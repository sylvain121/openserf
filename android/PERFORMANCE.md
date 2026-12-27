# FreeSerf Android - Performance Optimization Guide

This document provides guidance for optimizing FreeSerf performance on Android devices.

## General Principles

### Device Categories
- **High-end** (2022+): Snapdragon 8 Gen 2, Apple A16+, Exynos 2200+
- **Mid-range** (2020-2021): Snapdragon 765, Exynos 1080, Apple A14
- **Budget** (2019 or older): Snapdragon 665, Helio G25, Exynos 850

FreeSerf should run smoothly on **mid-range and above**. Budget devices may need optimization.

## Build Optimization

### Release Build
Always use release builds for performance testing:

```bash
./gradlew assembleRelease
```

Release builds enable:
- ProGuard/R8 code optimization
- Compiler optimizations (-O3)
- Symbol stripping
- Asset compression

### CMake Optimization Flags

Edit `android/app/CMakeLists.txt`:

```cmake
# For maximum optimization (release)
target_compile_options(freeserf-jni PRIVATE -O3 -DNDEBUG)

# For debugging (development)
target_compile_options(freeserf-jni PRIVATE -O0 -g)
```

## Architecture-Specific Performance

### Supported Architectures
- `arm64-v8a` (64-bit ARM) - **RECOMMENDED**, best performance
- `armeabi-v7a` (32-bit ARM) - Wider device support, 15-20% slower
- `x86` (Intel/Emulator) - Development only
- `x86_64` (Intel/Emulator) - Development only

### Build Single Architecture

To reduce build time and APK size:

```gradle
// android/app/build.gradle
ndk {
    abiFilters 'arm64-v8a'  // Only 64-bit ARM
}
```

This reduces build time by ~60% and APK size by ~40%.

## Memory Optimization

### Typical Memory Usage
- **Startup**: ~50-80MB
- **Gameplay**: ~100-150MB
- **Peak**: ~200MB (map generation, many units)

### Low-Memory Devices
If targeting devices with <2GB RAM:

1. **Reduce texture quality** (if applicable)
2. **Limit concurrent audio tracks** in `src/audio.cc`
3. **Disable music** (highest memory consumer)
4. **Enable OnLowMemory callback** in `MainActivity.java`

```java
@Override
public void onLowMemory() {
    super.onLowMemory();
    // Notify C++ to free non-essential resources
    nativeOnLowMemory();
}
```

## CPU & Thermal Management

### Frame Rate
Default: ~60 FPS (can be adjusted in game settings)

For low-end devices, target 30 FPS:
```cpp
// src/interface.h or src/event_loop.cc
const int TARGET_FPS = 30;  // Instead of 60
```

### Avoid Thermal Throttling
- Reduce frame rate (above)
- Minimize background threads
- Use efficient algorithms for pathfinding

Check CPU temp:
```bash
adb shell cat /sys/class/thermal/thermal_zone*/temp
```

## Battery Optimization

### Screen Brightness
- Keep landscape mode locked (already done)
- Use hardware acceleration (SDL2 enables this)

### Background Threads
FreeSerf uses minimal threads:
- Render thread (main)
- Audio thread (SDL2 internal)
- Event loop (main)

No additional optimization needed.

### Measure Battery Impact

Use Android Profiler:
1. Android Studio → **Profile 'app'**
2. Monitor **Energy** tab
3. Compare before/after optimizations

Typical battery drain: ~15-25% per hour during active gameplay.

## Storage Optimization

### Asset Compression
Current: Assets stored uncompressed in APK (~5MB assets, ~50MB APK)

To reduce further, use compression:
```bash
# In android/app/src/main/assets/
find . -name "*.PA" -exec gzip {} \;

# In DataSourceAndroid::load(), decompress:
// Pseudo-code:
auto compressed = AAssetManager_open("SPAE.PA.gz");
auto decompressed = decompress(compressed);
```

### Save Game Location
Save games stored in:
- `getFilesDir()` - app-specific directory
- Typically `/data/data/com.freeserf/files/`

No optimization needed; managed by Android.

## Rendering Optimization

### GPU Utilization
SDL2 handles rendering. Generally optimal for mobile.

### Fullscreen Immersive Mode
Already enabled in `MainActivity.java`. Improves performance by:
- Removing system UI overhead
- Dedicating more GPU to game rendering

## Network & Threading

### No Network Usage
FreeSerf doesn't use network APIs, so no optimization needed.

### Thread Safety
C++ code is thread-safe for:
- Rendering (single thread)
- Event handling (main thread)
- Audio (internal thread, managed by SDL2)

## Testing Performance

### On-Device Profiling
1. **Android Studio Profiler**
   - CPU, Memory, Network, Energy
   - Real-time monitoring
   
2. **Logcat Performance Metrics**
   ```bash
   adb logcat | grep -i "fps\|frame\|perf"
   ```

3. **Frame Rate Monitoring**
   - Check system settings for developer options
   - Enable "Profile GPU Rendering"

### Benchmarking
Test on:
- [ ] High-end phone (Snapdragon 8 Gen 2)
- [ ] Mid-range phone (Snapdragon 765)
- [ ] Tablet (iPad, Samsung Tab)
- [ ] Budget phone (Snapdragon 665)

Expected results:
- **High-end**: 60 FPS constant
- **Mid-range**: 45-60 FPS
- **Budget**: 30-45 FPS
- **Old devices**: 15-30 FPS

## Specific Optimizations by Feature

### Game Initialization
- Assets loaded at startup: ~2-3 seconds
- If slower, check device storage speed (SSD vs eMMC)

### Map Rendering
- Isometric view rendering: efficient
- Large maps: may drop frames on budget devices
- Optimization: Use level-of-detail (LOD) rendering

### Unit Pathfinding
- A* algorithm: O(n log n)
- With hundreds of units: may spike CPU
- Optimization: Pathfind every N frames instead of every frame

### Audio Playback
- Music: ~5MB memory per track
- Effects: ~100-500KB per effect
- Optimization: Load effects on-demand, not all at startup

## Advanced Optimization

### NDK Profiling
Use NDK built-in profiler:
```bash
# Requires debuggable app
adb shell "setprop debug.force_rtl 1"

# Use gdbserver for native debugging
android-studio-path/bin/lldb
```

### Flame Graph Analysis
Capture CPU profile:
```bash
adb shell cmd trace start --buf-size 8000 -o /data/trace.trace
# Run game for 10-30 seconds
adb shell cmd trace stop
adb pull /data/trace.trace
```

View in Perfetto: https://ui.perfetto.dev

## Common Performance Issues

### High CPU Usage
- [ ] Check for busy-wait loops in event loop
- [ ] Verify pathfinding not recalculating every frame
- [ ] Profile with Android Studio

### High Memory
- [ ] Check for asset leaks (unreleased graphics)
- [ ] Verify audio buffers cleaned up
- [ ] Monitor GC (Garbage Collection) pauses

### Frame Drops
- [ ] Reduce frame rate target
- [ ] Check thermal throttling
- [ ] Profile GPU rendering
- [ ] Disable unnecessary visual effects

### Battery Drain
- [ ] Reduce frame rate (largest impact)
- [ ] Disable music playback
- [ ] Reduce screen brightness (user setting)
- [ ] Use lower-power CPU state

## Recommended Settings

For best user experience:

```cpp
// Optimal defaults
const int DEFAULT_FPS = 30;  // Battery-friendly
const bool ENABLE_AUDIO = true;  // Optional
const bool ENABLE_MUSIC = false;  // Music = high battery drain
const bool ENABLE_EFFECTS = true;
```

## Further Reading

- Android Performance Best Practices: https://developer.android.com/topic/performance
- NDK Profiling: https://developer.android.com/ndk/guides/profiling
- SDL2 Optimization: https://wiki.libsdl.org/Android

---

Last updated: 2024
