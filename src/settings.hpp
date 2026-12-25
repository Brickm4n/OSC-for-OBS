// settings.hpp - persistent plugin configuration (JSON in plugin_config dir)
#pragma once

#include <mutex>
#include <string>

namespace oscobs {

struct PluginSettings {
	// OSC input (server)
	bool enabled = true;
	std::string inIp = "127.0.0.1";
	int inPort = 3333;

	// OSC output / feedback
	bool feedbackEnabled = false; // "Enable OSC Command Out on Active OBS Scene"
	bool touchOscMode = false;    // TouchOSC dynamic feedback
	std::string outIp = "127.0.0.1";
	int outPort = 53000;
	std::string outPrefix = "/cue/";
	std::string outSuffix = "/start";
};

class Settings {
public:
	static Settings &instance();

	void load();
	void save();

	const PluginSettings &data() const;
	PluginSettings &mutableData();

	// Thread-safe copy + replace helpers
	PluginSettings snapshot() const;
	void apply(const PluginSettings &next);

private:
	mutable std::mutex mtx;
	PluginSettings current;
};

} // namespace oscobs