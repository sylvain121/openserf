# AGENTS.md – FreeSerf Developer Guide

## Build System

C++11, CMake ≥3.14, project `0.3.0`.

```bash
mkdir build && cd build && cmake .. && make   # desktop
make test                                      # run all tests
make check_style                               # cpplint v1.6.1 (warnings only)
```

Dependencies: `libsdl2-dev`, `libsdl2-mixer-dev`, `libsdl2-image-dev` (Ubuntu).  
SDL2_mixer optional: `-DENABLE_SDL2_MIXER=OFF`. SDL2_image optional: `-DENABLE_SDL2_IMAGE=OFF`.  
VCPKG auto-detected if `VCPKG_ROOT` set and `CMAKE_TOOLCHAIN_FILE` not set.  

Version header `src/version-vcs.h` generated at CMake time from `cmake/GitTools.cmake`.  
Android hardcodes `0.3.0-android` instead.

## Code Architecture

**Libraries** (all STATIC, via `src/CMakeLists.txt`):

| Library | Contents |
|---------|----------|
| `tools` | debug, logging, config, buffer |
| `game` | map, player, serf, savegame, building, mission, game-manager, **AI** (9 files: `ai.cc` + 8 `ai_state_*.cc`) |
| `platform` | video, audio, event loop. SDL2 backends compiled when SDL2 found; dummy fallbacks otherwise |
| `data` | DOS/Amiga/legacy/custom data parsing. SDL2_image sprite backend or dummy |

**Executables:** `FreeSerf` (main), `profiler` (debug tool).  
**Entry points:** Desktop `freeserf_main()` in `src/freeserf.cc`; Android via `FreeSerfActivity` → `SDL_main` → `freeserf_main()`.

**Data files:** Original Sierra DOS `.PA` files are user-supplied and not tracked in this repository. Place them in a `SETTLERS/` directory (ignored by Git) or in `~/.local/share/freeserf`. Sentinel: `SPAE.PA`. For Android, copy them to `android/app/src/main/assets/data/` (ignored by Git). For custom web builds, copy them there before building without `FREESERF_WASM_OPEN_HD`.

**HD assets:** `open_hd/` is the ready-to-run texture pack loaded by the game/web build; `assets/` contains the original HD source assets, metadata and manifests. Both are licensed CC0 1.0 (`assets/LICENSE`).

## AI Subsystem

Actively developed. State machine stack-based with raw `new`/`delete` (no RAII).  
**9 states** in `src/ai_state_*.cc`: Idle, CheckNeededBuilding, BuildBuilding, AdjustSettings, Attack, FindMinerals, CraftTool, DestroyUseless, LinkOrphanFlags.

### Building Phases (linear, never regress)

```
PHASE_1_LUMBERJACK → PHASE_2_BASE_RESOURCES → PHASE_3_ADVANCED
```

- **Phase 1** — only Lumberjack + Stonecutter (one each). Validates when both have serfs AND plank≥15 AND stone≥15.
- **Phase 2** — adds Fisher + Farm. Fisher skipped if `resource_depleted_ticks_[TypeFish] ≥ 3000` (no water in territory). Validates with Fisher (or skipped) + Farm worker AND plank≥20 AND stone≥15.
- **Phase 3** — full building priority list. Dependencies checked inline.
- `PHASE_4_MINERALS` defined but **never transitioned to**; mineral prospecting happens in Phase 3 via `AIStateFindMinerals`.

### Planner-level gotchas

- **Max 3 concurrent building sites** (`kMaxActiveBuildingSites`). CheckNeededBuilding kills itself if 3 active.
- **`mineral_memory_` is `static`** — shared across ALL AI players. Never cleared between games. Stale data pollutes after restart.
- **`default_personalities_[11]`** is public mutable static — runtime changes affect all AI players.
- **AI state is NOT saved/loaded.** Loading a savegame creates a fresh AI restarting from Phase 1.
- **No RAII on state stack** — `~AI()` cleans up, but if `push_state` throws, memory leaks.
- **`AIStateFindMinerals` bypasses the 3-concurrent-build cap** by calling `game->build_building()` directly.
- **`AIStateDestroyUseless` only handles stonecutters** despite the generic name (mine demolition is a TODO).
- **`validate_phase2` skips Fisher** if `depleted_fish ≥ 3000 && !fisher` (no water available).

### Attack system

- Only attacks enemy military buildings with `threat_level == 3` (border-proximate).
- Sets `player->building_attacked` and `player->knights_attacking` directly before `start_attack()`.

## Building Placement Rules

**Flag position:** Always `move_down_right(building_pos)` — every building needs a flag one step down-right.

**Terrain constraints** (`game.cc:can_build_small/mine/large`):

| Type | Terrain |
|------|---------|
| Small (Fisher, Lumberjack, Stonecutter, Forester, **Hut**, Mill) | All 6 faces `TerrainGrass0..Grass3` |
| Mine (Stone/Coal/Iron/Gold) | At least 1 face `TerrainTundra0..Snow0`, rest `Grass0..Grass3` |
| Large (Farm, Sawmill, SteelSmelter, **Tower**, **Fortress**, etc.) | All 6 faces **exactly `TerrainGrass1`** (not Grass0/2/3) |

**Military exclusion:** No other military building within 19-tile radius.

**AI scoring for environment-dependent buildings** (`ai_state_build_building.cc::score_position`):
- Fisher: needs water within 12-tile radius. Score ≤ 0 means no water — building is skipped.
- Lumberjack/Sawmill: prefers trees (positive score).
- Forester: prefers open space (negative tree score).
- Stonecutter: prefers stone boulders.
- Mines: prefers matching mineral deposit.

## Testing

Three GoogleTest suites (v1.12.1, auto-downloaded):
```bash
cd build
./test_map                  # working dir: repo root (tests/..)
./test_save_game            # working dir: build dir
./test_map_geometry         # working dir: build dir
```

Unlike `test_map`, the other two do NOT set `WORKING_DIRECTORY`. Run from `build/`.

## Android Port

### Prerequisites & build

- Java 17 JDK (system Java 11/21 won't work — AGP needs `jlink`)
- Android SDK API 33, build-tools 34, NDK r25
- Run `./download-sdl2.sh` in `android/` first: it downloads `SDL2-2.28.5/` at the repo root and `android/SDL2_mixer-2.8.0/` (both ignored by Git, built from source)
- Copy your own game data files to `android/app/src/main/assets/data/` (not tracked)
- Package: `com.freeserf` (not `com.freeserf.freeserf`)

```bash
cd android
./download-sdl2.sh
export JAVA_HOME=~/jdk-17.0.19+10
./gradlew assembleDebug                 # ~10MB APK, 4 ABIs
./gradlew installDebug                  # install on device
adb shell am start -n "com.freeserf/.FreeSerfActivity"   # launch
```

Android specifics: `minSdk=21`, `targetSdk=33`, `versionCode=1`.

### Architecture gotchas

- **`SDL_main` export trick:** `freeserf_main` static lib linked with `--whole-archive` so `dlsym("SDL_main")` finds it.
- **SDL2_mixer on Android** — built from source (`android/SDL2_mixer-2.8.0/`, download via `android/download-sdl2.sh`). Only built-in codecs enabled: WAV, FLAC (drflac), MP3 (minimp3), OGG (stb_vorbis), MIDI (timidity). Uses `audio-sdlmixer.cc` instead of `audio-dummy.cc`. Still uses `sprite-file-dummy.cc` (SDL2_image not available). Gradle passes `-DENABLE_SDL2_MIXER=ON` — relevant for `src/CMakeLists.txt` but Android's own `CMakeLists.txt` hardcodes its sources.
- **Preprocessor guards:** Root CMake defines `BUILD_ANDROID`; NDK defines `ANDROID` and `__ANDROID__`. For NDK-compiled files use `defined(ANDROID) || defined(__ANDROID__)`; for files that also compile on desktop use `BUILD_ANDROID`.
- **`getenv("HOME")` returns NULL on Android.** Use JNI bridge `get_internal_path()` instead.
- **SDL2 include path:** Do NOT add `SDL2-2.28.5/include` to global `include_directories`. SDL2's `add_subdirectory` sets its own includes.
- **CMake target isolation:** Use `freeserf_target_setup()` macro (per-target PRIVATE includes/defines) to avoid leaking `-DBUILD_ANDROID` into SDL2's build.

### Android data loading

`DataSourceAndroid` extracts APK assets to `get_internal_path() + "/game_data/"` (skips existing files via `stat()`), then delegates to `DataSourceDOS`. Fallback: `/tmp/freeserf_data`.

## Style

Google C++ Style Guide via cpplint (auto-downloaded, warnings only).  
Run: `make check_style`.

## PR Conventions

- Topic branch off `master`; rebase, don't merge master back
- One logical change per commit, max 80 chars first line
- `Fix #N: ...` in first line for issue fixes
- Each commit must compile standalone
