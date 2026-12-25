// installer.cpp - install/uninstall helper for the OSC-for-OBS plugin.
//
// Built twice (see CMakeLists.txt):
//   INSTALLER_MODE_INSTALL   -> Install-OSC-for-OBS.exe
//   INSTALLER_MODE_UNINSTALL -> Uninstall-OSC-for-OBS.exe
//
// The installer copies the osc-for-obs.dll sitting next to the .exe into
// C:\ProgramData\obs-studio\plugins\osc-for-obs\ (where OBS 30+ looks for
// third-party plugins). The embedded manifest requests administrator rights,
// so a single UAC prompt appears on launch.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h> // IsUserAnAdmin

#include <string>

#ifndef INSTALLER_MODE_INSTALL
#ifndef INSTALLER_MODE_UNINSTALL
#error "Define INSTALLER_MODE_INSTALL or INSTALLER_MODE_UNINSTALL"
#endif
#endif

namespace {

const wchar_t *kDestDir = L"C:\\ProgramData\\obs-studio\\plugins\\osc-for-obs";
const wchar_t *kDllName = L"osc-for-obs.dll";
const wchar_t *kTitle = L"OSC for OBS";

std::wstring exeDirectory()
{
	wchar_t path[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, path, MAX_PATH);
	std::wstring result(path);
	const size_t slash = result.find_last_of(L"\\/");
	return slash == std::wstring::npos ? std::wstring() : result.substr(0, slash);
}

bool isElevated()
{
	return IsUserAnAdmin() != FALSE;
}

// Creates a full directory chain (CreateDirectoryW alone is one level only).
bool createDirectoryChain(const std::wstring &path)
{
	std::wstring current;
	size_t i = 0;
	while (i < path.size()) {
		const size_t sep = path.find(L'\\', i);
		const std::wstring part =
			(sep == std::wstring::npos) ? path.substr(i) : path.substr(i, sep - i);
		if (!part.empty()) {
			current += part;
			const DWORD attrs = GetFileAttributesW(current.c_str());
			if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY))
				CreateDirectoryW(current.c_str(), nullptr);
		}
		current += L'\\';
		if (sep == std::wstring::npos)
			break;
		i = sep + 1;
	}
	return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

void showError(const std::wstring &message, const std::wstring &detail)
{
	const std::wstring text = detail.empty() ? message : message + L"\n\n" + detail;
	MessageBoxW(nullptr, text.c_str(), kTitle, MB_OK | MB_ICONERROR);
}

void showInfo(const std::wstring &message)
{
	MessageBoxW(nullptr, message.c_str(), kTitle, MB_OK | MB_ICONINFORMATION);
}

#ifdef INSTALLER_MODE_INSTALL
int run()
{
	const std::wstring src = exeDirectory() + L"\\" + kDllName;
	if (GetFileAttributesW(src.c_str()) == INVALID_FILE_ATTRIBUTES) {
		showError(L"Plugin not found.",
			 L"osc-for-obs.dll is missing next to this installer.\nExpected it at:\n" + src);
		return 1;
	}

	if (!createDirectoryChain(kDestDir)) {
		showError(L"Could not create the plugin folder.",
			 std::wstring(kDestDir) + L"\n(Winerr " + std::to_wstring(GetLastError()) + L")");
		return 1;
	}

	const std::wstring dest = std::wstring(kDestDir) + L"\\" + kDllName;
	if (!CopyFileW(src.c_str(), dest.c_str(), FALSE)) {
		const DWORD err = GetLastError();
		if (err == ERROR_SHARING_VIOLATION || err == ERROR_ACCESS_DENIED) {
			showError(L"Could not copy the plugin.",
				  L"OBS Studio appears to be running and is holding the file.\n\n"
				  L"Close OBS Studio, then run this installer again.");
		} else {
			showError(L"Could not copy the plugin.",
				  std::wstring(L"Winerr ") + std::to_wstring(err));
		}
		return 1;
	}

	showInfo(L"OSC for OBS was installed to:\n" + dest +
		L"\n\nRestart OBS Studio to load the plugin.\n"
		L"Then open it via: Docks > OSC for OBS");
	return 0;
}
#else
int run()
{
	const DWORD attrs = GetFileAttributesW(kDestDir);
	if (attrs == INVALID_FILE_ATTRIBUTES) {
		showInfo(L"OSC for OBS is not installed (nothing found at:\n" + std::wstring(kDestDir) + L")");
		return 0;
	}

	const std::wstring dll = std::wstring(kDestDir) + L"\\" + kDllName;
	if (!DeleteFileW(dll.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND) {
		const DWORD err = GetLastError();
		if (err == ERROR_SHARING_VIOLATION) {
			showError(L"Could not remove the plugin.",
				  L"OBS Studio appears to be running and is holding the file.\n\n"
				  L"Close OBS Studio, then run this uninstaller again.");
		} else {
			showError(L"Could not remove the plugin.",
				  std::wstring(L"Winerr ") + std::to_wstring(err));
		}
		return 1;
	}

	if (!RemoveDirectoryW(kDestDir)) {
		// Folder may contain extra files the user added; report rather than force.
		showError(L"Plugin DLL removed, but the folder was not empty.",
			  std::wstring(kDestDir) + L"\nRemove it manually if you want a clean uninstall.");
		return 1;
	}

	showInfo(L"OSC for OBS was removed.\nRestart OBS Studio for the change to take effect.");
	return 0;
}
#endif

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
	// The manifest already requests administrator rights; this guard covers
	// the case where the exe is launched in a way that bypasses it.
	if (!isElevated()) {
		wchar_t exe[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, exe, MAX_PATH);
		const std::wstring dir = exeDirectory();
		ShellExecuteW(nullptr, L"runas", exe, nullptr, dir.c_str(), SW_SHOWNORMAL);
		return 0;
	}
	return run();
}