// keysend.cpp
#include "keysend.hpp"

#include "log.hpp"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <vector>

namespace keysend {

namespace {

std::string toLower(const std::string &s)
{
	std::string out = s;
	std::transform(out.begin(), out.end(), out.begin(),
		       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return out;
}

std::string trim(const std::string &s)
{
	size_t begin = s.find_first_not_of(" \t\r\n");
	if (begin == std::string::npos)
		return {};
	size_t end = s.find_last_not_of(" \t\r\n");
	return s.substr(begin, end - begin + 1);
}

bool isModifier(const std::string &token)
{
	static const char *mods[] = {"shift", "control", "ctrl", "alt", "command", "meta", "win", "windows"};
	for (const char *m : mods) {
		if (token == m)
			return true;
	}
	return false;
}

WORD modifierVk(const std::string &token)
{
	if (token == "shift")
		return VK_SHIFT;
	if (token == "control" || token == "ctrl")
		return VK_CONTROL;
	if (token == "alt")
		return VK_MENU;
	return VK_LWIN; // command / meta / win
}

bool keyVk(const std::string &token, WORD &out)
{
	if (token.size() == 1) {
		const char c = token[0];
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
			out = WORD(toupper(static_cast<unsigned char>(c)));
			return true;
		}
	}
	if (token == "space") {
		out = VK_SPACE;
		return true;
	}
	if (token == "enter" || token == "return") {
		out = VK_RETURN;
		return true;
	}
	if (token == "tab") {
		out = VK_TAB;
		return true;
	}
	if (token == "esc" || token == "escape") {
		out = VK_ESCAPE;
		return true;
	}
	if (token == "backspace") {
		out = VK_BACK;
		return true;
	}
	if (token == "delete" || token == "del") {
		out = VK_DELETE;
		return true;
	}
	if (token == "insert" || token == "ins") {
		out = VK_INSERT;
		return true;
	}
	if (token == "home") {
		out = VK_HOME;
		return true;
	}
	if (token == "end") {
		out = VK_END;
		return true;
	}
	if (token == "pageup" || token == "pgup") {
		out = VK_PRIOR;
		return true;
	}
	if (token == "pagedown" || token == "pgdn") {
		out = VK_NEXT;
		return true;
	}
	if (token == "up") {
		out = VK_UP;
		return true;
	}
	if (token == "down") {
		out = VK_DOWN;
		return true;
	}
	if (token == "left") {
		out = VK_LEFT;
		return true;
	}
	if (token == "right") {
		out = VK_RIGHT;
		return true;
	}
	if (token.size() >= 2 && token[0] == 'f' &&
	    std::all_of(token.begin() + 1, token.end(), [](char c) { return c >= '0' && c <= '9'; })) {
		const int num = std::atoi(token.c_str() + 1);
		if (num >= 1 && num <= 24) {
			out = static_cast<WORD>(VK_F1 + num - 1);
			return true;
		}
	}
	return false;
}

void sendKey(WORD vk, bool down)
{
	INPUT input{};
	input.type = INPUT_KEYBOARD;
	input.ki.wVk = vk;
	input.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
	SendInput(1, &input, sizeof(INPUT));
	Sleep(15);
}

} // namespace

bool sendKeySequence(const std::string &spec)
{
	std::vector<std::string> tokens;
	std::string current;
	for (char c : spec) {
		if (c == ',') {
			tokens.push_back(trim(current));
			current.clear();
		} else {
			current.push_back(c);
		}
	}
	tokens.push_back(trim(current));

	std::vector<WORD> heldModifiers;
	for (const std::string &rawToken : tokens) {
		if (rawToken.empty())
			continue;
		const std::string token = toLower(rawToken);

		if (isModifier(token)) {
			const WORD vk = modifierVk(token);
			if (std::find(heldModifiers.begin(), heldModifiers.end(), vk) == heldModifiers.end()) {
				heldModifiers.push_back(vk);
				sendKey(vk, true);
			}
			continue;
		}

		WORD vk;
		if (!keyVk(token, vk)) {
			oscobs::logLine("keypress: unknown key \"" + rawToken + "\"");
			// release any held modifiers and abort
			for (WORD mod : heldModifiers)
				sendKey(mod, false);
			return false;
		}

		sendKey(vk, true);
		sendKey(vk, false);
		// release modifiers after the combination completes
		for (WORD mod : heldModifiers)
			sendKey(mod, false);
		heldModifiers.clear();
	}

	// release anything still held (trailing modifiers)
	for (WORD mod : heldModifiers)
		sendKey(mod, false);
	return true;
}

} // namespace keysend