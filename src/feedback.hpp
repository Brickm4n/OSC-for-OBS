// feedback.hpp - OBS -> OSC feedback (scene notifications, TouchOSC dynamic
// state, stats). Port of the app's obs.on(...) handlers.
#pragma once

#include "osc-client.hpp"

#include <obs.hpp>
#include <obs-frontend-api.h>

namespace oscobs {

// The shared client used for all outgoing OSC (feedback + text polling).
OscClient &feedbackClient();

// Open the client and start the state poller. Call on the UI thread once the
// frontend is ready (OBS_FRONTEND_EVENT_FINISHED_LOADING).
void feedbackInit();

// Stop the poller and close the client.
void feedbackShutdown();

// Frontend event callback (registered with obs_frontend_add_event_callback).
void feedbackFrontendEvent(enum obs_frontend_event event, void *param);

// Re-read settings (output target, enable flags). Call after settings change.
void feedbackApplySettings();

} // namespace oscobs