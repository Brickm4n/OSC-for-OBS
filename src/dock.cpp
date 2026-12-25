// dock.cpp
#include "dock.hpp"

#include "commands.hpp"
#include "log.hpp"
#include "obs-control.hpp"
#include "plugin.hpp"
#include "processor.hpp"
#include "settings.hpp"

#include <QCheckBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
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
	m_test->setPlaceholderText(QStringLiteral("/scene Wide   (test an OSC command)"));
	m_testSend = new QPushButton(QStringLiteral("Send"), root);
	connect(m_testSend, &QPushButton::clicked, this, &Dock::onTestSend);
	connect(m_test, &QLineEdit::returnPressed, this, &Dock::onTestSend);
	testLayout->addWidget(m_test, 1);
	testLayout->addWidget(m_testSend);
	layout->addLayout(testLayout);

	setWidget(root);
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

void showDock(QWidget *mainWindow)
{
	auto *dock = new Dock(mainWindow);
	dock->setProcessor(&processor());
	obs_frontend_add_dock_by_id(kDockId, "OSC for OBS", dock);
}

} // namespace oscobs