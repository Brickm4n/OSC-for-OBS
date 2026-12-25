// dock.cpp
#include "dock.hpp"

#include "commands.hpp"
#include "log.hpp"
#include "obs-control.hpp"
#include "plugin.hpp"
#include "processor.hpp"
#include "settings.hpp"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QCompleter>
#include <QEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QStringListModel>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include <obs-frontend-api.h>

namespace oscobs {

namespace {
constexpr const char *kDockId = "osc-for-obs-dock";
}

Dock::Dock(QWidget *parent) : QDockWidget(parent)
{
	setObjectName(kDockId);
	setWindowTitle(QStringLiteral("OSC for OBS"));
	setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable |
		    QDockWidget::DockWidgetClosable);
	buildUi();

	// Log lines originate on the UI thread (commands/feedback run there), but
	// marshal defensively in case a future caller logs from another thread.
	setLogSink([this](const std::string &line) {
		const QString text = QString::fromStdString(line);
		if (QThread::currentThread() == thread()) {
			onLogLine(text);
		} else {
			QMetaObject::invokeMethod(this, [this, text] { onLogLine(text); },
						  Qt::QueuedConnection);
		}
	});

	m_statusTimer = new QTimer(this);
	connect(m_statusTimer, &QTimer::timeout, this, &Dock::updateStatus);
	m_statusTimer->start(1000);

	refreshFromSettings();
	updateStatus();
}

void Dock::buildUi()
{
	auto *root = new QWidget;
	auto *layout = new QVBoxLayout(root);
	layout->setContentsMargins(8, 8, 8, 8);
	layout->setSpacing(6);

	// --- status ---
	m_status = new QLabel(root);
	m_status->setWordWrap(true);
	layout->addWidget(m_status);

	// --- OSC input ---
	auto *inGroup = new QGroupBox(QStringLiteral("OSC Input (to OBS)"), root);
	auto *inForm = new QFormLayout(inGroup);
	inForm->setContentsMargins(8, 4, 8, 4);
	m_enabled = new QCheckBox(QStringLiteral("Enable OSC input"), inGroup);
	inForm->addRow(m_enabled);
	m_inIp = new QLineEdit(inGroup);
	inForm->addRow(QStringLiteral("Bind IP:"), m_inIp);
	m_inPort = new QLineEdit(inGroup);
	inForm->addRow(QStringLiteral("Port:"), m_inPort);
	layout->addWidget(inGroup);

	// --- OSC output ---
	auto *outGroup = new QGroupBox(QStringLiteral("OSC Output (from OBS)"), root);
	auto *outForm = new QFormLayout(outGroup);
	outForm->setContentsMargins(8, 4, 8, 4);
	m_feedback = new QCheckBox(QStringLiteral("Send OSC on active scene change"), outGroup);
	outForm->addRow(m_feedback);
	m_touchOsc = new QCheckBox(QStringLiteral("TouchOSC feedback mode"), outGroup);
	outForm->addRow(m_touchOsc);
	m_outIp = new QLineEdit(outGroup);
	outForm->addRow(QStringLiteral("Output IP:"), m_outIp);
	m_outPort = new QLineEdit(outGroup);
	outForm->addRow(QStringLiteral("Output Port:"), m_outPort);
	m_prefix = new QLineEdit(outGroup);
	outForm->addRow(QStringLiteral("Prefix:"), m_prefix);
	m_suffix = new QLineEdit(outGroup);
	outForm->addRow(QStringLiteral("Suffix:"), m_suffix);
	layout->addWidget(outGroup);

	// --- buttons ---
	auto *buttons = new QVBoxLayout;
	m_apply = new QPushButton(QStringLiteral("Apply && Save"), root);
	m_reset = new QPushButton(QStringLiteral("Reset to Defaults"), root);
	connect(m_apply, &QPushButton::clicked, this, &Dock::onApply);
	connect(m_reset, &QPushButton::clicked, this, &Dock::onReset);
	buttons->addWidget(m_apply);
	buttons->addWidget(m_reset);
	layout->addLayout(buttons);

	// --- log ---
	auto *logGroup = new QGroupBox(QStringLiteral("Log"), root);
	auto *logLayout = new QVBoxLayout(logGroup);
	logLayout->setContentsMargins(4, 4, 4, 4);
	m_log = new QPlainTextEdit(logGroup);
	m_log->setReadOnly(true);
	m_log->setMaximumBlockCount(1000);
	m_log->setMinimumHeight(120);
	logLayout->addWidget(m_log);
	layout->addWidget(logGroup, 1);

	// --- OSC tester ---
	auto *testLayout = new QHBoxLayout;
	m_test = new QLineEdit(root);
	m_test->setPlaceholderText(QStringLiteral("/scene Wide   (Up/Down: history, Tab: complete)"));
	m_testSend = new QPushButton(QStringLiteral("Send"), root);
	connect(m_testSend, &QPushButton::clicked, this, &Dock::onTestSend);
	connect(m_test, &QLineEdit::returnPressed, this, &Dock::onTestSend);
	testLayout->addWidget(m_test, 1);
	testLayout->addWidget(m_testSend);
	layout->addLayout(testLayout);

	setWidget(root);

	// --- tester autocomplete (popup) + history keys ---
	m_completionModel = new QStringListModel(this);
	m_completer = new QCompleter(m_completionModel, m_test);
	m_completer->setCompletionMode(QCompleter::PopupCompletion);
	m_completer->setFilterMode(Qt::MatchStartsWith);
	m_completer->setCaseSensitivity(Qt::CaseInsensitive);
	m_completer->setMaxVisibleItems(12);
	m_completer->setWidget(m_test);
	m_test->installEventFilter(this);
	m_historyPos = 0;

	connect(m_test, &QLineEdit::textChanged, this, &Dock::updateCompletion);
	connect(m_test, &QLineEdit::cursorPositionChanged, this, &Dock::updateCompletion);
}

void Dock::setProcessor(CommandProcessor *processor)
{
	m_processor = processor;
}

void Dock::refreshFromSettings()
{
	const PluginSettings s = Settings::instance().snapshot();
	m_enabled->setChecked(s.enabled);
	m_inIp->setText(QString::fromStdString(s.inIp));
	m_inPort->setText(QString::number(s.inPort));
	m_feedback->setChecked(s.feedbackEnabled);
	m_touchOsc->setChecked(s.touchOscMode);
	m_outIp->setText(QString::fromStdString(s.outIp));
	m_outPort->setText(QString::number(s.outPort));
	m_prefix->setText(QString::fromStdString(s.outPrefix));
	m_suffix->setText(QString::fromStdString(s.outSuffix));
}

void Dock::onApply()
{
	PluginSettings s = Settings::instance().snapshot();
	s.enabled = m_enabled->isChecked();
	s.inIp = m_inIp->text().trimmed().toStdString();
	s.inPort = m_inPort->text().trimmed().toUInt(nullptr, 10);
	s.feedbackEnabled = m_feedback->isChecked();
	s.touchOscMode = m_touchOsc->isChecked();
	s.outIp = m_outIp->text().trimmed().toStdString();
	s.outPort = m_outPort->text().trimmed().toUInt(nullptr, 10);
	s.outPrefix = m_prefix->text().toStdString();
	s.outSuffix = m_suffix->text().toStdString();

	if (s.inIp.empty())
		s.inIp = "0.0.0.0";
	if (s.outIp.empty())
		s.outIp = "127.0.0.1";

	Settings::instance().apply(s);
	Settings::instance().save();
	applySettings(); // restarts server/client with new values
	refreshFromSettings();
	updateStatus();
}

void Dock::onReset()
{
	PluginSettings defaults;
	Settings::instance().apply(defaults);
	Settings::instance().save();
	applySettings();
	refreshFromSettings();
	updateStatus();
	logLine("Settings reset to defaults");
}

void Dock::onTestSend()
{
	if (!m_processor)
		return;
	const QString text = m_test->text().trimmed();
	if (text.isEmpty())
		return;

	// Very small test-message syntax: "/address arg1 arg2 ..."
	const QStringList tokens = text.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
	if (tokens.isEmpty() || !tokens.first().startsWith('/')) {
		logLine("Tester: message must start with an OSC address, e.g. /scene Wide");
		return;
	}

	OscMessage msg;
	msg.address = tokens.first().toStdString();
	for (int i = 1; i < tokens.size(); ++i) {
		const QString token = tokens.at(i);
		bool ok = false;
		const double value = token.toDouble(&ok);
		if (ok && token.contains('.'))
			msg.args.push_back(OscArg::makeFloat(static_cast<float>(value)));
		else if (ok)
			msg.args.push_back(OscArg::makeInt(static_cast<int32_t>(value)));
		else
			msg.args.push_back(OscArg::makeString(token.toStdString()));
	}
	m_processor->postLocal(std::move(msg));

	// Remember the command in history (skip exact duplicates of the newest)
	const QString sent = m_test->text().trimmed();
	if (!sent.isEmpty() && (m_history.isEmpty() || m_history.last() != sent)) {
		m_history.append(sent);
		while (m_history.size() > 100)
			m_history.removeFirst();
	}
	m_historyPos = m_history.size();
	m_inHistory = false;
	m_historyDraft.clear();
	m_test->clear();
}

void Dock::onLogLine(const QString &line)
{
	m_log->appendPlainText(line);
}

void Dock::updateStatus()
{
	QString status = QString::fromStdString(serverStatusLine());
	if (commands::hasActiveItem())
		status += QStringLiteral("\nSelected item: %1")
				   .arg(QString::fromStdString(commands::activeItemDescription()));
	m_status->setText(status);
}

// ---------------------------------------------------------------------------
// Tester line: command history + context-aware autocomplete
// ---------------------------------------------------------------------------

namespace {

// Static top-level OSC commands. Path-style commands with dynamic segments
// (e.g. /[scene]/[source]/visible) are completed from the live OBS project
// in Dock::completionCandidates().
const QStringList kCommands = {
	"/scene",
	"/previewScene",
	"/studioTransition",
	"/go",
	"/back",
	"/setRecording",
	"/startRecording",
	"/stopRecording",
	"/pauseRecording",
	"/resumeRecording",
	"/toggleRecording",
	"/setStreaming",
	"/startStreaming",
	"/stopStreaming",
	"/toggleStreaming",
	"/setVirtualCam",
	"/startVirtualCam",
	"/stopVirtualCam",
	"/toggleVirtualCam",
	"/setStudioMode",
	"/enableStudioMode",
	"/disableStudioMode",
	"/toggleStudioMode",
	"/setSceneCollection",
	"/setProfile",
	"/logAllSceneItems",
	"/addSceneItem",
	"/select",
	"/move",
	"/movex",
	"/movey",
	"/align",
	"/size",
	"/spin",
	"/getSceneItemTransform",
	"/fitToScreen",
	"/duplicateCurrentScene",
	"/rename",
	"/sendCC",
	"/startOutput",
	"/stopOutput",
	"/listOutputs",
	"/takeScreenshot",
	"/openExternal",
	"/keypress",
	"/getSourceSettings",
};

// Verbs after "/[source]/" (no leading slash; paths are assembled)
const QStringList kSourceVerbs = {
	"setText",
	"mute",
	"unmute",
	"audioToggle",
	"volume",
	"monitorOff",
	"monitorOnly",
	"monitorAndOutput",
	"mediaPlay",
	"mediaPause",
	"mediaRestart",
	"mediaStop",
	"mediaCursor",
	"refreshBrowser",
	"getTextFreetype",
	"getTextGDI",
};

// Verbs after "/[source]/[filter]/"
const QStringList kFilterVerbs = {
	"filterVisibility",
	"opacity",
	"gamma",
	"contrast",
	"brightness",
	"saturation",
	"hueShift",
};

// Verbs after "/[scene]/[source]/"
const QStringList kSceneItemVerbs = {
	"visible",
	"position",
	"scale",
	"rotate",
	"alignment",
};

} // namespace

QString Dock::currentToken() const
{
	const QString text = m_test->text();
	const int pos = m_test->cursorPosition();
	int start = text.lastIndexOf(QLatin1Char(' '), pos - 1);
	start = (start < 0) ? 0 : start + 1;
	return text.mid(start, pos - start);
}

QString Dock::previousWord() const
{
	const QString text = m_test->text();
	int end = m_test->cursorPosition() - currentToken().length();
	while (end > 0 && text.at(end - 1) == QLatin1Char(' '))
		--end;
	int start = end;
	while (start > 0 && text.at(start - 1) != QLatin1Char(' '))
		--start;
	return text.mid(start, end - start);
}

QStringList Dock::candidatesForCurrentInput() const
{
	const QString token = currentToken();

	if (token.startsWith(QLatin1Char('/')))
		return completionCandidates(token);

	// Argument position: after /scene or /previewScene, complete scene names
	// (spaced form, like the argument syntax)
	if (!token.isEmpty()) {
		const QString prev = previousWord();
		if (prev == QLatin1String("/scene") || prev == QLatin1String("/previewScene")) {
			QStringList out;
			for (const std::string &scene : obsctl::sceneNames()) {
				const QString name = QString::fromStdString(scene);
				if (name.startsWith(token, Qt::CaseInsensitive))
					out << name;
			}
			return out;
		}
	}
	return {};
}

QStringList Dock::completionCandidates(const QString &token) const
{
	QStringList out;
	if (token.isEmpty() || token.at(0) != QLatin1Char('/'))
		return out;

	const auto addMatches = [&](const QStringList &names, const QString &prefix,
				    const QString &filter) {
		for (const QString &name : names) {
			if (name.startsWith(filter, Qt::CaseInsensitive))
				out << prefix + name;
		}
	};

	// Resolve an underscore-form scene name back to the real name
	const auto resolveScene = [&](const QString &usName) -> QString {
		for (const std::string &scene : obsctl::sceneNames()) {
			const QString candidate = QString::fromStdString(obsctl::sp2us(scene));
			if (candidate.compare(usName, Qt::CaseInsensitive) == 0)
				return candidate;
		}
		return {};
	};
	const auto sourcesOf = [&](const QString &sceneUsName) -> QStringList {
		const QString resolved = resolveScene(sceneUsName);
		if (resolved.isEmpty())
			return {};
		QStringList result;
		obs_source_t *source =
			obsctl::findSourceByName(obsctl::us2sp(resolved.toStdString()).c_str());
		if (source) {
			obs_scene_t *scene = obs_scene_from_source(source); // borrowed
			for (const auto &item : obsctl::sceneItemsUIOrder(scene))
				result << QString::fromStdString(obsctl::sp2us(item.first));
			obs_source_release(source);
		}
		return result;
	};
	const auto filtersOf = [&](const QString &sourceUsName) -> QStringList {
		obs_source_t *source =
			obsctl::findSourceByName(obsctl::us2sp(sourceUsName.toStdString()).c_str());
		QStringList result;
		if (source) {
			for (const std::string &filter : obsctl::filterNames(source))
				result << QString::fromStdString(obsctl::sp2us(filter));
			obs_source_release(source);
		}
		return result;
	};
	const auto sourceExists = [&](const QString &usName) {
		obs_source_t *source =
			obsctl::findSourceByName(obsctl::us2sp(usName.toStdString()).c_str());
		if (source)
			obs_source_release(source);
		return source != nullptr;
	};

	const QStringList parts = token.split(QLatin1Char('/'), Qt::KeepEmptyParts);
	// parts[0] == "" for tokens starting with '/'

	if (parts.size() <= 2) {
		// Completing the command head itself
		for (const QString &command : kCommands) {
			if (command.startsWith(token, Qt::CaseInsensitive))
				out << command;
		}
		return out;
	}

	const QString lastSeg = parts.last();
	QString left = token;
	left.chop(lastSeg.length()); // e.g. "/scene/" or "/Wide/"

	const QString head = parts[1];
	const bool headIsSceneKeyword =
		head.compare("scene", Qt::CaseInsensitive) == 0 ||
		head.compare("previewScene", Qt::CaseInsensitive) == 0 ||
		head.compare("select", Qt::CaseInsensitive) == 0;

	if (parts.size() == 3) {
		if (headIsSceneKeyword) {
			// /scene/<...>, /previewScene/<...>, /select/<...> -> scene names
			for (const std::string &scene : obsctl::sceneNames()) {
				const QString us = QString::fromStdString(obsctl::sp2us(scene));
				if (us.startsWith(lastSeg, Qt::CaseInsensitive))
					out << left + us;
			}
		} else if (!resolveScene(head).isEmpty()) {
			// /[scene]/<...> -> sources in that scene
			addMatches(sourcesOf(head), left, lastSeg);
		} else if (sourceExists(head)) {
			// /[source]/<...> -> filters and source-level verbs
			addMatches(filtersOf(head), left, lastSeg);
			addMatches(kSourceVerbs, left, lastSeg);
		}
		return out;
	}

	if (parts.size() == 4) {
		const QString seg2 = parts[2];
		if (headIsSceneKeyword) {
			// /scene/[scene]/<...> -> sources in the named scene
			addMatches(sourcesOf(seg2), left, lastSeg);
		} else if (!resolveScene(head).isEmpty()) {
			// /[scene]/[source]/<...> -> scene-item verbs
			addMatches(kSceneItemVerbs, left, lastSeg);
		} else if (sourceExists(head)) {
			// /[source]/[filter]/<...> -> filter verbs
			addMatches(kFilterVerbs, left, lastSeg);
		}
	}
	// Deeper paths: nothing left to complete
	return out;
}

void Dock::updateCompletion()
{
	const QString token = currentToken();
	const QStringList candidates = candidatesForCurrentInput();
	m_completionModel->setStringList(candidates);
	m_completer->setCompletionPrefix(token);
}

void Dock::suppressCompletionPopup()
{
	m_completer->setCompletionPrefix(QString());
	m_completer->popup()->hide();
}

void Dock::replaceCurrentToken(const QString &replacement)
{
	const QString token = currentToken();
	const int pos = m_test->cursorPosition();
	const int start = pos - token.length();
	m_test->setText(m_test->text().left(start) + replacement + m_test->text().mid(pos));
	m_test->setSelection(start + replacement.length(), 0);
}

void Dock::acceptCompletion()
{
	QString completion = m_completer->currentCompletion();
	if (completion.isEmpty()) {
		const QStringList candidates = candidatesForCurrentInput();
		if (!candidates.isEmpty())
			completion = candidates.first();
	}
	if (completion.isEmpty())
		return;
	replaceCurrentToken(completion);
	suppressCompletionPopup();
}

void Dock::tabComplete()
{
	if (m_completer->popup()->isVisible()) {
		acceptCompletion();
		return;
	}

	const QStringList candidates = candidatesForCurrentInput();
	if (candidates.isEmpty())
		return;

	// Insert the longest common prefix of all candidates
	QString best = candidates.first();
	for (const QString &candidate : candidates) {
		int i = 0;
		const int limit = qMin(best.length(), candidate.length());
		while (i < limit && best.at(i).toLower() == candidate.at(i).toLower())
			++i;
		best = best.left(i);
	}
	const QString token = currentToken();
	if (best.length() > token.length()) {
		replaceCurrentToken(best);
		suppressCompletionPopup();
	}
}

void Dock::handleHistoryKey(int direction)
{
	if (m_history.isEmpty())
		return;

	if (!m_inHistory) {
		// Entering history mode: keep whatever was being typed
		m_historyDraft = m_test->text();
		m_historyPos = m_history.size();
		m_inHistory = true;
	}

	if (direction < 0) {
		if (m_historyPos > 0)
			--m_historyPos;
	} else if (m_historyPos < m_history.size()) {
		++m_historyPos;
	}

	m_test->setText(m_historyPos >= m_history.size() ? m_historyDraft
							 : m_history.at(m_historyPos));
	m_test->setSelection(m_test->text().length(), 0);
	suppressCompletionPopup();
}

bool Dock::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == m_test && event->type() == QEvent::KeyPress) {
		auto *key = static_cast<QKeyEvent *>(event);
		switch (key->key()) {
		case Qt::Key_Up:
			handleHistoryKey(-1);
			return true;
		case Qt::Key_Down:
			handleHistoryKey(1);
			return true;
		case Qt::Key_Tab:
		case Qt::Key_Backtab:
			tabComplete();
			return true;
		case Qt::Key_Return:
		case Qt::Key_Enter:
			if (m_completer->popup()->isVisible()) {
				// Enter accepts the highlighted completion; press again to send
				acceptCompletion();
				return true;
			}
			break;
		default:
			break;
		}
	}
	return QDockWidget::eventFilter(watched, event);
}

void showDock(QWidget *mainWindow)
{
	auto *dock = new Dock(mainWindow);
	dock->setProcessor(&processor());
	obs_frontend_add_dock_by_id(kDockId, "OSC for OBS", dock);
}

} // namespace oscobs