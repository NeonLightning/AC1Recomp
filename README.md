# AC1Recomp

Play **Armored Core**, **Project Phantasma**, and **Master of Arena** on Windows or Linux with widescreen support, customizable controls, and in-game settings.

<a href="https://recomplauncher.com/game/ac1recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

## Getting started

You'll need your own US disc image for each game. Choose a CHD, CUE, BIN or raw ISO. Keep the BIN files beside their CUE. **Master of Arena** needs both discs in order.

**Both US Armored Core discs are supported.** The original v1.0 (SCUS-94182) has BIN CRC32 `F0E0806D` and the v1.1 rerelease (SLUS-01323) has `32D117F3`.

**Japanese voices** — You can select images already patched with [swosho’s UNDUB v1.1-beta](https://www.reddit.com/r/armoredcore/comments/pm8j6f/undub_patches_for_the_entire_1st_gen/). Use the US rerelease for Armored Core, the US disc for Project Phantasma and both US discs in order for Master of Arena. For a prepatched copy, select the image during setup. To keep your original image, use **Mods → Undub** instead. Keep the full 2,352-byte sectors or compress the patched BIN/CUE to CHD. A 2,048-byte ISO loses audio data. The player lets interrupted Japanese voice lines finish at their original speed. A new spoken line takes priority.

| Download | How to start |
| --- | --- |
| [Windows ZIP](https://github.com/NeonLightning/AC1Recomp/releases/download/0.2.9/armored-core-recomp-0.2.9-windows-x64.zip) | Extract everything and open `ArmoredCoreLauncher.exe`. |
| [Linux tar.gz](https://github.com/NeonLightning/AC1Recomp/releases/download/0.2.9/armored-core-recomp-0.2.9-linux-x64.tar.gz) | Extract everything and open `ArmoredCoreLauncher`. |
| [Linux AppImage](https://github.com/NeonLightning/AC1Recomp/releases/download/0.2.9/armored-core-recomp-0.2.9-linux-x64-setup.AppImage) | Allow the file to run as a program, then open it. |

### Setup in 0.2.9

The **Windows ZIP** and **Linux AppImage** include the tools to build all three games. On Bazzite or SteamOS, use the AppImage. The **Linux tar.gz** still needs the [Linux build dependencies](scripts/REFERENCE.md#prerequisites).

Back up your saves before updating. Extract archives into a fresh writable folder and keep `runtime` beside the launcher. On Windows, leave `runtime/toolchain` in place. Under Wine, you can start the extracted ZIP with `bash runtime/Launcher-Wine.sh`. The AppImage unpacks its build tools automatically on first launch.

1. Choose a game and select your disc image in the **Game** tab.
2. Click **⚙ SET UP**. A second window opens. For Armored Core, it's called **AC1**.
3. Verify your disc and choose **Generate & rebuild**. Let it finish, even if the window closes.
4. Reopen the launcher and click **▶ PLAY**. Keep your disc image available for future launches.

## RecompLauncher

Choose a game and run **Easy Setup** with your own disc images. After setup, press **Play** to start that game directly. In **Settings**, change display, audio and fast-forward options or turn on **Bundled mods**. Choose **Use game settings** to keep the selections from the in-game menu. Use **Open Mods Folder** for local packages.

RecompLauncher backs up the shared `saves` folder for all three games. Use the in-game memory card when moving between builds. Quick saves may require the same build.

## Controls and saves

Use the keyboard or any connected controller in the standalone launcher. The amber outline shows focus. The Play button uses a cyan outline.

| Action | Keyboard | Controller |
| --- | --- | --- |
| Move between items | Arrow keys or Tab / Shift+Tab | D-pad or left stick |
| Select or toggle | Enter or Space | A / Cross |
| Previous or next tab | F1 / F2 | LB / RB or L1 / R1 |
| Close a list, stop editing or return to games | Esc | B / Circle |
| Focus Play or Set Up | F5 | Start / Options |

Press Right from the game list to focus the active tab, then Down to enter its settings. Long lists scroll as you move. Focusing Play or Set Up requires a separate press to confirm. Use a keyboard for typed text and keyboard bindings.

Choose your gameplay controller under **Controls → Scheme → Control device**.

Find your saves under **System → Memory card folder**. Back up that folder before updating. If you use RecompLauncher, back up `recompdata/saves/`.

## Configuring mods

In **Mods**, select a name to see its settings. Tick the box beside the name to enable it. Graphics mods apply to all three games. Cheats are separate for each game. Click **Sync settings to games** to save now, or start a game.

**Japanese voices without patching the disc**

1. Set up the original US game. Armored Core needs the v1.1 rerelease (SLUS-01323). The launcher checks the image when you press Play. If it detects US v1.0 (SCUS-94182), choose the rerelease under **Game** or turn off Undub.
2. Open **Mods → Undub → Import Xdelta** in Armored Core Launcher. Choose the extracted [swosho v1.1-beta patch](https://www.reddit.com/r/armoredcore/comments/pm8j6f/undub_patches_for_the_entire_1st_gen/). For Master of Arena, import each disc’s patch separately.
3. Wait for **Imported**, tick **Undub** for the game and press **Play**. Untick it and relaunch to restore English voices.

Under Wine, start the launcher with `bash scripts/Launcher-Wine.sh` from the source folder or `bash runtime/Launcher-Wine.sh` from the extracted ZIP. Wait for import to finish before closing the launcher.

The mod reads replacement data as you play. It leaves your disc untouched and uses about 83–122 MiB of local storage per disc. Use a memory card save when switching versions. An already patched image will keep its Japanese voices even with the mod off.

**Video** and **Mods** share the same graphics settings.

- **Internal Resolution** defaults to **4x**. Pick a scale or choose **Auto**. Turning it off returns to native resolution.
- **CRT Filter** needs a **Screen model** such as **CRT** or **Trinitron** for a visible change. For scanlines, set **Scanlines** to **On** and adjust **Scanline strength**.
- **Bezel Artwork** fills the side margins when playing in 4:3 on a widescreen display with OpenGL. Choose **Raven**, **Eclipse** or **Crown**, or use **Selected file...** at the bottom of the dropdown to browse for your own image. The preview below the dropdown shows the 4:3 game area. The same bezel applies to all three games and stays visible during movies with side margins. Full-width video covers the artwork.

### Single-player cheats

Select a game, open **Mods → Cheats**, tick the box and choose the effects you want. Start the game from the launcher. Changes take effect on the next launch.

- All three games offer max credits, infinite AP, energy and ammunition, and part unlocks.
- Armored Core also offers Human Plus, unlimited mission time and weak enemies.
- Master of Arena has a weak opponent option for the arena.

Active cheats pause RetroAchievements for the session. Link VS ignores cheats. **Use a separate save slot.** Credits, inventory and other changes can remain in a saved game. **Clear cheats** turns off the options for future launches. It cannot undo changes you saved.

## RetroAchievements

RetroAchievements support powered by RetroAchievements (retroachievements.org)

AC1Recomp sends unlocks directly to [RetroAchievements](https://retroachievements.org/). They use the original game's achievement set, stay separate from Recomp Achievements and do not appear in RecompLauncher.

Open **Achievements** in the main launcher and sign in once for all three games. Leave it blank to play offline. Unlocks and progress appear during play. Sign out in the same tab before switching accounts.

This integration supports [casual mode](https://docs.retroachievements.org/general/recomps-and-decomps). You can keep visual mods, fast-forward and save states enabled. Hardcore mode and leaderboards are unavailable. An “Unknown Emulator” warning may appear until RetroAchievements registers AC1Recomp.

## In-game overlay

Press **Esc** or the controller’s **Guide** button to open the menu while playing. Use the arrow keys, D-pad, or left stick to move and adjust settings. Press **Enter** or **A** to select, and **Esc** or **B** to go back.

| Menu | What you can change |
| --- | --- |
| **Display** | Switch between widescreen and the original 4:3 view, toggle fullscreen, resize the window, or adjust scanlines and image smoothing. |
| **Graphics** | Change resolution, smooth jagged edges, reduce geometry wobble, adjust VSync, choose a CRT filter, or skip video cutscenes. |
| **Audio** | Mute the game, adjust volume, or choose whether sound plays during fast-forward. |
| **Input** | Choose the controller port, enable twin-stick controls, or copy face buttons to the shoulder buttons. |
| **Disc** | Reinsert the current disc or switch discs in Master of Arena. Choose **Selected disc**, then **Insert disc and resume**. |
| **System** | Resume, save or load a state, restart the game, return to the launcher, or quit. |

**Twin-stick controls** let you move and strafe with the left stick and turn and aim with the right. With **Duplicate face buttons** enabled, use **L1** to switch weapons, **R1** to boost, **L2** for the energy blade, and **R2** to fire.

**Save states** let you pick up at the exact moment you saved. Under **System**, choose a **State slot**, then **Save state**. To return to it, select the same slot and choose **Load state**. Use a different slot to keep your previous state.

## Multiplayer with Link VS

Link VS is experimental and works with the original **Armored Core**. Finish setup on both sides and close single-player first. Use a trusted network. Host mode checks your public IP through api.ipify.org.

1. **Host** — Open **Link VS**, choose **Host**, and click **Serve**. Share the LAN address and port with the other player.
2. **Client** — Choose **Client**, enter the host's address and port, and click **Connect**. The default port is `9418`.
3. Leave both launchers open. In both games, choose **VS Mode (Link) → VS Start**. Use **Disconnect** to end the session.

Each player uses their own single-player saves. Avoid pausing, fast-forwarding, or loading a save state during a match.

**Playing on one PC?** Open the launcher twice and connect to `127.0.0.1`. With two controllers, **Automatic** assigns one to each player. If both windows use the same memory cards, the second plays on a copy. Its changes stay separate.

## If the screen stays black

Try **OpenGL** with **Internal Resolution** disabled. Turn off external textures and other graphics mods for the test. If it still happens, share the game version, GPU and driver, refresh rate, and whether you see the BIOS intro or the game logo. Include the latest log and mention whether you use Windows or Wine.

## More help

See the [reference guide](scripts/REFERENCE.md) for launcher settings, RecompLauncher, and instructions for building from source.
