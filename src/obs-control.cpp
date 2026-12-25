// obs-control.cpp
#include "obs-control.hpp"

#include <obs-frontend-api.h>
#include <util/bmem.h>

#include <windows.h>

#include <psapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>

#pragma warning(push)
#pragma warning(disable : 4996) // obs_source_set_monitoring_type is deprecated but still the only public path

namespace obsctl {

namespace {

bool isSceneSource(const obs_source_t *source)
{
	return source && strcmp(obs_source_get_id(source), "scene") == 0;
}

std::string obsDataToJson(obs_data_t *data)
{
	// obs_data_get_json returns a string cached by the data object - copy it.
	const char *json = obs_data_get_json(data);
	return json ? std::string(json) : std::string();
}

} // namespace

// --- name helpers -------------------------------------------------------------

std::string us2sp(const std::string &s)
{
	std::string out = s;
	std::replace(out.begin(), out.end(), '_', ' ');
	return out;
}

std::string sp2us(const std::string &s)
{
	std::string out = s;
	std::replace(out.begin(), out.end(), ' ', '_');
	return out;
}

// --- scenes -------------------------------------------------------------------

std::vector<std::string> sceneNames()
{
	std::vector<std::string> names;
	obs_enum_scenes(
		+[](void *param, obs_source_t *source) -> bool {
			auto *list = static_cast<std::vector<std::string> *>(param);
			list->push_back(obs_source_get_name(source));
			return true;
		},
		&names);
	return names;
}

std::string currentProgramSceneName()
{
	obs_source_t *scene = obs_frontend_get_current_scene();
	if (!scene)
		return {};
	std::string name = obs_source_get_name(scene);
	obs_source_release(scene);
	return name;
}

obs_source_t *currentProgramSceneRef()
{
	return obs_frontend_get_current_scene();
}

bool setCurrentProgramScene(obs_source_t *scene)
{
	if (!scene || !isSceneSource(scene))
		return false;
	obs_frontend_set_current_scene(scene);
	return true;
}

bool setCurrentProgramSceneByName(const std::string &name, std::string &err)
{
	obs_source_t *source = obs_get_source_by_name(name.c_str());
	if (!source) {
		err = "There is no scene or source named \"" + name + "\"";
		return false;
	}
	if (!isSceneSource(source)) {
		obs_source_release(source);
		err = "\"" + name + "\" is not a scene";
		return false;
	}
	obs_frontend_set_current_scene(source);
	obs_source_release(source);
	return true;
}

bool setCurrentPreviewSceneByName(const std::string &name, std::string &err)
{
	obs_source_t *source = obs_get_source_by_name(name.c_str());
	if (!source) {
		err = "There is no scene named \"" + name + "\"";
		return false;
	}
	if (!isSceneSource(source)) {
		obs_source_release(source);
		err = "\"" + name + "\" is not a scene";
		return false;
	}
	obs_frontend_set_current_preview_scene(source);
	obs_source_release(source);
	return true;
}

bool duplicateCurrentScene(std::string &err)
{
	obs_source_t *cur = obs_frontend_get_current_scene();
	if (!cur) {
		err = "no current scene";
		return false;
	}
	std::string baseName = obs_source_get_name(cur);
	obs_scene_t *scene = obs_scene_from_source(cur); // borrowed
	if (!scene) {
		obs_source_release(cur);
		err = "current scene is not a scene";
		return false;
	}

	// The app tried "<name> 2" then fell back to "<name> 2 3"
	std::string newName = baseName + " 2";
	if (obs_get_source_by_name(newName.c_str())) {
		newName = baseName + " 2 3";
		if (obs_get_source_by_name(newName.c_str())) {
			// find the first free "<name> 2 N"
			for (int i = 2; i < 1000; ++i) {
				std::string candidate = baseName + " 2 " + std::to_string(i + 1);
				if (!obs_get_source_by_name(candidate.c_str())) {
					newName = candidate;
					break;
				}
			}
		}
	}

	obs_scene_t *dup = obs_scene_duplicate(scene, newName.c_str(), OBS_SCENE_DUP_COPY);
	if (!dup) {
		obs_source_release(cur);
		err = "failed to duplicate scene";
		return false;
	}
	obs_scene_release(dup);
	obs_source_release(cur);
	return true;
}

bool addSceneItemToCurrentScene(const std::string &name, const std::string &kind, std::string &err)
{
	obs_source_t *cur = obs_frontend_get_current_scene();
	if (!cur) {
		err = "no current scene";
		return false;
	}
	obs_scene_t *scene = obs_scene_from_source(cur); // borrowed
	if (!scene) {
		obs_source_release(cur);
		err = "current scene is not a scene";
		return false;
	}

	obs_source_t *source = obs_source_create(kind.c_str(), name.c_str(), nullptr, nullptr);
	if (!source) {
		obs_source_release(cur);
		err = "could not create source of kind \"" + kind + "\"";
		return false;
	}
	obs_sceneitem_t *item = obs_scene_add(scene, source);
	obs_source_release(source);
	obs_source_release(cur);
	if (!item) {
		err = "failed to add source to scene";
		return false;
	}
	return true;
}

// --- generic source lookup ----------------------------------------------------

obs_source_t *findSourceByName(const std::string &name)
{
	return obs_get_source_by_name(name.c_str());
}

// --- scene items --------------------------------------------------------------

obs_sceneitem_t *findSceneItem(obs_scene_t *scene, const std::string &sourceName)
{
	if (!scene)
		return nullptr;

	struct Ctx {
		std::string name;
		obs_sceneitem_t *found = nullptr;
	} ctx{sourceName, nullptr};

	obs_scene_enum_items(
		scene,
		+[](obs_scene_t *, obs_sceneitem_t *item, void *param) -> bool {
			auto *c = static_cast<Ctx *>(param);
			obs_source_t *src = obs_sceneitem_get_source(item);
			if (src && c->name == obs_source_get_name(src)) {
				c->found = item;
				obs_sceneitem_addref(item);
				return false; // stop enumeration
			}
			return true;
		},
		&ctx);
	return ctx.found;
}

std::vector<std::pair<std::string, bool>> sceneItemsUIOrder(obs_scene_t *scene)
{
	std::vector<std::pair<std::string, bool>> items;
	if (!scene)
		return items;

	obs_scene_enum_items(
		scene,
		+[](obs_scene_t *, obs_sceneitem_t *item, void *param) -> bool {
			auto *list = static_cast<std::vector<std::pair<std::string, bool>> *>(param);
			obs_source_t *src = obs_sceneitem_get_source(item);
			if (src)
				list->emplace_back(obs_source_get_name(src), obs_sceneitem_visible(item));
			return true;
		},
		&items);

	// Scene order is bottom-up; the OBS UI (and the app's reversed arrays) are
	// top-down.
	std::reverse(items.begin(), items.end());
	return items;
}

// --- transforms ---------------------------------------------------------------

namespace {

bool withItemInfo(obs_sceneitem_t *item, std::string &err,
		  std::function<void(obs_transform_info &)> modify)
{
	if (!item) {
		err = "no scene item";
		return false;
	}
	obs_transform_info info;
	obs_sceneitem_get_info2(item, &info);
	modify(info);
	obs_sceneitem_set_info2(item, &info);
	return true;
}

} // namespace

bool setItemPosition(obs_sceneitem_t *item, float x, float y, std::string &err)
{
	return withItemInfo(item, err, [&](obs_transform_info &info) {
		info.pos.x = x;
		info.pos.y = y;
	});
}

bool setItemScale(obs_sceneitem_t *item, float scale, std::string &err)
{
	return withItemInfo(item, err, [&](obs_transform_info &info) {
		info.scale.x = scale;
		info.scale.y = scale;
	});
}

bool setItemRotation(obs_sceneitem_t *item, float degrees, std::string &err)
{
	return withItemInfo(item, err, [&](obs_transform_info &info) { info.rot = degrees; });
}

bool setItemAlignment(obs_sceneitem_t *item, uint32_t alignment, std::string &err)
{
	return withItemInfo(item, err, [&](obs_transform_info &info) { info.alignment = alignment; });
}

std::string itemTransformJson(obs_sceneitem_t *item)
{
	if (!item)
		return "{}";
	obs_transform_info info;
	obs_sceneitem_get_info2(item, &info);

	obs_data_t *data = obs_data_create();
	obs_data_set_double(data, "positionX", info.pos.x);
	obs_data_set_double(data, "positionY", info.pos.y);
	obs_data_set_double(data, "scaleX", info.scale.x);
	obs_data_set_double(data, "scaleY", info.scale.y);
	obs_data_set_double(data, "rotation", info.rot);
	obs_data_set_int(data, "alignment", info.alignment);
	obs_data_set_int(data, "boundsType", int(info.bounds_type));
	obs_data_set_double(data, "boundsX", info.bounds.x);
	obs_data_set_double(data, "boundsY", info.bounds.y);
	std::string json = obsDataToJson(data);
	obs_data_release(data);
	return json;
}

// --- filters ------------------------------------------------------------------

obs_source_t *findFilterByName(obs_source_t *source, const std::string &filterName)
{
	if (!source)
		return nullptr;

	struct Ctx {
		std::string name;
		obs_source_t *found = nullptr;
	} ctx{filterName, nullptr};

	obs_source_enum_filters(
		source,
		+[](obs_source_t *, obs_source_t *filter, void *param) {
			auto *c = static_cast<Ctx *>(param);
			if (c->name == obs_source_get_name(filter)) {
				c->found = filter;
				obs_source_get_ref(filter);
			}
		},
		&ctx);
	return ctx.found;
}

std::vector<std::string> filterNames(obs_source_t *source)
{
	std::vector<std::string> names;
	if (!source)
		return names;
	obs_source_enum_filters(
		source,
		+[](obs_source_t *, obs_source_t *filter, void *param) {
			auto *list = static_cast<std::vector<std::string> *>(param);
			list->push_back(obs_source_get_name(filter));
		},
		&names);
	return names;
}

bool setFilterDouble(obs_source_t *filter, const char *key, double value, std::string &err)
{
	if (!filter) {
		err = "filter not found";
		return false;
	}
	obs_data_t *settings = obs_source_get_settings(filter); // caller owns ref
	if (!settings) {
		err = "no filter settings";
		return false;
	}
	obs_data_set_double(settings, key, value);
	obs_source_update(filter, settings);
	obs_data_release(settings);
	return true;
}

bool setFilterEnabled(obs_source_t *source, const std::string &filterName, bool enabled, std::string &err)
{
	obs_source_t *filter = findFilterByName(source, filterName);
	if (!filter) {
		err = "source \"" + std::string(obs_source_get_name(source)) + "\" has no filter \"" + filterName + "\"";
		return false;
	}
	// Filters are sources; the generic source-enabled flag is the filter's
	// on/off state (this is what OBS's own filter dialog toggles).
	obs_source_set_enabled(filter, enabled);
	obs_source_release(filter);
	return true;
}

// --- source settings / text ---------------------------------------------------

bool setSourceText(obs_source_t *source, const std::string &text, std::string &err)
{
	if (!source) {
		err = "source not found";
		return false;
	}
	obs_data_t *settings = obs_source_get_settings(source);
	if (!settings) {
		err = "no source settings";
		return false;
	}
	obs_data_set_string(settings, "text", text.c_str());
	obs_source_update(source, settings);
	obs_data_release(settings);
	return true;
}

std::string sourceSettingsJson(obs_source_t *source)
{
	if (!source)
		return "{}";
	obs_data_t *settings = obs_source_get_settings(source);
	if (!settings)
		return "{}";
	std::string json = obsDataToJson(settings);
	obs_data_release(settings);
	return json;
}

std::string sourceText(obs_source_t *source)
{
	if (!source)
		return {};
	obs_data_t *settings = obs_source_get_settings(source);
	if (!settings)
		return {};
	std::string text = obs_data_get_string(settings, "text");
	obs_data_release(settings);
	return text;
}

// --- audio --------------------------------------------------------------------

bool setMuted(obs_source_t *source, bool muted)
{
	if (!source)
		return false;
	obs_source_set_muted(source, muted);
	return true;
}

bool toggleMuted(obs_source_t *source)
{
	if (!source)
		return false;
	obs_source_set_muted(source, !obs_source_muted(source));
	return true;
}

bool isMuted(obs_source_t *source)
{
	return source ? obs_source_muted(source) : false;
}

bool setVolume(obs_source_t *source, float multiplier)
{
	if (!source)
		return false;
	obs_source_set_volume(source, multiplier);
	return true;
}

float getVolume(obs_source_t *source)
{
	return source ? obs_source_get_volume(source) : 0.0f;
}

bool setMonitoring(obs_source_t *source, int type)
{
	if (!source)
		return false;
	obs_source_set_monitoring_type(source, static_cast<obs_monitoring_type>(type));
	return true;
}

// --- media --------------------------------------------------------------------

bool mediaPlay(obs_source_t *source)
{
	if (!source)
		return false;
	obs_source_media_play_pause(source, false);
	return true;
}

bool mediaPause(obs_source_t *source)
{
	if (!source)
		return false;
	obs_source_media_play_pause(source, true);
	return true;
}

bool mediaRestart(obs_source_t *source)
{
	if (!source)
		return false;
	obs_source_media_restart(source);
	return true;
}

bool mediaStop(obs_source_t *source)
{
	if (!source)
		return false;
	obs_source_media_stop(source);
	return true;
}

bool mediaSetTime(obs_source_t *source, int64_t ms)
{
	if (!source)
		return false;
	obs_source_media_set_time(source, ms);
	return true;
}

// --- video --------------------------------------------------------------------

void canvasSize(uint32_t &width, uint32_t &height)
{
	obs_video_info ovi{};
	if (obs_get_video_info(&ovi)) {
		width = ovi.base_width;
		height = ovi.base_height;
	} else {
		width = 1920;
		height = 1080;
	}
}

// --- outputs ------------------------------------------------------------------

std::vector<std::string> outputNames()
{
	std::vector<std::string> names;
	obs_enum_outputs(
		+[](void *param, obs_output_t *output) -> bool {
			auto *list = static_cast<std::vector<std::string> *>(param);
			list->push_back(obs_output_get_name(output));
			return true;
		},
		&names);
	return names;
}

bool startOutputByName(const std::string &name, std::string &err)
{
	struct Ctx {
		std::string name;
		bool found = false;
		bool ok = false;
	} ctx{name, false, false};
	obs_enum_outputs(
		+[](void *param, obs_output_t *output) -> bool {
			auto *c = static_cast<Ctx *>(param);
			if (c->name == obs_output_get_name(output)) {
				c->found = true;
				c->ok = obs_output_start(output);
				return false;
			}
			return true;
		},
		&ctx);
	if (!ctx.found) {
		err = "no output named \"" + name + "\"";
		return false;
	}
	return ctx.ok;
}

bool stopOutputByName(const std::string &name, std::string &err)
{
	struct Ctx {
		std::string name;
		bool found = false;
		bool ok = false;
	} ctx{name, false, false};
	obs_enum_outputs(
		+[](void *param, obs_output_t *output) -> bool {
			auto *c = static_cast<Ctx *>(param);
			if (c->name == obs_output_get_name(output)) {
				c->found = true;
				if (obs_output_active(output))
					obs_output_stop(output);
				c->ok = true;
				return false;
			}
			return true;
		},
		&ctx);
	if (!ctx.found) {
		err = "no output named \"" + name + "\"";
		return false;
	}
	return true;
}

// --- transitions --------------------------------------------------------------

std::string currentTransitionName()
{
	obs_source_t *transition = obs_frontend_get_current_transition();
	if (!transition)
		return {};
	std::string name = obs_source_get_name(transition);
	obs_source_release(transition);
	return name;
}

int currentTransitionDuration()
{
	return obs_frontend_get_transition_duration();
}

bool setCurrentTransitionByName(const std::string &name, std::string &err)
{
	struct obs_frontend_source_list list;
	memset(&list, 0, sizeof(list));
	obs_frontend_get_transitions(&list);

	bool found = false;
	for (size_t i = 0; i < list.sources.num; ++i) {
		obs_source_t *source = list.sources.array[i];
		if (name == obs_source_get_name(source)) {
			obs_frontend_set_current_transition(source);
			found = true;
			break;
		}
	}
	obs_frontend_source_list_free(&list);

	if (!found) {
		err = "no transition named \"" + name + "\"";
		return false;
	}
	return true;
}

void setCurrentTransitionDuration(int ms)
{
	obs_frontend_set_transition_duration(ms);
}

// --- studio mode --------------------------------------------------------------

bool studioModeEnabled()
{
	return obs_frontend_preview_program_mode_active();
}

void setStudioMode(bool enabled)
{
	obs_frontend_set_preview_program_mode(enabled);
}

void toggleStudioMode()
{
	obs_frontend_set_preview_program_mode(!obs_frontend_preview_program_mode_active());
}

void triggerStudioTransition()
{
	obs_frontend_preview_program_trigger_transition();
}

// --- streaming / recording / virtual camera -----------------------------------

bool recordingActive() { return obs_frontend_recording_active(); }
bool recordingPaused() { return obs_frontend_recording_paused(); }
void startRecording() { obs_frontend_recording_start(); }
void stopRecording() { obs_frontend_recording_stop(); }
void toggleRecording()
{
	if (obs_frontend_recording_active())
		obs_frontend_recording_stop();
	else
		obs_frontend_recording_start();
}
void pauseRecording(bool pause) { obs_frontend_recording_pause(pause); }

bool streamingActive() { return obs_frontend_streaming_active(); }
void startStreaming() { obs_frontend_streaming_start(); }
void stopStreaming() { obs_frontend_streaming_stop(); }
void toggleStreaming()
{
	if (obs_frontend_streaming_active())
		obs_frontend_streaming_stop();
	else
		obs_frontend_streaming_start();
}

bool virtualCamActive() { return obs_frontend_virtualcam_active(); }
void startVirtualCam() { obs_frontend_start_virtualcam(); }
void stopVirtualCam() { obs_frontend_stop_virtualcam(); }
void toggleVirtualCam()
{
	if (obs_frontend_virtualcam_active())
		obs_frontend_stop_virtualcam();
	else
		obs_frontend_start_virtualcam();
}

// --- profiles / collections ---------------------------------------------------

void setSceneCollection(const std::string &name)
{
	obs_frontend_set_current_scene_collection(name.c_str());
}

void setProfile(const std::string &name)
{
	obs_frontend_set_current_profile(name.c_str());
}

// --- misc ---------------------------------------------------------------------

bool renameSource(const std::string &oldName, const std::string &newName, std::string &err)
{
	obs_source_t *source = obs_get_source_by_name(oldName.c_str());
	if (!source) {
		err = "no source named \"" + oldName + "\"";
		return false;
	}
	obs_source_set_name(source, newName.c_str());
	obs_source_release(source);
	return true;
}

bool sendCaption(const std::string &text, std::string &err)
{
	obs_output_t *output = obs_frontend_get_streaming_output();
	if (!output) {
		err = "streaming is not active (captions require a stream output)";
		return false;
	}
	obs_output_output_caption_text1(output, text.c_str());
	obs_output_release(output);
	return true;
}

void takeScreenshot()
{
	obs_source_t *scene = obs_frontend_get_current_scene();
	if (scene) {
		obs_frontend_take_source_screenshot(scene);
		obs_source_release(scene);
	}
}

void openProjector(const std::string &type, int monitor, const std::string &name)
{
	obs_frontend_open_projector(type.c_str(), monitor, "", name.empty() ? nullptr : name.c_str());
}

// --- stats --------------------------------------------------------------------

namespace {

double systemCpuUsage()
{
	static FILETIME prevIdle{}, prevKernel{}, prevUser{};
	static bool havePrev = false;

	FILETIME idle{}, kernel{}, user{};
	if (!GetSystemTimes(&idle, &kernel, &user))
		return 0.0;

	auto toU64 = [](const FILETIME &ft) -> uint64_t {
		return (uint64_t(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
	};
	uint64_t idleU = toU64(idle), kernelU = toU64(kernel), userU = toU64(user);

	double usage = 0.0;
	if (havePrev) {
		uint64_t dIdle = idleU - toU64(prevIdle);
		uint64_t dKernel = kernelU - toU64(prevKernel);
		uint64_t dUser = userU - toU64(prevUser);
		uint64_t dTotal = dKernel + dUser; // kernel includes idle
		if (dTotal > 0)
			usage = 100.0 * double(dTotal - dIdle) / double(dTotal);
	}
	prevIdle = idle;
	prevKernel = kernel;
	prevUser = user;
	havePrev = true;
	return usage;
}

uint64_t freeDiskMB()
{
	ULARGE_INTEGER freeBytes;
	if (GetDiskFreeSpaceExW(L"C:\\", &freeBytes, nullptr, nullptr))
		return freeBytes.QuadPart / (1024 * 1024);
	return 0;
}

uint64_t processMemoryMB()
{
	PROCESS_MEMORY_COUNTERS counters{};
	counters.cb = sizeof(counters);
	if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
		return counters.WorkingSetSize / (1024 * 1024);
	return 0;
}

double baseFps()
{
	obs_video_info ovi{};
	if (obs_get_video_info(&ovi) && ovi.fps_den > 0)
		return double(ovi.fps_num) / double(ovi.fps_den);
	return 0.0;
}

uint64_t streamingTotalBytes()
{
	obs_output_t *output = obs_frontend_get_streaming_output();
	if (!output)
		return 0;
	uint64_t bytes = obs_output_get_total_bytes(output);
	obs_output_release(output);
	return bytes;
}

} // namespace

Stats getStats()
{
	Stats stats;
	stats.fps = baseFps();
	stats.cpuUsage = systemCpuUsage();
	stats.freeDiskSpaceMB = freeDiskMB();
	stats.memoryUsageMB = processMemoryMB();

	// Encoder kbps from the delta of total output bytes between polls
	static uint64_t lastBytes = 0;
	static DWORD lastTick = 0;
	const uint64_t bytes = streamingTotalBytes();
	const DWORD tick = GetTickCount();
	if (lastTick != 0 && bytes >= lastBytes && tick > lastTick) {
		const double seconds = double(tick - lastTick) / 1000.0;
		stats.kbpsEncoder = double(bytes - lastBytes) * 8.0 / 1000.0 / seconds;
	}
	lastBytes = bytes;
	lastTick = tick;

	return stats;
}

} // namespace obsctl

#pragma warning(pop)