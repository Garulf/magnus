# Builds the plugin on Linux with clang-cl against the Windows SDK that xwin or cargo-xwin unpacks.
# XWIN_DIR holds its crt/ and sdk/ directories, LLVM_BIN_DIR the LLVM tools (or leave it to PATH).
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)

# xwin leaves the debug runtime out, which CMake's compiler checks link by default.
set(CMAKE_TRY_COMPILE_CONFIGURATION Release)
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)

list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES XWIN_DIR LLVM_BIN_DIR)
foreach(variable XWIN_DIR LLVM_BIN_DIR)
	if(NOT DEFINED ${variable} AND DEFINED ENV{${variable}})
		set(${variable} "$ENV{${variable}}")
	endif()
endforeach()
if(NOT IS_DIRECTORY "${XWIN_DIR}/crt/include")
	message(FATAL_ERROR "Set XWIN_DIR to a directory with the crt/ and sdk/ that xwin unpacks")
endif()

find_program(CMAKE_C_COMPILER clang-cl HINTS "${LLVM_BIN_DIR}" REQUIRED)
find_program(CMAKE_CXX_COMPILER clang-cl HINTS "${LLVM_BIN_DIR}" REQUIRED)
find_program(CMAKE_LINKER lld-link HINTS "${LLVM_BIN_DIR}" REQUIRED)
find_program(CMAKE_AR llvm-lib HINTS "${LLVM_BIN_DIR}" REQUIRED)
find_program(CMAKE_RC_COMPILER llvm-rc HINTS "${LLVM_BIN_DIR}" REQUIRED)
find_program(CMAKE_MT llvm-mt HINTS "${LLVM_BIN_DIR}" REQUIRED)

set(compile_flags "--target=x86_64-pc-windows-msvc")
foreach(directory crt/include sdk/include/ucrt sdk/include/um sdk/include/shared sdk/include/winrt)
	string(APPEND compile_flags " /imsvc \"${XWIN_DIR}/${directory}\"")
	string(APPEND resource_flags " /I \"${XWIN_DIR}/${directory}\"")
endforeach()
foreach(directory crt/lib sdk/lib/ucrt sdk/lib/um)
	string(APPEND link_flags " /libpath:\"${XWIN_DIR}/${directory}/x86_64\"")
endforeach()

set(CMAKE_C_FLAGS_INIT "${compile_flags}")
set(CMAKE_CXX_FLAGS_INIT "${compile_flags} /EHsc")
set(CMAKE_RC_FLAGS_INIT "${resource_flags}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${link_flags}")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${link_flags}")
