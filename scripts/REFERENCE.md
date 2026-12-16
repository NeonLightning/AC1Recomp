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

Choose a title and supply your own US CHD, CUE with its BIN, or raw BIN. Master of Arena needs both discs in order. Setup verifies the data track and builds each selected title locally. Linux needs the native build tools below. Windows may download a compiler. Leave the original disc images available for future setup requests.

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

Armored Core uses the USA `SCUS-94182` disc.

Armored Core: Master of Arena uses the USA `SLUS-01030` (Disc 1) and
`SLUS-01081` (Disc 2) profile; pick the disc in its launcher's Disc Selection.

Project Phantasma uses the USA `SLUS-00670` profile. Keep your legally dumped
disc in the configured local disc path or select it in that title's launcher;
disc images are not included in the repository.

### Creating an End-User Release Package

Use `scripts/build_release.sh` for the Linux runtime tarball or
`scripts/build_windows.sh` for the Windows ZIP. Windows users can also run
`scripts/build_windows.bat` from a MinGW environment with Bash.
Both scripts force first-run setup hosts, even if you already generated game C.
Windows uses `build/windows-setup` and Linux uses `build/appimage-setup`.
The first argument optionally overrides the compiler work directory.
Extract the whole archive into a writable directory, select your own disc
and choose **Generate & rebuild**. Setup may download a compiler.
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

For the Linux first-run setup image run `scripts/build_appimage.sh`.

The AppImage is written to `dist/armored-core-recomp-<version>-linux-x64-setup.AppImage`.
It is a first-run setup build: the complete source/SDK is embedded, but generated
game C and disc content are not. On first launch, select a legal disc and use
**Generate & rebuild**; the rebuilt executables are retained for later launches.

All writable state is structured below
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

In **Mods**, the checkbox enables a feature and the name opens its options. **Video** and **Mods** edit the same resolution and CRT settings. Hover over a control for help. Use **Sync settings to games** to save changes before launching. **Link VS** also saves the selected mods before starting a session.

Source builds store mod selections in `build/linux/mods/state.toml` or `build/windows/mods/state.toml`. Extracted setup packages use `runtime/build-release/mods/state.toml`. If you move an installation, select any artwork or texture folders again to update their paths.
