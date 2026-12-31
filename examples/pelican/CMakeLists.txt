cmake_minimum_required(VERSION 3.24)
project(Pelican LANGUAGES CXX)

if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_CXX_STANDARD 23)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Release)
    endif()
    add_subdirectory(../.. PlaystationEnvironment)
endif()

set(PELICAN_SOURCES
    src/disc.cpp src/draw.cpp src/film.cpp src/game.cpp src/hud.cpp src/ports.cpp src/scene.cpp src/sound.cpp src/system.cpp)
file(GLOB PELICAN_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.hpp")

# ── The game on this computer ────────────────────────────────────────────────

add_executable(pelican ${PELICAN_SOURCES} native/main.cpp native/meter.cpp)
target_link_libraries(pelican PRIVATE PlaystationEnvironment)

# ── The game for the console, when there is a compiler for it ────────────────

find_program(PELICAN_MIPS_COMPILER mipsel-none-elf-g++ HINTS "$ENV{HOME}/.local/mipsel-none-elf/bin")
set(PELICAN_DISC_ARGUMENTS)
set(PELICAN_DISC_DEPENDS)
if(PELICAN_MIPS_COMPILER)
    string(REGEX REPLACE "g\\+\\+[^/]*$" "objcopy" PELICAN_MIPS_OBJCOPY "${PELICAN_MIPS_COMPILER}")
    set(program "${CMAKE_CURRENT_BINARY_DIR}/pelican-ps1")
    set(flags -std=c++23 -O2 -march=r3000 -mabi=32 -mfp32 -msoft-float -G0 -fno-pic -mno-abicalls -mno-check-zero-division
        -ffreestanding -fno-exceptions -fno-rtti -fno-threadsafe-statics -Wall -Wextra
        "-I${CMAKE_CURRENT_SOURCE_DIR}/../../include/PlaystationEnvironment")
    set(objects)
    foreach(source IN LISTS PELICAN_SOURCES ITEMS ps1/machine.cpp ps1/start.S)
        get_filename_component(name ${source} NAME_WE)
        set(object "${CMAKE_CURRENT_BINARY_DIR}/ps1-${name}.o")
        if(source MATCHES "\\.S$")
            set(options -march=r3000 -mabi=32 -msoft-float -G0)
        else()
            set(options ${flags})
        endif()
        add_custom_command(OUTPUT "${object}"
            COMMAND "${PELICAN_MIPS_COMPILER}" ${options} -c "${CMAKE_CURRENT_SOURCE_DIR}/${source}" -o "${object}"
            DEPENDS ${source} ${PELICAN_HEADERS}
            VERBATIM)
        list(APPEND objects "${object}")
    endforeach()
    add_custom_command(OUTPUT "${program}.bin"
        COMMAND "${PELICAN_MIPS_COMPILER}" -march=r3000 -mabi=32 -msoft-float -G0 -nostdlib
            -T "${CMAKE_CURRENT_SOURCE_DIR}/ps1/program.ld" ${objects} -lgcc -o "${program}.elf"
        COMMAND "${PELICAN_MIPS_OBJCOPY}" -O binary "${program}.elf" "${program}.bin"
        DEPENDS ${objects} ps1/program.ld
        VERBATIM)
    list(APPEND PELICAN_DISC_ARGUMENTS --program "${program}.bin")
    list(APPEND PELICAN_DISC_DEPENDS "${program}.bin")
endif()

# ── The disc, for both ───────────────────────────────────────────────────────

# The music becomes the disc's audio track. Without a program that can read it, the disc gets the
# waltz of src/score.hpp instead.
set(PELICAN_MUSIC "${CMAKE_CURRENT_SOURCE_DIR}/music/La Course aux Jouets.mp3" CACHE FILEPATH "Music for the disc's audio track")
find_program(PELICAN_FFMPEG ffmpeg)
find_program(PELICAN_AFCONVERT afconvert)
if(EXISTS "${PELICAN_MUSIC}" AND (PELICAN_FFMPEG OR PELICAN_AFCONVERT))
    set(music "${CMAKE_CURRENT_BINARY_DIR}/pelican-music.wav")
    if(PELICAN_FFMPEG)
        set(convert "${PELICAN_FFMPEG}" -hide_banner -loglevel error -y -i "${PELICAN_MUSIC}" -vn -ar 44100 -ac 2 -c:a pcm_s16le "${music}")
    else()
        set(convert "${PELICAN_AFCONVERT}" -f WAVE -d LEI16@44100 -c 2 "${PELICAN_MUSIC}" "${music}")
    endif()
    add_custom_command(OUTPUT "${music}" COMMAND ${convert} DEPENDS "${PELICAN_MUSIC}" VERBATIM)
    list(APPEND PELICAN_DISC_ARGUMENTS --music "${music}")
    list(APPEND PELICAN_DISC_DEPENDS "${music}")
else()
    message(STATUS "Pelican: no music file, or neither ffmpeg nor afconvert to read it; the disc gets a waltz instead")
endif()

add_executable(pelican_make_disc disc/make_disc.cpp)
set(PELICAN_DISC "$<TARGET_FILE_DIR:pelican>/pelican-disc")
file(GLOB PELICAN_ASSETS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/*")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/pelican-disc.stamp"
    COMMAND pelican_make_disc "${CMAKE_CURRENT_SOURCE_DIR}/assets" "${PELICAN_DISC}" ${PELICAN_DISC_ARGUMENTS}
    COMMAND "${CMAKE_COMMAND}" -E touch "${CMAKE_CURRENT_BINARY_DIR}/pelican-disc.stamp"
    DEPENDS pelican_make_disc ${PELICAN_ASSETS} ${PELICAN_DISC_DEPENDS}
    VERBATIM)
add_custom_target(pelican_disc ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/pelican-disc.stamp")
add_dependencies(pelican pelican_disc)
