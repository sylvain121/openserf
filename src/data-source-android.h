/*
 * data-source-android.h - Android asset data source
 *
 * Copyright (C) 2024  FreeSerf Contributors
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

#ifndef SRC_DATA_SOURCE_ANDROID_H_
#define SRC_DATA_SOURCE_ANDROID_H_

#include <string>
#include <memory>

#ifdef ANDROID
#include <android/asset_manager.h>
#endif

#include "src/data.h"
#include "src/data-source.h"

class DataSourceDOS;

// DataSourceAndroid: extracts game assets from APK to a temp directory,
// then delegates to DataSourceDOS for actual data parsing.
class DataSourceAndroid : public DataSourceBase {
 public:
  explicit DataSourceAndroid(const std::string &path);
  virtual ~DataSourceAndroid();

  virtual std::string get_name() const { return "Android"; }
  virtual unsigned int get_scale() const { return 1; }
  virtual unsigned int get_bpp() const { return 8; }

  virtual bool check();
  virtual bool load();

  virtual Data::MaskImage get_sprite_parts(Data::Resource res, size_t index);

  virtual Data::Animation get_animation(size_t animation, size_t phase);
  virtual size_t get_animation_phase_count(size_t animation);

  virtual PBuffer get_sound(size_t index);
  virtual Data::MusicFormat get_music_format();
  virtual PBuffer get_music(size_t index);

 private:
  std::string extract_dir_;
  DataSourceDOS *dos_source_;

#ifdef ANDROID
  AAssetManager *asset_manager_;

  // Extract all assets from APK to a temporary directory
  bool extract_assets();
  // Get pointer to asset manager (set by JNI)
  AAssetManager *get_asset_manager() const;
#endif
};

#endif  // SRC_DATA_SOURCE_ANDROID_H_
