# Installing AC1Recomp

[AC1Recomp](../README.md) · [Releases](https://github.com/NeonLightning/AC1Recomp/releases) · [Moving saves](saves.md)

## Choose a package

The AppImage includes the Unity player, compiler and build dependencies. You can run setup and play single-player offline with your own disc image. Setup extracts the included tools and compiles files locally. A missing compiler cache is restored from the image. Update checks and public IP lookup are optional. A saved RetroAchievements login reconnects automatically during eligible play. Sign out to stay offline.

Under **Assets**, choose a package by its filename ending. The AppImage’s `.zsync` file is update metadata.

| System | Filename ending | Start |
| --- | --- | --- |
| Windows x64 | `windows-x64.zip` | Extract everything to a short writable path such as `C:\AC1`. Open `ArmoredCoreLauncher.exe`. |
| Linux x86-64 | `.AppImage` | Allow the file to run as a program in its properties, then open it. |
| Linux x86-64 | `linux-x64.tar.gz` | Extract with `tar -xzf` to preserve hard links. Open `ArmoredCoreLauncher`. |
| Wine | Windows ZIP | From the extracted folder run `bash runtime/Launcher-Wine.sh`. |

**Windows testing** — We tested the Windows ZIP under Wine on Linux. We haven’t tested it on native Windows.

Keep `runtime/` beside the launcher and allow room for disc tracks, generated files and cache. For updates, [back up your saves](saves.md) and extract to a fresh folder. If your AppImage came from the Unity test repository, download the [main AC1Recomp AppImage](https://github.com/NeonLightning/AC1Recomp/releases) once to switch update feeds.

To verify the 0.4.3 AppImage, put its matching checksum beside the file and run `sha256sum -c AC1Recomp-0.4.3-x86_64.AppImage.sha256`. For a tarball, substitute its checksum filename. In PowerShell, run `Get-FileHash .\armored-core-recomp-0.4.3-windows-x64.zip -Algorithm SHA256` and compare the result with the supplied checksum. Adjust the version to match your download.

## Set up a game

Use a [supported US disc](../README.md#start-playing). Select the CUE for multi-track images and keep all tracks beside it. Raw ISOs need 2,352-byte sectors to preserve audio. Leave **System → General & Undub → BIOS image** empty to use the bundled OpenBIOS.

Select the title under **Game**, add its disc image and click **Set Up**. After verification, choose **Generate & rebuild**. The first build can take several minutes. Wait for it to finish, reopen the launcher and choose **Play**. Repeat for each game. Both AC1 revisions share the same executable.

For Master of Arena, keep both disc paths configured. At the disc prompt, press **Esc → Disc → Selected disc**, choose the requested disc, then **Insert disc and resume**.

## RecompLauncher

Choose a game, supply its disc images under **Easy Setup**, then press **Play**. All three titles share one `recompdata/` folder. Built-in options appear under **Video**, **Audio**, **Controls**, **System** and **Cheats**. **Use game settings** leaves the saved preference in effect.

For [GameBanana mods](https://gamebanana.com/games/26866), open **Settings → Plugins → Get Plugins** in the desktop app and install GameBanana. Use RecompLauncher's Mods page to install, update or remove downloads. If the catalog is unavailable, use **Open Mods Folder** and extract one mod per folder. For example, put `head.glb` beside `mods/installed/Solstice/manifest.toml`.

Select **Settings → Mods → Local Mods menu → Show before Play** to configure installed mods for your game. **Save & Play** applies the settings and starts the game. **Play directly** skips this window. Removing a mod keeps its settings for later.

### Standalone launcher

Select the game in the main launcher or open its individual launcher, then choose **Game → Local Mods**. Choose one of two installation methods.

- **GameBanana → Files → Install** downloads the ZIP you pick from the Armored Core hub. Check **View mod page** for compatibility first. Only files with a clean scan are available. Opening the launcher or Local Mods does not contact the store.
- **Install ZIP** works offline. Select a single mod such as `Solstice-1.0.0.zip`. If you downloaded the [example collection](https://github.com/NeonLightning/AC1Recomp/releases/download/0.4.3/AC1Recomp-0.4.3-mod-source.zip), unpack it first and pick a ZIP from `packages/`.

For [movie and texture packs](replacements.md), run setup once for games built with an older version. Keep original disc conversions local.

Installing adds files immediately. Review the mod's settings and choose **Save & Close**. **Cancel** or **Esc** discards unsaved edits and keeps installed files. To remove or replace a mod, move its folder out of `mods/installed/` before installing another copy. Save any edits before installing or refreshing.

For a manual install choose **Open Mods Folder**, extract one mod per folder and choose **Refresh**. The stable AppImage uses `~/.config/ACRecomp/project-0.4.3-<build>/source/mods/installed/`. If you tested the preview, use the original ZIPs or copy your mod folders from `~/.config/ACRecomp/preview-data/mods/installed/`. If you set `XDG_CONFIG_HOME`, use that folder in place of `~/.config`.

You can also open the same editor directly from a terminal in the launcher's folder.

| Package | Command |
| --- | --- |
| Linux tarball | `./ArmoredCoreLauncher --edit-local-mods armored-core` |
| Windows ZIP (PowerShell) | `.\ArmoredCoreLauncher.exe --edit-local-mods armored-core` |
| Linux AppImage | `./AC1Recomp-0.4.3-x86_64.AppImage --edit-local-mods armored-core` |

For the other games, replace `armored-core` with `project-phantasma` or `master-of-arena`. The examples archive contains **Hangar Clock**, the **Solstice** helmet and nine body and weapon packs. Extract only the ZIPs you want. A new sample is enabled by default. Your choices apply to all supported titles in that installation. To inspect the models offline, open `Solstice.html` in a browser. See [making HUD and model mods](modding.md).

**Upgrading from an earlier build**

Close the launcher and game. [Back up your saves](saves.md) and extract archives to a fresh folder. The stable AppImage keeps a separate project for each build. Use **Open Mods Folder** to find the active installation. Generate the player once for each title or rerun Easy Setup in RecompLauncher. You can then install or switch models by restarting the game.

## Folder layout

In the new layout, the launcher and three games sit beside `recomplauncher.json`. The same four folders organize extracted packages and writable game data.

| Folder | Contents |
| --- | --- |
| `runtime/` | Tools, generated games, settings, built-in features and imported Undub indexes |
| `saves/` | Shared memory cards and savestates |
| `mods/` | Installed HUD, model, movie and texture packs |
| `replacements/` | [Music and original captures](replacements.md) |

Start in a fresh folder. Copy saved progress and any personal media into their new locations. Import your Undub patches under **System → General & Undub**.

## Mission cache

On an upgrade, [back up your saves](saves.md) and run setup once per game. The first setup rebuilds the matching modules. Later runs reuse them.

In the Windows or Linux launcher, choose **Mission cache** before **Generate & rebuild**. **Combat focused** is the default. The custom loading screen tracks work for the current mission or arena. A first visit can take longer if a module is missing.

| Mode | When it prepares code |
| --- | --- |
| Combat focused | Prepares common combat and opening movie code during setup. Builds missing priority modules when the area loads. |
| Quick setup | Minimizes initial work and reuses existing code. |
| Build on load | Builds missing code as you enter a supported area. The first visit can take longer. |
| Full setup | Prepares the available list for the selected disc during setup. |

**Combat focused** prepares the following modules from verified US discs. Each Windows DLL or Linux shared library has a matching address range file. The platforms keep separate caches.

| Game | Shared combat modules | Opening modules |
| --- | ---: | ---: |
| Armored Core 1.0 | 9 | 2 |
| Armored Core 1.1 | 4 | 2 |
| Project Phantasma | 7 | 2 |
| Master of Arena | 8 | 7 |

Armored Core 1.1 has a verified schedule for the qualification test. Later missions use normal discovery. Master uses Disc 1 to build the common code. Both discs have their own read-ahead lists. **Quick setup** and **Build on load** still recognize the lists. A working cache can report zero new modules on a mission’s first load.

Keep the cache when switching modes. Rebuilding code and [moving saves](saves.md) are separate tasks.
