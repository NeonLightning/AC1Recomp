# AC1Recomp reference

See the [quick start](../README.md) for installation and multiplayer. Run build commands from the project root.

- [RecompLauncher](#recomplauncher)
- [Building the project](#building-the-project)
- [Creating release packages](#creating-an-end-user-release-package)
- [In-game overlay options](../docs/controls.md#in-game-menu)
- [Launcher settings](#launcher-configuration)
- [RetroAchievements](#retroachievements)
- [Bezel images](../UI_ASSETS.md#bezel-artwork)

## Measure Unity frame pacing

Run `python3 scripts/check_cache_fps.py --all-windows --unity path/to/unity-game.log` with the adjacent `unity-player.log`. Use `--blend` in place of `--unity` to also require active frame interpolation. Enable `PSX_RUNTIME_PERF_DIAG=1` and `PSX_FPS_TELEMETRY=1` and leave the debug server off. Without `--all-windows`, only game samples overlapping compilation count toward the game FPS floor.

Report game and Unity half-second lows separately. Compare update gaps on a physical display. The maximum gap in the Unity overlay is a rolling statistic, so repeated identical maxima can describe a single stall. For visual comparisons, run `python3 scripts/test_frame_history.py` and inspect moving edges and flashes on both renderers. Use separate runs for video capture and timing.

## Preserve brightness in upscaled texture pages

For a pack generated from your own dumps, install Pillow and NumPy and run the following after upscaling and sharpening. Choose a new output directory. Use one `--keep filename.png` per custom font or deliberately edited mask.

```sh
python3 scripts/match_hd_tones.py dump/textures textures corrected-pages
python3 scripts/test_match_hd_tones.py
```

The tool reads matching `texpage-*.png` files with a uniform integer scale. It corrects the average RGB of each source footprint using a smoothly interpolated adjustment and preserves black semitransparent shadows. It checks alpha against nearest-neighbor enlargement and clears hidden RGB in transparent pixels. Custom pages passed with `--keep` are copied unchanged. Review the output before installing it under `textures`. Preserve unrelated files in your pack. No runtime filter is required. Skip this step for packs with intentionally different lighting.

For an optional brighter armor preview, repeat `--lift-armor filename.png` for identified armor pages. This lifts opaque dark paint above the original brightness, including any other parts sharing those textures. Black, highlights at full intensity, transparent pixels and semitransparent shadows retain their values. Avoid applying it to whole packs.

## Combat HUD and texture regression checks

Run `python3 scripts/test_ac_world_hud.py` and `python3 scripts/test_unity_state_compat.py` after changes to GPU submission. Review the generated execution manifests for every prepared title. The shared machine contract must match before adding a destination in `unity/prepare.py`. With the directional radar fix the execution IDs are `53e540a1` with native calls and `20e1e9b5` with the alternate call configuration. They accept the earlier HUD test profiles `0853d203` and `d0cb6da5`. Existing offline v11 slots migrate in memory. Raw memory cards are unchanged.

The mapped compiler uses CMake source identity `b6d419d7`. Keep existing `6fd56f02` and earlier caches separate. Verified Windows x64 builds split independent Clang units and publish a module only after linking its exports. A single-unit build remains available if splitting fails. Run `python3 -B scripts/test_unity_state_compat.py` when the compiler inputs change. Review both ABI flavors, check the execution contract and test copied slots and cards before adding any mapping.

For a save compatibility check, run `python3 -B unity/test_slot_peers.py` from the candidate source tree alongside the existing state tests. Use disposable copies of both cards and the oldest working original slot. Also make a fresh offline state in the original AC1Recomp build. Verify its resume point on each package, move in combat, write a separate quicksave and load it. Compare the imported cards, slot and thumbnail with their original hashes. Verify the game serial and Master disc token independently. Keep private saves out of the build tree used for packaging.

The offline v11 reader in `unity/prepare.py` accepts reviewed original saves and model-enabled peers through title-specific pairs. The updated model players use emitter `b6d419d7`. The reader also recognizes the previous `6fd56f02` model builds, including the original 0.4.2 download. Check OpenBIOS `c4daeb88`, PGXP ABI `20027`, the game entry and the execution ID before converting a copy in memory. Retain the normal resume, provider and section checks. Raw memory cards and network snapshots use their own formats.

| Game | Earlier Linux | Earlier Windows | Model Linux | Model Windows |
| --- | --- | --- | --- | --- |
| AC1 1.0 and 1.1 | `ceb7a4da` | `c2905d0b` | `01fd9acd` | `41c1fd7b` |
| Project Phantasma | `b79a1726` | `53e540a1` | `9e7fbbca` | `b6b393b8` |
| Master of Arena | `81739d13` | `53e540a1` | `a887647a` | `b6b393b8` |

When a Linux or Windows player ID changes, review the complete execution manifest in `pp_compiler.py` or `moa_compiler.py` before allowing the new build to use its combat plan. Keep each ID paired with the SHA-256 of the corresponding canonical JSON. Run `python3 -B scripts/test_pp_compiler.py` and `python3 -B scripts/test_moa_preload.py`. In a fresh **Combat focused** setup, verify the mission schedule, mode and nonempty module pairs for each game, then repeat setup and compare the inventory. Check the first arena load for compilation. A launcher can report ready after falling back to live builds.

Edit the common HD minification shader in `unity/Bridge/world-mip.inc`. Run `python3 unity/shader.py` followed by `python3 unity/index.py` before staging. Compare 4:3 and 16:9 combat on each disc, with Vulkan and OpenGL. Check AP, energy, radar contacts and weapons against the sides, and check moving lock text and compass position separately. Inspect title and menu text before loading a save. Check Project Phantasma’s directional radar glyphs in A.C. Test. A passing boot or an unchanged execution manifest alone cannot verify combat.

Test both AC1 revisions with the same game binary in a disposable installation. Record its SHA-256 before switching discs and verify it again after the second run. In the game log, check the detected disc serial and active texture folder together. Expect `SCUS-94182` with `armored-core-1.0` and `SLUS-01323` with `armored-core-1.1`. The shared game configuration ID alone cannot identify the mounted disc.

## RecompLauncher

The [AC1Recomp releases](https://github.com/NeonLightning/AC1Recomp/releases) support RecompLauncher and the standalone launcher. Keep `NeonLightning/AC1Recomp` in the release manifest and AppImage update feed. The package name and desktop ID stay unchanged.

Choose a title and supply your own US CHD, CUE with its BIN, or raw BIN/ISO. Master of Arena needs both discs in order. Setup verifies the data track and builds each selected title locally. The Windows ZIP, Linux tarball and AppImage include offline build tools for all three titles. The tarball launcher and RecompLauncher share the portable compiler in `runtime/toolchain/`. Keep that folder in place for future builds. Setup retains the verified tracks for future builds. Keep your originals as a backup. A successful setup writes `games/prepared.json` in the data folder with the titles built for this SDK. Each game also has a separate completion marker.

RecompLauncher groups built-in settings by function. The folder loader reads `mods/installed/<download name>/manifest.toml`. The native installer can also use `mods/installed/<package-id>/<version>/manifest.toml`. **Open Mods Folder** opens `mods/installed/`. The hub and each title launcher expose the editor under **Game → Local Mods**. **Settings → Mods → Local Mods menu → Show before Play** opens the editor for the selected title. The editor and runtime reserve the bundled package IDs. With the same local ID, a pinned version wins. Otherwise they use the newest version. Local packages can provide data and use [supported manifest operations](../psxrecomp/psxmod.md#choose-the-right-kind-of-mod). They cannot register new native callbacks. See [managed setup](../docs/setup.md#recomplauncher) and the [HUD and model mod formats](../docs/modding.md).

Run `python3 -B scripts/test_player_models.py --sanitize` from the source tree with a C++17 compiler. It checks the sample packages, rigid GLB profile, actor selection, chassis layouts, effects, slot conflicts and draw lifecycle using synthetic input. For a visual check on a player built from your disc, `AC1_MODEL_TRACE=1` logs draws and fallbacks in `runtime/logs/unity-game.log`. Inspect the screen during movement and firing as well. In Armored Core, verify the replacement floor shadow in combat. Other games retain their original floor shadows. Opponents, Garage views and Link VS retain their original models.

RecompLauncher sets `RECOMPLAUNCHER_DATA` to the installation’s `recompdata/` folder. The games share `saves/`, `mods/`, `replacements/` and `runtime/`. Setup writes `runtime/logs/setup.log`, `runtime/games/<title>/` and `runtime/cache/build/`. Settings live in `runtime/settings.toml`, `runtime/launcher.ini` and `runtime/features/state.toml`. Back up `saves/` separately. Supported older states are checked against the BIOS, title and resume PC. Their headers are adapted in memory. Shared memory cards keep the raw PlayStation format.

The AppImage embeds `recomplauncher.json` at its root and runs from `AppRun`. RecompLauncher unpacks it into a plain game folder (`APPIMAGE` is unset). `start.program` and `prepare.program` name the AppImage entry first; the launcher rebinds it to the installed `AppRun`. The Windows ZIP and Linux tarball name `ArmoredCoreLauncher.exe` and `ArmoredCoreLauncher` after it.

The Linux overlay compiler bundles musl 1.2.5 headers for TinyCC only. It does not
replace the game's glibc runtime or require a system musl installation. The shipped
launcher, games and build tools use the normal glibc loader; a `ld-musl` or
"musl missing" error therefore indicates a damaged or incorrectly staged custom
toolchain, not a dependency users should install. The bundled TinyCC also marks
overlay stacks non-executable for hardened glibc loaders. Rebuild the package
from the Jammy packaging path and keep `overlay_toolchain/tcc/libc-include`
intact.

The AppImage keeps its mounted files read-only, as the AppImage format requires.
Generated overlay caches and capture history belong to the current user under
`${XDG_CACHE_HOME:-~/.cache}/ACRecomp/overlays/`; RecompLauncher uses its own
`runtime/cache/ACRecomp/overlays/`. These directories persist across AppImage project
versions and contain no discs, saves or settings. Each title has a separate
cache, namespaced by compiler, architecture, codegen/config hashes and runtime
flavor. Toggling PGXP in-game does not invalidate it; separate PGXP and non-PGXP
binaries use their existing `_f2` and `_f0` namespaces.

On Linux and Windows x64, Generate & rebuild and managed setup invoke
`scripts/precompile_cache.py --scope mapped` after linking and staging the
offline compiler. The original US AC1 v1.0 or v1.1 disc must match the expected size,
SHA-1 and archive digests. The bundled OpenBIOS and all input regions have
their own SHA-256 checks. The v9 plan holds reviewed disc positions, lengths,
checksums and numeric identifiers. On US 1.0 an offline Full build checks 183 archive
inputs and nine first-combat inputs. A donor can supply evidence for a module
without itself needing an output.

For managed setup, use `--prepare --mission-cache=combat` (the default on a fresh installation), `--mission-cache=quick`, `--mission-cache=load` or
`--mission-cache=full`. The native launchers pass `AC1_MISSION_CACHE`.
The hub stores Combat focused as 3 and retains Quick 0, Full 1 and Build
on load 2. Quick and Build on load install the validated schedule without
compiling overlays. See the [mission cache table](../docs/setup.md#mission-cache) for the number of modules built by Combat focused. Full uses the same optimizing Clang toolchain
to build 269 outputs on US 1.0, including shared and hosted mission variants. The
active compiler folder holds `ac1-missions-v3.plan` and a small
`ac1-missions-v3.mode` file. An explicit launcher choice overrides the
stored policy. Only `combat` and `load` opt into a mission-time build.
An older plan with no mode file defaults to Quick for direct play.

The US 1.1 reprint uses a separate `ac1-us11-pilot-v1.plan` and
`ac1-us11-pilot-v1.mode`. The pilot schedule has 60 rows for request zero
and its own pinned digest. Only the original 9b4c1b51 track has a verified
reprint plan. The player selects a table after identifying the disc, even
when both tables share a compiler folder. Combat focused validates the same
12-entry list on both revisions. Build on load and Full use the 60 pilot targets. The compiler
also publishes one sibling pair used for dispatch. A complete fresh
build has 61 pairs while the progress display counts only the 60 targets.
Quick reuses already compiled modules. Loading a state or entering the Nest or mission board
returns the reprint to ordinary discovery. Keep US 1.1 campaign triggers
and prepatched discs outside this schedule. The same AC1 executable can use
the US 1.1 pilot plan with live Undub. Confirm the detected serial and
active layout before comparing warm and cold results.

When only the other revision has a valid schedule, the player discards that list and waits for ordinary map reads. It holds off live compilation for the same supported period as the matching list. Fast loading still requires a validated matching plan. With no valid schedule or an unsupported layout, keep ordinary discovery.

For AC1, Combat focused verifies the twelve identifiers in `scripts/ac1_combat.txt`. The setup adapter supplies `--setup-dir` and chooses nine primary modules for US 1.0 or four for US 1.1. Both revisions build the same two movie modules separately. Only Full setup writes a Full receipt. Confirmed modules can be reused if setup is interrupted.

Project Phantasma and Master of Arena verify their own disc identity and schedule. The two Master discs have equal lengths. Use the directory fingerprint and the actual mounted archive table to identify the layout. Live and prepatched Undub use the translated positions. Unknown layouts fall back to normal reads. Master setup uses the verified first disc for the shared code. Project Phantasma uses the original installed track for live Undub. On its prepatched track, verify the full track and archive, then relocate both combat and opening inputs by FDAT extent. The compiler checks the same module digests after relocation. `scripts/test_moa_preload.py` and `scripts/test_moa_preload.cpp` cover selection and read triggers without disc data.

At mission entry the player and offline helper select at most two candidates.
Position 1 is shared. Position 3 is for the pilot and position 8 is for campaign
missions, counting from zero. Only keys that belong to the destination may build.
US 1.0 has 30 two-module schedules including the pilot and 18 single-module
schedules. The US 1.1 pilot uses the same two keys from its own verified input.
The earlier preview built every matching key on that list, up to 12 at once.

The compiler keeps all donor images for cross-image call discovery. The
`--prewarm-primaries` option filters segment views after building that index.
Missing primary keys fail validation. The offline tool skips interior searches
only on explicit primary builds with a selection. Older helpers still use the
general search. Two missing primaries can prepare objects concurrently. The
foreground build retains the original order and checks the final pairs. Full
setup and Build on load can reuse the matching output files.
Existing matching modules remain eligible for preparation under every policy.
For an empty-cache Quick comparison, use a separate profile with an empty
mission directory. Changing the policy on a populated profile measures
reuse. After a successful Combat focused pilot, Quick can open and run
the same matching native modules, including larger sets left by earlier versions. A zero build count alone says
nothing about the number of existing modules in use.
If the priority file is missing or unrecognized at launch, the player keeps
using existing images and interprets missing code. The compiler identity separates the new cache from old output.

The Linux live mission worker can compile later selected primary images in
separate temporary output folders while the first pass runs. Every worker
sees the complete capture. Only the foreground pass writes the normal
module pairs and verifies the full selection in compiler order. A shared
set of file locks limits simultaneous split-unit compilations. There is no
change to Clang optimization, CPS behavior or the module namespace.

The optional per-title store is
`<overlay cache>/SCUS-94182/.ac1-mission-objects-v1/`. It keeps up to
96 MiB of compiler objects after workers exit, including across restarts.
Keys include the active namespace, toolchain and runtime header identities,
flags, includes and exact generated unit. The loader checks the key and
object digest before reuse. For a different source ordinal it restores the
file symbol with the bundled `llvm-objcopy` or compiles the source normally.
The descriptor is private to these children. The title build lock covers
trimming. A missing private store or low space falls back to scratch. No
completed modules, captures, cards or states are candidates for trimming.
Quick, Full and ordinary unplanned builds do not start lookahead workers.

`AC1_FAST_MISSION_LOAD=0` disables the extra acceleration behind the
custom mission screen without changing the build policy. The fast
path requires the mapped original US disc, a testing or launch signal, a
completed data read, evidence of guest consumption, and Unity showing
that exact visit. A compiler may continue only for the same pending
mission. Entry still waits for its result and a rescan of published files.
A briefing, fallback, unrelated compiler, XA, movie, link,
netplay, self-check or fast-loading opt-out keeps normal mission pacing.
The existing runtime advances the SPU and sends its surplus samples to
the discard sink. The host pauses the playback device during this window
so queued PCM survives. Cancel and handoff restore it, reset pacing and
resynchronize audio. This path changes neither guest instructions nor
CD clocks. A manual fast-forward and the card loader keep their behavior.

The schedule holds 2,716 entries over 48 destinations. Request zero is
the single-player qualification test with 60 required pairs and two
conditional combat variants. The 47 mission lists include shared
dependencies for entry from an old save. Verified US 1.0 schedules suppress
startup capture replay and the periodic compiler, including in combat
and after state loads. Retain the ordinary interpreter for missing code.
Data read-ahead runs independently. Other revisions use their own paths.

The previous 2,712-row list is accepted by its own SHA-256 digest. Refresh
setup for the extra pilot and door sequence entries. During an acknowledged
loading screen the player can open existing mission libraries up to 64 MiB
per visit. Only the normal loader registers a module after validation.
The next visit releases unused references. Suppress speculative opens
during a briefing, an active compiler job or a frozen loader. If the
compiler finishes on the last tick, either on-load mode can spend up to 150 ms
opening the remaining libraries in small batches. The pass ends when it
stops making progress. Dependency outputs can outnumber the files shown
in the progress counter, which tracks the requested runtime code.

In either on-load mode, name confirmation can start pilot work behind the
briefing. The full screen waits for dismissal. It reports missing pairs
then requested sectors and holds control while the worker progresses.
The limits for a stalled build, stalled reader and display acknowledgement
are 120 s without a new required pair, 1.5 s and 250 ms respectively.
An expired mapped compiler job is stopped and joined before the player
returns to combat. Only the owning process group is eligible. Published
pairs are rescanned. The timer on the build screen uses elapsed real time.
A small amber corner spinner is
reserved for unplanned background builds. Cache checks and successful
completions are silent.

The read-ahead worker uses a private file handle sharing the mounted drive's
verified, immutable Undub patch. It uses the live archive offsets to locate
the start and end of each mission read. Voice and movie addresses use the
mounted layout. Unverified patched images stay on the normal drive path.

Repeat Easy Setup reuses a completed build. Passing an explicit mission
mode to managed setup refreshes that policy without regenerating the game.
Full setup records its verified digest in `ac1-missions-v3.full` on US 1.0
or `ac1-us11-pilot-v1.full` on US 1.1 beside the private compiler outputs.
A repeat verifies the disc, plan, configuration, tools, cache identity
and each of the 269 or 60 scheduled pairs. The US 1.1 Full pass uses the
same parallel preparation as the on-load pilot without dropping Full's
entry checks or changing the foreground compiler's output order. Missing,
altered or mismatched files take the normal compiler path. Runtime module
validation is unchanged. Only the offline Full selection can expand an
already valid primary pair. Check each selected library independently
even where a sibling has the same function. The update verifies both
library exports and ABI and requires the old entries, CRCs and ranges to
remain in order within the new manifest. It uses the normal capacity
limit, cache locks, transactional publication and recovery. Live builds
and supplemental modules retain the first valid pair. The mapped pass does not replay additive capture history.
Set `AC1_PRECACHE=0` to disable it for diagnosis. Other compiler selections,
unmapped discs and the AC1 v1.1 campaign keep the recorded workflow.
Verify the linker, execution descriptor, module set and repeat setup in a
clean offline build.

The capture store records actual game code bytes and execution metadata. Treat
it as copyrighted game-derived data: keep it local and do not include it in
public bug reports or shared packages.

Without that environment variable the usual launcher opens. Standalone saves are left in place. To test a Linux archive manually, run these commands from the extracted folder with a fresh data directory.

```bash
export RECOMPLAUNCHER=1 RECOMPLAUNCHER_DATA="$PWD/recompdata"
./ArmoredCoreLauncher --prepare --ac1="/path/to/Armored Core.cue"
./ArmoredCoreLauncher --title=armored-core
```

For Project Phantasma use `--acpp=...` and `--title=project-phantasma`. For Master of Arena use `--moa1=...` and `--moa2=...` together and launch with `--title=master-of-arena`.

### Keyboard profiles

The hub and individual launchers share `launcher.ini`. The [keyboard wizard](../docs/controls.md#change-your-bindings) edits `bind.*` for keyboard or `mouse_bind.*` for keyboard and mouse. On upgrade, existing custom bindings seed both layouts. The original preset and the overlapping WASD edit of that preset migrate to the new defaults.

The launcher writes the layout selected by `mouse_aim` to the game's `keybinds.ini` under `[player1]`. The controller fallback reads those same keys. Controller sources stay in `input.ini`. Shoulder duplication applies only to the controller.

### Unity presentation and mouse preferences

RecompLauncher writes the shared `settings.toml`. The following values apply to all three titles when launched through Unity.

| Key | Type and values |
| --- | --- |
| `video.frame_interpolation` | Boolean, consecutive-frame blending |
| `controller.mouse_aim` | Boolean, enables mouse movement during combat |
| `controller.mouse_aim_sensitivity` | Integer, 25–200 percent, default 100 |
| `controller.mouse_left_action` | Integer, default 7 (fire) |
| `controller.mouse_right_action` | Integer, default 5 (change weapon) |
| `controller.mouse_middle_action` | Integer, default 13 (Target Assist) |

Mouse action IDs are 0 Disabled, 1 Move forward, 2 Move backward, 3 Turn left, 4 Turn right, 5 Change weapon, 6 Boost, 7 Fire, 8 Energy blade, 9 Strafe left, 10 Look up, 11 Strafe right, 12 Look down and 13 Target Assist. Target Assist must be enabled separately. Mouse mode is optional and the pointer is available outside single-player combat. With `controller.mouse_aim` enabled, the in-game **Input** menu also shows **Mouse aim sensitivity (%)** in steps of 5. Accepted changes save to `[controller] mouse_aim_sensitivity` in `settings.toml`.

For [original movies](../docs/video.md#original-movie-scaling), Unity receives the decoded image, dimensions and selected filter together on Vulkan and OpenGL. In the enabled `image-filtering` feature in `runtime/features/state.toml`, set `smoothing = "smooth"` and choose `fmv_filtering` from `nearest`, `bilinear`, `sharp` or `bicubic`. The in-game Movies menu overrides the mode for the session. The Unity player log reports the decoded dimensions and filter number (0–3 in that order). Verify the active backend in `logs/unity-game.log` and look for `AC1 Unity FMV` in `logs/unity-player.log`.

Set PGXP and filtering in **Video**, enhanced audio in **Audio** and rewind in **System**. They read and write `runtime/features/state.toml`. The launcher migrates older enabled preferences and removes deprecated conflicting keys on save. Fast boot and HLE BIOS choices use the top-level `settings_format = 2`. Fresh preview profiles enable Lock to 30 FPS. The hub and title launchers share launcher.ini. RecompLauncher exposes --lock-30fps=on or --lock-30fps=off under Display. Direct play accepts AC1_LOCK_30FPS=1 or 0. A session change takes priority. The cap temporarily suppresses Unity frame blending and dynamic frame skipping without clearing either preference.

---

## Building the Project

### Prerequisites

Release packages include the Unity player and offline toolchains. Building the player from source requires the Unity editor and the matching platform modules. See the [Linux](../docs/building.md#linux) and [Windows](../docs/building.md#windows-from-linux) build instructions.

#### Linux (Arch Linux / Manjaro)
```bash
sudo pacman -S base-devel cmake ninja sdl3 freetype2 harfbuzz libpng zlib openssl curl vulkan-headers shaderc
```

#### Linux (Ubuntu / Debian 24.04+)
```bash
sudo apt-get update
sudo apt-get install build-essential cmake ninja-build libsdl3-dev libfreetype-dev libharfbuzz-dev libpng-dev zlib1g-dev libssl-dev libcurl4-openssl-dev libvulkan-dev glslc
```

### RetroAchievements

RetroAchievements support powered by RetroAchievements (retroachievements.org)

The game uses the [RetroAchievements component](https://github.com/elripalda/RecompAchievements/blob/main/docs/retroachievements.md) of Recomp Achievements. AC1Recomp identifies itself by name and version. It uses the original achievement set without modifications and sends requests directly to RetroAchievements. The client does not publish progress or credentials to RecompLauncher.

The main launcher stores one sign-in for all three games. Windows uses Credential Manager. Linux stores the username and login token in a user-only file at `$XDG_CONFIG_HOME/AC1Recomp/ra-token`, defaulting to `~/.config/AC1Recomp/ra-token`. Sign out from the Achievements tab to remove it. Never include that file in a bug report.

Casual mode uses the original disc's RetroAchievements hash and the first 2 MiB of PlayStation RAM plus the 1 KiB scratchpad, including when the 8 MiB enhancement is active. Keep the `.pst.ra` file with each save state to restore achievement progress. Older states and rewind reset in-progress counters. Windows uses WinHTTP and Linux builds need libcurl development files. Configure with `-DAC1_RETROACHIEVEMENTS=OFF` to omit the client.

### Compiling

Build and launch the optimized Linux version from the project root.

```bash
./scripts/build.sh linux
./scripts/launch.sh
```

The launcher and all three games build and run in `build/linux/`.

Local Linux builds and profile staging generate `overlay_toolchain/clang-sdk` from
the SHA-256 verified RetComM 1.0.14 archive in `.cache/appimage-tools/`.
The first download is about 795 MiB. Subsequent staging works offline.
To refresh only the C overlay compiler, run
`python3 scripts/linux_overlay_sdk.py build/linux/overlay_toolchain`.
It checks a shared-library build before replacing the SDK and records the
relative path `clang-sdk/bin/clang` in `compiler.txt`. The full setup SDK
still includes C++ and the tools needed to build games.
For Windows, cross-compile with `./scripts/build.sh windows` and run `scripts/launch.bat`
on Windows or `./scripts/Launcher-Wine.sh` on Linux. Both use `build/windows/`.
Running `./scripts/build.sh` with no argument builds both platforms.

Game-derived C, extracted boot executables, and disc assets are intentionally
not committed. On a fresh checkout the three executables are setup hosts: launch
the combined launcher, choose a title and legal disc image, and use
**Generate & rebuild**. The setup host writes the generated C under the local
`games/*/generated/` directory and rebuilds the full game. Generated files stay
ignored; only original runtime/UI code and project configuration are published.

Armored Core accepts USA v1.0 `SCUS-94182` (BIN SHA-1 `13ca2ba5279ddf6cef410bea1d2184d5afb1c284`) and USA v1.1 `SLUS-01323` (BIN SHA-1 `9b4c1b5115804e16df7d254128594017857f3653`). Setup keeps the selected disc intact and stages its identical executable under the original name for code generation. See the [disc hashes](https://titlescreen.org/release/rkamfg3v/armored-core) and [revision list](https://memoriacosmica.foroactivo.com/t112-revisiones-de-juegos).

The offline Armored Core runtime accelerates card reads and the Raven’s Nest loading sequence. Set `AC1_FAST_SAVE_LOAD=0` or turn off **Faster save loading** in RecompLauncher to compare with normal timing.

Armored Core: Master of Arena uses the USA `SLUS-01030` (Disc 1) and
`SLUS-01081` (Disc 2) profile; pick the disc in its launcher's Disc Selection.

Project Phantasma uses the USA `SLUS-00670` profile. Keep your legally dumped
disc in the configured local disc path or select it in that title's launcher;
disc images are not included in the repository.

### Custom Soundtrack

The standalone launcher writes per-game music settings in `launcher.ini` and passes the selected game index and absolute INI path through `AC1_MUSIC` to its single-player child. The runtime matches stereo XA sectors by bank extent and channel. It streams replacement samples into the same 44.1 kHz stereo buffer before CD volume processing. It leaves original XA decoding active for fallback. Each slot can have a matching folder, such as `BGM01_03/`, with a nonrecursive pool. Manual assignments take priority, then the pool, then a top-level file or shuffle, then disc audio. Both Master of Arena discs share the same configuration. Live reload checks the folder, modification time and settings at roughly one-second intervals during playback. Normalization applies one constant gain based on the loudest quarter-second RMS in the first 12 seconds. Seamless mode trims short silent padding and overlaps up to 220 frames. The 0–5000 ms crossfade is bounded by available audio.

Raven's Nest and the garage use sequenced SPU instruments. The menu slot follows the XA banks at `BGM02_00` in AC1 and Project Phantasma and `BGM04_00` in Master of Arena. The mixer uses the voice tap to keep interface sounds audible. With **Include original tracks in rotation** enabled, automatic slots can return to the live game mix for a disc cycle or two minutes of menu music before the next selection.

F7 writes an optional `.pst.music` sidecar with a save fingerprint, relative filenames, decoded frame offsets, pending transition, fade and shuffle state. Missing or mismatched sidecars fall back to the XA sector offset. This leaves guest serialization and fast-forward behavior unchanged. Keep the tracks and playback settings identical for sample-accurate restoration. This applies to file saves, not rewind snapshots.

The static `ac-music` target uses [miniaudio 0.11.23](https://github.com/mackron/miniaudio/tree/0.11.23) and [stb_vorbis](https://github.com/nothings/stb/blob/f58f558c120e9b32c217290b80bad1a0729fbb2c/stb_vorbis.c) from `psxrecomp/third_party/music`. License notices are embedded in both sources. No external player or codec installation is required. For a decoder regression check link `scripts/test_soundtrack.cpp` with `libac-music.a` and pass the scratch folder described in the test header. Link `scripts/test_music_pools.cpp` the same way and pass an empty temporary folder to test pools, transitions, live reload and state restoration.

### Live Undub

The standalone launcher stores a per-title switch in `launcher.ini`. Import runs `scripts/undub.py PATCH DESTINATION` using bundled Python. It accepts only four pinned v1.1-beta Xdelta files and indexes VCDIFF instructions without reading the original image. Each local `runtime/undub/*.acu` contains a little-endian ACU1 header, target length, span count, pairs of target starts and source offsets, then literal bytes. Bit 31 selects literal offsets. Keep these files private.

On launch, `AC1_UNDUB` points the single-player drive to this directory. Each mount checks the original sector count and SHA-256 of the first 128 sectors, then verifies the entire index against a pinned digest. This supplements full setup verification. Incompatible, prepatched or missing inputs leave the mounted image unchanged. Look for `Undub active` or `Undub skipped` in the log. Restart after toggling. For regression testing, link `scripts/test_undub.cpp` with the runtime ISO reader, cue sheet, SHA-256 and libchdr. Set `AC1_UNDUB` and pass the clean image followed by an independently patched raw BIN to compare every sector.

The standalone launcher checks AC1 against the sector count and SHA-256 of the leading 128 raw sectors via ISOReader. It recognizes original, rerelease and prepatched media including CHD. Both original US revisions use the same verified ac.acu. With Undub enabled the launcher blocks Play on an unrecognized image or a missing index for a clean disc. The per-game setup wizard still verifies the full track.

On US v1.0 the drive regenerates missing XA checksums before applying COPY instructions and redirects three dictionary ranges used by FDAT.T. It keeps the original disc identity, boot files, menu graphics and credits. AC1 Undub shifts movie sectors by 855. Custom FMVs look for a matching filename first and fall back to the clean disc number. Standalone Xdelta still requires v1.1. No second disc or precomputed game data is distributed.

For a v1.0 regression check, pass the clean original and an independently patched v1.1 BIN to `scripts/test_undub.cpp` with `--ac10` as the last argument. The test compares shared sectors directly and checks the complete virtual disc digest, including revision-specific sectors.

Wine 11.23 can hang in a MountPointManager request when its bundled Python opens python313.zip on ntfs3. On that filesystem Launcher-Wine.sh disables mountmgr.sys for the dedicated prefix at launch. The script leaves custom prefixes and explicit overrides alone. Native Windows needs no wrapper.

The index format is identical on Linux and Windows. If Wine stalls starting its embedded Python, use native Linux Python from the project root with `python3 scripts/undub.py "/path/to/patch.xdelta" build/windows/undub`. In a Windows setup package use `runtime/undub` under the extracted directory. The launcher lists imported discs automatically.

### XA voice playback

On verified live or prepatched images the drive recognizes the CPU and TALK voice file ranges. When a command interrupts speech it preserves unplayed samples, follows the same file and channel at 16-sector intervals and decodes up to EOF. The host mixes those samples outside the guest CD queue. It leaves music, movies, guest timing and capture RAM alone. A subsequent voice takes priority. A scene skip can let the previous line continue briefly. Continuations are cleared on state restore.

Compile `scripts/test_undub_audio.c` and `scripts/test_undub_mix.c` separately with `cc -O2 -ffunction-sections -fdata-sections -Ipsxrecomp/runtime/include -Wl,--gc-sections`. Run the mixer test without arguments. Pass the decoder test a private patched BIN, first voice sector and exclusive limit. Use `43596 72764` for AC1, `43760 75072` for Project Phantasma and `105648 133104` for each Master of Arena disc. The test interrupts every line halfway through and compares remaining PCM samples with uninterrupted decoding.

### Prepatched UNDUB images

Setup checks swosho’s v1.1-beta output against the same list for raw images and decompressed CHD tracks. These CRC32 values refer to raw 2,352-byte sectors. The boot executables are unchanged. Keep the original and patched discs separate. Re-run Easy Setup with the new selection to change an installed copy.

| US patch base | Patched track CRC32 |
| --- | --- |
| Armored Core v1.1 | `37F01718` |
| Project Phantasma | `E5FAFE9C` |
| Master of Arena disc 1 | `221BA210` |
| Master of Arena disc 2 | `3462CB30` |

### Creating an End-User Release Package

Use `scripts/build_release.sh` for the Linux runtime tarball or
`scripts/build_windows.sh` for the Windows ZIP. Windows users can also run
`scripts/build_windows.bat` from a MinGW environment with Bash.
Both scripts force first-run setup hosts, even if you already generated game C. Before packaging, build and index the matching Unity player using the [Linux](../docs/building.md#linux) or [Windows](../docs/building.md#windows-from-linux) instructions.
Windows uses `build/windows-setup`. Linux release builds require Docker, Git,
Python 3, Vulkan headers and `glslc` on the build machine. Use
`scripts/build_linux_packages.sh` to produce both Linux packages in one build.
To retest a version without overwriting earlier packages, set
`AC1RECOMP_DIST_DIR` to a fresh directory, such as `dist/jammy-test`.
The Linux scripts export setup sources into a fresh directory under your
cache and compile all hosts, SDL3 and the emitters in Ubuntu 22.04. The
optional work directory argument selects the parent of this temporary
directory. Local development builds stay in `build/linux`.
Extract the whole archive into a writable directory, select your own disc
and choose **Generate & rebuild**.

| Package | Build tools for players |
| --- | --- |
| Windows ZIP | Keep `runtime/toolchain/` in the extracted folder. It contains Clang, LLD, CMake, Ninja, Python, SDL3, zlib and MinGW OpenGL headers and libraries. |
| Linux AppImage | Run the image directly. Allow about 900 MiB for the cached compiler in addition to the game build. |
| Linux tar.gz | Keep `runtime/toolchain/` beside the setup hosts. No system compiler is needed. |

Packaging fetches the Windows and Linux packs from RetComM version 1.0.14 and verifies each SHA-256 digest. Build hosts cache them in `.cache/windows-tools/` and `.cache/appimage-tools/`. RecompLauncher reads the bundled tools in place, outside the save backup. The separate `overlay_toolchain/` supplies runtime overlay support.

For Windows troubleshooting, run `runtime\AC1.exe --setup-selfcheck` from the extracted folder. A fresh install can report `sources_missing: true` until you generate the game. Look for `"toolchain_ready": true`. In RecompLauncher, check `logs/setup.log` in the data folder if generation stops. Version 0.2.6 fixes redirected Unicode output and a Clang compilation error in RetroAchievements save-state handling.

Use `./scripts/build.sh` for private playable builds. Keep those folders off GitHub.

GitHub Actions checks the tracked tree, build graph, setup hosts and archives.
To publish from a previously private checkout with game data in its history,
use `python3 scripts/setup_release.py export ../AC1Recomp-public` to make a
new source directory without Git history. Review it before publishing. Release archives and their
SHA-256 checksums go in `dist/`.

Run `scripts/build_clean.sh --dry-run` to preview removable work directories.
The default clean keeps the playable builds and finished releases.

**Warning** — `scripts/build_clean.sh --all` permanently deletes every
untracked and ignored file in this checkout, including local source files,
saves, settings, discs, generated game code, speed checkpoints, builds and
releases. Preview with `scripts/build_clean.sh --all --dry-run` and back up
anything you want to keep outside the checkout before running it.

This uses `git clean -fdx`. Git keeps the repository metadata, tracked files
and their edits, staged files and nested Git repositories. Other worktrees
are unaffected.

Release builders need Vulkan C headers and `glslc` on PATH. Set `VULKAN_SDK` if the headers are outside the system or MinGW prefix. Setup packages include the headers and compiled shaders so players can build the Vulkan renderer offline. Vulkan is the recommended renderer and requires a compatible graphics driver.

For the Linux first-run setup image run `scripts/build_appimage.sh`.

The AppImage is written to `dist/AC1Recomp-<version>-x86_64.AppImage`.
It is a first-run setup build: the complete source/SDK is embedded, but generated
game C and disc content are not. On first launch, select a legal disc and use
**Generate & rebuild**; the rebuilt executables are retained for later launches.

### Standalone Linux previews

Build a preview with `scripts/build_linux_packages.sh preview`. The destination defaults to `dist/preview/`. Keep the previous artifact available while packaging by setting `AC1RECOMP_DIST_DIR` to an empty staging directory first. The preview command builds the AppImage and update metadata only. The `appimage` and `both` commands also identify an output directory named `preview` automatically. In a private staging directory with another name, pass `AC1RECOMP_PREVIEW=1` to the builder. The build flag travels with the image after a rename.

A standalone preview uses `${XDG_CONFIG_HOME:-~/.config}/ACRecomp/project-preview/source`. It records the version, project hash and toolchain hash. Reopening that build keeps its generated game and local cache. Opening a different preview replaces the managed source, generated code, old build products and settings. The installer prepares a fresh copy before removing the old one, so leave room for one temporary copy of the setup files. If the previous preview is running, close it before changing builds.

The neighboring `preview-data/` folder holds shared saves, memory cards, Undub patches, replacement media and user dumps. The setup step carries local disc images and track files forward, omitting extracted boot executables. Shared toolchains and compiled overlays keep their existing cache paths. The switch never scans other versions for projects to remove. A regular release keeps its versioned path and RecompLauncher continues to use its managed data root. The 08eb5e1e AppImage predates this policy.

To validate a later build, use the synthetic cases in `scripts/test_appimage_preview.py` and a disposable XDG configuration. Check that a second start reuses the existing output. Switch between two preview builds and verify the same path, fresh generated files, unchanged cards and separate stable install.

### AppImage update files

The AppImage contains AppStream metadata and a pinned AppImageUpdate command-line
tool. Normal startup does not check for updates. To check manually, run the
AppImage with `--check-for-update` (0 means current, 1 means an update is
available). Use `--update` to download a separate copy, leaving the old image
in place. Use `--appimage-updateinformation` to inspect the embedded release
pattern offline. External AppImageUpdate clients can use the same metadata.

For a release, upload both `AC1Recomp-<version>-x86_64.AppImage` and its matching
`.AppImage.zsync` under their generated names. Include both in SHA256SUMS.
The main 0.4.2 AppImage looks for updates on the [AC1Recomp releases page](https://github.com/NeonLightning/AC1Recomp/releases). Users of the Unity test repository should download this image once to change feeds.
A missing index causes update lookup to fail. Existing images without update
metadata need a one-time manual download. The package is unsigned.

The catalog date defaults to the UTC build date. Set `AC1_RELEASE_DATE` to
`YYYY-MM-DD` for a rebuild of a dated release. Validate the extracted
`usr/share/metainfo/io.github.neonlightning.ac1recomp.appdata.xml` with
`appstreamcli validate --no-net` and check the desktop file with
`desktop-file-validate`.

### Offline setup tools

The Linux builds verify the SHA-256 of RetComM cmake-clang-v1 1.0.14
and include Clang, LLD, CMake, Ninja, Python, SDL3, zlib and a Linux sysroot
with OpenGL and curl development files. The AppImage extracts these tools to
`${XDG_CACHE_HOME:-~/.cache}/ACRecomp/toolchain-<hash>` on first use.
The tarball uses the compiler in place in `runtime/toolchain/`. Both formats work without a system compiler or development packages.
All three packages include the pinned libwebp source archive in the setup index.

Both Linux package builds run `scripts/test_appimage_jammy.sh` automatically.
Ubuntu 22.04 x86-64 is the Linux compatibility baseline. In line with the
[AppImage best practices](https://docs.appimage.org/reference/best-practices.html),
the test checks shared library paths and glibc and libstdc++ requirements
in a separate runtime container. It starts the launcher without networking
and verifies that the AppImage tools run after relocation. To repeat it, run
`scripts/test_appimage_jammy.sh dist/AC1Recomp-$(cat VERSION)-x86_64.AppImage`
with the `ac1-jammy-runtime` Docker image available. For the tarball, pass the .tar.gz path instead.

Install `squashfs-tools` to verify the archive permissions. Before publishing, test the finished AppImage and tarball with a private US Armored Core
disc. The test uses Bubblewrap on the build machine to disable networking
and hide host development tools and headers. It checks all three setup hosts,
builds AC1 and checks which compiler, Ninja, sysroot and OpenGL library were
used. The temporary build is removed on exit.

```sh
scripts/test_appimage_offline.sh dist/AC1Recomp-$(cat VERSION)-x86_64.AppImage "/path/to/Armored Core.chd"
scripts/test_appimage_offline.sh dist/armored-core-recomp-$(cat VERSION)-linux-x64.tar.gz "/path/to/Armored Core.chd"
```

To test a full offline build on the Ubuntu 22.04 baseline, use the same runtime image and a fresh private output directory per package. The container has networking disabled. Only the package, selected disc files and new output directory are mounted. The test checks the bundled compiler, linker output, Ninja, OpenGL sysroot, Vulkan build flags and shared libraries. Keep the output private because it contains disc data and generated game code. Test first boot separately with an available GPU.

```sh
scripts/test_cleanroom_build.sh dist/AC1Recomp-$(cat VERSION)-x86_64.AppImage "/path/to/Armored Core.cue" "$HOME/.cache/ac1-appimage-test"
scripts/test_cleanroom_build.sh dist/armored-core-recomp-$(cat VERSION)-linux-x64.tar.gz "/path/to/Armored Core.cue" "$HOME/.cache/ac1-tar-test"
```

Standalone release game data lives below
`${XDG_CONFIG_HOME:-~/.config}/ACRecomp/project-<version>-<build-id>/source`:

- `runtime/games/<title>/generated/` — locally generated recompilation C
- `runtime/games/<title>/disc/` — selected or copied disc inputs
- `runtime/games/<title>/settings.toml` — per-title launcher settings
- `runtime/settings.toml`, `runtime/config.ini`, `runtime/keybinds.ini`, `runtime/input.ini` — active settings
- `runtime/cache/`, `runtime/build-release/` — local cache and rebuilt binaries
- `saves/`, `mods/`, `replacements/` — player data, local add-ons and replacement media

Old AppImage sidecar/settings data outside this tree is intentionally ignored.
The AppImage downloads the pinned packaging tools during creation and caches
them under `${XDG_CACHE_HOME:-~/.cache}/recomp-appimage-tools`. The bundled
OpenBIOS image and license are included; a retail PS1 BIOS dump is not included.

---

## Launcher Configuration

Select a game in the main launcher. **Game** manages disc setup. **Video**, **Audio**, **Controls**, **Cheats** and **System** manage presentation, input and gameplay. See the [player guide](../README.md#launcher-settings) for graphics options and the [in-game menu](../docs/controls.md#in-game-menu) for changes during play.

In each title's launcher, **System → Invalidate Build Cache** deletes generated game C and compiled overlay caches, then starts **Generate & rebuild** when the disc and build tools are ready. The main launcher's **System** tab offers the same action for the selected title and opens that title's setup. This applies to Armored Core, Project Phantasma and Master of Arena. Disc images, saves, settings and the portable compiler are preserved.

**Vulkan** is recommended. Unity presents bezel artwork with both Vulkan and OpenGL. See the [artwork guide](../UI_ASSETS.md#bezel-artwork) for supported image formats and presets.

Use **Cheats** to choose effects for the selected game. **Controls → Scheme** applies Target Assist across titles. Both disable achievement unlocks for the session. The main launcher and individual launchers save the same settings.

Development builds store feature selections in `build/linux/features/state.toml` or `build/windows/features/state.toml`. Extracted packages use `runtime/features/state.toml` beside `runtime/features/bundled/`. If you move an installation, reselect any custom artwork or texture paths.

## Testing cheats

The standalone launcher passes the selected game's flags to its single-player process. The runtime checks the title and mounted US disc serial and skips achievement sign-in when a cheat is active. Target Assist also suspends achievements for the session, independently of the cheat master switch. A checked master switch with no effects selected leaves achievements available when Target Assist is off.

Run the isolated logic tests from the project root.

```bash
c++ -std=c++17 scripts/test_cheats.cpp -o /tmp/ac1-test-cheats
/tmp/ac1-test-cheats
```

The profiles use data offsets from the US [Armored Core](https://etherealgames.com/ps1/a/armored-core/gameshark-codes/), [Project Phantasma](https://almarsguides.com/retro/walkthroughs/ps1/games/armoredcoreprojectphantasma/codebreaker/) and [Master of Arena 1.0](https://almarsguides.com/retro/walkthroughs/PS1/Games/ArmoredCoreMasterOfArena/CodeBreaker/Version1.0/) code lists. The Master of Arena 1.1 offsets differ. Only use the US discs supported by this project.

### Master of Arena inventory and save compatibility

The Unlock parts change applies in the running game after a card or checkpoint load while the cheat is enabled. The inventory is shared by the two Master of Arena profiles. Clear the three reserved entries at ownership offsets 52, 82 and 123 in the in-memory inventory. Never grant those positions. The valid optional range starts at 124 and includes 136. Refill zero quantities only. A larger count on a valid item stays intact. The disabled option does not sanitize a save, and activating it will grant the other valid items too.

The state header, game identity, disc naming, memory card format and migration behavior are unchanged. A player can return to a checkpoint before opening the frozen preview and save the corrected inventory to another slot. A snapshot captured in the middle of the stalled allocation is outside this check. See scripts/test_cheats.cpp and scripts/SCAN_METHOD.md for isolated verification.

### Vulkan work command buffer ownership

One queue services work and presentation. Retain the primary work command buffers in a host array and select the next unused handle with the submission count. A pending handle cannot be recorded again until its queue completes and the whole work pool resets successfully. The [Vulkan pool reset contract](https://docs.vulkan.org/refpages/latest/refpages/source/vkResetCommandPool.html) leaves allocated handles in the initial state. Discarding a handle after submission and allocating a fresh one each interval made the next reset process more handles every time.

Grow the array by eight handles on demand. Keep the existing scanout thresholds, including the staged Unity limit. The pool owns the Vulkan handles until destruction. Teardown also releases the host array and clears the cursor. This change does not change shader, disc, checkpoint or cache identities.

Run `python3 scripts/test_vk_work_buffers.py` with a C compiler and Vulkan headers. It exercises the real work functions from the base and staged renderer with mock queue calls. Compare a fixed, rotating Garage model over an extended paced run with no menu keys. Include compiler-busy samples, frame intervals and process memory in the comparison. A short launch can hide growth over time.

## Mission cache and startup checks

See the [setup guide](../docs/setup.md#mission-cache) for the player options. Build the Unity player again after changing the opening UI. Check the packaged player log on a normal boot. A measured opening has one repaint between the start and the first logo or movie. A direct restore skips the opening.

For Master of Arena, setup validates Disc 1 and prepares code shared by both discs. Each mount separately verifies the current disc and selects the matching original or Undub sector plan. On Windows, verify `.dll` and `.ranges` pairs in the `gcc/win-x64` cache. Remove one pair from a disposable test copy and check the loading screen, worker exit and cache rescan before entering combat. Run `python3 -B scripts/test_moa_preload.py` and compile `scripts/test_moa_preload.cpp` with C++17 to check the setup and runtime plans.

For a live check, set `AC1_PRECACHE_STATS=1` and enter a mission or arena through the game menus. Check the mounted serial, layout and request, then compare queued sectors against actual hits and misses. A state restored inside the fight skips the loading transition. Keep that check separate from an ordinary launch.
