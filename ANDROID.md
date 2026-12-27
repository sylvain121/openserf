# FreeSerf Android Port

This document describes how to build and run FreeSerf on Android devices.

## Prerequisites

### Required
- Android Studio 2022.1+
- Android NDK r25+ (can be installed via Android Studio SDK Manager)
- Android SDK API 33+
- Gradle 8.0+
- Java 11+

### Recommended
- Android device or emulator with API 21+ (Android 5.0+)
- 5+ GB free disk space for build artifacts

## Building from Android Studio

### 1. Open the Android Project

```bash
cd freeserf/android
```

Open this directory in Android Studio as a project.

### 2. Configure SDK & NDK

Run the SDL download script once (fetches `SDL2-2.28.5/` and
`android/SDL2_mixer-2.8.0/`, both ignored by Git), and copy your own game
data files into `app/src/main/assets/data/`:

```bash
cd freeserf/android
./download-sdl2.sh
cp /path/to/SETTLERS/* app/src/main/assets/data/
```

Then in Android Studio:
- **File** → **Project Structure** → **SDK Location**
- Ensure Android SDK is installed (Tools → SDK Manager)
- Ensure Android NDK is installed (API 21+ support)

### 3. Build the APK

```bash
cd freeserf/android
./gradlew assembleDebug     # Debug build (~100MB)
./gradlew assembleRelease   # Release build (optimized, ~50MB)
```

Build output:
- Debug: `app/build/outputs/apk/debug/app-debug.apk`
- Release: `app/build/outputs/apk/release/app-release.apk`

### 4. Install & Run

**Via Android Studio:**
- Connect device via USB (or use emulator)
- Click **Run** (green play button)

**Via command line:**
```bash
./gradlew installDebug
adb shell am start -n com.freeserf/com.freeserf.MainActivity
```

## Build System Details

### CMake Configuration

The Android build uses:
- **CMakeLists.txt** (root): Detects `ANDROID` flag, disables tests/style checks
- **android/app/CMakeLists.txt**: Compiles JNI bridge + core game libraries
- **src/CMakeLists.txt**: Compiles with `data-source-android.cc` when `ANDROID=ON`

### Asset Bundling

Game data is **not included** in this repository. Copy your own legally
obtained SETTLERS files into the APK assets directory before building:
- **Location:** `android/app/src/main/assets/data/` (ignored by Git)
- **Contents:** `SPAE.PA`, `BLOCK*.PA`, `SOUNDS.PA`, etc.
- **Size:** ~5MB (compressed to ~2MB in APK)

```bash
./download-sdl2.sh
cp /path/to/SETTLERS/* app/src/main/assets/data/
./gradlew assembleDebug
```

### JNI Bridge

The **jni_bridge.cc** provides:
- `initializeGame(String assetPath, AssetManager assetManager)` → launches game
- `nativeShutdown()` → cleanup
- Asset manager access for C++ code

### Data Loading (Android)

**Flow:**
1. Java `MainActivity.initializeGame()` called
2. JNI bridge passes asset manager to C++
3. `DataSourceAndroid` loads files from APK assets
4. Game logic (unchanged) runs normally

**Key files:**
- `src/data-source-android.cc`: Android asset source
- `src/data-source-android.h`: Header
- `src/data.cc`: Modified to detect Android

## Troubleshooting

### Build Fails: "Cannot find SDL2"

Download the SDL sources into the expected locations (both are Git-ignored):

```bash
cd android
./download-sdl2.sh
```

### Crashes on Startup

Check logcat:
```bash
adb logcat | grep FreeSerf
```

Common issues:
- Game data missing → copy your SETTLERS files to `android/app/src/main/assets/data/`
- Missing libfreeserf-jni.so → rebuild with `./gradlew clean assembleDebug`

### Game Runs but No Data

Ensure:
1. Your SETTLERS files are copied to `android/app/src/main/assets/data/` (never commit them)
2. File names match: `SPAE.PA`, `SOUNDS.PA`, etc.
3. Check logcat for "Loaded asset" messages

## Performance Tuning

### Optimization Flags

Edit `android/app/build.gradle`:
```gradle
cppFlags "-std=c++11 -fexceptions -O3 -DNDEBUG"
```

### Supported Architectures

Default: `armeabi-v7a`, `arm64-v8a`, `x86`, `x86_64`

Reduce build time by limiting ABIs in `build.gradle`:
```gradle
ndk {
    abiFilters 'arm64-v8a'  // Only 64-bit ARM
}
```

## Deployment

### Google Play Store

1. Generate signing key:
```bash
keytool -genkey -v -keystore ~/my-release-key.jks \
  -keyalg RSA -keysize 2048 -validity 10000 \
  -alias freeserf
```

2. Build signed release:
```bash
./gradlew assembleRelease \
  -Pandroid.injected.signing.store.file=$HOME/my-release-key.jks \
  -Pandroid.injected.signing.store.password=PASS \
  -Pandroid.injected.signing.key.alias=freeserf \
  -Pandroid.injected.signing.key.password=PASS
```

3. Upload APK to Play Store console

### APK Size Reduction

- **ProGuard/R8:** Enabled by default in release builds
- **Asset compression:** Use XZ compression for assets (script needed)
- **Split APK:** Use Android App Bundle (AAB) for per-device optimization

## Development

### Adding Features

For Android-specific code, use:
```cpp
#ifdef BUILD_ANDROID
  // Android-specific code
#endif
```

### Modifying Assets

Game data is user-supplied and ignored by Git:
```bash
cp /path/to/SETTLERS/* android/app/src/main/assets/data/
./gradlew assembleDebug
```

### Debugging JNI Code

Via gdb:
```bash
./gradlew assembleDebug -DBUILD_DEBUG_SYMBOLS=ON
ndk-gdb --launch=com.freeserf.MainActivity
```

## Contributing

See main HACKING.md for contribution guidelines. Android-specific PRs should:
- Include changes to `android/` directory
- Update AGENTS.md if adding Android-specific build quirks
- Test on at least one device API version

## References

- Android NDK docs: https://developer.android.com/ndk
- SDL2 Android: https://wiki.libsdl.org/AndroidSDL
- Gradle docs: https://gradle.org/releases/
