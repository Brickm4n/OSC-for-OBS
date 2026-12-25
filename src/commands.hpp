// commands.hpp - OSC -> OBS command router (port of the Electron app's
// server.on('message') handler chain)
#pragma once

#include "osc.hpp"

#include <string>

namespace oscobs {
struct OscMessage;
}

namespace commands {

// Dispatch one parsed OSC message. Must run on the OBS UI thread.
void dispatch(const oscobs::OscMessage &msg);

// --- "selected" scene item ----------------------------------------------------
// The original app tracked the OBS UI selection via obs-websocket events, which
// are not available to out-of-tree plugins. The plugin instead keeps an
// explicitly selected item, set with /select/[scene]/[source]. The selection
// family (/move /movex /movey /align /size /spin /fitToScreen
// /getSceneItemTransform) operates on it.
void setActiveItem(const std::string &sceneName, const std::string &sourceName);
void clearActiveItem();
bool hasActiveItem();
std::string activeItemDescription();

// --- repeated text-source polling (/getTextFreetype, /getTextGDI) -------------
void startTextLoop(const std::string &addressPart, const std::string &sourceName);
void stopTextLoop(const std::string &addressPart);
void stopAllTextLoops();

} // namespace commands