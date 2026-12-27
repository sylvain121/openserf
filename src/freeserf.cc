/*
 * freeserf.cc - Main program source.
 *
 * Copyright (C) 2013-2018  Jon Lund Steffensen <jonlst@gmail.com>
 *
 * This file is part of freeserf.
 *
 * freeserf is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * freeserf is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with freeserf.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "src/freeserf.h"

#include <cstdint>
#include <string>
#include <iostream>

#include "src/log.h"
#include "src/version.h"
#include "src/data.h"
#include "src/audio.h"
#include "src/gfx.h"
#include "src/interface.h"
#include "src/game-manager.h"
#include "src/command_line.h"
#include "src/mission.h"

#ifdef WIN32
# include <SDL.h>
#endif  // WIN32

// freeserf_main: wrapper function for JNI and regular main()
// This allows the game to be called from both native main() and Android JNI
int
freeserf_main(int argc, char *argv[]) {
  std::string data_dir;
  std::string save_file;
  bool ai_only = false;

  unsigned int screen_width = 0;
  unsigned int screen_height = 0;
  bool fullscreen = false;
  uint64_t remote_match_timeout_ms = 0;

  CommandLine command_line;
  command_line.add_option('a', "Start a four-AI test game",
                          [&ai_only](){ ai_only = true; });
  command_line.add_option('d', "Set Debug output level")
                .add_parameter("NUM", [](std::istream& s) {
                  int d;
                  s >> d;
                  if (d >= 0 && d < Log::LevelMax) {
                    Log::set_level(static_cast<Log::Level>(d));
                  }
                  return true;
                });
  command_line.add_option('f', "Run in Fullscreen mode",
                          [&fullscreen](){ fullscreen = true; });
  command_line.add_option('g', "Use specified data directory")
                .add_parameter("DATA-PATH", [&data_dir](std::istream& s) {
                  s >> data_dir;
                  return true;
                });
  command_line.add_option('h', "Show this help text", [&command_line](){
                  command_line.show_help();
                  exit(EXIT_SUCCESS);
                });
  command_line.add_option('l', "Load saved game")
                .add_parameter("FILE", [&save_file](std::istream& s) {
                  std::getline(s, save_file);
                  return true;
                });
  command_line.add_option('m',
                          "Set remote match snapshot timeout in ms")
                .add_parameter("MS",
                               [&remote_match_timeout_ms](std::istream& s) {
                  unsigned long long ms = 0;
                  if (!(s >> ms)) {
                    return false;
                  }
                  if (ms < 1 || ms > 600000) {
                    return false;
                  }
                  remote_match_timeout_ms = static_cast<uint64_t>(ms);
                  return true;
                });
  command_line.add_option('r', "Set display resolution (e.g. 800x600)")
                .add_parameter("RES",
                              [&screen_width, &screen_height](std::istream& s) {
                  s >> screen_width;
                  char c; s >> c;
                  s >> screen_height;
                  return true;
                });
  command_line.set_comment("Please report bugs to <" PACKAGE_BUGREPORT ">");
  if (!command_line.process(argc, argv)) {
    return EXIT_FAILURE;
  }

  Log::Info["main"] << "freeserf " << FREESERF_VERSION;

  Data &data = Data::get_instance();
  if (!data.load(data_dir)) {
    Log::Error["main"] << "Could not load game data.";
    return EXIT_FAILURE;
  }

  Log::Info["main"] << "Initialize graphics...";

  Graphics &gfx = Graphics::get_instance();

  /* TODO move to right place */
  Audio &audio = Audio::get_instance();
  Audio::PPlayer player = audio.get_music_player();
  if (player) {
    Audio::PTrack t = player->play_track(Audio::TypeMidiTrack0);
  }

  GameManager &game_manager = GameManager::get_instance();

  /* Either load a save game if specified or
     start a new game. */
  if (ai_only) {
    PGameInfo ai_game = GameInfo::get_mission(11);
    if (!ai_game) {
      return EXIT_FAILURE;
    }
    for (int i = 0; i < 4; i++) {
      ai_game->get_player(i)->set_character(4 + i);
    }
    if (!game_manager.start_game(ai_game)) {
      return EXIT_FAILURE;
    }
  } else if (!save_file.empty()) {
    if (!game_manager.load_game(save_file)) {
      return EXIT_FAILURE;
    }
  } else {
    if (!game_manager.start_random_game()) {
      return EXIT_FAILURE;
    }
  }

  /* Initialize interface */
  Interface interface;
  if (remote_match_timeout_ms >= 1 && remote_match_timeout_ms <= 600000) {
    interface.set_remote_match_snapshot_timeout_ms(remote_match_timeout_ms);
  }
  if ((screen_width == 0) || (screen_height == 0)) {
    gfx.get_resolution(&screen_width, &screen_height);
  }
  interface.set_size(screen_width, screen_height);
  interface.set_displayed(true);

  if (save_file.empty() && !ai_only) {
    interface.open_game_init();
  }

  /* Init game loop */
  EventLoop &event_loop = EventLoop::get_instance();
  event_loop.add_handler(&interface);

  /* Start game loop */
  event_loop.run();

  event_loop.del_handler(&interface);

  Log::Info["main"] << "Cleaning up...";

  return EXIT_SUCCESS;
}

#ifdef BUILD_ANDROID
// On Android, SDL2's SDLActivity calls nativeRunMain() which uses dlsym()
// to find "SDL_main" in the shared library. We provide it here.
// Do NOT include SDL.h here (it #define's main -> SDL_main which conflicts).

extern "C" int SDL_main(int argc, char *argv[]) {
  // SDLActivity passes getArguments() from FreeSerfActivity as argv.
  // Asset extraction happens in DataSourceAndroid::load().
  return freeserf_main(argc, argv);
}
#else
// On desktop platforms, provide a standard main() entry point
int
main(int argc, char *argv[]) {
  return freeserf_main(argc, argv);
}
#endif

