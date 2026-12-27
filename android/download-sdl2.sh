#!/bin/bash
#
# download-sdl2.sh - Download and extract SDL2 for Android NDK
#
# This script downloads SDL2 and SDL2_mixer source for use with
# the FreeSerf Android build. SDL2 goes in the repo root, SDL2_mixer
# in android/SDL2_mixer-<version>/.
#
# Usage: ./download-sdl2.sh

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

# Versions
SDL2_VERSION="2.28.5"
SDL2_MIXER_VERSION="2.8.0"

# URLs
SDL2_URL="https://github.com/libsdl-org/SDL/releases/download/release-${SDL2_VERSION}/SDL2-${SDL2_VERSION}.tar.gz"
SDL2_MIXER_URL="https://github.com/libsdl-org/SDL_mixer/releases/download/release-${SDL2_MIXER_VERSION}/SDL2_mixer-${SDL2_MIXER_VERSION}.tar.gz"

echo "FreeSerf SDL2 Android Downloader"
echo "=================================="
echo ""

# --- SDL2 ---
if [ -d "$REPO_ROOT/SDL2-${SDL2_VERSION}" ]; then
  echo "[SKIP] SDL2-${SDL2_VERSION} already exists at $REPO_ROOT/SDL2-${SDL2_VERSION}"
else
  echo "[INFO] Downloading SDL2 ${SDL2_VERSION}..."
  curl -sL "$SDL2_URL" -o /tmp/sdl2.tar.gz
  echo "[INFO] Extracting SDL2..."
  tar xzf /tmp/sdl2.tar.gz -C "$REPO_ROOT"
  rm /tmp/sdl2.tar.gz
  echo "[OK]   SDL2 extracted to $REPO_ROOT/SDL2-${SDL2_VERSION}"
fi

# --- SDL2_mixer ---
if [ -d "$SCRIPT_DIR/SDL2_mixer-${SDL2_MIXER_VERSION}" ]; then
  echo "[SKIP] SDL2_mixer-${SDL2_MIXER_VERSION} already exists at $SCRIPT_DIR/SDL2_mixer-${SDL2_MIXER_VERSION}"
else
  echo "[INFO] Downloading SDL2_mixer ${SDL2_MIXER_VERSION}..."
  curl -sL "$SDL2_MIXER_URL" -o /tmp/sdl2_mixer.tar.gz
  echo "[INFO] Extracting SDL2_mixer..."
  tar xzf /tmp/sdl2_mixer.tar.gz -C "$SCRIPT_DIR"
  mv "$SCRIPT_DIR/SDL_mixer-release-${SDL2_MIXER_VERSION}" \
     "$SCRIPT_DIR/SDL2_mixer-${SDL2_MIXER_VERSION}"
  rm /tmp/sdl2_mixer.tar.gz
  echo "[OK]   SDL2_mixer extracted to $SCRIPT_DIR/SDL2_mixer-${SDL2_MIXER_VERSION}"
fi

echo ""
echo "All dependencies ready."
