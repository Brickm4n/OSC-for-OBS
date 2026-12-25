// processor.hpp - marshals OSC messages from the server thread onto the UI
// thread, where all libobs/frontend calls are made.
#pragma once

#include "osc.hpp"

#include <QObject>

#include <deque>
#include <mutex>

class QTimer;

namespace oscobs {

class CommandProcessor : public QObject {
	Q_OBJECT

public:
	explicit CommandProcessor(QObject *parent = nullptr);
	~CommandProcessor() override;

	// Thread-safe: called from the OSC server thread.
	void post(OscMessage msg);

	// Inject a message directly (used by the dock's test input, UI thread).
	void postLocal(OscMessage msg);

	void start();
	void stop();

private:
	void drain();

	std::mutex mtx;
	std::deque<OscMessage> queue;
	QTimer *timer = nullptr;
};

} // namespace oscobs