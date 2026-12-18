# AC1Recomp

Play **Armored Core**, **Project Phantasma**, and **Master of Arena** on Windows or Linux with widescreen support, customizable controls, and in-game settings.

<a href="https://recomplauncher.com/game/ac1recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

## Download AC1Recomp 0.2.10

Bring your own US disc images. The launcher builds each game on your computer during setup. The downloads include no game data or voice patches.

| Platform | Download | How to start |
| --- | --- | --- |
| Windows | [ZIP](https://github.com/NeonLightning/AC1Recomp/releases/download/0.2.10/armored-core-recomp-0.2.10-windows-x64.zip) | Extract the ZIP and open `ArmoredCoreLauncher.exe`. |
| Linux, including Bazzite and SteamOS | [AppImage](https://github.com/NeonLightning/AC1Recomp/releases/download/0.2.10/armored-core-recomp-0.2.10-linux-x64-setup.AppImage) | Allow the file to run as a program, then open it. |
| Linux with [build dependencies](scripts/REFERENCE.md#prerequisites) installed | [tar.gz](https://github.com/NeonLightning/AC1Recomp/releases/download/0.2.10/armored-core-recomp-0.2.10-linux-x64.tar.gz) | Extract the archive and open `ArmoredCoreLauncher`. |

The Windows ZIP and Linux AppImage include the build tools for all three games. **Using Wine?** Open a terminal in the extracted ZIP folder and run `bash runtime/Launcher-Wine.sh`. This also helps prevent patch imports from hanging on NTFS drives.

**Updating?** [Back up your saves](#controls-and-saves) first. Extract the new archive into a fresh, writable folder. Keep `runtime` beside the launcher and leave `runtime/toolchain` in place on Windows.

## Getting started

Choose a CHD, CUE, BIN or raw ISO. If you have a CUE and BIN, select the CUE and keep the files together. A raw ISO retains all 2,352 bytes per sector. A 2,048-byte ISO loses audio data.

| Game | US discs for regular play | For [Japanese voices](#japanese-voices-undub) |
| --- | --- | --- |
| Armored Core | v1.0 original (SCUS-94182) or v1.1 rerelease (SLUS-01323) | **v1.1 rerelease only** |
| Project Phantasma | SLUS-00670 | One patch |
| Master of Arena | Disc 1 (SLUS-01030) and Disc 2 (SLUS-01081), in that order | One patch for each disc |

### First-time setup

1. Open Armored Core Launcher, choose a game and select your disc image under **Game**. For Master of Arena, fill in both disc slots.
2. Click **⚙ SET UP**. A second window opens. For Armored Core, the window is called **AC1**.
3. Verify the disc and choose **Generate & rebuild**. Let the build finish even if the window closes.
4. Reopen the launcher and click **▶ PLAY**. Keep the disc image available for future launches.

Repeat these steps for each game you want to play. If you use RecompLauncher, follow **Easy Setup** below instead.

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

In **Mods**, select a name to see its settings. Tick the box beside the name to enable it. Graphics settings are shared across all three games. Custom Soundtrack, Undub and cheats are set separately for each game. Click **Sync settings to games** to save now, or start a game.

### Custom Soundtrack

1. Select a game in **Armored Core Launcher**. Open **Mods** and tick **Custom Soundtrack**.
2. Pick an **Original track** and use **Preview original** to identify it from your disc. You can give it a name in **Original title**. Replacement files show artist and title when available.
3. Choose a **Replacement**, or leave it on **Automatic** and use the folders below. Preview clips last up to 15 seconds.
4. Press **Play**. Your disc stays unchanged and you can use Undub at the same time.

The launcher shows the full folder path. Open `TRACKS.txt` in `mods/music/<game-id>/` for the slot list. **Choose folder** also works with your own music library. Use MP3, FLAC, Ogg Vorbis or WAV.

- **Raven's Nest and garage** — use **BGM02_00** in Armored Core and Project Phantasma, or **BGM04_00** in Master of Arena. Put songs in the matching folder under `mods/music/<game-id>/`. You can preview replacements in the launcher. The game plays the original from instrument samples, so you can only hear it in-game.
- **One song** — use a matching name such as `BGM00_00.mp3`.
- **Random songs for one slot** — put songs with any filenames inside `BGM00_00/`. With **Loop replacements** on, another song plays when one ends. With it off, playback ends in silence. Empty the folder to go back to the single file.
- **Shuffle automatic slots** — randomly assign top-level files to slots without pools when the disc opens. Manual selections and **Original disc** always take priority.
- **Include original tracks in rotation** — lets each Automatic slot randomly play its own original alongside your songs. The game music resumes where it is in-game. With looping on, it plays for one disc cycle or two minutes at Raven's Nest before the next pick. Manual choices stay fixed.
- **Live reload** — add or replace files while playing. The game checks during music playback. Replacing the active song restarts it. Use **Refresh** in the launcher to reread updated tags.

**Seamless loops** softens the join between repeats. **Crossfade** blends song changes for up to five seconds. **Finish song before switching** delays a change to another replacement until the current song ends or reaches its crossfade. The game still controls stops, fades and disc audio. **Normalize volume** estimates a consistent level from each song's opening. **Music volume** adjusts both original and replacement music.

Keep the `.pst.music` file beside its F7 save state to restore the same song and playback position. Use the same music files and settings on the other PC. Older states still load without it.

### Japanese voices (Undub)

**Using an original disc image?** The standalone launcher can apply [swosho’s UNDUB v1.1-beta patches](https://www.reddit.com/r/armoredcore/comments/pm8j6f/undub_patches_for_the_entire_1st_gen/) as you play. You keep one unmodified image and use about 83–122 MiB of extra storage per disc.

1. Finish setup with the original US image. For Armored Core, use the **v1.1 rerelease (SLUS-01323)**.
2. Select the game in Armored Core Launcher. Open **Mods → Undub → Import Xdelta** and choose the extracted `.xdelta` file.
3. Wait until the disc shows **Imported**. For Master of Arena, import the second patch and check that both discs show **Imported**.
4. Tick **Undub** and press **Play**. To restore English voices, untick **Undub** and relaunch.

**Already patched your image?** Select the patched BIN/CUE, raw ISO or CHD during setup and leave Undub off. To return to English, select the original image and run setup again. Use a memory card save when switching versions.

If a text box closes early, the Japanese line can finish at its original speed. The next spoken line takes priority, so you may hear a voice briefly after skipping a scene.

### Graphics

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

## Troubleshooting

### The launcher says Undub is unavailable

Both US versions of Armored Core work with Undub off. If the launcher detects **v1.0**, untick **Mods → Undub** to keep playing in English, or select **v1.1** under **Game** for Japanese voices. The launcher checks the disc contents when you press Play. Renaming the file won’t change its revision.

If you want to check an original BIN yourself, its CRC32 is `F0E0806D` for v1.0 or `32D117F3` for v1.1. These values apply to the unmodified BIN. The compressed CHD has a different checksum.

### The patch still shows Missing patch

Check that you imported the extracted v1.1-beta Xdelta for the selected game and disc. If Wine stalls, cancel the import, close the launcher and restart it from the extracted ZIP folder with `bash runtime/Launcher-Wine.sh`. For a source build, use `bash scripts/Launcher-Wine.sh` from the project folder.

### If the screen stays black

Try **OpenGL** with **Internal Resolution** disabled. Turn off external textures and other graphics mods for the test. If it still happens, share the game version, GPU and driver, refresh rate, and whether you see the BIOS intro or the game logo. Include the latest log and mention whether you use Windows or Wine.

## More help

See the [reference guide](scripts/REFERENCE.md) for launcher settings, RecompLauncher, and instructions for building from source.
