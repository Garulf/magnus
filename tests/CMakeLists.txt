include(FetchContent)
FetchContent_Declare(doctest
	URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.12.tar.gz
	URL_HASH SHA256=73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70
	DOWNLOAD_EXTRACT_TIMESTAMP OFF
	SOURCE_SUBDIR headers-only)
FetchContent_MakeAvailable(doctest)

add_executable(magnus_tests
	main.cpp
	alpha_state_test.cpp
	cover_test.cpp
	effect_test.cpp
	fog_test.cpp
	gloss_test.cpp
	grade_test.cpp
	work_budget_test.cpp
	copies_test.cpp
	distant_land_test.cpp
	geometry_test.cpp
	hash_test.cpp
	looks_test.cpp
	planar_test.cpp
	lighting_test.cpp
	mesh_decode_test.cpp
	particles_test.cpp
	river_test.cpp
	settings_test.cpp
	water_test.cpp
	wind_test.cpp
	../tools/common/looks.cpp
	../tools/common/planar.cpp)
target_include_directories(magnus_tests PRIVATE "${doctest_SOURCE_DIR}" ../tools)
target_link_libraries(magnus_tests PRIVATE magnus_core)
add_test(NAME magnus_tests COMMAND magnus_tests)
