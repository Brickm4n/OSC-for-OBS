// plugin.hpp - OSC-for-OBS plugin lifecycle (OBS module entry points live in
// plugin.cpp)
#pragma once

#include "osc-server.hpp"
#include "processor.hpp"

#include <string>

namespace oscobs {

// Bring up settings, the command processor and the OSC input server.
void pluginStart();

// Tear everything down (module unload).
void pluginStop();

// Restart server/client after a settings change (UI thread).
void applySettings();

// Human-readable status line for the dock.
std::string serverStatusLine();

// The UI-thread command processor (created during pluginStart).
CommandProcessor &processor();

} // namespace oscobs