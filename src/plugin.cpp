// plugin.cpp - OBS module entry points and plugin lifecycle.
//
// "OSC for OBS" as a native OBS plugin: instead of a separate Electron app
// bridging OSC -> obs-websocket -> OBS, the OSC server runs inside OBS and
// talks to libobs directly.
//
// Lineage & license: independent C++ reimplementation of the OSC command
// protocol of "OSC for OBS" by Joe Shea (MIT, preserved under legacy/).
// Links libobs / obs-frontend-api (OBS Studio, GPL-2.0) -> this plugin is
// distributed under GPL-2.0-only. See LICENSE and README.md.
#include "plugin.hpp"

#include "commands.hpp"
#include "dock.hpp"
#include "feedback.hpp"
#include "log.hpp"
#include "obs-control.hpp"
#include "settings.hpp"

#include <obs-module.h>
#include <obs-frontend-api.h>

#include <winsock2.h>
#include <ws2tcpip.h>

#include <memory>

// Required: provides obs_current_module(), used by obs_module_config_path()
OBS_DECLARE_MODULE();

namespace oscobs {

namespace {

OscServer g_server;
std::unique_ptr<CommandProcessor> g_processor;
bool g_started = false;

void startServerIfEnabled()
{
	const PluginSettings s = Settings::instance().snapshot();
	if (!s.enabled) {
		logLine("OSC input disabled");
		return;
	}

	std::string err;
	const bool ok = g_server.start(s.inIp, static_cast<uint16_t>(s.inPort),
				       [](const OscMessage &msg) { processor().post(msg); }, err);
	if (!ok) {
		logLine("ERROR: could not start OSC input server: " + err);
	} else {
		logLine("OSC input listening on " + s.inIp + ":" + std::to_string(s.inPort));
		logLine("OSC output sending to " + s.outIp + ":" + std::to_string(s.outPort));
		logLine("Scene feedback " + std::string(s.feedbackEnabled ? "enabled" : "disabled") +
			(s.touchOscMode ? " (TouchOSC mode)" : ""));
	}
}

void logSceneList()
{
	const std::vector<std::string> scenes = obsctl::sceneNames();
	logLine(std::to_string(scenes.size()) + " scenes available:");
	for (size_t i = 0; i < scenes.size(); ++i)
		logLine(std::to_string(i + 1) + " - " + scenes[i]);
}

void handleFrontendEvent(enum obs_frontend_event event, void *param)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING: {
		// The main window now exists: create the dock and start feedback.
		void *window = obs_frontend_get_main_window();
		if (window)
			showDock(static_cast<QWidget *>(window));
		feedbackInit();
		logSceneList();
		logLine("-- Reference docs/osc-commands.md for all OSC commands --");
		break;
	}
	case OBS_FRONTEND_EVENT_EXIT:
		Settings::instance().save();
		break;
	default:
		break;
	}

	// Forward to the feedback module (scene/stream/recording notifications)
	feedbackFrontendEvent(event, param);
}

// obs_frontend_add_event_callback expects a C-linkage function pointer
extern "C" void pluginFrontendEventBridge(enum obs_frontend_event event, void *param)
{
	handleFrontendEvent(event, param);
}

} // namespace

void pluginStart()
{
	if (g_started)
		return;
	g_started = true;

	g_processor = std::make_unique<CommandProcessor>();
	g_processor->start();

	startServerIfEnabled();

	obs_frontend_add_event_callback(pluginFrontendEventBridge, nullptr);
	logLine("OSC for OBS plugin loaded");
}

void pluginStop()
{
	if (!g_started)
		return;
	g_started = false;

	commands::stopAllTextLoops();
	feedbackShutdown();
	g_server.stop();
	if (g_processor) {
		g_processor->stop();
		g_processor.reset();
	}
}

void applySettings()
{
	g_server.stop();
	startServerIfEnabled();
	feedbackApplySettings();
}

std::string serverStatusLine()
{
	const PluginSettings s = Settings::instance().snapshot();
	if (!s.enabled)
		return "OSC input: disabled";
	if (g_server.running())
		return "OSC input: listening on " + s.inIp + ":" + std::to_string(g_server.port());
	return "OSC input: not listening (" + s.inIp + ":" + std::to_string(s.inPort) + ")";
}

CommandProcessor &processor()
{
	return *g_processor;
}

} // namespace oscobs

// ---- OBS module entry points -------------------------------------------------

extern "C" {

bool obs_module_load(void)
{
	WSADATA wsaData;
	WSAStartup(MAKEWORD(2, 2), &wsaData);

	oscobs::Settings::instance().load();
	oscobs::pluginStart();
	return true;
}

void obs_module_unload(void)
{
	oscobs::pluginStop();
	WSACleanup();
}

const char *obs_module_name(void)
{
	return "OSC for OBS";
}

const char *obs_module_description(void)
{
	return "Control OBS via OSC (Open Sound Control) - native plugin port of OSC for OBS";
}

} // extern "C"