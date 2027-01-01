# Movie mods, texture mods and music

[AC1Recomp](../README.md) · [Installing mods](setup.md#standalone-launcher) · [Making a mod](modding.md#movie-and-texture-mods)

## Movie and texture packs in 0.4.5

1. Run setup once for each game generated with an older runtime. After that, adding or changing a pack only needs a game restart.
2. Select the game and choose **Mods → Install ZIP**. In RecompLauncher use its mod manager. Check the pack is enabled and choose **Save & Close**.
3. Choose Vulkan or OpenGL. For movies, turn off **Skip FMVs** and make `ffmpeg` available on PATH. The game supplies audio, timing and skip controls. The original video plays if the mod has no matching slot or the decoder is unavailable.

If a briefing still shows an original image in the middle panel, run **Set Up** with the updated runtime and restart. Older builds skipped some pictures near the right edge of video memory, including in texture dumps. Dump those briefings again if you are making a pack. Identical texture files under different lookup names can share one decoded image in the preload cache.

Under **Video**, choose **Manage movie mods** or **Manage texture mods** to open Local Mods. From the installed package list, **Save & Close**, **Cancel** and **Esc** return to the button you used. Press **Enter** to reopen it.

Disable a pack to restore the original assets. Multiple packs can supply different assets. If two enabled packs replace the same movie or texture key, the player keeps the original for that key. Disable one of the conflicting packs.

**Migrating from 0.4.2** — Your loose `fmv/` and `textures/` folders stay in place. Since 0.4.3, the player reads movies and textures from installed mods. Use the [pack builder](modding.md#pack-an-existing-folder) for edited files you already have. Music still uses the folder and controls below.

## Night Shift for Armored Core

The optional packs below are for the US releases of the first game. Each link downloads one ZIP. Open **Mods → Install ZIP** and choose the packs you want, or use RecompLauncher’s mod manager. Restart the game to apply changes. For a sharper image try **4×** internal resolution. Keep texture dumping off during play.

| Download | What changes |
| --- | --- |
| [Interface and World](https://github.com/NeonLightning/AC1Recomp/releases/download/0.4.4/AC1-NightShift-Interface-World-1.0.0.zip) | VT323 lettering, menus, HUD, all 137 briefing and mail illustrations, and selected mission scenery and effects. |
| [AC Parts](https://github.com/NeonLightning/AC1Recomp/releases/download/0.4.4/AC1-NightShift-AC-Parts-1.0.0.zip) | Military-blue, cel-shaded armor and equipment for all 138 equippable parts. Custom colors may keep the original textures. |
| [Enemy ACs](https://github.com/NeonLightning/AC1Recomp/releases/download/0.4.4/AC1-NightShift-Enemy-ACs-1.0.0.zip) | Selected opponents in AC Battle. You can use this without changing your own AC. |
| [1.1 compatibility](https://github.com/NeonLightning/AC1Recomp/releases/download/0.4.4/AC1-NightShift-Interface-World-1.1-Compat-1.0.0.zip) | Optional red Ravens’ Nest emblem for US 1.1. Install Interface and World first. Skip this add-on on 1.0. |

Disable a pack and restart to restore the original look. Your parts, stats, memory cards and savestates stay the same. If a restored state keeps an old image, start from the memory card.

## Night Shift for Project Phantasma

Choose any combination for US **SLUS-00670**. Install the ZIPs individually and restart the game. If you used the preview, remove its copy of the same mod before reinstalling. Each pack works on its own.

| Download | What changes |
| --- | --- |
| [Interface and World](https://github.com/NeonLightning/AC1Recomp/releases/download/0.4.5/ACPP-NightShift-Interface-World-1.0.0.zip) | VT323 text, combat instruments, selected environments, road surfaces, briefing art and Arena selection windows. |
| [AC Parts](https://github.com/NeonLightning/AC1Recomp/releases/download/0.4.5/ACPP-NightShift-AC-Parts-1.0.0.zip) | Military-blue cel shading for standard equipment. Custom paint can keep its original appearance. Rivals using identical equipment can share its finish. |
| [Enemy ACs](https://github.com/NeonLightning/AC1Recomp/releases/download/0.4.5/ACPP-NightShift-Enemy-ACs-1.0.0.zip) | Body armor for all 49 Arena rivals, matched by part and palette. A custom player with an exact match can share the finish. |

**Interface and World requires 0.4.5 or newer.** Run **Set Up** again if you built the game with an older player. The player combines detail patches with pictures from your own disc as they appear. It preserves native transparency and applies the changes in memory. You can play offline. The pack leaves music, movies and unmodified surfaces alone.

[Making a texture patch](modding.md#texture-detail-patches) · [Night Shift for Armored Core](#night-shift-for-armored-core)

## Capture your own files

Choose your BIN or CUE under **Game**. Use **Video → Custom FMVs → Dump FMVs → Open dumps**. MP4 export requires FFmpeg. **Original STR instead of MP4** preserves raw disc sectors. For textures, enable **Video → Textures & Bezels → Dump textures**, visit the relevant screens and exit the game to finish writing. Turn off capture when done. Preserve filenames and alpha when editing images.

Captures go to `replacements/<disc>/dump/fmv/` and `replacements/<disc>/dump/textures/`. Keep extracts and disc-derived conversions private.

| Game | Disc folder | Intro sector |
| --- | --- | --- |
| Armored Core 1.0 | `armored-core-1.0` | 157932 |
| Armored Core 1.1 | `armored-core-1.1` | 157932 |
| Project Phantasma | `project-phantasma` | 129039 |
| Master of Arena, both discs | `master-of-arena` | 209541 |

The AC1 Undub checks its shifted sector first, then the matching original sector. A shared AC1 movie pack can cover both revisions and leave the revised credits to a separate 1.1 add-on.

## Music

The paths below start at `replacements/<disc>/`.

Under **Audio**, enable **Custom Soundtrack**, choose an **Original track** and select a replacement. MP3, FLAC, Ogg Vorbis and WAV are supported. See `music/TRACKS.txt` for slot names.

For **Automatic**, put a file such as `BGM00_00.mp3` in `music/`. To rotate multiple songs for that slot, put them in `music/BGM00_00/`. The Nest and garage use `BGM02_00` in AC1 and Project Phantasma, or `BGM04_00` in Master of Arena. Their original music plays in game.

Use **Live reload** to pick up changed files. Keep a state’s `.pst.music` companion and the same music library to resume replacement playback.
