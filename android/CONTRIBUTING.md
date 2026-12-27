# Contributing to FreeSerf Android Port

Thank you for interest in contributing to the FreeSerf Android port!

## Getting Started

1. **Setup your environment** (see `ANDROID.md`)
2. **Fork & clone** the repository
3. **Create a topic branch** off `master`
4. **Make your changes**
5. **Test** on an Android device or emulator
6. **Submit a PR**

## Code Style

Follow the [Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html) for C++ code.

For Java, follow [Google Java Style Guide](https://google.github.io/styleguide/javaguide.html).

## Platform-Specific Code

Use `#ifdef BUILD_ANDROID` for Android-only C++ code:

```cpp
#ifdef BUILD_ANDROID
  // Android-specific implementation
  DataSourceAndroid loader(path);
#else
  // Desktop implementation
  DataSourceDOS loader(path);
#endif
```

For Java, place Android code in `android/app/src/main/java/com/freeserf/`.

## Build & Test

### Build APK
```bash
cd android
./gradlew assembleDebug
```

### Test on Device
```bash
./gradlew installDebug
adb logcat | grep FreeSerf
```

### Check Logs
```bash
adb logcat FreeSerf:* *:S  # Only FreeSerf logs
```

## Common Tasks

### Adding a New Feature

1. **Add C++ code** to `src/` (unchanged for both platforms)
2. **If Android-specific**, wrap with `#ifdef BUILD_ANDROID`
3. **If UI changes**, add Java code to `android/app/src/main/java/`
4. **Test on both** desktop and Android

### Modifying Assets

Game data is supplied locally and ignored by Git (`android/app/src/main/assets/data/`):

```bash
# Copy your own legally obtained files (never commit them)
cp /path/to/SETTLERS/* android/app/src/main/assets/data/

# Rebuild APK
./gradlew assembleDebug
```

Run `./download-sdl2.sh` once before the first Android build to fetch
`SDL2-2.28.5/` and `android/SDL2_mixer-2.8.0/` (both ignored by Git).

### Debugging

Enable logging:
```cpp
#include <android/log.h>

__android_log_print(ANDROID_LOG_DEBUG, "FreeSerf", "Debug: %d", value);
```

View logs:
```bash
adb logcat
```

### Performance Profiling

Use Android Profiler in Android Studio:
- **Run** → **Profile 'app'**
- Monitor CPU, memory, network usage

## Commit Guidelines

- **One logical change per commit**
- **Max 80 chars first line**
- **Reference issues:** `Fix #123: Description`
- **Each commit must compile and work**

Example:
```
Fix #456: Improve touch input handling on Android

- Added touch sensitivity option
- Fixed multi-touch recognition
- Tested on API 21-33 devices
```

## Testing Checklist

Before submitting a PR:

- [ ] Code compiles without warnings
- [ ] Tested on emulator (API 21, 24, 33)
- [ ] Tested on physical device (if possible)
- [ ] No regressions in existing features
- [ ] Logcat output is clean (no errors)
- [ ] Assets load correctly

## PR Review Process

1. **CI checks** must pass (build, style)
2. **At least one review** from maintainers
3. **Resolve feedback** via new commits
4. **Maintainer merges** when approved

## Questions?

- Check `ANDROID.md` for detailed build guide
- See `../HACKING.md` for general contribution rules
- Open an issue if you're unsure!

Thanks for contributing! 🎉
