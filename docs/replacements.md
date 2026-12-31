# Movie mods, texture mods and music

[AC1Recomp](../README.md) · [Installing mods](setup.md#standalone-launcher) · [Making a mod](modding.md#movie-and-texture-mods)

## Movie and texture packs in 0.4.3

1. Run setup once for each game generated with an older runtime. After that, adding or changing a pack only needs a game restart.
2. Select the game and choose **Game → Local Mods → Install ZIP**. In RecompLauncher use its mod manager. Check the pack is enabled and choose **Save & Close**.
3. Choose Vulkan or OpenGL. For movies, turn off **Skip FMVs** and make `ffmpeg` available on PATH. The game supplies audio, timing and skip controls. The original video plays if the mod has no matching slot or the decoder is unavailable.

Under **Video**, choose **Manage movie mods** or **Manage texture mods** to open Local Mods. From the installed package list, **Save & Close**, **Cancel** and **Esc** return to the button you used. Press **Enter** to reopen it.

Disable a pack to restore the original assets. Multiple packs can supply different assets. If two enabled packs replace the same movie or texture key, the player keeps the original for that key. Disable one of the conflicting packs.

**Migrating from 0.4.2** — Your loose `fmv/` and `textures/` folders stay in place. Version 0.4.3 reads movies and textures from installed mods. Use the [pack builder](modding.md#pack-an-existing-folder) for edited files you already have. Music still uses the folder and controls below.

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
