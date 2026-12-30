include(FetchContent)

FetchContent_Declare(minhook
	GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
	GIT_TAG v1.3.4
	GIT_SHALLOW ON)
FetchContent_Declare(spdlog
	GIT_REPOSITORY https://github.com/gabime/spdlog.git
	GIT_TAG v1.17.0
	GIT_SHALLOW ON
	OVERRIDE_FIND_PACKAGE)
FetchContent_Declare(directxtk
	GIT_REPOSITORY https://github.com/microsoft/DirectXTK.git
	GIT_TAG oct2025
	GIT_SHALLOW ON
	SOURCE_SUBDIR headers-only
	OVERRIDE_FIND_PACKAGE)
FetchContent_Declare(commonlibsse
	GIT_REPOSITORY https://github.com/alandtse/CommonLibVR.git
	GIT_TAG v22.6.0
	GIT_SHALLOW ON)

set(SPDLOG_USE_STD_FORMAT ON CACHE BOOL "" FORCE)
set(SPDLOG_WCHAR_SUPPORT ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(minhook spdlog directxtk)

add_library(directxtk_headers INTERFACE)
target_include_directories(directxtk_headers SYSTEM INTERFACE "${directxtk_SOURCE_DIR}/Inc")
add_library(Microsoft::DirectXTK ALIAS directxtk_headers)

# COMMONLIB_PREBUILT_DIR points at an unpacked release bundle of CommonLib and saves compiling it.
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(commonlibsse)

configure_file(cmake/version.h.in "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h" @ONLY)

add_library(Magnus SHARED
	src/game_draws.cpp
	src/hooks.cpp
	src/plugin.cpp
	src/remix/runtime.cpp
	src/renderer.cpp
	src/scene/effects.cpp
	src/scene/copies.cpp
	src/scene/grade.cpp
	src/scene/index_readback.cpp
	src/scene/lights.cpp
	src/scene/materials.cpp
	src/scene/particles.cpp
	src/scene/rivers.cpp
	src/scene/roots.cpp
	src/scene/shapes.cpp
	src/scene/sky.cpp
	src/scene/texture_bake.cpp)
target_precompile_headers(Magnus PRIVATE src/pch.h)
target_include_directories(Magnus SYSTEM PRIVATE extern/remix)
target_include_directories(Magnus PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(Magnus PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_compile_options(Magnus PRIVATE /W4)
target_link_libraries(Magnus PRIVATE magnus_core CommonLibSSE::CommonLibSSE minhook)

add_executable(scene_check EXCLUDE_FROM_ALL
	tools/scene_check/main.cpp
	tools/common/picture.cpp
	src/remix/runtime.cpp
	src/scene/texture_bake.cpp)
target_include_directories(scene_check SYSTEM PRIVATE extern/remix)
target_include_directories(scene_check PRIVATE src tools)
target_compile_definitions(scene_check PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_link_libraries(scene_check PRIVATE magnus_core spdlog::spdlog d3d11 dxgi user32)

add_library(MagnusGameCheck SHARED EXCLUDE_FROM_ALL
	tools/game_check/main.cpp
	tools/common/look_study.cpp
	tools/common/looks.cpp
	tools/common/picture.cpp
	tools/common/planar.cpp
	tools/common/recorder.cpp)
target_include_directories(MagnusGameCheck SYSTEM PRIVATE extern/remix)
target_include_directories(MagnusGameCheck PRIVATE tools)
target_compile_definitions(MagnusGameCheck PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_compile_options(MagnusGameCheck PRIVATE /W4)
target_link_libraries(MagnusGameCheck PRIVATE CommonLibSSE::CommonLibSSE minhook)
