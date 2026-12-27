# FreeSerf Android Port

This directory contains the Android build configuration and Android-specific code for FreeSerf.

## Project Structure

```
android/
├── app/                          # Android app module
│   ├── build.gradle              # Gradle build configuration
│   ├── proguard-rules.pro         # ProGuard/R8 optimization rules
│   ├── CMakeLists.txt             # CMake for JNI compilation
│   └── src/main/
│       ├── cpp/
│       │   └── jni_bridge.cc      # JNI bridge to C++ game code
│       ├── java/com/freeserf/
│       │   └── MainActivity.java  # Android entry point
│       ├── assets/data/           # Game data files (SETTLERS/)
│       ├── res/
│       │   ├── mipmap-*/          # App icons (ldpi to xxxhdpi)
│       │   └── values/
│       │       └── strings.xml    # String resources
│       └── AndroidManifest.xml    # App manifest
├── build.gradle                   # Root gradle config
├── settings.gradle                # Gradle settings
├── gradlew                        # Gradle wrapper (Linux/macOS)
├── gradlew.bat                    # Gradle wrapper (Windows)
└── gradle/wrapper/
    └── gradle-wrapper.properties  # Wrapper config

../src/                            # Core C++ code (shared with desktop)
├── data-source-android.cc         # Android asset loading
├── data-source-android.h
└── ...

../ANDROID.md                      # Full Android build guide
```

## Quick Start

### Prerequisites
- Android Studio 2022.1+
- Android NDK r25+
- Java 11+
- SDL2 sources downloaded locally (ignored by Git)
- Your own legally obtained SETTLERS game data files (not in repo)

### Fetch dependencies and add game data

```bash
cd android
./download-sdl2.sh
cp /path/to/SETTLERS/* app/src/main/assets/data/
```

### Build

```bash
cd android
./gradlew assembleDebug
```

Output: `app/build/outputs/apk/debug/app-debug.apk`

### Run

```bash
./gradlew installDebug
adb shell am start -n com.freeserf/.MainActivity
```

Or use Android Studio's **Run** button.

## Key Components

### JNI Bridge (`jni_bridge.cc`)
- Loads the native game library
- Exposes Java methods:
  - `initializeGame(String assetsPath, AssetManager assetManager)`
  - `nativeShutdown()`
- Passes asset manager to C++ code

### MainActivity (`MainActivity.java`)
- Android Activity entry point
- Manages app lifecycle
- Calls JNI methods to run game
- Handles fullscreen + immersive mode

### Data Loading (`data-source-android.cc`)
- Loads game data from APK assets
- Uses Android `AssetManager` API
- Compatible with existing `Data::load()` framework

### Build Configuration (`build.gradle`)
- NDK setup (API 21+)
- CMake integration
- Asset bundling
- Multiple ABI support (arm64-v8a, armeabi-v7a, x86, x86_64)

## Important Notes

### Asset Files
Game data is **not bundled in this repository**. Copy your own SETTLERS
files to `assets/data/` (`SPAE.PA`, `BLOCK*.PA`, etc.) before building; that
directory is ignored by Git and must not be committed. Data is loaded from
APK assets on app start.

### JNI Library
The C++ game is compiled as a native library (`libfreeserf-jni.so`).
Source: `src/data-source-android.cc`, `android/app/src/main/cpp/jni_bridge.cc`

### Compilation
Compiles when:
1. `cmake` detects `ANDROID` flag
2. `src/CMakeLists.txt` includes `data-source-android.cc`
3. JNI bridge compiled with Android NDK C++ standard library

## Troubleshooting

**Build fails with "Cannot find SDL2" / missing SDL2_mixer**
Run the download script first:
```bash
cd android
./download-sdl2.sh
```

**App crashes on startup**
Check logcat:
```bash
adb logcat | grep FreeSerf
```

**No icons showing**
Icons auto-generated at build time. Check `app/src/main/res/mipmap-*/ic_launcher.png`

## Development

For Android-specific code, use:
```cpp
#ifdef BUILD_ANDROID
  // Android code here
#endif
```

See `../ANDROID.md` for detailed development guide.
