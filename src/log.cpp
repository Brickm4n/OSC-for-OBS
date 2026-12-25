// log.cpp
#include "log.hpp"

#include <obs.h>

#include <mutex>

namespace oscobs {

namespace {
LogSink g_sink;
std::mutex g_sinkMtx;
} // namespace

void setLogSink(LogSink sink)
{
	std::lock_guard<std::mutex> lock(g_sinkMtx);
	g_sink = std::move(sink);
}

void logLine(const std::string &line)
{
	blog(LOG_INFO, "[osc-for-obs] %s", line.c_str());

	LogSink sink;
	{
		std::lock_guard<std::mutex> lock(g_sinkMtx);
		sink = g_sink;
	}
	if (sink)
		sink(line);
}

} // namespace oscobs