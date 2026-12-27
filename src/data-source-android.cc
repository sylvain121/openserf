/*
 * data-source-android.cc - Android asset data source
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

#include "src/data-source-android.h"

#include <cstring>
#include <fstream>
#include <sys/stat.h>

#ifdef ANDROID
#include <android/log.h>
#include <android/asset_manager.h>

#define LOG_TAG "FreeSerf"
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#else
#define LOGE(...)
#define LOGD(...)
#endif

#include "src/log.h"
#include "src/data-source-dos.h"

#ifdef ANDROID
// Forward declarations from jni_bridge.cc
extern AAssetManager* get_asset_manager();
extern const char* get_assets_path();
extern const char* get_internal_path();
#endif

DataSourceAndroid::DataSourceAndroid(const std::string &path)
  : DataSourceBase(path), dos_source_(nullptr) {
#ifdef ANDROID
  asset_manager_ = ::get_asset_manager();
  if (!asset_manager_) {
    Log::Warn["android"] << "Failed to get AssetManager from JNI";
  }
  // Use internal storage for extracted files
  const char *internal = get_internal_path();
  if (internal) {
    extract_dir_ = std::string(internal) + "/game_data";
  } else {
    extract_dir_ = "/tmp/freeserf_data";
  }
#else
  extract_dir_ = path;
#endif
}

DataSourceAndroid::~DataSourceAndroid() {
  delete dos_source_;
}

#ifdef ANDROID
AAssetManager* DataSourceAndroid::get_asset_manager() const {
  return ::get_asset_manager();
}

bool DataSourceAndroid::extract_assets() {
  AAssetManager *mgr = get_asset_manager();
  if (!mgr) {
    LOGE("Asset manager is null");
    return false;
  }

  // Create extract directory
  mkdir(extract_dir_.c_str(), 0755);

  // List files in "data/" asset directory
  AAssetDir *dir = AAssetManager_openDir(mgr, "data");
  if (!dir) {
    LOGE("Failed to open data/ asset directory");
    return false;
  }

  const char *filename;
  int count = 0;
  while ((filename = AAssetDir_getNextFileName(dir)) != nullptr) {
    std::string asset_path = std::string("data/") + filename;
    std::string out_path = extract_dir_ + "/" + filename;

    // Check if already extracted
    struct stat st;
    if (stat(out_path.c_str(), &st) == 0 && st.st_size > 0) {
      LOGD("Asset already extracted: %s", filename);
      count++;
      continue;
    }

    AAsset *asset = AAssetManager_open(mgr, asset_path.c_str(),
                                        AASSET_MODE_BUFFER);
    if (!asset) {
      LOGE("Failed to open asset: %s", asset_path.c_str());
      continue;
    }

    size_t size = AAsset_getLength(asset);
    const void *buf = AAsset_getBuffer(asset);

    std::ofstream ofs(out_path, std::ios::binary);
    if (ofs.is_open()) {
      ofs.write(static_cast<const char*>(buf), size);
      ofs.close();
      LOGD("Extracted asset: %s (%zu bytes)", filename, size);
      count++;
    } else {
      LOGE("Failed to write: %s", out_path.c_str());
    }

    AAsset_close(asset);
  }

  AAssetDir_close(dir);
  Log::Info["android"] << "Extracted " << count << " assets to "
                       << extract_dir_;
  return count > 0;
}
#endif

bool DataSourceAndroid::check() {
#ifdef ANDROID
  if (!asset_manager_) return false;
  // Try to open the main data file from assets
  AAsset *asset = AAssetManager_open(asset_manager_, "data/SPAE.PA",
                                      AASSET_MODE_UNKNOWN);
  if (asset) {
    AAsset_close(asset);
    return true;
  }
  return false;
#else
  return false;
#endif
}

bool DataSourceAndroid::load() {
#ifdef ANDROID
  Log::Info["android"] << "Loading data from Android assets";

  // Extract assets from APK to filesystem
  if (!extract_assets()) {
    Log::Error["android"] << "Failed to extract assets from APK";
    return false;
  }

  // Create a DOS data source pointing at extracted files
  dos_source_ = new DataSourceDOS(extract_dir_);
  if (!dos_source_->check()) {
    Log::Error["android"] << "DOS data check failed on extracted assets";
    delete dos_source_;
    dos_source_ = nullptr;
    return false;
  }
  if (!dos_source_->load()) {
    Log::Error["android"] << "DOS data load failed on extracted assets";
    delete dos_source_;
    dos_source_ = nullptr;
    return false;
  }

  loaded = true;
  Log::Info["android"] << "Successfully loaded game data from APK assets";
  return true;
#else
  return false;
#endif
}

Data::MaskImage DataSourceAndroid::get_sprite_parts(Data::Resource res,
                                                     size_t index) {
  if (dos_source_) {
    return dos_source_->get_sprite_parts(res, index);
  }
  return std::make_tuple(nullptr, nullptr);
}

Data::Animation
DataSourceAndroid::get_animation(size_t animation, size_t phase) {
  if (dos_source_) {
    return dos_source_->get_animation(animation, phase);
  }
  return {0, 0, 0};
}

size_t
DataSourceAndroid::get_animation_phase_count(size_t animation) {
  if (dos_source_) {
    return dos_source_->get_animation_phase_count(animation);
  }
  return 0;
}

PBuffer DataSourceAndroid::get_sound(size_t index) {
  if (dos_source_) {
    return dos_source_->get_sound(index);
  }
  return nullptr;
}

Data::MusicFormat DataSourceAndroid::get_music_format() {
  if (dos_source_) {
    return dos_source_->get_music_format();
  }
  return Data::MusicFormatNone;
}

PBuffer DataSourceAndroid::get_music(size_t index) {
  if (dos_source_) {
    return dos_source_->get_music(index);
  }
  return nullptr;
}
