// feedback.cpp - OBS -> OSC feedback.
//
// Port of the app's obs.on(...) handlers. The app relied on obs-websocket
// events (InputVolumeChanged, SceneItemEnableStateChanged, ...); those are not
// exposed to out-of-tree plugins, so state-based feedback is produced by a
// 500ms poller that diffs against the last seen state and sends the same OSC
// messages the app sent.
#include "feedback.hpp"

#include "log.hpp"
#include "obs-control.hpp"
#include "settings.hpp"

#include <windows.h>

#include <QTimer>

#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

namespace oscobs {

using namespace obsctl;

namespace {

OscClient g_client;
QTimer *g_pollTimer = nullptr;
bool g_initialized = false;

// --- state caches for change detection ---------------------------------------

std::string g_lastScene;
std::vector<std::pair<std::string, bool>> g_lastItems;
std::map<std::string, double> g_lastVolume;
std::map<std::string, bool> g_lastMuted;
std::map<std::string, int> g_lastMediaState;
DWORD g_streamStartTick = 0;

std::string toHHMMSS(uint64_t totalSeconds)
{
	const uint64_t hours = totalSeconds / 3600;
	const uint64_t minutes = (totalSeconds % 3600) / 60;
	const uint64_t seconds = totalSeconds % 60;

	char buf[32];
	std::snprintf(buf, sizeof(buf), "%02llu:%02llu:%02llu",
		      static_cast<unsigned long long>(hours),
		      static_cast<unsigned long long>(minutes),
		      static_cast<unsigned long long>(seconds));
	return buf;
}

double round2(double v)
{
	return std::round(v * 100.0) / 100.0;
}

bool feedbackActive()
{
	const PluginSettings &s = Settings::instance().snapshot();
	return s.feedbackEnabled;
}

bool touchOscActive()
{
	const PluginSettings &s = Settings::instance().snapshot();
	return s.feedbackEnabled && s.touchOscMode;
}

void sendSceneNotification(const std::string &sceneName)
{
	const PluginSettings &s = Settings::instance().snapshot();
	const std::string address = s.outPrefix + sp2us(sceneName) + s.outSuffix;
	g_client.sendString(address, "1");
	logLine("OSC OUT: " + address + " 1");
}

void sendTouchOscTransitionInfo()
{
	g_client.sendString("/transitionType", currentTransitionName());
	g_client.sendInt("/transitionDuration", currentTransitionDuration());
}

void refreshTouchOscItems()
{
	// Reset the first 50 TouchOSC slots, then fill in the real list
	for (int i = 0; i < 50; ++i) {
		g_client.sendInt("/item/" + std::to_string(i) + "/visibility", 0);
		g_client.sendString("/item/" + std::to_string(i) + "/name", "-");
	}

	obs_source_t *sceneSource = currentProgramSceneRef();
	if (!sceneSource)
		return;
	obs_scene_t *scene = obs_scene_from_source(sceneSource);
	const std::vector<std::pair<std::string, bool>> items = sceneItemsUIOrder(scene);
	obs_source_release(sceneSource);

	for (size_t i = 0; i < items.size(); ++i) {
		g_client.sendInt("/item/" + std::to_string(i) + "/visibility", items[i].second ? 1 : 0);
		g_client.sendString("/item/" + std::to_string(i) + "/name", items[i].first);
	}
	sendTouchOscTransitionInfo();

	g_lastScene = currentProgramSceneName();
	g_lastItems = items;
}

void sendStats()
{
	const Stats stats = getStats();

	g_client.sendString("/fps", std::to_string(static_cast<int>(stats.fps)) + " fps");

	uint64_t streamSeconds = 0;
	if (g_streamStartTick != 0 && streamingActive())
		streamSeconds = (GetTickCount() - g_streamStartTick) / 1000;
	g_client.sendString("/streamTime", toHHMMSS(streamSeconds));

	g_client.sendString("/cpuUsage",
			    std::to_string(static_cast<int>(std::round(stats.cpuUsage))) + "% cpu");
	g_client.sendString("/freeDiskSpace",
			    std::to_string(stats.freeDiskSpaceMB) + " free disk space");
	g_client.sendString("/memoryUsage",
			    std::to_string(stats.memoryUsageMB) + " memory usage");
	g_client.sendString("/kbpsEncoder",
			    std::to_string(static_cast<int>(std::round(stats.kbpsEncoder))) + " kbps");
}

void pollSourceState(obs_source_t *source, const std::string &sourceName)
{
	// Volume (sent as a float so TouchOSC faders track it)
	const double volume = round2(getVolume(source));
	auto volIt = g_lastVolume.find(sourceName);
	if (volIt == g_lastVolume.end() || volIt->second != volume) {
		g_lastVolume[sourceName] = volume;
		if (volIt != g_lastVolume.end()) { // only report changes, not first sight
			g_client.sendFloat("/" + sp2us(sourceName) + "/volume", static_cast<float>(volume));
		}
	}

	// Mute
	const bool muted = isMuted(source);
	auto muteIt = g_lastMuted.find(sourceName);
	if (muteIt == g_lastMuted.end() || muteIt->second != muted) {
		g_lastMuted[sourceName] = muted;
		if (muteIt != g_lastMuted.end()) {
			g_client.sendInt("/" + sp2us(sourceName) + "/audioToggle", muted ? 1 : 0);
		}
	}

	// Media playback state
	const int state = static_cast<int>(obs_source_media_get_state(source));
	auto stateIt = g_lastMediaState.find(sourceName);
	if (stateIt == g_lastMediaState.end() || stateIt->second != state) {
		g_lastMediaState[sourceName] = state;
		if (stateIt != g_lastMediaState.end()) {
			const std::string base = "/" + sp2us(sourceName);
			const bool playing = state == OBS_MEDIA_STATE_PLAYING || state == OBS_MEDIA_STATE_BUFFERING ||
					     state == OBS_MEDIA_STATE_OPENING;
			const bool paused = state == OBS_MEDIA_STATE_PAUSED;
			const bool stopped = state == OBS_MEDIA_STATE_STOPPED || state == OBS_MEDIA_STATE_ENDED;
			if (playing || paused || stopped) {
				g_client.sendInt(base + "/mediaPlay", playing ? 1 : 0);
				g_client.sendInt(base + "/mediaPause", paused ? 1 : 0);
				g_client.sendInt(base + "/mediaStop", stopped ? 1 : 0);
			}
		}
	}
}

void pollTick()
{
	if (!touchOscActive())
		return;

	// --- scene items (visibility, names, order) ---
	obs_source_t *sceneSource = currentProgramSceneRef();
	std::vector<std::pair<std::string, bool>> items;
	std::string sceneName;
	if (sceneSource) {
		sceneName = obs_source_get_name(sceneSource);
		obs_scene_t *scene = obs_scene_from_source(sceneSource);
		items = sceneItemsUIOrder(scene);
		obs_source_release(sceneSource);
	}

	if (sceneName != g_lastScene || items != g_lastItems) {
		const bool sameShape = (items.size() == g_lastItems.size());
		bool namesMatch = sameShape;
		if (sameShape) {
			for (size_t i = 0; i < items.size(); ++i) {
				if (items[i].first != g_lastItems[i].first) {
					namesMatch = false;
					break;
				}
			}
		}

		if (!sameShape || !namesMatch) {
			// structure changed (add/remove/rename/scene switch): full refresh
			refreshTouchOscItems();
		} else {
			// visibility-only changes: send per-item messages like the app did
			for (size_t i = 0; i < items.size(); ++i) {
				if (items[i].second != g_lastItems[i].second) {
					g_client.sendInt("/" + sp2us(sceneName) + "/" + sp2us(items[i].first) +
							     "/visible",
							 items[i].second ? 1 : 0);
				}
			}
			g_lastItems = items;
			g_lastScene = sceneName;
		}
	}

	// --- per-source audio/media state ---
	for (const auto &item : items) {
		obs_source_t *source = findSourceByName(item.first);
		if (source) {
			pollSourceState(source, item.first);
			obs_source_release(source);
		}
	}

	// --- stats while streaming/recording ---
	if (streamingActive() || recordingActive())
		sendStats();
}

} // namespace

OscClient &feedbackClient()
{
	return g_client;
}

void feedbackInit()
{
	if (g_initialized)
		return;

	std::string err;
	if (!g_client.isOpen() && !g_client.open(err))
		logLine("feedback: could not open OSC client: " + err);
	feedbackApplySettings();

	g_pollTimer = new QTimer();
	g_pollTimer->setInterval(500);
	QObject::connect(g_pollTimer, &QTimer::timeout, [] { pollTick(); });
	g_pollTimer->start();
	g_initialized = true;
	logLine("Feedback initialized");
}

void feedbackShutdown()
{
	if (g_pollTimer) {
		g_pollTimer->stop();
		g_pollTimer->deleteLater();
		g_pollTimer = nullptr;
	}
	g_client.close();
	g_initialized = false;
	g_lastScene.clear();
	g_lastItems.clear();
	g_lastVolume.clear();
	g_lastMuted.clear();
	g_lastMediaState.clear();
	g_streamStartTick = 0;
}

void feedbackApplySettings()
{
	const PluginSettings &s = Settings::instance().snapshot();
	g_client.setTarget(s.outIp, static_cast<uint16_t>(s.outPort));
}

void feedbackFrontendEvent(enum obs_frontend_event event, void *param)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_SCENE_CHANGED: {
		if (!feedbackActive())
			break;
		const std::string sceneName = currentProgramSceneName();
		if (sceneName.empty())
			break;
		const PluginSettings &s = Settings::instance().snapshot();
		if (!s.touchOscMode) {
			sendSceneNotification(sceneName);
		} else {
			refreshTouchOscItems();
			logLine("OSC OUT: scene changed -> " + sceneName);
		}
		break;
	}
	case OBS_FRONTEND_EVENT_TRANSITION_STOPPED:
		if (touchOscActive()) {
			const std::string sceneName = currentProgramSceneName();
			if (!sceneName.empty()) {
				g_client.sendString("/activeSceneCompleted", sceneName);
				sendTouchOscTransitionInfo();
			}
		}
		break;
	case OBS_FRONTEND_EVENT_TRANSITION_CHANGED:
	case OBS_FRONTEND_EVENT_TRANSITION_DURATION_CHANGED:
		if (touchOscActive())
			sendTouchOscTransitionInfo();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		g_streamStartTick = GetTickCount();
		if (touchOscActive()) {
			g_client.sendInt("/streaming", 1);
			logLine("OSC OUT: /streaming 1");
		}
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		g_streamStartTick = 0;
		if (touchOscActive()) {
			g_client.sendInt("/streaming", 0);
			logLine("OSC OUT: /streaming 0");
		}
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STARTED:
		if (touchOscActive()) {
			g_client.sendInt("/recording", 1);
			logLine("OSC OUT: /recording 1");
		}
		break;
	case OBS_FRONTEND_EVENT_RECORDING_STOPPED:
		if (touchOscActive()) {
			g_client.sendInt("/recording", 0);
			logLine("OSC OUT: /recording 0");
		}
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		feedbackShutdown();
		break;
	default:
		break;
	}
}

} // namespace oscobs