# AC1Recomp

Play **Armored Core**, **Project Phantasma**, and **Master of Arena** on Windows or Linux with widescreen support, customizable controls, and in-game settings.

<a href="https://recomplauncher.com/game/ac1recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

## What’s new in 0.2.17

- **Internal resolution** now goes up to **12×** in Software, OpenGL and Vulkan. Choose it under **Video** in the launcher or **Graphics** in the in-game menu. The default stays at **4×**. Higher settings can slow gameplay, especially in Software.
- **Vulkan** checks GPU limits and can step down to a smaller scale when memory is tight. Older settings above 12× now use the new limit.
- **Linux AppImage** fixes a permission error that prevented startup on some systems. Look for `AC1Recomp-0.2.17-x86_64.AppImage`.

## Download AC1Recomp 0.2.17

Bring your own US disc images. The launcher builds each game on your computer during setup. The downloads include no game data or voice patches.

| Platform | Download | How to start |
| --- | --- | --- |
| Windows | [ZIP](https://github.com/NeonLightning/AC1Recomp/releases/download/0.2.17/armored-core-recomp-0.2.17-windows-x64.zip) | Extract the ZIP and open `ArmoredCoreLauncher.exe`. |
| Linux, including Bazzite and SteamOS | [AppImage](https://github.com/NeonLightning/AC1Recomp/releases/download/0.2.17/AC1Recomp-0.2.17-x86_64.AppImage) | Allow the file to run as a program, then open it. |
| Linux with [build dependencies](scripts/REFERENCE.md#prerequisites) installed | [tar.gz](https://github.com/NeonLightning/AC1Recomp/releases/download/0.2.17/armored-core-recomp-0.2.17-linux-x64.tar.gz) | Extract the archive and open `ArmoredCoreLauncher`. |

The Windows ZIP and Linux AppImage include the build tools for all three games. **Using Wine?** Open a terminal in the extracted ZIP folder and run `bash runtime/Launcher-Wine.sh`. This also helps prevent patch imports from hanging on NTFS drives.

[Verify your download with SHA256SUMS](https://github.com/NeonLightning/AC1Recomp/releases/download/0.2.17/SHA256SUMS)

**AppImage updates** — Download the refreshed 0.2.17 AppImage once. Run it with `--check-for-update` to check for a newer build or `--update` to download a separate copy. The updater reads the matching `.zsync` file automatically. Normal startup works offline.

**Updating a ZIP or tarball?** [Back up your saves](#controls-and-saves) first. Extract the new archive into a fresh, writable folder. Keep `runtime` beside the launcher and leave `runtime/toolchain` in place on Windows.

## Getting started

Choose a CHD, CUE, BIN or raw ISO. If you have a CUE and BIN, select the CUE and keep the files together. A raw ISO retains all 2,352 bytes per sector. A 2,048-byte ISO loses audio data.

| Game | US discs for regular play | For [Japanese voices](#japanese-voices-undub) |
| --- | --- | --- |
| Armored Core | v1.0 original (SCUS-94182) or v1.1 rerelease (SLUS-01323) | Either revision with live Undub |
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

### Vulkan (experimental)

For **Armored Core**, select **Video → Renderer → Vulkan** and launch the game. Press **Esc** or the controller’s **Guide** button to open the same in-game settings menu. Disable bezel artwork first because that mod switches the renderer to OpenGL. Vulkan supports custom movies, mipmap emulation and anisotropic filtering. The scaling filter for original movies still requires OpenGL. OpenGL remains the default.

### Camera distance (experimental)

For **Armored Core US 1.0 and 1.1**, choose **Video → Display → Camera distance** in the launcher. Scroll below **Aspect ratio** to find it. The original chase camera is **100%**. Try **150%** for a wider view of your surroundings.

In a single-player mission or AC Test, open **Esc → Display → Camera distance** and resume to see the change. In-game changes last for the session. The launcher sets the default for your next launch.

### Proportional sticks (experimental)

In **Controls → Scheme**, select a controller and enable **Dual analog buttons**, then **Proportional sticks**. In single-player missions and AC Test, push the left stick partway to walk or strafe more slowly. Use the right stick for finer turns and vertical aim. Full travel keeps the AC’s normal speed limits.

Use the default stick bindings for continuous input. The left stick steers between the game’s eight walking directions while keeping its original animations. Boost, menus and Link VS keep their usual controls. Turn off **Proportional sticks** to return to the digital twin-stick mapping.

## Configuring mods

In **Mods**, select a name to see its settings. Tick the box beside the name to enable it. Graphics settings are shared across all three games. Custom Soundtrack, Undub and cheats are set separately for each game. Click **Sync settings to games** to save now, or start a game.

### Custom Soundtrack

1. Select a game in **Armored Core Launcher**. Open **Mods** and tick **Custom Soundtrack**.
2. Pick an **Original track** and use **Preview original** to identify it from your disc. You can give it a name in **Original title**. Replacement files show artist and title when available.
3. Choose a **Replacement**, or leave it on **Automatic** and use the folders below. Preview clips last up to 15 seconds.
4. Press **Play**. Your disc stays unchanged and you can use Undub at the same time.

The launcher shows the full folder path. Open `TRACKS.txt` in `mods/<game>/replacement/music/` for the slot list. **Choose folder** also works with your own music library. Use MP3, FLAC, Ogg Vorbis or WAV.

- **Raven's Nest and garage** — use **BGM02_00** in Armored Core and Project Phantasma, or **BGM04_00** in Master of Arena. Put songs in the matching folder under `mods/<game>/replacement/music/`. You can preview replacements in the launcher. The game plays the original from instrument samples, so you can only hear it in-game.
- **One song** — use a matching name such as `BGM00_00.mp3`.
- **Random songs for one slot** — put songs with any filenames inside `BGM00_00/`. With **Loop replacements** on, another song plays when one ends. With it off, playback ends in silence. Empty the folder to go back to the single file.
- **Shuffle automatic slots** — randomly assign top-level files to slots without pools when the disc opens. Manual selections and **Original disc** always take priority.
- **Include original tracks in rotation** — lets each Automatic slot randomly play its own original alongside your songs. The game music resumes where it is in-game. With looping on, it plays for one disc cycle or two minutes at Raven's Nest before the next pick. Manual choices stay fixed.
- **Live reload** — add or replace files while playing. The game checks during music playback. Replacing the active song restarts it. Use **Refresh** in the launcher to reread updated tags.

**Seamless loops** softens the join between repeats. **Crossfade** blends song changes for up to five seconds. **Finish song before switching** delays a change to another replacement until the current song ends or reaches its crossfade. The game still controls stops, fades and disc audio. **Normalize volume** estimates a consistent level from each song's opening. **Music volume** adjusts both original and replacement music.

Keep the `.pst.music` file beside its F7 save state to restore the same song and playback position. Use the same music files and settings on the other PC. Older states still load without it.

### Japanese voices (Undub)

**Using an original disc image?** The standalone launcher can apply [swosho’s UNDUB v1.1-beta patches](https://www.reddit.com/r/armoredcore/comments/pm8j6f/undub_patches_for_the_entire_1st_gen/) as you play. You keep one unmodified image and use about 83–122 MiB of extra storage per disc.

1. Finish setup with the original US image. For Armored Core, **v1.0 and v1.1** use the same live patch.
2. Select the game in Armored Core Launcher. Open **Mods → Undub → Import Xdelta** and choose the extracted `.xdelta` file.
3. Wait until the disc shows **Imported**. For Master of Arena, import the second patch and check that both discs show **Imported**.
4. Tick **Undub** and press **Play**. To restore English voices, untick **Undub** and relaunch.

**Applying Xdelta outside the launcher?** The Armored Core patch still requires the US v1.1 rerelease. Use live Undub for v1.0.

**Already patched your image?** Select the patched BIN/CUE, raw ISO or CHD during setup and leave Undub off. To return to English, select the original image and run setup again. Use a memory card save when switching versions.

If a text box closes early, the Japanese line can finish at its original speed. The next spoken line takes priority, so you may hear a voice briefly after skipping a scene.

### Graphics

**Video** and **Mods** share the same graphics settings.

Enable **Video → Lock to 30 FPS** for a steady 30 FPS picture at normal game speed. You can also set it in **Mods → Custom FMVs** or toggle it for the current session under **Display** in the in-game menu. The game still processes input and audio at its usual rate.

- **Internal Resolution** defaults to **4x**. Pick a scale or choose **Auto**. Turning it off returns to native resolution.
- **CRT Filter** needs a **Screen model** such as **CRT** or **Trinitron** for a visible change. For scanlines, set **Scanlines** to **On** and adjust **Scanline strength**.
- **Bezel Artwork** fills the side margins when playing in 4:3 on a widescreen display with OpenGL. Choose **Raven**, **Eclipse** or **Crown**, or use **Selected file...** at the bottom of the dropdown to browse for your own image. The preview below the dropdown shows the 4:3 game area. The same bezel applies to all three games and stays visible during movies with side margins. Full-width video covers the artwork.

Under **Video**, choose **Internal Resolution** to sharpen 3D graphics without resizing the window. Software, OpenGL and Vulkan accept 1× through 12×. The actual scale depends on GPU limits and memory. Start at 4× and try 8× if gameplay stays smooth. Restart after changing Vulkan or Software resolution. High scales can be especially slow in Software mode.

Under **Video**, select **OpenGL** or **Vulkan** and turn on **Mipmap emulation** to reduce shimmering on distant surfaces. **Anisotropic filtering** helps textures stay sharp at an angle. Start with **4×** or **8×**. Use **1×** to switch it off. Original textures need mipmap emulation for this setting. HD packs also depend on your graphics driver and the selected texture filter.

### Custom movies (experimental)

1. Make sure the `ffmpeg` command is available on your system. Choose **OpenGL** or **Vulkan**, turn off **Skip FMVs** in **System**, then enable **Mods → Custom FMVs → Load replacement FMVs**. This is the same switch as **Video → Custom movies**.
2. Launch the game and watch the start of the movie you want to replace. Check `movies.log` in the game's `replacement/fmv` folder under `mods/` next to the launcher. It lists possible filenames as movies play.
3. Add your own MP4 or WebM using the number from the log. Restart the game to test.

These opening movie filenames work with the US discs. Use the same number with `.webm` for WebM files.

| Game | File next to the launcher |
| --- | --- |
| Armored Core 1.0 | `mods/armored-core-1.0/replacement/fmv/157932.mp4` |
| Armored Core 1.1 | `mods/armored-core-1.1/replacement/fmv/157932.mp4` |
| Project Phantasma | `mods/project-phantasma/replacement/fmv/129039.mp4` |
| Master of Arena (Disc 1) | `mods/master-of-arena/replacement/fmv/209541.mp4` |

With live Undub enabled, AC1 still accepts the original filenames above. If you have both `158787.mp4` and `157932.mp4`, the Undub intro uses `158787.mp4` first.

Use a local video that matches the original duration. The game keeps its audio, timing and skip controls. A shorter video returns to the original picture. A longer one stops when the scene ends. MP4 takes priority over WebM. If decoding fails, the game shows the original. You can use upscaled movies up to 4096 × 2160. The player supports up to 60 fps. With **Lock to 30 FPS**, a 60 fps video shows every other frame. A 65-second movie still lasts 65 seconds. The decoder takes its frame rate when the movie starts, so disabling the lock mid-movie restores full-rate decoding on the next movie. Lower frame rates keep their original timing by repeating frames. For smoother motion, supply a 60 fps video with distinct frames. Try 720p if playback stutters.

#### Dump movies from your own disc

Select a game and choose its BIN or CUE on the **Game** tab. In **Mods**, select the **Custom FMVs** name and click **Dump FMVs**. Click **Open dumps** to see the results. You can leave playback off while dumping. For original disc sectors, check **Original STR instead of MP4** before dumping.

To do the same from the project folder, run one of these commands with Python 3 and FFmpeg installed.

```sh
python3 scripts/dump_fmvs.py armored-core
python3 scripts/dump_fmvs.py project-phantasma
python3 scripts/dump_fmvs.py master-of-arena
```

The script reads the game's raw BIN file under `games/<game>/disc/`. Use `--bin "/path/to/disc.bin"` to select another copy. Add `--list` to preview the files or `--raw` to keep the original STR sectors instead of converting to video-only MP4.

The launcher chooses the game folder from the selected disc. AC1 1.0 and 1.1 use separate folders because movie `192620.mp4` differs. Both Arena discs share one folder. Existing dumps are skipped.

| Folder under `mods/<game>/` | Contents |
| --- | --- |
| `dump/fmv/` | Movies extracted from your disc |
| `dump/music/` | Reserved for original music exports |
| `dump/textures/` | Original textures captured while playing |
| `replacement/fmv/` | Your MP4 or WebM replacements |
| `replacement/music/` | Your music, slot folders and `TRACKS.txt` |
| `replacement/textures/` | Your replacement textures |

Use **Mods → HD Texture Packs** for texture capture and playback. Leave the pack folder unset to use these defaults.

The 16:9 and 21:9 views use one projection across the screen on OpenGL and Vulkan. The combat HUD keeps its original proportions. Armored Core 1.0 and 1.1 show startup dialogs and base menus at 4:3 so the text fits. Combat uses your selected aspect ratio. These changes happen inside the same window and leave the internal resolution setting alone.

### Single-player cheats

Select a game, open **Mods → Cheats**, tick the box and choose the effects you want. Start the game from the launcher. Changes take effect on the next launch.

- **Target Assist** is a shared switch in **Mods → Cheats** and the in-game **Cheats** menu. It works independently of **Enable cheats**. Press R3 or click the middle mouse button to lock onto a visible enemy in range. Press again to release, or flick the right stick or move the mouse to switch targets. It supports Armored Core 1.0 and 1.1 missions, Project Phantasma missions and Arena, and Master of Arena missions, AC Test and EX Arena. In EX Arena, face your opponent before locking on. Target Assist disengages during replays. In Armored Core and Master of Arena, walls within the same room may not block the lock.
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
| **System** | Resume, choose a state slot, save or load a state, pause while the menu is open, return to the launcher, restart or quit. |
| **Link VS** | Reopen connection settings while VS Start is highlighted, or disconnect from a linked game. |
| **Display** | Adjust window size, fullscreen, aspect ratio, camera distance, the 30 FPS lock, VSync, smoothing, CRT filter and scanlines. |
| **Graphics** | Choose a renderer, set internal and dynamic resolution, reduce geometry wobble, smooth edges and adjust texture filtering, mipmaps, anisotropy and dithering. OpenGL also has render and presentation thread options. |
| **Input** | Choose the controller port and configure dual analog, proportional sticks, deadzone, duplicate face buttons and low latency. |
| **Playback** | Set fast-forward speed, button behavior and audio. Configure rewind, snapshot count and capture interval. |
| **Audio** | Adjust volume and high-quality SPU audio. |
| **Music** | Control the custom soundtrack, volume, normalization, shuffle, original tracks, looping, transitions and live reload. |
| **Movies** | Skip cutscenes or enable custom movies in OpenGL and Vulkan. OpenGL also offers filtering for original movies. |
| **Cheats** | Toggle **Target Assist** directly. For other options turn on **Enable cheats**, then choose the cheats available for your game. |
| **Disc** | Reinsert the current disc or switch discs in Master of Arena. Choose **Selected disc**, then **Insert disc and resume**. |

If your stick drifts, raise **Input → Stick deadzone (%)** a little at a time. This changes player one for the current session. For a lasting change, use **Controls → Scheme → Stick deadzone** in the launcher (0–50%, default 10%).

Available options depend on the game, renderer and network mode. Use the launcher for lasting defaults. **Applied** means the setting took effect for this session. Changing rewind depth or switching rewind off clears its history. Activating a cheat stops RetroAchievements until you restart the game. Turning cheats off cannot undo changes already written to a save.

**Twin-stick controls** let you move and strafe with the left stick and turn and aim with the right. With **Duplicate face buttons** enabled, use **L1** to switch weapons, **R1** to boost, **L2** for the energy blade, and **R2** to fire.

**Save states** let you pick up at the exact moment you saved. Under **System**, choose a **State slot**, then **Save state**. To return to it, select the same slot and choose **Load state**. Use a different slot to keep your previous state.

Older compatible single-player states load directly from their original slots. Loading leaves the file unchanged. Save to a new slot to keep a copy in the current format. For other builds or multiplayer, use a memory card save.

## Multiplayer with Link VS

For **Armored Core US 1.0 and 1.1**, finish setup on each PC and use a trusted network. Start the game normally on both PCs. Choose **VS Mode (Link)** at the title screen. You can use **Assemble** first. Select **VS Start** to open the connection menu.

1. **Host** selects **Serve** and shares the LAN address and TCP port (default `9418`).
2. **Client** opens a numeric keypad. Enter the host’s IPv4 address, choose **OK**, check the port and select **Connect**.
3. The match starts automatically once connected. Choose **Cancel** or press **B / Esc** on the role selection or waiting screen to return to the VS menu without starting. Open **Esc / Guide → Link VS → Connection** to disconnect.

Use the D-pad or left stick to highlight a key, **A / Cross** to enter it, **X / Square** to delete and **Start** to finish. You can also type the address directly and press **Enter**. To change the port, select **TCP port**, clear the current number and enter the same port on both PCs.

The in-game panel requires OpenGL or Vulkan. The [launcher method](LINK-VS.md) remains available and can also look up your public IP.

Each player uses their own single-player saves. Avoid pausing, fast-forwarding, or loading a save state during a match.

**Playing on one PC?** Open the launcher twice and connect to `127.0.0.1`. With two controllers, **Automatic** assigns one to each player. If both windows use the same memory cards, the second plays on a copy. Its changes stay separate.

## Troubleshooting

### The launcher says Undub is unavailable

Select an unmodified US v1.0 or v1.1 disc under **Game** and check that **Mods → Undub** shows **Imported**. For a prepatched disc, leave the switch off. The launcher checks the disc contents when you press Play. Renaming the file won’t change its revision.

If you want to check an original BIN yourself, its CRC32 is `F0E0806D` for v1.0 or `32D117F3` for v1.1. These values apply to the unmodified BIN. The compressed CHD has a different checksum.

### The patch still shows Missing patch

Check that you imported the extracted v1.1-beta Xdelta for the selected game and disc. If Wine stalls, cancel the import, close the launcher and restart it from the extracted ZIP folder with `bash runtime/Launcher-Wine.sh`. For a source build, use `bash scripts/Launcher-Wine.sh` from the project folder.

### If the screen stays black

Try **OpenGL** with **Internal Resolution** disabled. Turn off external textures and other graphics mods for the test. If it still happens, share the game version, GPU and driver, refresh rate, and whether you see the BIOS intro or the game logo. Include the latest log and mention whether you use Windows or Wine.

## More help

See the [reference guide](scripts/REFERENCE.md) for launcher settings, RecompLauncher, and instructions for building from source.
