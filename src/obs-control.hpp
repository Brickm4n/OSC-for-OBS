// obs-control.hpp - libobs/obs-frontend-api helpers used by the OSC command
// router. This is the plugin-side replacement for the obs-websocket calls the
// original Electron app made.
#pragma once

#include <obs.hpp>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace obsctl {

// --- name helpers -------------------------------------------------------------
// The original app mapped underscores in OSC addresses to spaces in OBS names.
std::string us2sp(const std::string &s); // '_' -> ' '
std::string sp2us(const std::string &s); // ' ' -> '_'

// --- scenes -------------------------------------------------------------------
std::vector<std::string> sceneNames(); // scene order, like GetSceneList
std::string currentProgramSceneName();
obs_source_t *currentProgramSceneRef();  // caller releases (nullable)
bool setCurrentProgramScene(obs_source_t *scene);
bool setCurrentProgramSceneByName(const std::string &name, std::string &err);
bool setCurrentPreviewSceneByName(const std::string &name, std::string &err);
bool duplicateCurrentScene(std::string &err);
bool addSceneItemToCurrentScene(const std::string &name, const std::string &kind, std::string &err);

// --- generic source lookup ----------------------------------------------------
obs_source_t *findSourceByName(const std::string &name); // caller releases (nullable)

// --- scene items --------------------------------------------------------------
obs_sceneitem_t *findSceneItem(obs_scene_t *scene, const std::string &sourceName); // caller releases
// Items in UI order (top of the OBS list first) - the app reversed websocket's
// bottom-up list, so index 0 == topmost item.
std::vector<std::pair<std::string, bool>> sceneItemsUIOrder(obs_scene_t *scene); // <sourceName, visible>

// --- transforms ---------------------------------------------------------------
bool setItemPosition(obs_sceneitem_t *item, float x, float y, std::string &err);
bool setItemScale(obs_sceneitem_t *item, float scale, std::string &err);
bool setItemRotation(obs_sceneitem_t *item, float degrees, std::string &err);
bool setItemAlignment(obs_sceneitem_t *item, uint32_t alignment, std::string &err);
std::string itemTransformJson(obs_sceneitem_t *item);

// --- filters ------------------------------------------------------------------
obs_source_t *findFilterByName(obs_source_t *source, const std::string &filterName); // caller releases
std::vector<std::string> filterNames(obs_source_t *source);                          // display names, in order
bool setFilterDouble(obs_source_t *filter, const char *key, double value, std::string &err);
bool setFilterEnabled(obs_source_t *source, const std::string &filterName, bool enabled, std::string &err);

// --- source settings / text ---------------------------------------------------
bool setSourceText(obs_source_t *source, const std::string &text, std::string &err);
std::string sourceSettingsJson(obs_source_t *source);
std::string sourceText(obs_source_t *source);

// --- audio --------------------------------------------------------------------
bool setMuted(obs_source_t *source, bool muted);
bool toggleMuted(obs_source_t *source);
bool isMuted(obs_source_t *source);
bool setVolume(obs_source_t *source, float multiplier);
float getVolume(obs_source_t *source);
// 0 = monitor off, 1 = monitor only, 2 = monitor and output
bool setMonitoring(obs_source_t *source, int type);

// --- media --------------------------------------------------------------------
bool mediaPlay(obs_source_t *source);
bool mediaPause(obs_source_t *source);
bool mediaRestart(obs_source_t *source);
bool mediaStop(obs_source_t *source);
bool mediaSetTime(obs_source_t *source, int64_t ms);

// --- video --------------------------------------------------------------------
void canvasSize(uint32_t &width, uint32_t &height);

// --- outputs (NDI etc.) -------------------------------------------------------
std::vector<std::string> outputNames();
bool startOutputByName(const std::string &name, std::string &err);
bool stopOutputByName(const std::string &name, std::string &err);

// --- transitions --------------------------------------------------------------
std::string currentTransitionName();
int currentTransitionDuration();
bool setCurrentTransitionByName(const std::string &name, std::string &err);
void setCurrentTransitionDuration(int ms);

// --- studio mode --------------------------------------------------------------
bool studioModeEnabled();
void setStudioMode(bool enabled);
void toggleStudioMode();
void triggerStudioTransition();

// --- streaming / recording / virtual camera -----------------------------------
bool recordingActive();
bool recordingPaused();
void startRecording();
void stopRecording();
void toggleRecording();
void pauseRecording(bool pause);
bool streamingActive();
void startStreaming();
void stopStreaming();
void toggleStreaming();
bool virtualCamActive();
void startVirtualCam();
void stopVirtualCam();
void toggleVirtualCam();

// --- profiles / collections ---------------------------------------------------
void setSceneCollection(const std::string &name);
void setProfile(const std::string &name);

// --- misc ---------------------------------------------------------------------
bool renameSource(const std::string &oldName, const std::string &newName, std::string &err);
bool sendCaption(const std::string &text, std::string &err);
void takeScreenshot();
void openProjector(const std::string &type, int monitor, const std::string &name);

// --- stats (for TouchOSC feedback) --------------------------------------------
struct Stats {
	double fps = 0.0;
	uint64_t streamTimeSec = 0;
	double cpuUsage = 0.0;      // percent
	uint64_t freeDiskSpaceMB = 0;
	uint64_t memoryUsageMB = 0; // process working set
	double kbpsEncoder = 0.0;
};
Stats getStats();

} // namespace obsctl