# AC1Recomp reference

See the [quick start](../README.md) for installation and multiplayer. Run build commands from the project root.

- [RecompLauncher](#recomplauncher)
- [Building the project](#building-the-project)
- [Creating release packages](#creating-an-end-user-release-package)
- [In-game overlay options](../README.md#in-game-overlay)
- [Launcher settings](#launcher-configuration)
- [RetroAchievements](#retroachievements)
- [Bezel images](../UI_ASSETS.md#bezel-artwork)

## RecompLauncher

RecompLauncher support starts with 0.2.2. The standalone launcher remains available.

Choose a title and supply your own US CHD, CUE with its BIN, or raw BIN/ISO. Master of Arena needs both discs in order. Setup verifies the data track and builds each selected title locally. The Linux tarball needs the native build tools below. Starting with 0.2.6 the AppImage and Windows ZIP include build tools. Windows setup and RecompLauncher share the portable compiler in `runtime/toolchain/`. Keep that folder in place for future builds. Setup retains the verified tracks for future builds. Keep your originals as a backup. A successful setup writes `games/prepared.json` in the data folder with the titles built for this SDK. Each game also has a separate completion marker.

RecompLauncher installs the bundled mods during setup. The **Bundled mods** settings pass optional launch arguments. The runtime applies them through its package manager. Use **Open Mods Folder** for local packages under `mods/packages`. The native RecompLauncher Mods tab requires a compatible Thunderstore or GameBanana listing.

RecompLauncher sets `RECOMPLAUNCHER_DATA` to the installation’s `recompdata` folder. The three games share `settings.toml`, `saves/` (memory cards and save states) and `mods/`. Look in `logs/setup.log` for build details. Disc copies and generated code live in `games/<title>/`. Build intermediates go in `cache/build/`. Back up `saves/` separately. Save states can require the same runtime profile that created them.

Without that environment variable the usual launcher opens. Standalone saves are left in place. To test a Linux archive manually, run these commands from the extracted folder with a fresh data directory.

```bash
export RECOMPLAUNCHER=1 RECOMPLAUNCHER_DATA="$PWD/recompdata"
./ArmoredCoreLauncher --prepare --ac1="/path/to/Armored Core.cue"
./ArmoredCoreLauncher --title=armored-core
```

For Project Phantasma use `--acpp=...` and `--title=project-phantasma`. For Master of Arena use `--moa1=...` and `--moa2=...` together and launch with `--title=master-of-arena`.

---

## Building the Project

### Prerequisites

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

The standalone launcher stores a per-title switch in `launcher.ini`. Import runs `scripts/undub.py PATCH DESTINATION` using bundled Python. It accepts only four pinned v1.1-beta Xdelta files and indexes VCDIFF instructions without reading the original image. Each local `mods/undub/*.acu` contains a little-endian ACU1 header, target length, span count, pairs of target starts and source offsets, then literal bytes. Bit 31 selects literal offsets. Keep these files private.

On launch, `AC1_UNDUB` points the single-player drive to this directory. Each mount checks the original sector count and SHA-256 of the first 128 sectors, then verifies the entire index against a pinned digest. This supplements full setup verification. Incompatible, prepatched or missing inputs leave the mounted image unchanged. Look for `Undub active` or `Undub skipped` in the log. Restart after toggling. For regression testing, link `scripts/test_undub.cpp` with the runtime ISO reader, cue sheet, SHA-256 and libchdr. Set `AC1_UNDUB` and pass the clean image followed by an independently patched raw BIN to compare every sector.

The standalone launcher checks AC1 against the sector count and SHA-256 of the leading 128 raw sectors via ISOReader. It recognizes original, rerelease and prepatched media including CHD. Both original US revisions use the same verified ac.acu. With Undub enabled the launcher blocks Play on an unrecognized image or a missing index for a clean disc. The per-game setup wizard still verifies the full track.

On US v1.0 the drive regenerates missing XA checksums before applying COPY instructions and redirects three dictionary ranges used by FDAT.T. It keeps the original disc identity, boot files, menu graphics and credits. AC1 Undub shifts movie sectors by 855. Custom FMVs look for a matching filename first and fall back to the clean disc number. Standalone Xdelta still requires v1.1. No second disc or precomputed game data is distributed.

For a v1.0 regression check, pass the clean original and an independently patched v1.1 BIN to `scripts/test_undub.cpp` with `--ac10` as the last argument. The test compares shared sectors directly and checks the complete virtual disc digest, including revision-specific sectors.

Wine 11.23 can hang in a MountPointManager request when its bundled Python opens python313.zip on ntfs3. On that filesystem Launcher-Wine.sh disables mountmgr.sys for the dedicated prefix at launch. The script leaves custom prefixes and explicit overrides alone. Native Windows needs no wrapper.

The index format is identical on Linux and Windows. If Wine stalls starting its embedded Python, use native Linux Python from the project root with `python3 scripts/undub.py "/path/to/patch.xdelta" build/windows/mods/undub`. In a Windows setup package use `runtime/mods/undub` under the extracted directory. The launcher lists imported discs automatically.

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
Both scripts force first-run setup hosts, even if you already generated game C.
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
| Linux tar.gz | Install the [Linux prerequisites](#prerequisites) before setup. |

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

Release builders need Vulkan C headers and `glslc` on PATH. Set `VULKAN_SDK` if the headers are outside the system or MinGW prefix. Setup packages include the headers and compiled shaders so players can build the Vulkan renderer offline. Playing with Vulkan requires a compatible graphics driver.

For the Linux first-run setup image run `scripts/build_appimage.sh`.

The AppImage is written to `dist/AC1Recomp-<version>-x86_64.AppImage`.
It is a first-run setup build: the complete source/SDK is embedded, but generated
game C and disc content are not. On first launch, select a legal disc and use
**Generate & rebuild**; the rebuilt executables are retained for later launches.

### AppImage update files

The AppImage contains AppStream metadata and a pinned AppImageUpdate command-line
tool. Normal startup does not check for updates. To check manually, run the
AppImage with `--check-for-update` (0 means current, 1 means an update is
available). Use `--update` to download a separate copy, leaving the old image
in place. Use `--appimage-updateinformation` to inspect the embedded release
pattern offline. External AppImageUpdate clients can use the same metadata.

For a release, upload both `AC1Recomp-<version>-x86_64.AppImage` and its matching
`.AppImage.zsync` under their generated names. Include both in SHA256SUMS.
The updater searches the latest stable NeonLightning/AC1Recomp release.
A missing index causes update lookup to fail. Existing images without update
metadata need a one-time manual download. The package is unsigned.

The catalog date defaults to the UTC build date. Set `AC1_RELEASE_DATE` to
`YYYY-MM-DD` for a rebuild of a dated release. Validate the extracted
`usr/share/metainfo/io.github.neonlightning.ac1recomp.appdata.xml` with
`appstreamcli validate --no-net` and check the desktop file with
`desktop-file-validate`.

### Offline setup tools

The AppImage build verifies the SHA-256 of RetComM cmake-clang-v1 1.0.14
and includes Clang, LLD, CMake, Ninja, Python, SDL3, zlib and a Linux sysroot
with OpenGL and curl development files. Both launchers unpack these tools to
`${XDG_CACHE_HOME:-~/.cache}/ACRecomp/toolchain-<hash>` on first use.
No system compiler or development packages are required for this AppImage.
All three packages include the pinned libwebp source archive in the setup index. The Linux tarball still requires the host build dependencies.

Both Linux package builds run `scripts/test_appimage_jammy.sh` automatically.
Ubuntu 22.04 x86-64 is the Linux compatibility baseline. In line with the
[AppImage best practices](https://docs.appimage.org/reference/best-practices.html),
the test checks shared library paths and glibc and libstdc++ requirements
in a separate runtime container. It starts the launcher without networking
and verifies that the AppImage tools run after relocation. To repeat it, run
`scripts/test_appimage_jammy.sh dist/AC1Recomp-$(cat VERSION)-x86_64.AppImage`
with the `ac1-jammy-runtime` Docker image available. For the tarball, pass the .tar.gz path instead.

Install `squashfs-tools` to verify the archive permissions. Before publishing, test the finished AppImage with a private US Armored Core
disc. The test uses Bubblewrap on the build machine to disable networking
and hide host development tools and headers. It checks all three setup hosts,
builds AC1 and checks which compiler, Ninja, sysroot and OpenGL library were
used. The temporary build is removed on exit.

```sh
scripts/test_appimage_offline.sh dist/AC1Recomp-$(cat VERSION)-x86_64.AppImage "/path/to/Armored Core.chd"
```

Standalone game data lives below
`${XDG_CONFIG_HOME:-~/.config}/ACRecomp/project-<version>-<build-id>/source`:

- `games/<title>/generated/` — locally generated recompilation C
- `games/<title>/disc/` — selected/copied disc inputs
- `games/<title>/settings.toml` — per-title launcher settings
- `settings.toml`, `config.ini`, `keybinds.ini`, `input.ini` — active runtime settings
- `saves/`, `cache/`, and `build-release/` — saves, overlays, and rebuilt binaries

Old AppImage sidecar/settings data outside this tree is intentionally ignored.
The AppImage downloads the pinned packaging tools during creation and caches
them under `${XDG_CACHE_HOME:-~/.cache}/recomp-appimage-tools`. The bundled
OpenBIOS image and license are included; a retail PS1 BIOS dump is not included.

---

## Launcher Configuration

Select a game in the main launcher. **Game** manages disc setup. **Video**, **Audio**, **Controls** and **System** manage playback, input and saves. See the [player guide](../README.md#configuring-mods) for graphics options and the [in-game menu](../README.md#in-game-overlay) for changes during play.

In **Mods**, the checkbox enables a feature and the name opens its options. The **Cheats** entry is specific to the selected game and stored in `launcher.ini`. **Video** and **Mods** edit the same resolution and CRT settings. Hover over a control for help. Use **Sync settings to games** to save changes before launching. **Link VS** also saves the selected mods before starting a session.

Source builds store mod selections in `build/linux/mods/state.toml` or `build/windows/mods/state.toml`. Extracted setup packages use `runtime/build-release/mods/state.toml`. If you move an installation, select any artwork or texture folders again to update their paths.

## Testing the cheats mod

Cheats are experimental. The standalone launcher passes the selected game's flags to its single-player process. The runtime checks the title and mounted US disc serial and skips achievement sign-in when a cheat is active. A checked master switch with no effects selected leaves achievements available.

Run the isolated logic tests from the project root.

```bash
c++ -std=c++17 scripts/test_cheats.cpp -o /tmp/ac1-test-cheats
/tmp/ac1-test-cheats
```

The profiles use data offsets from the US [Armored Core](https://etherealgames.com/ps1/a/armored-core/gameshark-codes/), [Project Phantasma](https://almarsguides.com/retro/walkthroughs/ps1/games/armoredcoreprojectphantasma/codebreaker/) and [Master of Arena 1.0](https://almarsguides.com/retro/walkthroughs/PS1/Games/ArmoredCoreMasterOfArena/CodeBreaker/Version1.0/) code lists. The Master of Arena 1.1 offsets differ. Only use the US discs supported by this project.
