cmake_minimum_required(VERSION 3.24)
project(PlaystationEnvironment LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

# Shared by default: consumers only re-link when their own objects change.
# Implementation-only edits rebuild the dylib in place. Set OFF for a static .a.
# MinGW defaults to static: the executable then carries the only copy of the C++
# runtime, so it needs no toolchain DLLs next to it.
if(MINGW)
    set(PLAYSTATION_ENVIRONMENT_SHARED_DEFAULT OFF)
else()
    set(PLAYSTATION_ENVIRONMENT_SHARED_DEFAULT ON)
endif()
option(PLAYSTATION_ENVIRONMENT_BUILD_SHARED
    "Build PlaystationEnvironment as a shared library"
    ${PLAYSTATION_ENVIRONMENT_SHARED_DEFAULT}
)

# Consumers can request shared FetchContent deps. Default is static archives embedded into PlaystationEnvironment.
option(PLAYSTATION_ENVIRONMENT_SHARED_DEPS
    "Build and link yaml-cpp/zlib/libpng as shared libraries"
    OFF
)

# Required when embedding static FetchContent deps into a shared library;
# also needed for shared deps. Harmless for a pure static build.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(Threads REQUIRED)

include(FetchContent)

# Use an installed SDL3 when there is one (package manager, CMAKE_PREFIX_PATH).
find_package(SDL3 QUIET)

FetchContent_Declare(
    yaml-cpp
    GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
    GIT_TAG        yaml-cpp-0.9.0
)

# OVERRIDE_FIND_PACKAGE: libpng's find_package(ZLIB) resolves to this build
# instead of the host system library.
FetchContent_Declare(
    zlib
    GIT_REPOSITORY https://github.com/madler/zlib.git
    GIT_TAG        v1.3.1
    OVERRIDE_FIND_PACKAGE
)

FetchContent_Declare(
    libpng
    GIT_REPOSITORY https://github.com/pnggroup/libpng.git
    GIT_TAG        v1.6.47
)

set(SKIP_INSTALL_ALL ON CACHE BOOL "" FORCE)
set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(PNG_FRAMEWORK   OFF CACHE BOOL "" FORCE)
set(PNG_TESTS       OFF CACHE BOOL "" FORCE)
set(PNG_TOOLS       OFF CACHE BOOL "" FORCE)
set(PNG_EXECUTABLES OFF CACHE BOOL "" FORCE)

if(PLAYSTATION_ENVIRONMENT_SHARED_DEPS)
    set(YAML_BUILD_SHARED_LIBS ON  CACHE BOOL "" FORCE)
    set(PNG_SHARED             ON  CACHE BOOL "" FORCE)
    set(PNG_STATIC             OFF CACHE BOOL "" FORCE)
    set(PLAYSTATION_ENVIRONMENT_PNG_TARGET png_shared)
    set(PLAYSTATION_ENVIRONMENT_ZLIB_TARGET zlib)
else()
    set(YAML_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(PNG_SHARED             OFF CACHE BOOL "" FORCE)
    set(PNG_STATIC             ON  CACHE BOOL "" FORCE)
    set(PLAYSTATION_ENVIRONMENT_PNG_TARGET png_static)
    set(PLAYSTATION_ENVIRONMENT_ZLIB_TARGET zlibstatic)
endif()

FetchContent_MakeAvailable(yaml-cpp zlib)

# zlib's CMake only creates the `zlib` / `zlibstatic` targets; libpng expects
# ZLIB::ZLIB.
if(NOT TARGET ZLIB::ZLIB)
    add_library(ZLIB::ZLIB ALIAS ${PLAYSTATION_ENVIRONMENT_ZLIB_TARGET})
endif()
set(ZLIB_FOUND TRUE)
set(ZLIB_INCLUDE_DIR "${zlib_SOURCE_DIR}" CACHE PATH "" FORCE)
set(ZLIB_INCLUDE_DIRS "${zlib_SOURCE_DIR}" "${zlib_BINARY_DIR}")
set(ZLIB_LIBRARY ${PLAYSTATION_ENVIRONMENT_ZLIB_TARGET} CACHE FILEPATH "" FORCE)
set(ZLIB_LIBRARIES ${PLAYSTATION_ENVIRONMENT_ZLIB_TARGET})

FetchContent_MakeAvailable(libpng)

# Without an installed SDL3, download and build it so no manual install is
# needed.
if(NOT TARGET SDL3::SDL3)
    message(STATUS "SDL3 not found; fetching it with FetchContent")
    # SDL3_mixer links SDL3::SDL3 or SDL3::SDL3-shared following the
    # shared/static choice of the other deps.
    if(PLAYSTATION_ENVIRONMENT_SHARED_DEPS)
        set(SDL_SHARED ON CACHE BOOL "" FORCE)
        set(SDL_STATIC OFF CACHE BOOL "" FORCE)
    else()
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
    endif()
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        SDL3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG        release-3.4.8
    )
    FetchContent_MakeAvailable(SDL3)
endif()

file(GLOB_RECURSE PLAYSTATION_ENVIRONMENT_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c"
)

# macOS presents through Metal directly.
if(APPLE)
    enable_language(OBJCXX)
    set(PLAYSTATION_ENVIRONMENT_METAL_SOURCE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/system/graphics/PresenterMetal.mm")
    set_source_files_properties(${PLAYSTATION_ENVIRONMENT_METAL_SOURCE} PROPERTIES
        COMPILE_OPTIONS "-fobjc-arc")
    list(APPEND PLAYSTATION_ENVIRONMENT_SOURCES ${PLAYSTATION_ENVIRONMENT_METAL_SOURCE})
endif()

if(PLAYSTATION_ENVIRONMENT_BUILD_SHARED)
    add_library(PlaystationEnvironment SHARED ${PLAYSTATION_ENVIRONMENT_SOURCES})
    set_target_properties(PlaystationEnvironment PROPERTIES
        WINDOWS_EXPORT_ALL_SYMBOLS ON
        # Same folder as sibling consumer binaries under a unified build tree is
        # not guaranteed; RPATH on consumers points at this target's output dir.
        BUILD_WITH_INSTALL_RPATH OFF
    )
else()
    add_library(PlaystationEnvironment STATIC ${PLAYSTATION_ENVIRONMENT_SOURCES})
endif()
add_library(PlaystationEnvironment::PlaystationEnvironment ALIAS PlaystationEnvironment)

if(MINGW)
    # llvm-mingw's libc++ and libunwind are DLLs by default; link them into each
    # executable instead of shipping them.
    target_link_options(PlaystationEnvironment PUBLIC -static-libgcc -static-libstdc++)
endif()

if(PLAYSTATION_ENVIRONMENT_SHARED_DEPS)
    # Runtime lookup for shared FetchContent deps (yaml-cpp, libpng, zlib).
    set_target_properties(PlaystationEnvironment PROPERTIES
        BUILD_RPATH
            "$<TARGET_FILE_DIR:yaml-cpp>;$<TARGET_FILE_DIR:png_shared>;$<TARGET_FILE_DIR:zlib>"
        INSTALL_RPATH
            "$<TARGET_FILE_DIR:yaml-cpp>;$<TARGET_FILE_DIR:png_shared>;$<TARGET_FILE_DIR:zlib>"
    )
endif()

set(PLAYSTATION_ENVIRONMENT_INCLUDE_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/include/PlaystationEnvironment"
)

# Public headers are included by their path from here: "system/memory/SystemMemory.hpp".
target_include_directories(PlaystationEnvironment PUBLIC
    ${PLAYSTATION_ENVIRONMENT_INCLUDE_DIR}
)

# SDL appears in public headers. Implementation-only deps stay private for a
# shared build so consumers do not re-link yaml/png/zlib on every dylib rebuild.
target_link_libraries(PlaystationEnvironment PUBLIC SDL3::SDL3)
target_link_libraries(PlaystationEnvironment PRIVATE Threads::Threads)
if(WIN32)
    target_link_libraries(PlaystationEnvironment PRIVATE ws2_32)
endif()
if(APPLE)
    target_link_libraries(PlaystationEnvironment PRIVATE
        "-framework Metal" "-weak_framework MetalFX" "-framework QuartzCore" "-framework Foundation")
endif()
if(PLAYSTATION_ENVIRONMENT_BUILD_SHARED)
    target_link_libraries(PlaystationEnvironment PRIVATE
        yaml-cpp::yaml-cpp
        ${PLAYSTATION_ENVIRONMENT_PNG_TARGET}
        ${PLAYSTATION_ENVIRONMENT_ZLIB_TARGET}
    )
else()
    target_link_libraries(PlaystationEnvironment PUBLIC
        yaml-cpp::yaml-cpp
        ${PLAYSTATION_ENVIRONMENT_PNG_TARGET}
        ${PLAYSTATION_ENVIRONMENT_ZLIB_TARGET}
    )
endif()

include(CTest)
if(BUILD_TESTING AND PROJECT_IS_TOP_LEVEL)
    # One executable per tests/NAME_test.cpp.
    function(playstation_environment_test NAME)
        set(target playstation_environment_${NAME}_test)
        add_executable(${target} tests/${NAME}_test.cpp)
        target_include_directories(${target} PRIVATE tests)
        target_link_libraries(${target} PRIVATE PlaystationEnvironment)
        target_compile_definitions(${target} PRIVATE
            TEST_VECTORS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/vectors")
        # Captures go to a folder of the test's own.
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${target}_files")
        add_test(NAME ${target} COMMAND ${target}
            WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/${target}_files")
        set_tests_properties(${target} PROPERTIES
            TIMEOUT 60
            ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
    endfunction()

    playstation_environment_test(system_memory)
    playstation_environment_test(scheduler)
    playstation_environment_test(video_timing)
    playstation_environment_test(registers)
    playstation_environment_test(dma)
    playstation_environment_test(timers)
    playstation_environment_test(gpu)
    playstation_environment_test(environment)
    playstation_environment_test(bios)
    playstation_environment_test(recompiled)
    playstation_environment_test(controllers)
    playstation_environment_test(memory_card)
    playstation_environment_test(spu)
    playstation_environment_test(cdrom)
    playstation_environment_test(mdec)

    # Writes the tests' disc to a file, to give the same one to Beetle PSX.
    add_executable(playstation_environment_test_disc tests/programs/test_disc.cpp)
    target_include_directories(playstation_environment_test_disc PRIVATE tests)
    target_link_libraries(playstation_environment_test_disc PRIVATE PlaystationEnvironment)

    # Runs a PS1 program through the test interpreter; see tools/beetle/compare.py.
    add_executable(playstation_environment_run_program tests/programs/run_program.cpp)
    target_include_directories(playstation_environment_run_program PRIVATE tests)
    target_link_libraries(playstation_environment_run_program PRIVATE PlaystationEnvironment)

    # The README's example; examples/triangle also builds by itself.
    add_executable(playstation_environment_triangle examples/triangle/main.cpp)
    target_link_libraries(playstation_environment_triangle PRIVATE PlaystationEnvironment)

    # The large example. It also builds by itself; the test loads its disc, plays its film and rides.
    add_subdirectory(examples/pelican)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/pelican_test_files")
    add_test(NAME pelican COMMAND pelican --card none.mcr --port 0 --check
        WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/pelican_test_files")
    set_tests_properties(pelican PROPERTIES TIMEOUT 120 ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")

    # A game in four layers, for this computer and the console.
    add_subdirectory(examples/lost_island)

    # The Python client, alone and playing a small game.
    add_executable(playstation_environment_remote_host tests/programs/remote_host.cpp)
    target_link_libraries(playstation_environment_remote_host PRIVATE PlaystationEnvironment)
    find_package(Python3 3.9 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        foreach(name client console)
            add_test(NAME playstation_environment_python_${name}_test
                COMMAND ${Python3_EXECUTABLE} -m unittest discover
                    -s ${CMAKE_CURRENT_SOURCE_DIR}/python/tests -p test_${name}.py)
            set_tests_properties(playstation_environment_python_${name}_test PROPERTIES
                TIMEOUT 180
                ENVIRONMENT "PYTHONPATH=${CMAKE_CURRENT_SOURCE_DIR}/python/src;PYTHONDONTWRITEBYTECODE=1;PLAYSTATION_REMOTE_HOST=$<TARGET_FILE:playstation_environment_remote_host>")
        endforeach()
    endif()

    # Real PS1 programs against Beetle PSX, when both are given:
    #   -DPLAYSTATION_ENVIRONMENT_BEETLE_RUN=.../beetle_run (tools/beetle)
    #   -DPLAYSTATION_ENVIRONMENT_TEST_PROGRAMS=FOLDER (tools/beetle/build_examples.sh)
    set(PLAYSTATION_ENVIRONMENT_BEETLE_RUN "" CACHE FILEPATH "beetle_run, to compare PS1 programs with")
    set(PLAYSTATION_ENVIRONMENT_TEST_PROGRAMS "" CACHE PATH "Folder of PS-X EXE files to compare")
    if(Python3_Interpreter_FOUND AND PLAYSTATION_ENVIRONMENT_BEETLE_RUN AND PLAYSTATION_ENVIRONMENT_TEST_PROGRAMS)
        file(GLOB PLAYSTATION_ENVIRONMENT_PROGRAMS "${PLAYSTATION_ENVIRONMENT_TEST_PROGRAMS}/*.exe")
        foreach(program IN LISTS PLAYSTATION_ENVIRONMENT_PROGRAMS)
            cmake_path(GET program STEM name)
            # cards shows its results only once it is done with the card.
            set(frame 200)
            if(name STREQUAL "cards")
                set(frame 800)
            endif()
            add_test(NAME playstation_environment_program_${name}
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/beetle/compare.py --frame ${frame}
                    --beetle ${PLAYSTATION_ENVIRONMENT_BEETLE_RUN}
                    --ours $<TARGET_FILE:playstation_environment_run_program> ${program})
            set_tests_properties(playstation_environment_program_${name} PROPERTIES TIMEOUT 120)
            if(name STREQUAL "vagsample")
                foreach(button cross circle)
                    add_test(NAME playstation_environment_sound_${name}_${button}
                        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/beetle/compare.py
                            --beetle ${PLAYSTATION_ENVIRONMENT_BEETLE_RUN} --sound --pad ${button} --frame 600
                            --ours $<TARGET_FILE:playstation_environment_run_program> ${program})
                    set_tests_properties(playstation_environment_sound_${name}_${button} PROPERTIES TIMEOUT 120)
                endforeach()
            endif()
        endforeach()
        # Discs, which Beetle's BIOS takes some seconds to start.
        function(playstation_environment_disc_test KIND NAME)
            set(disc "${PLAYSTATION_ENVIRONMENT_TEST_PROGRAMS}/${NAME}.cue")
            if(EXISTS ${disc})
                set(test playstation_environment_${KIND}_${NAME})
                add_test(NAME ${test}
                    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/beetle/compare.py
                        --beetle ${PLAYSTATION_ENVIRONMENT_BEETLE_RUN}
                        --ours $<TARGET_FILE:playstation_environment_run_program> ${disc} ${ARGN})
                set_tests_properties(${test} PROPERTIES TIMEOUT 120)
            endif()
        endfunction()
        playstation_environment_disc_test(program cdxa --frame 700)
        playstation_environment_disc_test(sound cdxa --frame 900 --pad cross --sound --seconds 1.6)
        # A video: near its start, and near its end. Then it begins again.
        playstation_environment_disc_test(program strvideo --frame 560)
        playstation_environment_disc_test(program_end strvideo --frame 690)
        playstation_environment_disc_test(sound strvideo --frame 800 --sound --seconds 4.2)
    endif()

    # Opens a real window: run it by hand to check presenting, filters and
    # hotkeys. See the top of the file.
    add_executable(playstation_environment_window_demo tests/manual/window_demo.cpp)
    target_link_libraries(playstation_environment_window_demo PRIVATE PlaystationEnvironment)
endif()
