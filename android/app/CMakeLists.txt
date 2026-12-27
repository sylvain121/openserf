cmake_minimum_required(VERSION 3.22)

project(freeserf-android)

set(ANDROID ON)
set(CMAKE_CXX_STANDARD 11)

# SDL2 source directory
set(SDL2_SRC_DIR ${CMAKE_SOURCE_DIR}/../../SDL2-2.28.5)

# Set up paths for build
set(FREESERF_SRC_DIR ${CMAKE_SOURCE_DIR}/../../src)
set(FREESERF_ROOT_DIR ${CMAKE_SOURCE_DIR}/../../)
set(FREESERF_CMAKE_DIR ${CMAKE_SOURCE_DIR}/../../cmake)

# Add cmake modules
list(APPEND CMAKE_MODULE_PATH ${FREESERF_CMAKE_DIR})

# Compile version header
set(VCS_TAG "0.3.0-android")
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/src)
file(WRITE ${CMAKE_BINARY_DIR}/src/version-vcs.h "#ifndef VERSION_VCS_H\n#define VERSION_VCS_H\n#define VERSION_VCS \"${VCS_TAG}\"\n#endif\n")

# ==========================================
# Build SDL2 as a shared library FIRST
# (before any global include/definitions that could interfere)
# ==========================================
add_subdirectory(${SDL2_SRC_DIR} SDL2)

# ==========================================
# Build SDL2_mixer as a static library
# (before FreeSerf flags to avoid leakage)
# ==========================================
set(SDL2_MIXER_SRC_DIR ${CMAKE_SOURCE_DIR}/../../android/SDL2_mixer-2.8.0)

set(BUILD_SHARED_LIBS OFF)
set(SDL2MIXER_VENDORED OFF)
set(SDL2MIXER_MOD OFF)
set(SDL2MIXER_OPUS OFF)
set(SDL2MIXER_WAVPACK OFF)
set(SDL2MIXER_FLAC_LIBFLAC OFF)
set(SDL2MIXER_MIDI_FLUIDSYNTH OFF)
set(SDL2MIXER_MIDI_NATIVE OFF)
set(SDL2MIXER_CMD OFF)
set(SDL2MIXER_INSTALL OFF)
set(SDL2MIXER_SAMPLES OFF)
add_subdirectory(${SDL2_MIXER_SRC_DIR} SDL2_mixer)

# ==========================================
# FreeSerf compile flags (after SDL2, so they don't leak into SDL2)
# ==========================================
# Common include directories for all FreeSerf libs
set(FREESERF_INCLUDES
    ${FREESERF_ROOT_DIR}
    ${FREESERF_SRC_DIR}
    ${CMAKE_BINARY_DIR}
)

# Common compile definitions for all FreeSerf libs
set(FREESERF_DEFS
    BUILD_ANDROID
    PACKAGE_BUGREPORT="https://github.com/freeserf/freeserf/issues"
)

# Helper macro to apply FreeSerf settings to a target
macro(freeserf_target_setup target)
    target_include_directories(${target} PRIVATE ${FREESERF_INCLUDES})
    target_compile_definitions(${target} PRIVATE ${FREESERF_DEFS})
endmacro()

# ==========================================
# FreeSerf libraries
# ==========================================

# Tools library
add_library(tools STATIC
    ${FREESERF_SRC_DIR}/debug.cc
    ${FREESERF_SRC_DIR}/log.cc
    ${FREESERF_SRC_DIR}/configfile.cc
    ${FREESERF_SRC_DIR}/buffer.cc
)
freeserf_target_setup(tools)

# Game library
add_library(game STATIC
    ${FREESERF_SRC_DIR}/building.cc
    ${FREESERF_SRC_DIR}/flag.cc
    ${FREESERF_SRC_DIR}/game.cc
    ${FREESERF_SRC_DIR}/inventory.cc
    ${FREESERF_SRC_DIR}/map.cc
    ${FREESERF_SRC_DIR}/pathfinder.cc
    ${FREESERF_SRC_DIR}/map-generator.cc
    ${FREESERF_SRC_DIR}/mission.cc
    ${FREESERF_SRC_DIR}/player.cc
    ${FREESERF_SRC_DIR}/random.cc
    ${FREESERF_SRC_DIR}/savegame.cc
    ${FREESERF_SRC_DIR}/serf.cc
    ${FREESERF_SRC_DIR}/game-manager.cc
    ${FREESERF_SRC_DIR}/ai.cc
    ${FREESERF_SRC_DIR}/ai_state_idle.cc
    ${FREESERF_SRC_DIR}/ai_state_check_needed_building.cc
    ${FREESERF_SRC_DIR}/ai_state_process_messages.cc
    ${FREESERF_SRC_DIR}/ai_state_send_geologists.cc
    ${FREESERF_SRC_DIR}/ai_state_optimize_roads.cc
    ${FREESERF_SRC_DIR}/ai_state_cycle_knights.cc
    ${FREESERF_SRC_DIR}/ai_state_build_building.cc
    ${FREESERF_SRC_DIR}/ai_state_adjust_settings.cc
    ${FREESERF_SRC_DIR}/ai_state_attack.cc
    ${FREESERF_SRC_DIR}/ai_state_find_minerals.cc
    ${FREESERF_SRC_DIR}/ai_state_craft_tool.cc
    ${FREESERF_SRC_DIR}/ai_state_destroy_useless.cc
    ${FREESERF_SRC_DIR}/ai_state_link_flags.cc
    ${FREESERF_SRC_DIR}/net-socket.cc
    ${FREESERF_SRC_DIR}/net-websocket.cc
    ${FREESERF_SRC_DIR}/multiplayer-protocol.cc
    ${FREESERF_SRC_DIR}/multiplayer-lobby.cc
    ${FREESERF_SRC_DIR}/host-session.cc
    ${FREESERF_SRC_DIR}/multiplayer-server.cc
    ${FREESERF_SRC_DIR}/multiplayer-client.cc
    ${FREESERF_SRC_DIR}/multiplayer-match.cc
    ${FREESERF_SRC_DIR}/signaling-server.cc
    ${FREESERF_SRC_DIR}/p2p-chunk.cc
    ${FREESERF_SRC_DIR}/p2p-session.cc
    ${FREESERF_SRC_DIR}/webrtc-bridge-stub.cc
)
freeserf_target_setup(game)

# Data library
add_library(data STATIC
    ${FREESERF_SRC_DIR}/data.cc
    ${FREESERF_SRC_DIR}/data-source-dos.cc
    ${FREESERF_SRC_DIR}/data-source-amiga.cc
    ${FREESERF_SRC_DIR}/data-source-legacy.cc
    ${FREESERF_SRC_DIR}/data-source-custom.cc
    ${FREESERF_SRC_DIR}/data-source-android.cc
    ${FREESERF_SRC_DIR}/tpwm.cc
    ${FREESERF_SRC_DIR}/sfx2wav.cc
    ${FREESERF_SRC_DIR}/xmi2mid.cc
    ${FREESERF_SRC_DIR}/pcm2wav.cc
    ${FREESERF_SRC_DIR}/data-source.cc
    ${FREESERF_SRC_DIR}/sprite-file-dummy.cc
)
freeserf_target_setup(data)
target_link_libraries(data PRIVATE SDL2)

# Platform library (SDL2 for video and event loop)
add_library(platform STATIC
    ${FREESERF_SRC_DIR}/video.cc
    ${FREESERF_SRC_DIR}/video-sdl.cc
    ${FREESERF_SRC_DIR}/audio.cc
    ${FREESERF_SRC_DIR}/event_loop.cc
    ${FREESERF_SRC_DIR}/event_loop-sdl.cc
    ${FREESERF_SRC_DIR}/audio-sdlmixer.cc
)
freeserf_target_setup(platform)
target_link_libraries(platform PRIVATE SDL2 SDL2_mixer)

# FreeSerf main library - game UI + SDL_main entry point
add_library(freeserf_main STATIC
    ${FREESERF_SRC_DIR}/gfx.cc
    ${FREESERF_SRC_DIR}/viewport.cc
    ${FREESERF_SRC_DIR}/minimap.cc
    ${FREESERF_SRC_DIR}/interface.cc
    ${FREESERF_SRC_DIR}/gui.cc
    ${FREESERF_SRC_DIR}/popup.cc
    ${FREESERF_SRC_DIR}/game-init.cc
    ${FREESERF_SRC_DIR}/multiplayer-box.cc
    ${FREESERF_SRC_DIR}/donation-box.cc
    ${FREESERF_SRC_DIR}/notification.cc
    ${FREESERF_SRC_DIR}/panel.cc
    ${FREESERF_SRC_DIR}/version.cc
    ${FREESERF_SRC_DIR}/text-input.cc
    ${FREESERF_SRC_DIR}/list.cc
    ${FREESERF_SRC_DIR}/freeserf.cc
    ${FREESERF_SRC_DIR}/command_line.cc
)
freeserf_target_setup(freeserf_main)
target_link_libraries(freeserf_main PRIVATE SDL2)

# ==========================================
# JNI shared library - loaded by SDLActivity
# ==========================================
add_library(freeserf-jni SHARED
    src/main/cpp/jni_bridge.cc
)
freeserf_target_setup(freeserf-jni)

# Use --whole-archive for freeserf_main to ensure SDL_main symbol is exported
# (SDL's nativeRunMain uses dlsym to find it)
target_link_libraries(freeserf-jni
    PRIVATE
    -Wl,--whole-archive
    freeserf_main
    -Wl,--no-whole-archive
    game
    tools
    platform
    data
    SDL2
    SDL2_mixer
    android
    log
    GLESv1_CM
    GLESv2
    OpenSLES
)
