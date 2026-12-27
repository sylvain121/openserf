/*
 * asset_extractor.cc - Extract DOS game assets to DataSourceCustom format.
 *
 * Copyright (C) 2024  FreeSerf contributors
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

#include <cstdlib>
#include <cstdio>
#include <string>
#include <sstream>
#include <iomanip>
#include <istream>
#include <fstream>
#include <tuple>

#include <sys/stat.h>
#include <sys/types.h>

#include <SDL.h>
#include <SDL_image.h>

#include "src/command_line.h"
#include "src/data.h"
#include "src/data-source.h"
#include "src/data-source-dos.h"
#include "src/configfile.h"
#include "src/buffer.h"
#include "src/log.h"
#include "src/version.h"

// Format a zero-padded 3-digit index string.
static std::string idx3(size_t index) {
  std::ostringstream ss;
  ss << std::setw(3) << std::setfill('0') << index;
  return ss.str();
}

// Create a directory (no error if it already exists).
static bool make_dir(const std::string &path) {
  struct stat st;
  if (stat(path.c_str(), &st) == 0) {
    return S_ISDIR(st.st_mode);
  }
#ifdef _WIN32
  return _mkdir(path.c_str()) == 0;
#else
  return mkdir(path.c_str(), 0755) == 0;
#endif
}

// Create nested directories.
static bool make_dirs(const std::string &path) {
  std::string current;
  for (size_t i = 0; i < path.size(); i++) {
    current += path[i];
    if (path[i] == '/' || path[i] == '\\' || i == path.size() - 1) {
      if (!current.empty() && current != "/" && current != ".") {
        if (!make_dir(current)) {
          return false;
        }
      }
    }
  }
  return true;
}

// Save BGRA pixel data as PNG (or BMP fallback).
static bool save_sprite_png(const std::string &path,
                            uint8_t *data, size_t width, size_t height) {
  if (data == nullptr || width == 0 || height == 0) {
    return false;
  }

  // BGRA pixel data: Blue=0x00FF0000 Green=0x0000FF00 Red=0x000000FF
  // Alpha=0xFF000000 in little-endian memory layout.
  SDL_Surface *surface = SDL_CreateRGBSurfaceFrom(
    data,
    static_cast<int>(width),
    static_cast<int>(height),
    32,
    static_cast<int>(width * 4),
    0x00FF0000,  // R mask (actually B in BGRA memory)
    0x0000FF00,  // G mask
    0x000000FF,  // B mask (actually R in BGRA memory)
    0xFF000000); // A mask

  if (surface == nullptr) {
    Log::Error["extractor"] << "Failed to create SDL surface: "
                            << SDL_GetError();
    return false;
  }

  int result = IMG_SavePNG(surface, path.c_str());
  SDL_FreeSurface(surface);

  if (result != 0) {
    Log::Warn["extractor"] << "IMG_SavePNG failed for " << path
                           << ", trying BMP fallback";
    // Recreate surface for BMP
    surface = SDL_CreateRGBSurfaceFrom(
      data, static_cast<int>(width), static_cast<int>(height), 32,
      static_cast<int>(width * 4),
      0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000);
    if (surface == nullptr) return false;
    std::string bmp_path = path.substr(0, path.rfind('.')) + ".bmp";
    result = SDL_SaveBMP(surface, bmp_path.c_str());
    SDL_FreeSurface(surface);
    return result == 0;
  }

  return true;
}

struct ExtractionStats {
  size_t sprites_ok;
  size_t sprites_fail;
  size_t sprites_skip;
  size_t masks_ok;
  size_t sounds_ok;
  size_t sounds_fail;
  size_t music_ok;
  size_t music_fail;
  size_t animations_ok;

  ExtractionStats()
    : sprites_ok(0), sprites_fail(0), sprites_skip(0), masks_ok(0),
      sounds_ok(0), sounds_fail(0), music_ok(0), music_fail(0),
      animations_ok(0) {}
};

// Extract all sprites for a given resource.
static void extract_sprites(DataSourceDOS *dos,
                            Data::Resource res,
                            const std::string &res_dir,
                            ExtractionStats *stats) {
  unsigned int count = Data::get_resource_count(res);
  std::string name = Data::get_resource_name(res);

  if (count == 0) return;

  make_dirs(res_dir);

  ConfigFile meta;
  bool has_any = false;

  for (size_t i = 0; i < count; i++) {
    std::string section = idx3(i);

    Data::MaskImage parts;
    try {
      parts = dos->get_sprite_parts(res, i);
    } catch (...) {
      Log::Warn["extractor"] << name << "[" << i << "] failed to decode";
      stats->sprites_fail++;
      continue;
    }

    Data::PSprite mask = std::get<0>(parts);
    Data::PSprite image = std::get<1>(parts);

    // For AssetFont/AssetFontShadow, DOS data source returns the sprite
    // in tuple slot 0 (mask) with slot 1 (image) as nullptr.
    // Use mask as image in that case.
    if (!image && mask) {
      image = mask;
      mask = nullptr;
    }

    if (!image || image->get_width() == 0 || image->get_height() == 0) {
      stats->sprites_skip++;
      continue;
    }

    // Save image sprite
    std::string img_filename = section + ".png";
    std::string img_path = res_dir + "/" + img_filename;

    if (save_sprite_png(img_path, image->get_data(),
                        image->get_width(), image->get_height())) {
      meta.set_value(section, "image_path", img_filename);
      meta.set_value(section, "delta_x",
                     std::to_string(image->get_delta_x()));
      meta.set_value(section, "delta_y",
                     std::to_string(image->get_delta_y()));
      meta.set_value(section, "offset_x",
                     std::to_string(image->get_offset_x()));
      meta.set_value(section, "offset_y",
                     std::to_string(image->get_offset_y()));
      stats->sprites_ok++;
      has_any = true;
    } else {
      Log::Warn["extractor"] << name << "[" << i << "] save failed";
      stats->sprites_fail++;
    }

    // Save mask sprite if present
    if (mask && mask->get_width() > 0 && mask->get_height() > 0) {
      std::string mask_filename = section + "_mask.png";
      std::string mask_path = res_dir + "/" + mask_filename;

      if (save_sprite_png(mask_path, mask->get_data(),
                          mask->get_width(), mask->get_height())) {
        meta.set_value(section, "mask_path", mask_filename);
        stats->masks_ok++;
      }
    }
  }

  if (has_any) {
    meta.save(res_dir + "/meta.ini");
  }
}

// Extract animation tables.
static void extract_animations(DataSourceDOS *dos,
                               const std::string &anim_dir,
                               ExtractionStats *stats) {
  make_dirs(anim_dir);

  // Write animation directory meta.ini (required by DataSourceCustom)
  ConfigFile anim_meta;
  anim_meta.set_value("general", "count", "200");
  anim_meta.save(anim_dir + "/meta.ini");

  for (size_t anim = 0; anim < 200; anim++) {
    size_t phase_count = dos->get_animation_phase_count(anim);

    ConfigFile anim_ini;
    anim_ini.set_value("general", "count",
                       std::to_string(phase_count));

    for (size_t phase = 0; phase < phase_count; phase++) {
      Data::Animation a = dos->get_animation(anim, phase);
      std::string section = idx3(phase);
      anim_ini.set_value(section, "sprite", std::to_string(a.sprite));
      anim_ini.set_value(section, "x", std::to_string(a.x));
      anim_ini.set_value(section, "y", std::to_string(a.y));
    }

    anim_ini.save(anim_dir + "/" + idx3(anim) + ".ini");
    stats->animations_ok++;
  }
}

// Extract sounds.
static void extract_sounds(DataSourceDOS *dos,
                            const std::string &sound_dir,
                            ExtractionStats *stats) {
  unsigned int count = Data::get_resource_count(Data::AssetSound);
  if (count == 0) return;

  make_dirs(sound_dir);

  ConfigFile meta;

  for (size_t i = 0; i < count; i++) {
    PBuffer buf;
    try {
      buf = dos->get_sound(i);
    } catch (...) {
      Log::Warn["extractor"] << "sound[" << i << "] failed to decode";
      stats->sounds_fail++;
      continue;
    }

    if (!buf || buf->get_size() == 0) {
      stats->sounds_fail++;
      continue;
    }

    std::string filename = idx3(i) + ".wav";
    std::string filepath = sound_dir + "/" + filename;

    if (buf->write(filepath)) {
      meta.set_value(idx3(i), "path", filename);
      stats->sounds_ok++;
    } else {
      Log::Warn["extractor"] << "sound[" << i << "] write failed";
      stats->sounds_fail++;
    }
  }

  meta.save(sound_dir + "/meta.ini");
}

// Extract music.
static void extract_music(DataSourceDOS *dos,
                           const std::string &music_dir,
                           ExtractionStats *stats) {
  unsigned int count = Data::get_resource_count(Data::AssetMusic);
  if (count == 0) return;

  make_dirs(music_dir);

  ConfigFile meta;

  for (size_t i = 0; i < count; i++) {
    PBuffer buf;
    try {
      buf = dos->get_music(i);
    } catch (...) {
      Log::Warn["extractor"] << "music[" << i << "] failed to decode";
      stats->music_fail++;
      continue;
    }

    if (!buf || buf->get_size() == 0) {
      stats->music_fail++;
      continue;
    }

    std::string filename = idx3(i) + ".mid";
    std::string filepath = music_dir + "/" + filename;

    if (buf->write(filepath)) {
      meta.set_value(idx3(i), "path", filename);
      stats->music_ok++;
    } else {
      Log::Warn["extractor"] << "music[" << i << "] write failed";
      stats->music_fail++;
    }
  }

  meta.save(music_dir + "/meta.ini");
}

// Write the extraction report.
static void write_report(const std::string &path,
                          const ExtractionStats &stats) {
  std::ofstream report(path);
  if (!report.is_open()) {
    Log::Error["extractor"] << "Cannot write report to " << path;
    return;
  }

  report << "=== FreeSerf Asset Extraction Report ===" << std::endl;
  report << std::endl;
  report << "Sprites extracted:  " << stats.sprites_ok << std::endl;
  report << "Sprites failed:     " << stats.sprites_fail << std::endl;
  report << "Sprites skipped:    " << stats.sprites_skip << std::endl;
  report << "Masks extracted:    " << stats.masks_ok << std::endl;
  report << "Animations:         " << stats.animations_ok << "/200"
         << std::endl;
  report << "Sounds extracted:   " << stats.sounds_ok << std::endl;
  report << "Sounds failed:      " << stats.sounds_fail << std::endl;
  report << "Music extracted:    " << stats.music_ok << std::endl;
  report << "Music failed:       " << stats.music_fail << std::endl;
  report << std::endl;
  report << "Total assets:       "
         << (stats.sprites_ok + stats.masks_ok + stats.animations_ok
             + stats.sounds_ok + stats.music_ok)
         << std::endl;

  report.close();
  Log::Info["extractor"] << "Report written to " << path;
}

int
main(int argc, char *argv[]) {
  std::string dos_path = ".";
  std::string output_path = "./extracted_assets";

  CommandLine command_line;
  command_line.add_option('h', "Show this help text", [&command_line](){
    command_line.show_help();
    exit(EXIT_SUCCESS);
  });
  command_line.add_option('d', "Path to DOS data directory (containing SPAE.PA)")
    .add_parameter("DIR", [&dos_path](std::istream& s) {
      std::getline(s, dos_path);
      return true;
    });
  command_line.add_option('o', "Output directory for extracted assets")
    .add_parameter("DIR", [&output_path](std::istream& s) {
      std::getline(s, output_path);
      return true;
    });
  command_line.set_comment("Extract DOS game assets to DataSourceCustom format."
    "\nPlease report bugs to <" PACKAGE_BUGREPORT ">");

  if (!command_line.process(argc, argv)) {
    return EXIT_FAILURE;
  }

  Log::Info["extractor"] << "FreeSerf Asset Extractor " << FREESERF_VERSION;
  Log::Info["extractor"] << "DOS data path: " << dos_path;
  Log::Info["extractor"] << "Output path:   " << output_path;

  // Initialize SDL (needed for SDL_CreateRGBSurfaceFrom)
  if (SDL_Init(0) != 0) {
    Log::Error["extractor"] << "SDL_Init failed: " << SDL_GetError();
    return EXIT_FAILURE;
  }

  // Initialize SDL_image
  int img_flags = IMG_INIT_PNG;
  if ((IMG_Init(img_flags) & img_flags) != img_flags) {
    Log::Warn["extractor"] << "IMG_Init PNG failed: " << IMG_GetError()
                           << " - will use BMP fallback";
  }

  // Load DOS data source
  DataSourceDOS dos(dos_path);
  if (!dos.check()) {
    Log::Error["extractor"] << "No DOS data found at: " << dos_path;
    Log::Error["extractor"] << "Make sure SPAE.PA is present in the directory.";
    IMG_Quit();
    SDL_Quit();
    return EXIT_FAILURE;
  }

  if (!dos.load()) {
    Log::Error["extractor"] << "Failed to load DOS data from: " << dos_path;
    IMG_Quit();
    SDL_Quit();
    return EXIT_FAILURE;
  }

  Log::Info["extractor"] << "DOS data loaded successfully.";

  // Create output directory structure
  if (!make_dirs(output_path)) {
    Log::Error["extractor"] << "Cannot create output directory: " << output_path;
    IMG_Quit();
    SDL_Quit();
    return EXIT_FAILURE;
  }

  ExtractionStats stats;

  // Write root meta.ini
  {
    ConfigFile root_meta;
    root_meta.set_value("general", "name", "DOS_Extracted");
    root_meta.set_value("general", "scale", "1");
    root_meta.save(output_path + "/meta.ini");
    Log::Info["extractor"] << "Root meta.ini written.";
  }

  // Extract all sprite resources
  Log::Info["extractor"] << "Extracting sprites...";
  for (int r = Data::AssetArtLandscape; r <= Data::AssetCursor; r++) {
    Data::Resource res = static_cast<Data::Resource>(r);
    Data::Type type = Data::get_resource_type(res);

    if (type == Data::TypeSprite) {
      std::string name = Data::get_resource_name(res);
      unsigned int count = Data::get_resource_count(res);
      Log::Info["extractor"] << "  " << name << " (" << count << " sprites)";

      std::string res_dir = output_path + "/" + name;
      extract_sprites(&dos, res, res_dir, &stats);
    }
  }

  // Extract animations
  Log::Info["extractor"] << "Extracting animations...";
  extract_animations(&dos, output_path + "/animation", &stats);

  // Extract sounds
  Log::Info["extractor"] << "Extracting sounds...";
  extract_sounds(&dos, output_path + "/sound", &stats);

  // Extract music
  Log::Info["extractor"] << "Extracting music...";
  extract_music(&dos, output_path + "/music", &stats);

  // Write report
  write_report(output_path + "/REPORT.txt", stats);

  // Summary
  Log::Info["extractor"] << "=== Extraction Complete ===";
  Log::Info["extractor"] << "Sprites: " << stats.sprites_ok << " ok, "
                         << stats.sprites_fail << " failed, "
                         << stats.sprites_skip << " skipped";
  Log::Info["extractor"] << "Masks:   " << stats.masks_ok;
  Log::Info["extractor"] << "Animations: " << stats.animations_ok << "/200";
  Log::Info["extractor"] << "Sounds:  " << stats.sounds_ok << " ok, "
                         << stats.sounds_fail << " failed";
  Log::Info["extractor"] << "Music:   " << stats.music_ok << " ok, "
                         << stats.music_fail << " failed";

  IMG_Quit();
  SDL_Quit();

  return EXIT_SUCCESS;
}
