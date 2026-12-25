# FindSIMDe (shim) - SIMD Everywhere is header-only; obs-deps provides the
# headers. libobs's exported CMake config requires SIMDe in config mode, which
# obs-deps does not ship a package config for, so locate it module-style.

find_path(
	SIMDe_INCLUDE_DIR
	NAMES simde/simde-common.h
	DOC "SIMD Everywhere include directory")

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(SIMDe REQUIRED_VARS SIMDe_INCLUDE_DIR)

if(SIMDe_FOUND AND NOT TARGET SIMDe::SIMDe)
	add_library(SIMDe::SIMDe INTERFACE IMPORTED)
	set_target_properties(SIMDe::SIMDe PROPERTIES
		INTERFACE_INCLUDE_DIRECTORIES "${SIMDe_INCLUDE_DIR}")
endif()

mark_as_advanced(SIMDe_INCLUDE_DIR)