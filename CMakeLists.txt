cmake_minimum_required(VERSION 3.22...3.30)

project(osc-for-obs
	VERSION 1.0.0
	DESCRIPTION "Control OBS via OSC - native OBS plugin port of OSC for OBS"
	LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

# ---------------------------------------------------------------------------
# SDK locations (built from obs-studio 33.0.3 + obs-deps + Qt).
# Override on the configure command line if yours live elsewhere:
#   -DOBS_BUILD_DIR=... -DOBS_DEPS_DIR=... -DQT_DIR=...
# ---------------------------------------------------------------------------
set(OBS_BUILD_DIR "C:/Users/Brix/Documents/obs-studio-build"
	CACHE PATH "Root of the obs-studio build tree (provides libobs + obs-frontend-api)")
set(OBS_DEPS_DIR "C:/Users/Brix/Documents/obs-deps"
	CACHE PATH "Extracted obs-deps (FFmpeg, jansson, zlib, ...)")
set(QT_DIR "C:/Users/Brix/Documents/Qt/6.10.3/msvc2022_64"
	CACHE PATH "Qt6 MSVC 2022 x64 kit")

list(APPEND CMAKE_PREFIX_PATH
	"${OBS_BUILD_DIR}/libobs"
	"${OBS_BUILD_DIR}/frontend/api"
	"${OBS_BUILD_DIR}/deps/w32-pthreads"
	"${QT_DIR}"
	"${OBS_DEPS_DIR}")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

find_package(libobs REQUIRED)
find_package(obs-frontend-api REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

# ---------------------------------------------------------------------------

add_library(osc-for-obs MODULE
	src/plugin.cpp
	src/osc.cpp
	src/osc-server.cpp
	src/osc-client.cpp
	src/settings.cpp
	src/log.cpp
	src/processor.cpp
	src/obs-control.cpp
	src/commands.cpp
	src/feedback.cpp
	src/dock.cpp
	src/keysend.cpp)

target_compile_definitions(osc-for-obs PRIVATE
	UNICODE
	_UNICODE
	WIN32_LEAN_AND_MEAN
	NOMINMAX)

target_include_directories(osc-for-obs PRIVATE src)

target_link_libraries(osc-for-obs PRIVATE
	OBS::libobs
	OBS::obs-frontend-api
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
	ws2_32
	psapi
	shell32)

set_target_properties(osc-for-obs PROPERTIES
	PREFIX ""
	OUTPUT_NAME "osc-for-obs")

install(TARGETS osc-for-obs
	RUNTIME DESTINATION obs-plugins/64bit
	LIBRARY DESTINATION obs-plugins/64bit)

# ---------------------------------------------------------------------------
# Installer / uninstaller helper executables (release tools)
#
# The installer embeds the freshly built osc-for-obs.dll as resource id 101,
# so Install-OSC-for-OBS.exe is a self-contained single-file installer.
# ---------------------------------------------------------------------------

# Stage the built plugin DLL where the resource compiler can pick it up.
set(PLUGIN_DLL_STAGING "${CMAKE_CURRENT_BINARY_DIR}/plugin-dll")
add_custom_target(osc-plugin-dll-staging
	COMMAND ${CMAKE_COMMAND} -E make_directory "${PLUGIN_DLL_STAGING}"
	COMMAND ${CMAKE_COMMAND} -E copy_if_different
		"$<TARGET_FILE:osc-for-obs>" "${PLUGIN_DLL_STAGING}/osc-for-obs.dll"
	DEPENDS osc-for-obs)

set(INSTALLER_RC_TITLE "Install OSC for OBS")
set(INSTALLER_RC_FILENAME "Install-OSC-for-OBS.exe")
# Embed the staged plugin DLL (resource id 101, see installer.cpp)
set(PLUGIN_DLL_RESOURCE "101 RCDATA \"${PLUGIN_DLL_STAGING}/osc-for-obs.dll\"")
configure_file(src/installer.rc.in "${CMAKE_CURRENT_BINARY_DIR}/install-osc-for-obs.rc" @ONLY)

set(INSTALLER_RC_TITLE "Uninstall OSC for OBS")
set(INSTALLER_RC_FILENAME "Uninstall-OSC-for-OBS.exe")
set(PLUGIN_DLL_RESOURCE "")
configure_file(src/installer.rc.in "${CMAKE_CURRENT_BINARY_DIR}/uninstall-osc-for-obs.rc" @ONLY)

add_executable(Install-OSC-for-OBS WIN32
	src/installer.cpp
	"${CMAKE_CURRENT_BINARY_DIR}/install-osc-for-obs.rc")
add_dependencies(Install-OSC-for-OBS osc-plugin-dll-staging)
target_compile_definitions(Install-OSC-for-OBS PRIVATE INSTALLER_MODE_INSTALL)
target_link_libraries(Install-OSC-for-OBS PRIVATE shell32)
# The rc embeds our requireAdministrator manifest; stop the linker from
# generating its own (duplicate resource CVT1100 otherwise).
target_link_options(Install-OSC-for-OBS PRIVATE /MANIFEST:NO)
set_target_properties(Install-OSC-for-OBS PROPERTIES OUTPUT_NAME "Install-OSC-for-OBS")

add_executable(Uninstall-OSC-for-OBS WIN32
	src/installer.cpp
	"${CMAKE_CURRENT_BINARY_DIR}/uninstall-osc-for-obs.rc")
target_compile_definitions(Uninstall-OSC-for-OBS PRIVATE INSTALLER_MODE_UNINSTALL)
target_link_libraries(Uninstall-OSC-for-OBS PRIVATE shell32)
target_link_options(Uninstall-OSC-for-OBS PRIVATE /MANIFEST:NO)
set_target_properties(Uninstall-OSC-for-OBS PROPERTIES OUTPUT_NAME "Uninstall-OSC-for-OBS")