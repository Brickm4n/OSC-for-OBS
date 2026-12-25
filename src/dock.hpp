// dock.hpp - OBS dock UI for the OSC-for-OBS plugin (port of the Electron
// app's configuration window + log + OSC tester)
#pragma once

#include <QDockWidget>

#include <QString>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTimer;

namespace oscobs {

class CommandProcessor;

class Dock : public QDockWidget {
	Q_OBJECT

public:
	explicit Dock(QWidget *parent = nullptr);

	void setProcessor(CommandProcessor *processor);
	void refreshFromSettings();

private slots:
	void onApply();
	void onReset();
	void onTestSend();
	void onLogLine(const QString &line);
	void updateStatus();

private:
	void buildUi();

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

	CommandProcessor *m_processor = nullptr;
};

// Creates and registers the dock with the OBS frontend. Call on the UI thread
// once the main window exists.
void showDock(QWidget *mainWindow);

} // namespace oscobs