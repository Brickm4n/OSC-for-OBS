// dock.hpp - OBS dock UI for the OSC-for-OBS plugin (port of the Electron
// app's configuration window + log + OSC tester)
#pragma once

#include <QDockWidget>

#include <QString>
#include <QStringList>

class QCheckBox;
class QCompleter;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QStringListModel;
class QTimer;

namespace oscobs {

class CommandProcessor;

class Dock : public QDockWidget {
	Q_OBJECT

public:
	explicit Dock(QWidget *parent = nullptr);

	void setProcessor(CommandProcessor *processor);
	void refreshFromSettings();

protected:
	// Handles the tester line's Up/Down (history) and Tab (completion) keys.
	bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
	void onApply();
	void onReset();
	void onTestSend();
	void onLogLine(const QString &line);
	void updateStatus();
	void updateCompletion();

private:
	void buildUi();

	// --- tester history & completion helpers ---
	void handleHistoryKey(int direction); // -1 = up, +1 = down
	void tabComplete();
	void acceptCompletion();
	void replaceCurrentToken(const QString &replacement);
	QString currentToken() const;
	QString previousWord() const;
	QStringList candidatesForCurrentInput() const;
	QStringList completionCandidates(const QString &token) const;
	void suppressCompletionPopup();

	QCheckBox *m_enabled = nullptr;
	QLineEdit *m_inIp = nullptr;
	QLineEdit *m_inPort = nullptr;

	QCheckBox *m_feedback = nullptr;
	QCheckBox *m_touchOsc = nullptr;
	QLineEdit *m_outIp = nullptr;
	QLineEdit *m_outPort = nullptr;
	QLineEdit *m_prefix = nullptr;
	QLineEdit *m_suffix = nullptr;

	QPushButton *m_apply = nullptr;
	QPushButton *m_reset = nullptr;

	QPlainTextEdit *m_log = nullptr;
	QLineEdit *m_test = nullptr;
	QPushButton *m_testSend = nullptr;

	QLabel *m_status = nullptr;
	QTimer *m_statusTimer = nullptr;

	// Tester line: autocomplete + command history
	QCompleter *m_completer = nullptr;
	QStringListModel *m_completionModel = nullptr;
	QStringList m_history; // oldest -> newest
	int m_historyPos = 0;  // m_history.size() means "typing a new command"
	QString m_historyDraft;
	bool m_inHistory = false;

	CommandProcessor *m_processor = nullptr;
};

// Creates and registers the dock with the OBS frontend. Call on the UI thread
// once the main window exists.
void showDock(QWidget *mainWindow);

} // namespace oscobs