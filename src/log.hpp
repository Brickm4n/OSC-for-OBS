// log.hpp - log bus feeding the dock's log view + the OBS log file
#pragma once

#include <functional>
#include <string>

namespace oscobs {

// Sink installed by the dock UI. Called for every log line.
using LogSink = std::function<void(const std::string &line)>;

void setLogSink(LogSink sink);

// Free-function helper used across the plugin. Also writes to the OBS log.
// Safe to call from any thread (the sink itself marshals to the UI thread).
void logLine(const std::string &line);

} // namespace oscobs