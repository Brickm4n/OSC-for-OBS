// settings.cpp
#include "settings.hpp"

#include <obs.h>
#include <obs-module.h>
#include <util/bmem.h>

#include <direct.h>
#include <fstream>
#include <sstream>

namespace oscobs {

namespace {

std::string configFilePath()
{
	// %APPDATA%/obs-studio/plugin_config/osc-for-obs/config.json
	const char *path = obs_module_config_path("config.json");
	if (!path)
		return {};
	std::string result(path);
	bfree(const_cast<char *>(path));
	return result;
}

void ensureDirectory(const std::string &filePath)
{
	const size_t slash = filePath.find_last_of("\\/");
	if (slash == std::string::npos)
		return;
	const std::string dir = filePath.substr(0, slash);
	_mkdir(dir.c_str());
}

} // namespace

Settings &Settings::instance()
{
	static Settings settings;
	return settings;
}

void Settings::load()
{
	std::lock_guard<std::mutex> lock(mtx);

	const std::string path = configFilePath();
	if (path.empty())
		return;

	std::ifstream file(path, std::ios::binary);
	if (!file.is_open())
		return; // first run: keep defaults

	std::ostringstream ss;
	ss << file.rdbuf();
	const std::string json = ss.str();
	if (json.empty())
		return;

	obs_data_t *data = obs_data_create_from_json(json.c_str());
	if (!data)
		return;

	auto getBool = [&](const char *key, bool def) {
		return obs_data_has_user_value(data, key) ? obs_data_get_bool(data, key) : def;
	};
	auto getStr = [&](const char *key, const char *def) {
		return obs_data_has_user_value(data, key) ? obs_data_get_string(data, key) : std::string(def);
	};
	auto getInt = [&](const char *key, int def) {
		return obs_data_has_user_value(data, key) ? obs_data_get_int(data, key) : def;
	};

	current.enabled = getBool("enabled", current.enabled);
	current.inIp = getStr("inIp", current.inIp.c_str());
	current.inPort = getInt("inPort", current.inPort);
	current.feedbackEnabled = getBool("feedbackEnabled", current.feedbackEnabled);
	current.touchOscMode = getBool("touchOscMode", current.touchOscMode);
	current.outIp = getStr("outIp", current.outIp.c_str());
	current.outPort = getInt("outPort", current.outPort);
	current.outPrefix = getStr("outPrefix", current.outPrefix.c_str());
	current.outSuffix = getStr("outSuffix", current.outSuffix.c_str());

	obs_data_release(data);
}

void Settings::save()
{
	std::lock_guard<std::mutex> lock(mtx);

	const std::string path = configFilePath();
	if (path.empty())
		return;
	ensureDirectory(path);

	obs_data_t *data = obs_data_create();
	obs_data_set_bool(data, "enabled", current.enabled);
	obs_data_set_string(data, "inIp", current.inIp.c_str());
	obs_data_set_int(data, "inPort", current.inPort);
	obs_data_set_bool(data, "feedbackEnabled", current.feedbackEnabled);
	obs_data_set_bool(data, "touchOscMode", current.touchOscMode);
	obs_data_set_string(data, "outIp", current.outIp.c_str());
	obs_data_set_int(data, "outPort", current.outPort);
	obs_data_set_string(data, "outPrefix", current.outPrefix.c_str());
	obs_data_set_string(data, "outSuffix", current.outSuffix.c_str());

	obs_data_save_json(data, path.c_str());
	obs_data_release(data);
}

const PluginSettings &Settings::data() const
{
	return current;
}

PluginSettings &Settings::mutableData()
{
	return current;
}

PluginSettings Settings::snapshot() const
{
	std::lock_guard<std::mutex> lock(mtx);
	return current;
}

void Settings::apply(const PluginSettings &next)
{
	std::lock_guard<std::mutex> lock(mtx);
	current = next;
}

} // namespace oscobs