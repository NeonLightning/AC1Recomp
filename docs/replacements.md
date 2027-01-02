# Movie mods, texture mods and music

[AC1Recomp](../README.md) · [All 25 mods](mods.md) · [Installing mods](setup.md#standalone-launcher) · [Make a mod](making-mods.md) · [Media formats](modding.md#movie-and-texture-mods)

## Movie and texture packs in 0.4.6

1. Run setup once for each game generated with an older runtime. After that, adding or changing a pack only needs a game restart.
2. Select the game and choose **Mods → Install ZIP**. In RecompLauncher use its mod manager. Check the pack is enabled and choose **Save & Close**.
3. Choose Vulkan or OpenGL. For movies, turn off **Skip FMVs** and make `ffmpeg` available on PATH. The game supplies audio, timing and skip controls. The original video plays if the mod has no matching slot or the decoder is unavailable.

If a briefing still shows an original image in the middle panel, run **Set Up** with the updated runtime and restart. Older builds skipped some pictures near the right edge of video memory, including in texture dumps. Dump those briefings again if you are making a pack. Identical texture files under different lookup names can share one decoded image in the preload cache.

Under **Video**, choose **Manage movie mods** or **Manage texture mods** to open Local Mods. From the installed package list, **Save & Close**, **Cancel** and **Esc** return to the button you used. Press **Enter** to reopen it.

**AC1Recomp 0.4.6** uses the [Local Mods order](setup.md#standalone-launcher). If two packs replace the same texture or movie, the higher enabled pack wins for that item. Put a small override above a full pack. The full pack still supplies everything else. Disable the override to reveal the next pack or disable both to restore the original.

**On 0.4.5**, competing replacements leave the original asset in place. Disable one of the two packs and restart.

Newer builds preload up to 1 GiB of decoded textures per session, capped at a quarter of available memory. They use a 512 MiB limit if memory availability is unknown. The player only allocates what it needs and loads remaining textures on demand. To lower the ceiling, set `AC1_TEXTURE_PRELOAD_MIB` to a whole number from 64 to 1024.

**Migrating from 0.4.2** — Your loose `fmv/` and `textures/` folders stay in place. Since 0.4.3, the player reads movies and textures from installed mods. Use the [pack builder](modding.md#pack-an-existing-folder) for edited files you already have. Music still uses the folder and controls below.

## Night Shift for Armored Core

[Download the Armored Core packs](mods.md#armored-core). US 1.0 and 1.1 share the same base packs. On 1.1, place the optional red Ravens’ Nest emblem above Interface and World. For more detail try **4×** internal resolution. Turn off texture dumping during normal play. If a restored state keeps an old image, start from the memory card.

## Night Shift for Project Phantasma

[Download the Project Phantasma packs](mods.md#project-phantasma). Interface and World requires 0.4.5 or newer. The player combines [detail patches](modding.md#texture-detail-patches) with pictures from your own disc as they appear. It preserves native transparency and applies the changes in memory. If you installed a preview of the same pack, move it out of the mods folder before importing the release.

## Night Shift for Master of Arena

[Download the Master of Arena packs](mods.md#master-of-arena). Each covers both discs. Parts and enemy skins match by equipment and paint, so a matching player and opponent can share a finish.

## Enhanced UI

[Choose Enhanced UI for your game](mods.md#enhanced-ui-and-night-shift) on 0.4.6 or newer. Interface and World already includes UI changes. To keep Night Shift scenery with the original menu style, put Enhanced UI above it in **Local Mods**. Only matching textures change.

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
