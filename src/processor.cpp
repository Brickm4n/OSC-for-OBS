// processor.cpp
#include "processor.hpp"

#include "commands.hpp"

#include <QTimer>

namespace oscobs {

CommandProcessor::CommandProcessor(QObject *parent) : QObject(parent) {}

CommandProcessor::~CommandProcessor()
{
	stop();
}

void CommandProcessor::post(OscMessage msg)
{
	{
		std::lock_guard<std::mutex> lock(mtx);
		queue.push_back(std::move(msg));
	}
}

void CommandProcessor::postLocal(OscMessage msg)
{
	// TouchOSC-style bundles can contain a samplerate element the app skipped
	if (msg.address.find("/_samplerate") != std::string::npos)
		return;
	commands::dispatch(msg);
}

void CommandProcessor::start()
{
	if (!timer) {
		timer = new QTimer(this);
		timer->setInterval(2); // ~2ms drain cadence: responsive, negligible CPU
		connect(timer, &QTimer::timeout, this, &CommandProcessor::drain);
		timer->start();
	}
}

void CommandProcessor::stop()
{
	if (timer) {
		timer->stop();
		timer->deleteLater();
		timer = nullptr;
	}
	std::lock_guard<std::mutex> lock(mtx);
	queue.clear();
}

void CommandProcessor::drain()
{
	std::deque<OscMessage> batch;
	{
		std::lock_guard<std::mutex> lock(mtx);
		if (queue.empty())
			return;
		batch.swap(queue);
	}
	for (OscMessage &msg : batch) {
		// Mirror the app: bundle elements containing /_samplerate are skipped
		if (msg.address.find("/_samplerate") != std::string::npos)
			continue;
		commands::dispatch(msg);
	}
}

} // namespace oscobs