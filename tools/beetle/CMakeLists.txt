cmake_minimum_required(VERSION 3.24)
project(BeetleReference LANGUAGES C CXX)

# Beetle PSX as the reference for how the hardware behaves (see README.md).
# A separate project, so that the library's own build never fetches or links
# the emulator: Beetle is GPL-2.0, the library is MIT.

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

if(WIN32)
    message(FATAL_ERROR "beetle_run needs dlopen; build it on macOS or Linux")
endif()

include(FetchContent)

set(BEETLE_COMMIT bbd539021cb31ae4dacd02788d1c45e9732583c7)
# SOURCE_SUBDIR names a folder without a CMakeLists.txt: Beetle is only
# fetched here, and built with its own Makefile below.
FetchContent_Declare(
    beetle_psx
    GIT_REPOSITORY https://github.com/libretro/beetle-psx-libretro.git
    GIT_TAG        ${BEETLE_COMMIT}
    SOURCE_SUBDIR  none
)
FetchContent_MakeAvailable(beetle_psx)

set(BEETLE_CORE
    "${beetle_psx_SOURCE_DIR}/mednafen_psx_libretro${CMAKE_SHARED_LIBRARY_SUFFIX}")
if(APPLE)
    set(BEETLE_CORE "${beetle_psx_SOURCE_DIR}/mednafen_psx_libretro.dylib")
endif()

include(ProcessorCount)
ProcessorCount(BEETLE_JOBS)
if(BEETLE_JOBS EQUAL 0)
    set(BEETLE_JOBS 1)
endif()

# Unmodified, with the software renderer. HAVE_LIGHTREC=0 leaves the dynamic
# recompiler out, so programs run in Beetle's interpreter, its most exact CPU.
find_program(BEETLE_MAKE NAMES gmake make REQUIRED)
add_custom_command(
    OUTPUT ${BEETLE_CORE}
    COMMAND ${CMAKE_COMMAND} -E env --unset=MAKEFLAGS --unset=MAKELEVEL
            ${BEETLE_MAKE} -s -j${BEETLE_JOBS} HAVE_LIGHTREC=0
    WORKING_DIRECTORY ${beetle_psx_SOURCE_DIR}
    COMMENT "Building Beetle PSX ${BEETLE_COMMIT}"
    VERBATIM
)
add_custom_target(beetle_core ALL DEPENDS ${BEETLE_CORE})

add_executable(beetle_run beetle_run.cpp)
add_dependencies(beetle_run beetle_core)
# Only libretro.h, the MIT-licensed interface header.
target_include_directories(beetle_run PRIVATE
    "${beetle_psx_SOURCE_DIR}/libretro-common/include")
target_compile_definitions(beetle_run PRIVATE BEETLE_CORE_PATH="${BEETLE_CORE}")
target_compile_options(beetle_run PRIVATE -Wall -Wextra)
target_link_libraries(beetle_run PRIVATE ${CMAKE_DL_LIBS})
