cmake_minimum_required(VERSION 3.25)

project(Magnus
	VERSION 0.1.0 # x-release-please-version
	DESCRIPTION "Path tracing for Skyrim Special Edition through RTX Remix"
	LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(magnus_core STATIC
	src/core/alpha_state.cpp
	src/core/cover.cpp
	src/core/effect.cpp
	src/core/fog.cpp
	src/core/gloss.cpp
	src/core/grade.cpp
	src/core/copies.cpp
	src/core/distant_land.cpp
	src/core/geometry.cpp
	src/core/hash.cpp
	src/core/lighting.cpp
	src/core/mesh_decode.cpp
	src/core/particles.cpp
	src/core/river.cpp
	src/core/settings.cpp
	src/core/water.cpp
	src/core/wind.cpp)
target_include_directories(magnus_core PUBLIC src)

if(WIN32)
	include(cmake/plugin.cmake)
else()
	enable_testing()
	target_compile_options(magnus_core PRIVATE -Wall -Wextra -Wpedantic)
	add_subdirectory(tests)
endif()
