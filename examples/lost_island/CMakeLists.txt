cmake_minimum_required(VERSION 3.24)
project(LostIsland LANGUAGES C CXX)

if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Release)
    endif()
    enable_testing()
    add_subdirectory(../.. PlaystationEnvironment)
endif()

# ── The four layers ──────────────────────────────────────────────────────────

# Each sees the headers of those below it and no others, on both machines.
set(LOST_ISLAND_LAYERS clib hw engine game)
set(LOST_ISLAND_clib src/memory.c src/numbers.c src/text.c)
set(LOST_ISLAND_hw src/disc.cpp src/gpu.cpp src/machine.cpp src/serial.cpp src/spu.cpp)
file(GLOB LOST_ISLAND_engine RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/engine" CONFIGURE_DEPENDS engine/src/*.cpp)
file(GLOB LOST_ISLAND_game RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/game" CONFIGURE_DEPENDS game/src/*.cpp)

# ── The game on this computer ────────────────────────────────────────────────

set(below)
foreach(layer IN LISTS LOST_ISLAND_LAYERS)
    list(TRANSFORM LOST_ISLAND_${layer} PREPEND "${layer}/" OUTPUT_VARIABLE sources)
    add_library(lost_island_${layer} STATIC ${sources})
    if(NOT layer STREQUAL "game")
        target_include_directories(lost_island_${layer} PUBLIC ${layer}/include)
    endif()
    target_link_libraries(lost_island_${layer} PUBLIC ${below})
    if(NOT MSVC)
        target_compile_options(lost_island_${layer} PRIVATE -Wall -Wextra)
    endif()
    set(below lost_island_${layer})
endforeach()
set_target_properties(lost_island_clib PROPERTIES C_STANDARD 11)
target_link_libraries(lost_island_hw PUBLIC PlaystationEnvironment)

# The hardware layer calls back into native/main.cpp.
add_executable(lost_island native/main.cpp native/meter.cpp)
target_link_libraries(lost_island PRIVATE lost_island_game)

# ── The game for the console, when there is a compiler for it ────────────────

find_program(LOST_ISLAND_MIPS_COMPILER mipsel-none-elf-g++ HINTS "$ENV{HOME}/.local/mipsel-none-elf/bin")
set(LOST_ISLAND_DISC_ARGUMENTS)
set(LOST_ISLAND_DISC_DEPENDS)
if(LOST_ISLAND_MIPS_COMPILER)
    string(REGEX REPLACE "g\\+\\+([^/]*)$" "gcc\\1" LOST_ISLAND_MIPS_C "${LOST_ISLAND_MIPS_COMPILER}")
    string(REGEX REPLACE "g\\+\\+[^/]*$" "objcopy" LOST_ISLAND_MIPS_OBJCOPY "${LOST_ISLAND_MIPS_COMPILER}")
    file(GLOB_RECURSE headers CONFIGURE_DEPENDS clib/*.h hw/*.hpp engine/*.hpp game/*.hpp)
    set(program "${CMAKE_CURRENT_BINARY_DIR}/lost-island-ps1")
    set(machine -march=r3000 -mabi=32 -msoft-float -G0)
    set(common ${machine} -O2 -mfp32 -fno-pic -mno-abicalls -mno-check-zero-division -ffreestanding -Wall -Wextra)
    option(LOST_ISLAND_PROFILE "The console's program counts where it spends its time; see tools/profiler.py" OFF)
    if(LOST_ISLAND_PROFILE)
        list(APPEND common -DLOST_ISLAND_PROFILE)
    endif()
    # Else memcpy() would be made into a call of memcpy().
    set(c ${common} -std=c11 -fno-tree-loop-distribute-patterns)
    set(cxx ${common} -std=c++23 -fno-exceptions -fno-rtti -fno-threadsafe-statics)
    set(objects)
    function(lost_island_console_object source includes)
        string(REPLACE "/" "-" name "${source}")
        set(object "${CMAKE_CURRENT_BINARY_DIR}/ps1-${name}.o")
        if(source MATCHES "\\.S$")
            set(compile "${LOST_ISLAND_MIPS_COMPILER}" ${machine})
        elseif(source MATCHES "\\.c$")
            set(compile "${LOST_ISLAND_MIPS_C}" ${c})
        else()
            set(compile "${LOST_ISLAND_MIPS_COMPILER}" ${cxx})
        endif()
        add_custom_command(OUTPUT "${object}"
            COMMAND ${compile} ${includes} -c "${CMAKE_CURRENT_SOURCE_DIR}/${source}" -o "${object}"
            DEPENDS ${source} ${headers}
            VERBATIM)
        set(objects ${objects} "${object}" PARENT_SCOPE)
    endfunction()
    set(includes)
    foreach(layer IN LISTS LOST_ISLAND_LAYERS)
        if(NOT layer STREQUAL "game")
            list(APPEND includes "-I${CMAKE_CURRENT_SOURCE_DIR}/${layer}/include")
        endif()
        foreach(source IN LISTS LOST_ISLAND_${layer})
            lost_island_console_object("${layer}/${source}" "${includes}")
        endforeach()
    endforeach()
    lost_island_console_object(ps1/machine.cpp "${includes}")
    lost_island_console_object(ps1/start.S "")
    add_custom_command(OUTPUT "${program}.bin"
        COMMAND "${LOST_ISLAND_MIPS_COMPILER}" ${machine} -nostdlib
            -T "${CMAKE_CURRENT_SOURCE_DIR}/ps1/program.ld" ${objects} -lgcc -o "${program}.elf"
        COMMAND "${LOST_ISLAND_MIPS_OBJCOPY}" -O binary "${program}.elf" "${program}.bin"
        DEPENDS ${objects} ps1/program.ld
        VERBATIM)
    list(APPEND LOST_ISLAND_DISC_ARGUMENTS --program "${program}.bin")
    list(APPEND LOST_ISLAND_DISC_DEPENDS "${program}.bin")
endif()

# ── The disc, for both ───────────────────────────────────────────────────────

add_executable(lost_island_make_disc tools/make_disc.cpp tools/make_sounds.cpp)
set(LOST_ISLAND_DISC "$<TARGET_FILE_DIR:lost_island>/lost-island-disc")
file(GLOB LOST_ISLAND_ASSETS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/*")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/lost-island-disc.stamp"
    COMMAND lost_island_make_disc "${CMAKE_CURRENT_SOURCE_DIR}/assets" "${LOST_ISLAND_DISC}" ${LOST_ISLAND_DISC_ARGUMENTS}
    COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_CURRENT_BINARY_DIR}/lost-island-disc.stamp"
    DEPENDS lost_island_make_disc ${LOST_ISLAND_ASSETS} ${LOST_ISLAND_DISC_DEPENDS}
    VERBATIM)
add_custom_target(lost_island_disc ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/lost-island-disc.stamp")
add_dependencies(lost_island lost_island_disc)

# ── Tests ────────────────────────────────────────────────────────────────────

if(BUILD_TESTING OR PROJECT_IS_TOP_LEVEL)
    add_executable(lost_island_clib_test tests/clib_test.cpp)
    target_link_libraries(lost_island_clib_test PRIVATE lost_island_clib)
    add_test(NAME lost_island_clib COMMAND lost_island_clib_test)
    add_executable(lost_island_engine_test tests/engine_test.cpp)
    target_link_libraries(lost_island_engine_test PRIVATE lost_island_engine)
    add_test(NAME lost_island_engine COMMAND lost_island_engine_test)
    # It plays itself, from the title to the end of the first part.
    add_test(NAME lost_island COMMAND lost_island --card none.mcr --port 0 --turbo 30 --set 11=1 --frames 60000 --expect-end)
    set_tests_properties(lost_island PROPERTIES TIMEOUT 240 ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
endif()
