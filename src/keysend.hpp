// keysend.hpp - simulate keypresses on the foreground window (Win32 SendInput),
// replacing the app's node-keys-simulator dependency.
#pragma once

#include <string>

namespace keysend {

// Spec syntax matches the app: comma-separated tokens.
//   "/keypress space"        -> space
//   "/keypress h,i"          -> h then i
//   "/keypress control,s"    -> Ctrl+S combination
// Modifier tokens: shift, control/ctrl, alt, command/meta/win.
// Keys: a-z, 0-9, space, enter/return, tab, esc/escape, backspace, delete/del,
//       insert, home, end, pageup, pagedown, up, down, left, right, f1-f24.
bool sendKeySequence(const std::string &spec);

} // namespace keysend