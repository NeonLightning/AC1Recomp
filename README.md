# AC1Recomp

Play **Armored Core**, **Project Phantasma** and **Master of Arena** on Windows or Linux with widescreen combat, remappable controls and shared memory cards.

AC1Recomp recompiles each game on your computer from your own US PlayStation disc image. The download includes the launcher, Unity player, OpenBIOS and offline compiler. You can set up and play without installing the Unity Editor or a separate compiler. Disc images and generated game code stay on your machine.

[Download 0.4.6](https://github.com/NeonLightning/AC1Recomp/releases/tag/0.4.6) · [Installation](docs/setup.md) · [Import saves](docs/saves.md) · [Troubleshooting](docs/troubleshooting.md)

<a href="https://recomplauncher.com/"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

## What’s new in 0.4.6

- **Window/Output** controls how sharp the menus and HUD look. Set it to your display size and tune the 3D resolution separately. [Video settings](docs/video.md)
- **Local Mods** lets you move a pack up or down. The highest enabled pack wins each shared item. You can layer a small override over a larger pack.
- **Link VS** now supports Project Phantasma and both Master of Arena discs, alongside both revisions of Armored Core.
- Try [Night Shift for Master of Arena](docs/replacements.md#night-shift-for-master-of-arena), [Enhanced UI for each game](docs/replacements.md#enhanced-ui) or [Johnny 5](https://github.com/NeonLightning/AC1Recomp/releases/download/0.4.6/JohnnyFive-1.0.1.zip) in single-player combat.

[Back up your saves](docs/saves.md) before upgrading. Run **Set Up** once per game to refresh its runtime. Existing Hangar Clock and Solstice mods still work.

## What you can do

- **Play in widescreen.** The radar, AP, energy and weapon displays sit near the screen edges while the reticle stays centered. Adjust camera distance in either revision of the first game.
- **Sharpen the picture.** Raise internal resolution up to 12×, use PGXP to steady geometry and apply mipmaps to distant surfaces while keeping the menus and HUD sharp.
- **Choose your controls.** Use a gamepad, keyboard or mouse aiming. Map each layout in the launcher and open the same settings in combat.
- **Pick up where you left off.** Share memory cards across the trilogy, keep separate savestate slots and use fast-forward or rewind in single player.
- **Customize the games.** Play with Japanese voices, load HD texture packs or replace movies and music. Both Vulkan and OpenGL support replacements.

## Choose a download

Open **Assets** on the [releases page](https://github.com/NeonLightning/AC1Recomp/releases). Pick one package for all three games.

| System | Package | How to start |
| --- | --- | --- |
| Windows x64 | `windows-x64.zip` | Extract the entire ZIP to a short writable path such as `C:\AC1`. Run `ArmoredCoreLauncher.exe`. **Tested under Wine on Linux only. Native Windows is untested.** |
| Linux x86-64 | `.AppImage` | Mark the file executable in Properties, then open it. |
| Linux x86-64 | `linux-x64.tar.gz` | Extract with `tar -xzf` and run `ArmoredCoreLauncher` from the extracted folder. |

Keep the `runtime/` directory beside the launcher when extracting an archive. RecompLauncher users can select the game and use **Easy Setup**. See [installation and updates](docs/setup.md) for checksums, Wine and managed installs.

## Start playing

| Game | Supported US discs |
| --- | --- |
| Armored Core | 1.0 `SCUS-94182` or 1.1 `SLUS-01323` |
| Project Phantasma | `SLUS-00670` |
| Master of Arena | Disc 1 `SLUS-01030` and Disc 2 `SLUS-01081` |

1. Select a title under **Game**. Choose a CHD, a CUE with its BIN tracks, a raw BIN or a 2,352-byte-sector ISO. Keep multi-track files together and select the CUE.
2. Choose a **Mission cache** mode or leave it on **Combat focused**. Leave **BIOS image** empty to use OpenBIOS.
3. Click **Set Up** once. The game launcher verifies your image, runs **Generate & rebuild** and starts the game. The first build can take several minutes. Use **Play** on later runs. Both AC1 revisions use the same executable.

For **Master of Arena**, supply both discs in order during setup. When the game asks for the other disc, open **Esc → Disc**, choose **Selected disc**, then **Insert disc and resume**.

### Loading and performance

New profiles start at 30 FPS. Turn off **Video → Lock to 30 FPS** for 60 FPS. Start with **Vulkan at 4×**. If a busy arena slows down, try **Dynamic resolution** before lowering the output resolution. The [video and audio guide](docs/video.md) explains frame pacing, filtering, bezels and enhanced audio.

The player reuses matching compiled code between runs. Use **Mission cache** to choose when to build it. **Quick setup** gets you to the game sooner but may leave more work for the first visit. [Compare all four modes](docs/setup.md#mission-cache).

### Average performance

**Test PC** · Intel Core i5-10400, 32 GB DDR4 RAM and an NVIDIA GeForce RTX 3060 with 12 GB VRAM.

| Game | Avg. displayed FPS (Linux) | Avg. fast-forward (Linux) | Native Windows |
| --- | ---: | ---: | --- |
| Armored Core | 60.0 | 2.17× | Untested |
| Project Phantasma | 60.0 | 1.47× | Untested |
| Master of Arena | 59.9 | 1.86× | Untested |

These figures are from the 0.4.1 AppImage on CachyOS at 720p with Vulkan and 4× internal resolution. Each average uses 15-second gameplay samples. Normal play was capped at 60 FPS. Fast-forward targeted 4× in a separate run.

## Controls and saves

<a id="keyboard-layouts"></a>

| Action | Keyboard | Mouse mode |
| --- | --- | --- |
| Move and strafe | W A S D | W A S D |
| Turn and pitch | Arrow keys | Move the mouse |
| Boost | Space | Space |
| Fire | Left Shift | Left click |
| Change weapon | Q | Right click |
| Target Assist when enabled | T | Middle click |

**Keyboard** and **Keyboard + Mouse** remember separate layouts. The keyboard wizard walks you through each binding. Controllers use the active keyboard layout for fallback input. [Controller setup, shortcuts and remapping](docs/controls.md)

### In-game overlay

Press **Esc** or **Guide** to open the menu. Use **Enter** or **A** to enter a submenu and **Esc** or **B** to go back. Under **System**, choose a state slot to save or load. Hold **Tab** to fast-forward, press **F9** to toggle it or **F** to show the FPS counter.

**Moving from the original AC1Recomp?** Back up both save folders first. The three games share raw PlayStation cards. Each game determines which saves it can import. Compatible offline states load in the newer player with the same game, disc, BIOS and Undub setting. Keep your originals and save new progress in another slot. [Save locations and one-way import](docs/saves.md)

## Launcher settings

**The AC1 US 1.1 Undub patch also works with US 1.0.** Select your original 1.0 image and use **System → General & Undub → Import Xdelta** in the standalone launcher. Import the 1.1 patch, check for **Imported**, enable **Undub** and play. The launcher applies it while reading the disc. Applying the patch directly with an external patcher requires US 1.1.

Project Phantasma has its own patch. Master of Arena uses one patch per disc. [Undub instructions for all five discs](docs/undub.md)

<a id="original-movie-scaling"></a>

Open **Video** for resolution, PGXP, filters, CRT effects, bezels and the movie and texture dump tools. Choose **Audio** for music replacements. **System** includes 8 MB RAM, CD speed and rewind. **Cheats** lists the effects for the selected game. Target Assist lives under **Controls → Scheme**.

Open **Mods** in the main or individual launcher to switch installed add-ons on or off. Choose **Local Mods** for options. [Move a pack up](docs/setup.md#standalone-launcher) to give it priority over another pack. Try **Hangar Clock** for a HUD timer or mix the ten **Solstice** packs to change the head, core, ordinary or weapon arms, legs, boosters and weapons on your AC. Each pack works on its own in single-player combat. Your equipment, stats and saves stay the same.

The [optional example collection](https://github.com/NeonLightning/AC1Recomp/releases/download/0.4.6/AC1Recomp-0.4.6-mod-source.zip) includes eleven packs and an offline model viewer. Unpack the collection first, then choose individual ZIPs from `packages/`.

In the standalone launcher, choose **GameBanana → Files → Install** or **Install ZIP** for an offline copy. In RecompLauncher, use its [GameBanana](https://gamebanana.com/games/26866) plugin. Keep user files in `saves/`, `replacements/` and `mods/`. The launcher stores built-in features and settings under `runtime/`. See [installing local mods](docs/setup.md#recomplauncher), [making mods](docs/modding.md), [replacement folders](docs/replacements.md) and [movie scaling](docs/video.md#original-movie-scaling).

## Achievements and multiplayer

Sign in under **Achievements** for casual RetroAchievements support. **Cheats and Target Assist disable unlocks for the rest of that session.** Turn both off and restart before earning achievements again. [Cheats and achievement rules](docs/cheats.md)

**Link VS** pairs two copies of the same game. This build covers both AC1 revisions, Project Phantasma and both Master of Arena discs. Choose **VS Mode (Link) → VS Start** in the game or **Link VS** in the launcher. [Two-player setup](LINK-VS.md)

## Help and development

- [Troubleshooting](docs/troubleshooting.md) covers disc recognition, missing saves, black screens and stutter.
- [Build from source](docs/building.md) covers the Unity player, Linux packages and Windows builds on Linux.
- [Developer reference](scripts/REFERENCE.md) covers launcher configuration, offline toolchains and package verification.
