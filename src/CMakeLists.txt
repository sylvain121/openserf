cmake_minimum_required(VERSION 3.14 FATAL_ERROR)

option(ENABLE_SDL2_MIXER "Enable audio support using SDL2_mixer" ON)
option(ENABLE_SDL2_IMAGE "Enable image loading using SDL2_image" ON)
option(FREESERF_WASM_OPEN_HD "Build Emscripten web version with Open HD (SDL2_image PNG) data pack" OFF)

if(EMSCRIPTEN)
  set(ENABLE_SDL2_MIXER OFF CACHE BOOL "Enable audio support using SDL2_mixer" FORCE)
  if(FREESERF_WASM_OPEN_HD)
    set(ENABLE_SDL2_IMAGE ON CACHE BOOL "Enable image loading using SDL2_image" FORCE)
  else()
    set(ENABLE_SDL2_IMAGE OFF CACHE BOOL "Enable image loading using SDL2_image" FORCE)
  endif()
  # Emscripten provides SDL2 via the -sUSE_SDL=2 port.
  add_compile_options("SHELL:-sUSE_SDL=2" "SHELL:-fexceptions")
  add_link_options("SHELL:-sUSE_SDL=2" "SHELL:-fexceptions")
  if(FREESERF_WASM_OPEN_HD)
    # SDL2_image port (PNG) for Open HD sprite loading.
    add_compile_options("SHELL:-sUSE_SDL_IMAGE=2" "SHELL:-sSDL2_IMAGE_FORMATS=png")
    add_link_options("SHELL:-sUSE_SDL_IMAGE=2" "SHELL:-sSDL2_IMAGE_FORMATS=png")
    if(NOT TARGET SDL2_image::SDL2_image)
      add_library(SDL2_image::SDL2_image INTERFACE IMPORTED)
    endif()
    set(SDL2_image_DIR "emscripten-port")
  endif()
  if(NOT TARGET SDL2::SDL2)
    add_library(SDL2::SDL2 INTERFACE IMPORTED)
  endif()
  set(SDL2_DIR "emscripten-port")
  set(SDL2_FOUND TRUE)
else()
  find_package(SDL2 REQUIRED)
  if(SDL2_DIR)
    if(ENABLE_SDL2_MIXER)
      find_package(SDL2_mixer)
    endif()
    if(ENABLE_SDL2_IMAGE)
      find_package(SDL2_image)
    endif()
  endif()
endif()

if(WIN32)
  add_definitions(/D_CRT_SECURE_NO_WARNINGS /D_SCL_SECURE_NO_WARNINGS)
endif()

# Tools library

set(TOOLS_SOURCES debug.cc
                  log.cc
                  configfile.cc
                  buffer.cc)

set(TOOLS_HEADERS debug.h
                  log.h
                  misc.h
                  configfile.h
                  buffer.h)

add_library(tools STATIC ${TOOLS_SOURCES} ${TOOLS_HEADERS})
target_check_style(tools)

# Game library

set(GAME_SOURCES building.cc
                 flag.cc
                 game.cc
                 inventory.cc
                 map.cc
                 pathfinder.cc
                 map-generator.cc
                 mission.cc
                 player.cc
                 random.cc
                 savegame.cc
                 serf.cc
                 game-manager.cc
                 ai.cc
                 ai_state_idle.cc
                 ai_state_check_needed_building.cc
                 ai_state_build_building.cc
                 ai_state_adjust_settings.cc
                 ai_state_attack.cc
                 ai_state_process_messages.cc
                  ai_state_find_minerals.cc
                 ai_state_send_geologists.cc
                 ai_state_cycle_knights.cc
                 ai_state_optimize_roads.cc
                 ai_state_craft_tool.cc
                 ai_state_destroy_useless.cc
                 ai_state_link_flags.cc
                 net-socket.cc
                 net-websocket.cc
                 multiplayer-protocol.cc
                 multiplayer-lobby.cc
                 host-session.cc
                 multiplayer-server.cc
                 multiplayer-client.cc
                 multiplayer-match.cc
                 signaling-server.cc
                 p2p-chunk.cc
                 p2p-session.cc)

set(GAME_HEADERS building.h
                 flag.h
                 game.h
                 inventory.h
                 map.h
                 map-generator.h
                 map-geometry.h
                 mission.h
                 objects.h
                 pathfinder.h
                 player.h
                 random.h
                 resource.h
                 savegame.h
                 serf.h
                 game-manager.h
                 ai.h
                 ai_state.h
                 net-socket.h
                 net-websocket.h
                 multiplayer-protocol.h
                 multiplayer-lobby.h
                 host-session.h
                 multiplayer-server.h
                 multiplayer-client.h
                 multiplayer-match.h
                 signaling-server.h
                 webrtc-bridge.h
                 p2p-chunk.h
                 p2p-session.h)

if(EMSCRIPTEN)
  list(APPEND GAME_SOURCES webrtc-bridge-emscripten.cc)
else()
  list(APPEND GAME_SOURCES webrtc-bridge-stub.cc)
endif()

add_library(game STATIC ${GAME_SOURCES} ${GAME_HEADERS})
target_check_style(game)

# Platform library

set(PLATFORM_SOURCES video.cc
                     audio.cc
                     event_loop.cc)

set(PLATFORM_HEADERS video.h
                     audio.h
                     event_loop.h)

if(SDL2_DIR)
  list(APPEND PLATFORM_SOURCES video-sdl.cc event_loop-sdl.cc)
  list(APPEND PLATFORM_HEADERS video-sdl.h event_loop-sdl.h)
endif()

if(ENABLE_SDL2_MIXER AND SDL2_mixer_DIR)
  list(APPEND PLATFORM_SOURCES audio-sdlmixer.cc)
  list(APPEND PLATFORM_HEADERS audio-sdlmixer.h)
else()
  list(APPEND PLATFORM_SOURCES audio-dummy.cc)
  list(APPEND PLATFORM_HEADERS audio-dummy.h )
endif()

add_library(platform STATIC ${PLATFORM_SOURCES} ${PLATFORM_HEADERS})
target_link_libraries(platform SDL2::SDL2)
if(ENABLE_SDL2_MIXER AND SDL2_mixer_DIR)
  target_link_libraries(platform SDL2_mixer::SDL2_mixer)
endif()
target_check_style(platform)

# Data library

set(DATA_SOURCES data.cc
                 data-source-dos.cc
                 data-source-amiga.cc
                 data-source-legacy.cc
                 data-source-custom.cc
                 tpwm.cc
                 sfx2wav.cc
                 xmi2mid.cc
                 pcm2wav.cc
                 data-source.cc)

set(DATA_HEADERS data.h
                 data-source-dos.h
                 data-source-amiga.h
                 data-source-legacy.h
                 data-source-custom.h
                 tpwm.h
                 sfx2wav.h
                 xmi2mid.h
                 pcm2wav.h
                 data-source.h
                 sprite-file.h)

if(ENABLE_SDL2_IMAGE AND SDL2_image_DIR)
  list(APPEND DATA_SOURCES sprite-file-sdl.cc)
else()
  list(APPEND DATA_SOURCES sprite-file-dummy.cc)
endif()

if(ANDROID)
  list(APPEND DATA_SOURCES data-source-android.cc)
  list(APPEND DATA_HEADERS data-source-android.h)
endif()

add_library(data STATIC ${DATA_SOURCES} ${DATA_HEADERS})
if(ENABLE_SDL2_IMAGE AND SDL2_image_DIR)
  target_link_libraries(data SDL2::SDL2 SDL2_image::SDL2_image)
endif()
target_check_style(data)

# FreeSerf executable

set(OTHER_SOURCES gfx.cc
                  viewport.cc
                  minimap.cc
                  interface.cc
                  gui.cc
                  popup.cc
                  game-init.cc
                  multiplayer-box.cc
                  donation-box.cc
                  notification.cc
                  panel.cc
                  version.cc
                  text-input.cc
                  list.cc
                  command_line.cc)

set(OTHER_HEADERS gfx.h
                  viewport.h
                  minimap.h
                  interface.h
                  gui.h
                  popup.h
                  game-init.h
                  multiplayer-box.h
                  donation-box.h
                  notification.h
                  panel.h
                  misc.h
                  freeserf_endian.h
                  version.h
                  text-input.h
                  list.h
                  convertor.h
                  command_line.h)

set(FREESERF_SOURCES freeserf.cc ${OTHER_SOURCES})
set(FREESERF_HEADERS freeserf.h ${OTHER_HEADERS})
add_executable(FreeSerf MACOSX_BUNDLE WIN32 ${FREESERF_SOURCES} ${FREESERF_HEADERS})
target_check_style(FreeSerf)

target_link_libraries(FreeSerf game platform data tools)
if(SDL2_DIR)
  target_link_libraries(FreeSerf SDL2::SDL2)
  if(WIN32 AND NOT EMSCRIPTEN)
    target_link_libraries(FreeSerf SDL2::SDL2main)
  endif()
  if(SDL2_mixer_DIR)
    target_link_libraries(FreeSerf SDL2_mixer::SDL2_mixer)
  endif()
  if(SDL2_image_DIR)
    target_link_libraries(FreeSerf SDL2_image::SDL2_image)
  endif()
endif()

if(EMSCRIPTEN)
  target_compile_options(FreeSerf PRIVATE "SHELL:-fexceptions")
  if(FREESERF_WASM_OPEN_HD)
    set(_freeserf_wasm_name "FreeSerfHD")
    set(_freeserf_wasm_preload "SHELL:--preload-file ${CMAKE_SOURCE_DIR}/open_hd@/open_hd")
    set(_freeserf_wasm_initial_memory "134217728")
  else()
    set(_freeserf_wasm_name "FreeSerf")
    set(_freeserf_wasm_preload "SHELL:--preload-file ${CMAKE_SOURCE_DIR}/android/app/src/main/assets/data@/data")
    set(_freeserf_wasm_initial_memory "67108864")
  endif()
  set_target_properties(FreeSerf PROPERTIES OUTPUT_NAME "${_freeserf_wasm_name}" SUFFIX ".html")
  target_link_options(FreeSerf PRIVATE
    "SHELL:-sUSE_SDL=2"
    "SHELL:-sASYNCIFY"
    "SHELL:-sASYNCIFY_STACK_SIZE=65536"
    "SHELL:-sALLOW_MEMORY_GROWTH=1"
    "SHELL:-sINITIAL_MEMORY=${_freeserf_wasm_initial_memory}"
    "SHELL:-sFORCE_FILESYSTEM=1"
    "SHELL:-fexceptions"
    "SHELL:-lwebsocket.js"
    "SHELL:--js-library ${CMAKE_CURRENT_SOURCE_DIR}/webrtc_bridge.js"
    "SHELL:--shell-file ${CMAKE_CURRENT_SOURCE_DIR}/shell.html"
    ${_freeserf_wasm_preload})
  set_target_properties(FreeSerf PROPERTIES
    LINK_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/webrtc_bridge.js;${CMAKE_CURRENT_SOURCE_DIR}/shell.html")
endif()

install(TARGETS FreeSerf DESTINATION ".")

if(WIN32)
  install(CODE [[
                 include(InstallRequiredSystemLibraries)
                 include(BundleUtilities)
                 fixup_bundle("${CMAKE_INSTALL_PREFIX}/$<TARGET_FILE_NAME:FreeSerf>" "" "$<TARGET_FILE_DIR:FreeSerf>")
                 verify_app("${CMAKE_INSTALL_PREFIX}/$<TARGET_FILE_NAME:FreeSerf>")
               ]])
elseif(APPLE)
  install(CODE [[
                 include(BundleUtilities)
                 set(BU_CHMOD_BUNDLE_ITEMS TRUE)
                 fixup_bundle("${CMAKE_INSTALL_PREFIX}/$<TARGET_BUNDLE_DIR_NAME:FreeSerf>" "" "")
                 verify_app("${CMAKE_INSTALL_PREFIX}/$<TARGET_BUNDLE_DIR_NAME:FreeSerf>")
               ]])
endif()

set(CPACK_RESOURCE_FILE_LICENSE ${PROJECT_SOURCE_DIR}/COPYING)
set(CPACK_PACKAGE_VERSION_MAJOR	${PROJECT_VERSION_MAJOR})
set(CPACK_PACKAGE_VERSION_MINOR	${PROJECT_VERSION_MINOR})
set(CPACK_PACKAGE_VERSION_PATCH	${PROJECT_VERSION_PATCH})
if(WIN32)
  if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(WIN_ARCH_STRING x64)
  else()
    set(WIN_ARCH_STRING x86)
  endif()
  set(CPACK_GENERATOR "NSIS")
  if("${CMAKE_BUILD_TYPE}" STREQUAL "")
    set(CPACK_PACKAGE_FILE_NAME "${PROJECT_NAME}-${WIN_ARCH_STRING}-Develop")
  else()
    set(CPACK_PACKAGE_FILE_NAME "${PROJECT_NAME}-${WIN_ARCH_STRING}-${CMAKE_BUILD_TYPE}")
  endif()
  set(CPACK_PACKAGE_INSTALL_DIRECTORY ${PROJECT_NAME})
  set(CPACK_NSIS_EXECUTABLES_DIRECTORY ".")
  set(CPACK_PACKAGE_EXECUTABLES "FreeSerf;FreeSerf")
  # install VC redistributables
  if (CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(CMAKE_INSTALL_DEBUG_LIBRARIES TRUE)
    set(CMAKE_INSTALL_DEBUG_LIBRARIES_ONLY TRUE)
  endif(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(CMAKE_INSTALL_UCRT_LIBRARIES TRUE)
  set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
  include(InstallRequiredSystemLibraries)
elseif(APPLE)
  set(CPACK_GENERATOR "DragNDrop")
  set(CPACK_PACKAGE_FILE_NAME "${CMAKE_PROJECT_NAME}")
else()
  set(CPACK_SOURCE_PACKAGE_FILE_NAME "${CMAKE_PROJECT_NAME}")
endif()
include(CPack)

if(NOT EMSCRIPTEN)
# Profiler executable

set(PROFILER_SOURCES profiler.cc
                     version.cc
                     command_line.cc)

set(PROFILER_HEADERS profiler.h
                     version.h
                     command_line.h)

add_executable(profiler ${PROFILER_SOURCES} ${PROFILER_HEADERS})
target_check_style(profiler)
target_link_libraries(profiler game tools)

# AI Arena executable

set(AI_ARENA_SOURCES ai_arena.cc
                     version.cc
                     command_line.cc)

set(AI_ARENA_HEADERS version.h
                     command_line.h)

add_executable(ai_arena ${AI_ARENA_SOURCES} ${AI_ARENA_HEADERS})
target_check_style(ai_arena)
target_link_libraries(ai_arena game tools)

# Asset extractor executable

set(ASSET_EXTRACTOR_SOURCES asset_extractor.cc
                            version.cc
                            command_line.cc)

set(ASSET_EXTRACTOR_HEADERS version.h
                            command_line.h)

add_executable(asset_extractor ${ASSET_EXTRACTOR_SOURCES}
                               ${ASSET_EXTRACTOR_HEADERS})
target_check_style(asset_extractor)
target_link_libraries(asset_extractor data tools)


# Dedicated multiplayer server (no SDL)

add_executable(freeserf-server freeserf-server.cc)
target_link_libraries(freeserf-server game tools)
target_check_style(freeserf-server)
endif()
