// commands.cpp - OSC -> OBS command router.
//
// This is a faithful port of the OSC message handler chain from the original
// Electron app (src/index.js server.on('message')), re-implemented directly
// against libobs / obs-frontend-api instead of obs-websocket.
//
// Deliberate, documented deviations from the app:
//  - /go and /back follow the app's README (go = next scene, back = previous);
//    the app's code had them swapped relative to its own documentation.
//  - "selected item" commands operate on the plugin-side selection set with
//    /select/[scene]/[source] (OBS UI selection is not exposed to plugins).
//  - /move /movex /movey take canvas-pixel coordinates instead of the app's
//    TouchOSC-specific fader scaling.
//  - /hotkey, /transOverrideType, /transOverrideDuration and /refreshBrowser
//    have no public libobs API (obs-websocket used private hooks); they log a
//    notice instead.
#include "commands.hpp"

#include "feedback.hpp"
#include "keysend.hpp"
#include "log.hpp"
#include "obs-control.hpp"

#include <windows.h>
#include <shellapi.h> // ShellExecuteW (excluded by WIN32_LEAN_AND_MEAN)

#include <QTimer>

#include <map>
#include <mutex>

namespace commands {

namespace {

using namespace oscobs;

// --- active item state ---------------------------------------------------------

struct ActiveItem {
	std::string scene;
	std::string source;
};

ActiveItem g_activeItem;
bool g_hasActiveItem = false;
std::mutex g_activeMtx;

// --- text loops ---------------------------------------------------------------

struct TextLoop {
	std::string addressPart; // underscored name used in the outgoing address
	std::string sourceName;  // real OBS source name
};

std::map<std::string, TextLoop> g_textLoops;
std::mutex g_textMtx;
QTimer *g_textTimer = nullptr; // single shared 500ms poller (UI thread)

// --- small helpers ---------------------------------------------------------------

std::string joinArgs(const OscMessage &msg, size_t from)
{
	std::string joined;
	for (size_t i = from; i < msg.argCount(); ++i) {
		if (i > from)
			joined += ' ';
		joined += msg.args[i].asString();
	}
	return joined;
}

// JavaScript parseInt(): leading integer, stops at the first non-digit.
int jsParseInt(const std::string &s, bool &ok)
{
	ok = false;
	size_t i = 0;
	while (i < s.size() && (s[i] == ' ' || s[i] == '\t'))
		++i;
	bool negative = false;
	if (i < s.size() && (s[i] == '-' || s[i] == '+')) {
		negative = s[i] == '-';
		++i;
	}
	int value = 0;
	bool any = false;
	while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
		value = value * 10 + (s[i] - '0');
		any = true;
		++i;
	}
	if (!any)
		return 0;
	ok = true;
	return negative ? -value : value;
}

bool argIsExactlyOne(const OscMessage &msg, size_t idx)
{
	// JavaScript `msg[idx] === 1` (strict): numeric type with value 1 only.
	if (!msg.hasArg(idx) || !msg.args[idx].isNumeric())
		return false;
	double d;
	return msg.args[idx].asDouble(d) && d == 1.0;
}

// Loose `msg[idx] == 1` / `== 0` used by the app's set* commands: numbers and
// fully-numeric strings both count.
bool argLooseEquals(const OscMessage &msg, size_t idx, double value)
{
	double d;
	return msg.hasArg(idx) && msg.args[idx].asDouble(d) && d == value;
}

void logIn(const OscMessage &msg)
{
	std::string line = "OSC IN: " + msg.address;
	for (size_t i = 0; i < msg.argCount(); ++i)
		line += " " + msg.args[i].asString();
	logLine(line);
}

void fail(const std::string &message, const OscMessage &msg)
{
	logLine("ERROR: " + message + "\nOSC Received: " + msg.address);
}

// Resolve the plugin-side active scene item. Caller releases the item.
obs_sceneitem_t *resolveActiveItem(std::string &err)
{
	std::lock_guard<std::mutex> lock(g_activeMtx);
	if (!g_hasActiveItem) {
		err = "no selected scene item - use /select/[scene_name]/[source_name] first";
		return nullptr;
	}
	ActiveItem item = g_activeItem;
	obs_source_t *sceneSource = obsctl::findSourceByName(item.scene);
	if (!sceneSource) {
		err = "selected scene \"" + item.scene + "\" no longer exists";
		return nullptr;
	}
	obs_scene_t *scene = obs_scene_from_source(sceneSource); // borrowed
	obs_sceneitem_t *sceneItem = scene ? obsctl::findSceneItem(scene, item.source) : nullptr;
	obs_source_release(sceneSource);
	if (!sceneItem) {
		err = "selected source \"" + item.source + "\" no longer exists in scene \"" + item.scene + "\"";
	}
	return sceneItem;
}

obs_source_t *resolveSourcePart(const std::string &part, std::string &err)
{
	obs_source_t *source = obsctl::findSourceByName(obsctl::us2sp(part));
	if (!source)
		err = "no source named \"" + obsctl::us2sp(part) + "\"";
	return source;
}

void setVisibilityByUIIndex(obs_scene_t *scene, int uiIndex, bool visible, const OscMessage &msg)
{
	const std::vector<std::pair<std::string, bool>> items = obsctl::sceneItemsUIOrder(scene);
	if (uiIndex < 0 || uiIndex >= static_cast<int>(items.size())) {
		fail("item index " + std::to_string(uiIndex) + " out of range", msg);
		return;
	}
	// Re-enumerate to grab the actual item for the requested index
	struct Ctx {
		int target = -1;
		int seen = 0;
		int count = 0;
		bool visible = false;
	} ctx;
	ctx.count = static_cast<int>(items.size());
	ctx.target = uiIndex;
	ctx.visible = visible;

	obs_scene_enum_items(
		scene,
		+[](obs_scene_t *, obs_sceneitem_t *item, void *param) -> bool {
			auto *c = static_cast<Ctx *>(param);
			// scene order is bottom-up; UI order is the reverse
			const int uiIdx = c->count - 1 - c->seen;
			c->seen++;
			if (uiIdx == c->target) {
				obs_sceneitem_set_visible(item, c->visible);
				return false;
			}
			return true;
		},
		&ctx);
}

void sendTextForLoop(const TextLoop &loop)
{
	obs_source_t *source = obsctl::findSourceByName(loop.sourceName);
	if (!source)
		return;
	const std::string text = obsctl::sourceText(source);
	obs_source_release(source);

	OscMessage out;
	out.address = "/" + loop.addressPart + "text";
	out.args.push_back(OscArg::makeString(text));
	feedbackClient().send(out);
	logLine("OSC OUT: " + out.address + " " + text);
}

void textPollTick()
{
	std::lock_guard<std::mutex> lock(g_textMtx);
	for (const auto &[key, loop] : g_textLoops)
		sendTextForLoop(loop);
}

void openExternal(const std::string &target)
{
	// UTF-8 -> UTF-16 for the Win32 shell
	const int width = MultiByteToWideChar(CP_UTF8, 0, target.c_str(), -1, nullptr, 0);
	if (width <= 0)
		return;
	std::wstring wide(static_cast<size_t>(width), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, target.c_str(), -1, wide.data(), width);
	ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

} // namespace

// --- public API ---------------------------------------------------------------

void setActiveItem(const std::string &sceneName, const std::string &sourceName)
{
	std::lock_guard<std::mutex> lock(g_activeMtx);
	g_activeItem.scene = obsctl::us2sp(sceneName);
	g_activeItem.source = obsctl::us2sp(sourceName);
	g_hasActiveItem = true;
}

void clearActiveItem()
{
	std::lock_guard<std::mutex> lock(g_activeMtx);
	g_hasActiveItem = false;
	g_activeItem = {};
}

bool hasActiveItem()
{
	std::lock_guard<std::mutex> lock(g_activeMtx);
	return g_hasActiveItem;
}

std::string activeItemDescription()
{
	std::lock_guard<std::mutex> lock(g_activeMtx);
	if (!g_hasActiveItem)
		return "(none)";
	return g_activeItem.scene + " / " + g_activeItem.source;
}

void startTextLoop(const std::string &addressPart, const std::string &sourceName)
{
	{
		std::lock_guard<std::mutex> lock(g_textMtx);
		g_textLoops[addressPart] = TextLoop{addressPart, sourceName};
	}
	if (!g_textTimer) {
		// dispatch() always runs on the UI thread, so creating the timer here
		// is safe. One shared 500ms poller for all text sources.
		g_textTimer = new QTimer();
		g_textTimer->setInterval(500);
		QObject::connect(g_textTimer, &QTimer::timeout, [] { textPollTick(); });
		g_textTimer->start();
	}
}

void stopTextLoop(const std::string &addressPart)
{
	std::lock_guard<std::mutex> lock(g_textMtx);
	g_textLoops.erase(addressPart);
}

void stopAllTextLoops()
{
	std::lock_guard<std::mutex> lock(g_textMtx);
	g_textLoops.clear();
	if (g_textTimer) {
		g_textTimer->stop();
		g_textTimer->deleteLater();
		g_textTimer = nullptr;
	}
}

// --- router ---------------------------------------------------------------------

void dispatch(const oscobs::OscMessage &msg)
{
	const std::string &addr = msg.address;
	const std::vector<std::string> parts = msg.parts(); // parts[0] is "" for "/..."
	std::string err;

	// ===== Scenes ==============================================================

	if (addr == "/scene" && msg.argIsNumber(0)) {
		// /scene <index>  (1-based, floats floored)
		const int index = msg.integer(0) - 1;
		const std::vector<std::string> scenes = obsctl::sceneNames();
		if (index < 0 || index >= static_cast<int>(scenes.size())) {
			fail("Out of '/scene' range", msg);
			return;
		}
		logLine("OSC IN: /scene " + std::to_string(index + 1) + " (" + scenes[static_cast<size_t>(index)] + ")");
		if (!obsctl::setCurrentProgramSceneByName(scenes[static_cast<size_t>(index)], err))
			fail(err, msg);
		return;
	}

	if (addr == "/scene" && msg.argCount() > 1) {
		// /scene <part1> <part2> ...  -> join with spaces (QLab quoted names)
		const std::string name = joinArgs(msg, 0);
		logLine("OSC IN: /scene " + name);
		if (!obsctl::setCurrentProgramSceneByName(name, err))
			fail("There is no scene \"" + name + "\" in OBS. Double check case sensitivity.", msg);
		return;
	}

	if (addr == "/scene" && msg.argIsString(0)) {
		// /scene <name>
		const std::string name = msg.str(0);
		logLine("OSC IN: /scene " + name);
		if (!obsctl::setCurrentProgramSceneByName(name, err))
			fail("There is no scene \"" + name + "\" in OBS. Double check case sensitivity.", msg);
		return;
	}

	if (addr.find("/scene") != std::string::npos && msg.argCount() == 0 && parts.size() > 2) {
		// /scene/<name_with_underscores>
		const std::string name = obsctl::us2sp(parts[2]);
		if (!obsctl::setCurrentProgramSceneByName(name, err))
			fail("There is no scene \"" + name + "\" in OBS. Double check case sensitivity.", msg);
		return;
	}

	if (addr.find("/scene") != std::string::npos && argIsExactlyOne(msg, 0) && parts.size() > 2) {
		// /scene/<name> 1  (TouchOSC push button)
		const std::string name = obsctl::us2sp(parts[2]);
		if (!obsctl::setCurrentProgramSceneByName(name, err))
			fail("There is no scene \"" + name + "\" in OBS. Double check case sensitivity.", msg);
		return;
	}

	if (addr == "/previewScene" && msg.argIsString(0)) {
		const std::string name = msg.str(0);
		logLine("OSC IN: /previewScene " + name);
		if (!obsctl::setCurrentPreviewSceneByName(name, err))
			fail("There is no scene \"" + name + "\" in OBS. Double check case sensitivity.", msg);
		return;
	}

	if (addr.find("/previewScene") != std::string::npos && msg.argCount() == 0 && parts.size() > 2) {
		const std::string name = obsctl::us2sp(parts[2]);
		if (!obsctl::setCurrentPreviewSceneByName(name, err))
			fail("There is no scene \"" + name + "\" in OBS. Double check case sensitivity.", msg);
		return;
	}

	if (addr == "/studioTransition") {
		// Optional transition type + duration, then trigger preview->program
		if (msg.argIsString(0) && !msg.str(0).empty()) {
			const std::string type = obsctl::us2sp(msg.str(0));
			if (!obsctl::setCurrentTransitionByName(type, err))
				fail(err, msg);
		}
		if (msg.hasArg(1))
			obsctl::setCurrentTransitionDuration(msg.integer(1));
		obsctl::triggerStudioTransition();
		return;
	}

	if (addr == "/go") {
		// Next scene, wrapping (README semantics; the app's code had this
		// swapped relative to its documentation)
		const std::vector<std::string> scenes = obsctl::sceneNames();
		if (scenes.empty()) {
			fail("No scenes available", msg);
			return;
		}
		const std::string current = obsctl::currentProgramSceneName();
		for (size_t i = 0; i < scenes.size(); ++i) {
			if (scenes[i] == current) {
				const std::string &next = scenes[(i + 1) % scenes.size()];
				obsctl::setCurrentProgramSceneByName(next, err);
				return;
			}
		}
		obsctl::setCurrentProgramSceneByName(scenes.front(), err);
		return;
	}

	if (addr == "/back") {
		// Previous scene, wrapping
		const std::vector<std::string> scenes = obsctl::sceneNames();
		if (scenes.empty()) {
			fail("No scenes available", msg);
			return;
		}
		const std::string current = obsctl::currentProgramSceneName();
		for (size_t i = 0; i < scenes.size(); ++i) {
			if (scenes[i] == current) {
				const size_t prev = (i == 0) ? scenes.size() - 1 : i - 1;
				obsctl::setCurrentProgramSceneByName(scenes[prev], err);
				return;
			}
		}
		obsctl::setCurrentProgramSceneByName(scenes.back(), err);
		return;
	}

	// ===== Recording / streaming / virtual camera / studio mode ==================

	if (addr == "/setRecording") {
		if (argLooseEquals(msg, 0, 1.0))
			obsctl::startRecording();
		else if (argLooseEquals(msg, 0, 0.0))
			obsctl::stopRecording();
		return;
	}
	if (addr == "/startRecording") {
		obsctl::startRecording();
		return;
	}
	if (addr == "/stopRecording") {
		obsctl::stopRecording();
		return;
	}
	if (addr == "/pauseRecording") {
		obsctl::pauseRecording(true);
		return;
	}
	if (addr == "/resumeRecording") {
		obsctl::pauseRecording(false);
		return;
	}
	if (addr == "/toggleRecording") {
		obsctl::toggleRecording();
		return;
	}

	if (addr == "/setStreaming") {
		if (argLooseEquals(msg, 0, 1.0))
			obsctl::startStreaming();
		else if (argLooseEquals(msg, 0, 0.0))
			obsctl::stopStreaming();
		return;
	}
	if (addr == "/startStreaming") {
		obsctl::startStreaming();
		return;
	}
	if (addr == "/stopStreaming") {
		obsctl::stopStreaming();
		return;
	}
	if (addr == "/toggleStreaming") {
		obsctl::toggleStreaming();
		return;
	}

	if (addr == "/setVirtualCam") {
		if (argLooseEquals(msg, 0, 1.0))
			obsctl::startVirtualCam();
		else if (argLooseEquals(msg, 0, 0.0))
			obsctl::stopVirtualCam();
		return;
	}
	if (addr == "/startVirtualCam") {
		obsctl::startVirtualCam();
		return;
	}
	if (addr == "/stopVirtualCam") {
		obsctl::stopVirtualCam();
		return;
	}
	if (addr == "/toggleVirtualCam") {
		obsctl::toggleVirtualCam();
		return;
	}

	if (addr == "/setStudioMode") {
		if (argLooseEquals(msg, 0, 1.0))
			obsctl::setStudioMode(true);
		else if (argLooseEquals(msg, 0, 0.0))
			obsctl::setStudioMode(false);
		return;
	}
	if (addr == "/enableStudioMode") {
		obsctl::setStudioMode(true);
		return;
	}
	if (addr == "/disableStudioMode") {
		obsctl::setStudioMode(false);
		return;
	}
	if (addr == "/toggleStudioMode") {
		obsctl::toggleStudioMode();
		return;
	}

	// ===== Source visibility / filters / text / color ============================

	if (addr.find("visible") != std::string::npos && parts.size() > 3) {
		// /[scene]/[source]/visible [0|1|on|off|true|false]
		bool visible;
		if (!msg.args.empty() && msg.args[0].asToggle(visible)) {
			obs_source_t *sceneSource = resolveSourcePart(parts[1], err);
			if (!sceneSource) {
				fail(err, msg);
				return;
			}
			obs_scene_t *scene = obs_scene_from_source(sceneSource);
			obs_sceneitem_t *item = scene ? obsctl::findSceneItem(scene, obsctl::us2sp(parts[2])) : nullptr;
			obs_source_release(sceneSource);
			if (!item) {
				fail("Invalid syntax: /[scene]/[source]/visible 0 or 1 - check scene and source names "
				     "(no spaces; use underscores)",
				     msg);
				return;
			}
			obs_sceneitem_set_visible(item, visible);
			obs_sceneitem_release(item);
		}
		return;
	}

	if (addr.find("filterVisibility") != std::string::npos && parts.size() > 3) {
		// /[source]/[filter]/filterVisibility [0|1|on|off|true|false]
		bool visible;
		if (!msg.args.empty() && msg.args[0].asToggle(visible)) {
			obs_source_t *source = resolveSourcePart(parts[1], err);
			if (!source) {
				fail(err, msg);
				return;
			}
			if (!obsctl::setFilterEnabled(source, obsctl::us2sp(parts[2]), visible, err))
				fail(err, msg);
			obs_source_release(source);
		}
		return;
	}

	if (addr.find("setText") != std::string::npos && parts.size() > 2) {
		// /[source]/setText <text>   (FreeType 2 / GDI+ text sources)
		obs_source_t *source = resolveSourcePart(parts[1], err);
		if (!source) {
			fail(err, msg);
			return;
		}
		if (!obsctl::setSourceText(source, msg.str(0), err))
			fail(err, msg);
		obs_source_release(source);
		return;
	}

	// Color-correction filter properties: /[source]/[filter]/<property> <value>
	struct ColorProp {
		const char *needle;
		const char *key;
	};
	static const ColorProp colorProps[] = {
		{"opacity", "opacity"},
		{"/gamma", "gamma"},
		{"/contrast", "contrast"},
		{"/brightness", "brightness"},
		{"/saturation", "saturation"},
		{"/hueShift", "hue_shift"},
	};
	for (const ColorProp &prop : colorProps) {
		if (addr.find(prop.needle) == std::string::npos || parts.size() < 4)
			continue;
		obs_source_t *source = resolveSourcePart(parts[1], err);
		if (!source) {
			fail(err, msg);
			return;
		}
		obs_source_t *filter = obsctl::findFilterByName(source, obsctl::us2sp(parts[2]));
		obs_source_release(source);
		if (!filter) {
			fail("No filter \"" + obsctl::us2sp(parts[2]) + "\" on source", msg);
			return;
		}
		if (!obsctl::setFilterDouble(filter, prop.key, msg.num(0), err))
			fail(err, msg);
		obs_source_release(filter);
		return;
	}

	if (addr.find("/transition") != std::string::npos && parts.size() > 2) {
		// /[Type]/transition [duration_ms]
		const std::string rawType = parts[1];
		const std::string type = obsctl::us2sp(rawType);
		if (rawType == "Cut" || rawType == "Stinger") {
			if (!obsctl::setCurrentTransitionByName(rawType, err))
				fail(err, msg);
			return;
		}
		if (!obsctl::setCurrentTransitionByName(type, err)) {
			fail("Invalid transition name (case sensitive; spaces as underscores)", msg);
			return;
		}
		if (msg.hasArg(0)) {
			obsctl::setCurrentTransitionDuration(msg.integer(0));
		} else {
			logLine("Current duration: " + std::to_string(obsctl::currentTransitionDuration()) + " ms");
		}
		return;
	}

	// ===== Transforms (by scene/source path) =====================================

	if (addr.find("position") != std::string::npos && parts.size() > 3) {
		// /[scene]/[source]/position x y  (offsets from canvas center)
		obs_source_t *sceneSource = resolveSourcePart(parts[1], err);
		if (!sceneSource) {
			fail(err, msg);
			return;
		}
		obs_scene_t *scene = obs_scene_from_source(sceneSource);
		obs_sceneitem_t *item = scene ? obsctl::findSceneItem(scene, obsctl::us2sp(parts[2])) : nullptr;
		obs_source_release(sceneSource);
		if (!item) {
			fail("Invalid position syntax", msg);
			return;
		}
		uint32_t cw, ch;
		obsctl::canvasSize(cw, ch);
		const float x = static_cast<float>(msg.num(0)) + float(cw) / 2.0f;
		const float y = static_cast<float>(msg.num(1)) + float(ch) / 2.0f;
		obsctl::setItemPosition(item, x, y, err);
		obs_sceneitem_release(item);
		return;
	}

	if (addr.find("scale") != std::string::npos && parts.size() > 3) {
		obs_source_t *sceneSource = resolveSourcePart(parts[1], err);
		if (!sceneSource) {
			fail(err, msg);
			return;
		}
		obs_scene_t *scene = obs_scene_from_source(sceneSource);
		obs_sceneitem_t *item = scene ? obsctl::findSceneItem(scene, obsctl::us2sp(parts[2])) : nullptr;
		obs_source_release(sceneSource);
		if (!item) {
			fail("Invalid scale syntax", msg);
			return;
		}
		obsctl::setItemScale(item, static_cast<float>(msg.num(0)), err);
		obs_sceneitem_release(item);
		return;
	}

	if (addr.find("rotate") != std::string::npos && parts.size() > 3) {
		obs_source_t *sceneSource = resolveSourcePart(parts[1], err);
		if (!sceneSource) {
			fail(err, msg);
			return;
		}
		obs_scene_t *scene = obs_scene_from_source(sceneSource);
		obs_sceneitem_t *item = scene ? obsctl::findSceneItem(scene, obsctl::us2sp(parts[2])) : nullptr;
		obs_source_release(sceneSource);
		if (!item) {
			fail("Invalid rotate syntax", msg);
			return;
		}
		obsctl::setItemRotation(item, static_cast<float>(msg.num(0)), err);
		obs_sceneitem_release(item);
		return;
	}

	if (addr.find("alignment") != std::string::npos && parts.size() > 3) {
		obs_source_t *sceneSource = resolveSourcePart(parts[1], err);
		if (!sceneSource) {
			fail(err, msg);
			return;
		}
		obs_scene_t *scene = obs_scene_from_source(sceneSource);
		obs_sceneitem_t *item = scene ? obsctl::findSceneItem(scene, obsctl::us2sp(parts[2])) : nullptr;
		obs_source_release(sceneSource);
		if (!item) {
			fail("Invalid alignment syntax", msg);
			return;
		}
		obsctl::setItemAlignment(item, static_cast<uint32_t>(msg.integer(0)), err);
		obs_sceneitem_release(item);
		return;
	}

	// ===== Audio ==================================================================

	if (addr.find("unmute") != std::string::npos && parts.size() > 2) {
		obs_source_t *source = resolveSourcePart(parts[1], err);
		if (!source) {
			fail(err, msg);
			return;
		}
		obsctl::setMuted(source, false);
		obs_source_release(source);
		return;
	}

	if (addr.find("mute") != std::string::npos && parts.size() > 2) {
		obs_source_t *source = resolveSourcePart(parts[1], err);
		if (!source) {
			fail(err, msg);
			return;
		}
		obsctl::setMuted(source, true);
		obs_source_release(source);
		return;
	}

	if (addr.find("audioToggle") != std::string::npos && parts.size() > 2) {
		obs_source_t *source = resolveSourcePart(parts[1], err);
		if (!source) {
			fail(err, msg);
			return;
		}
		obsctl::toggleMuted(source);
		obs_source_release(source);
		return;
	}

	if (addr.find("volume") != std::string::npos && parts.size() > 2) {
		obs_source_t *source = resolveSourcePart(parts[1], err);
		if (!source) {
			fail(err, msg);
			return;
		}
		obsctl::setVolume(source, static_cast<float>(msg.num(0)));
		obs_source_release(source);
		return;
	}

	struct MonitorMode {
		const char *needle;
		int type;
	};
	static const MonitorMode monitorModes[] = {
		{"monitorOff", 0},
		{"monitorOnly", 1},
		{"monitorAndOutput", 2},
	};
	for (const MonitorMode &mode : monitorModes) {
		if (addr.find(mode.needle) == std::string::npos || parts.size() < 3)
			continue;
		obs_source_t *source = resolveSourcePart(parts[1], err);
		if (!source) {
			fail(err, msg);
			return;
		}
		obsctl::setMonitoring(source, mode.type);
		obs_source_release(source);
		return;
	}

	// ===== Projectors ================================================================

	if (addr.find("openProjector") != std::string::npos && parts.size() > 2) {
		const std::string type = parts[1];
		const int monitor = msg.integer(0, -1);
		if (type == "Scene" || type == "Source") {
			obsctl::openProjector(type, monitor, msg.str(1));
		} else if (type == "StudioProgram") {
			obsctl::openProjector("Program", monitor, "");
		} else if (type == "Preview") {
			obsctl::openProjector("Preview", monitor, "");
		} else if (type == "Multiview") {
			obsctl::openProjector("Multiview", monitor, "");
		} else {
			fail("Invalid projector type (StudioProgram/Preview/Multiview/Scene/Source)", msg);
		}
		return;
	}

	// ===== Media ======================================================================

	struct MediaCmd {
		const char *needle;
		int action; // 0 play, 1 pause, 2 restart, 3 stop, 4 cursor
	};
	static const MediaCmd mediaCmds[] = {
		{"mediaPlay", 0},
		{"mediaPause", 1},
		{"mediaRestart", 2},
		{"mediaStop", 3},
		{"mediaCursor", 4},
	};
	for (const MediaCmd &cmd : mediaCmds) {
		if (addr.find(cmd.needle) == std::string::npos || parts.size() < 3)
			continue;
		obs_source_t *source = resolveSourcePart(parts[1], err);
		if (!source) {
			fail(err, msg);
			return;
		}
		switch (cmd.action) {
		case 0:
			obsctl::mediaPlay(source);
			break;
		case 1:
			obsctl::mediaPause(source);
			break;
		case 2:
			obsctl::mediaRestart(source);
			break;
		case 3:
			obsctl::mediaStop(source);
			break;
		case 4:
			obsctl::mediaSetTime(source, static_cast<int64_t>(msg.num(0)));
			break;
		}
		obs_source_release(source);
		return;
	}

	if (addr.find("refreshBrowser") != std::string::npos) {
		logLine("NOTE: /refreshBrowser is not supported by the plugin - browser refresh requires "
			 "obs-websocket's private API. Use the browser source's own controls instead.");
		return;
	}

	// ===== Collections / profiles =======================================================

	if (addr == "/setSceneCollection") {
		obsctl::setSceneCollection(msg.str(0));
		return;
	}
	if (addr == "/setProfile") {
		obsctl::setProfile(msg.str(0));
		return;
	}

	// ===== TouchOSC / scene-item utilities ================================================

	if (addr == "/logAllSceneItems") {
		logLine("--- Available Scene Items: ---");
		for (const std::string &sceneName : obsctl::sceneNames()) {
			obs_source_t *sceneSource = obsctl::findSourceByName(sceneName);
			if (!sceneSource)
				continue;
			obs_scene_t *scene = obs_scene_from_source(sceneSource);
			for (const auto &item : obsctl::sceneItemsUIOrder(scene))
				logLine(item.first);
			obs_source_release(sceneSource);
		}
		return;
	}

	if (addr == "/addSceneItem") {
		if (!obsctl::addSceneItemToCurrentScene(msg.str(0), msg.str(1), err))
			fail(err, msg);
		return;
	}

	if (addr == "/select" && parts.size() > 3) {
		// Plugin-side "selected item" for the /move family: /select/[scene]/[source]
		setActiveItem(parts[1], parts[2]);
		logLine("Selected item: " + activeItemDescription());
		return;
	}

	if (addr == "/move" && hasActiveItem()) {
		obs_sceneitem_t *item = resolveActiveItem(err);
		if (!item) {
			fail(err, msg);
			return;
		}
		obsctl::setItemPosition(item, static_cast<float>(msg.num(0)), static_cast<float>(msg.num(1)), err);
		obs_sceneitem_release(item);
		return;
	}

	if (addr == "/movex" && hasActiveItem()) {
		obs_sceneitem_t *item = resolveActiveItem(err);
		if (!item) {
			fail(err, msg);
			return;
		}
		obs_transform_info info;
		obs_sceneitem_get_info2(item, &info);
		info.pos.x = static_cast<float>(msg.num(0));
		obs_sceneitem_set_info2(item, &info);
		obs_sceneitem_release(item);
		return;
	}

	if (addr == "/movey" && hasActiveItem()) {
		obs_sceneitem_t *item = resolveActiveItem(err);
		if (!item) {
			fail(err, msg);
			return;
		}
		obs_transform_info info;
		obs_sceneitem_get_info2(item, &info);
		info.pos.y = static_cast<float>(msg.num(0));
		obs_sceneitem_set_info2(item, &info);
		obs_sceneitem_release(item);
		return;
	}

	if (addr == "/align" && hasActiveItem()) {
		obs_sceneitem_t *item = resolveActiveItem(err);
		if (!item) {
			fail(err, msg);
			return;
		}
		obsctl::setItemAlignment(item, static_cast<uint32_t>(msg.integer(0)), err);
		obs_sceneitem_release(item);
		return;
	}

	if (addr == "/size" && hasActiveItem()) {
		obs_sceneitem_t *item = resolveActiveItem(err);
		if (!item) {
			fail(err, msg);
			return;
		}
		obsctl::setItemScale(item, static_cast<float>(msg.num(0)), err);
		obs_sceneitem_release(item);
		return;
	}

	if (addr == "/spin" && hasActiveItem()) {
		obs_sceneitem_t *item = resolveActiveItem(err);
		if (!item) {
			fail(err, msg);
			return;
		}
		obsctl::setItemRotation(item, static_cast<float>(msg.num(0)), err);
		obs_sceneitem_release(item);
		return;
	}

	if (addr == "/getSceneItemTransform" && hasActiveItem()) {
		obs_sceneitem_t *item = resolveActiveItem(err);
		if (!item) {
			fail(err, msg);
			return;
		}
		logLine("Scene item transform: " + obsctl::itemTransformJson(item));
		obs_sceneitem_release(item);
		return;
	}

	if (addr.find("/transOverrideType") != std::string::npos || addr.find("/transOverrideDuration") != std::string::npos) {
		logLine("NOTE: per-scene transition overrides are not exposed by OBS's public plugin API "
			 "(obs-websocket used private hooks). Set the global transition with /[Type]/transition instead.");
		return;
	}

	if (addr.find("/hotkey") != std::string::npos) {
		logLine("NOTE: /hotkey is not supported by the plugin - triggering user hotkeys requires "
			 "obs-websocket's private API. Map the OSC address directly to an OBS action instead.");
		return;
	}

	if (addr == "/fitToScreen" && hasActiveItem()) {
		obs_sceneitem_t *item = resolveActiveItem(err);
		if (!item) {
			fail(err, msg);
			return;
		}
		obs_transform_info info;
		obs_sceneitem_get_info2(item, &info);
		info.alignment = 5; // same values the app used
		info.pos.x = 0.0f;
		info.pos.y = 0.0f;
		obs_sceneitem_set_info2(item, &info);
		obs_sceneitem_release(item);
		return;
	}

	if (addr == "/duplicateCurrentScene") {
		if (!obsctl::duplicateCurrentScene(err))
			fail(err, msg);
		return;
	}

	if (addr == "/rename") {
		const std::string oldName = obsctl::us2sp(msg.str(0));
		const std::string newName = obsctl::us2sp(msg.str(1));
		if (!obsctl::renameSource(oldName, newName, err))
			fail(err, msg);
		else
			logLine("Renamed " + oldName + " to " + newName);
		return;
	}

	if (addr == "/sendCC") {
		const std::string text = obsctl::us2sp(msg.str(0));
		if (!obsctl::sendCaption(text, err))
			fail(err, msg);
		else
			logLine("Captions \"" + text + "\" were sent.");
		return;
	}

	if (addr.find("/activeSceneItemVisibility") != std::string::npos && parts.size() > 2) {
		// /[index]/activeSceneItemVisibility [0|1]  (current program scene, UI order)
		bool visible;
		if (msg.args.empty() || !msg.args[0].asToggle(visible))
			return;
		bool ok;
		const int index = jsParseInt(parts[1], ok);
		if (!ok) {
			fail("Invalid item index", msg);
			return;
		}
		obs_source_t *sceneSource = obsctl::currentProgramSceneRef();
		if (!sceneSource)
			return;
		obs_scene_t *scene = obs_scene_from_source(sceneSource);
		setVisibilityByUIIndex(scene, index, visible, msg);
		obs_source_release(sceneSource);
		return;
	}

	if (addr.find("/itemVisibility") != std::string::npos && parts.size() > 3) {
		// /[scene]/[index]/itemVisibility [0|1]
		bool visible;
		if (msg.args.empty() || !msg.args[0].asToggle(visible))
			return;
		bool ok;
		const int index = jsParseInt(parts[2], ok);
		if (!ok) {
			fail("Invalid item index", msg);
			return;
		}
		obs_source_t *sceneSource = resolveSourcePart(parts[1], err);
		if (!sceneSource) {
			fail(err, msg);
			return;
		}
		obs_scene_t *scene = obs_scene_from_source(sceneSource);
		setVisibilityByUIIndex(scene, index, visible, msg);
		obs_source_release(sceneSource);
		return;
	}

	if ((addr.find("/getTextFreetype") != std::string::npos || addr.find("/getTextGDI") != std::string::npos) &&
	     parts.size() > 2) {
		// /[source]/getTextFreetype|getTextGDI [1|0] - poll text source every 500ms
		const std::string addressPart = parts[1];
		const std::string sourceName = obsctl::us2sp(parts[1]);
		const double enable = msg.num(0, 1.0);
		if (enable == 1.0) {
			startTextLoop(addressPart, sourceName);
		} else if (enable == 0.0) {
			stopTextLoop(addressPart);
			logLine("Stopped text polling for " + sourceName);
		}
		return;
	}

	// ===== Outputs ========================================================================

	if (addr == "/startOutput") {
		if (!obsctl::startOutputByName(msg.str(0), err))
			fail(err, msg);
		return;
	}
	if (addr == "/stopOutput") {
		if (!obsctl::stopOutputByName(msg.str(0), err))
			fail(err, msg);
		return;
	}
	if (addr == "/listOutputs") {
		logLine("-- List of Outputs names: --");
		for (const std::string &name : obsctl::outputNames())
			logLine(name);
		return;
	}

	// ===== Misc =============================================================================

	if (addr == "/takeScreenshot") {
		obsctl::takeScreenshot();
		logLine("Screenshot taken (saved to OBS's screenshot folder)");
		return;
	}

	if (addr == "/openExternal") {
		const std::string target = msg.str(0);
		logLine("Open External: " + target);
		openExternal(target);
		return;
	}

	if (addr == "/keypress") {
		const std::string spec = msg.str(0);
		logLine("Keypress: " + spec);
		keysend::sendKeySequence(spec);
		return;
	}

	if (addr == "/getSourceSettings") {
		obs_source_t *source = resolveSourcePart(msg.str(0), err);
		if (!source) {
			fail(err, msg);
			return;
		}
		logLine("Source settings for " + obsctl::us2sp(msg.str(0)) + ":\n" + obsctl::sourceSettingsJson(source));
		obs_source_release(source);
		return;
	}

	fail("Invalid OSC command. See docs/osc-commands.md for the command list.", msg);
}

} // namespace commands