# Texture, movie and music replacements

[AC1Recomp](../README.md) · [Video and audio](video.md) · [Japanese voices](undub.md)

Select a game in the launcher and use the folder buttons under **Video** or **Audio**. The paths below start inside the selected game’s folder under `replacements/`. AC1 uses a different folder for each disc revision.

| Disc | Folder under `replacements/` | Opening movie in that folder |
| --- | --- | --- |
| Armored Core 1.0 | `armored-core-1.0` | `fmv/157932.mp4` |
| Armored Core 1.1 | `armored-core-1.1` | `fmv/157932.mp4` |
| Project Phantasma | `project-phantasma` | `fmv/129039.mp4` |
| Master of Arena | `master-of-arena` for both discs | `fmv/209541.mp4` for Disc 1 |

## HD textures

Open **Video → Textures & Bezels** and enable **HD Texture Packs**. Select your pack directory or put the replacement images in `textures/`. Use Vulkan or OpenGL. To create a pack, enable texture dumping, visit the relevant screens, then turn dumping off. Keep each filename from `dump/textures/` and preserve transparency when resizing.

## Movies

1. Make `ffmpeg` available on your system. Choose Vulkan or OpenGL, turn off **System → General & Undub → Skip FMVs** and enable **Video → Custom FMVs**.
2. Start the original movie and check `fmv/movies.log` for the expected filename. Place your MP4 or WebM beside the log and relaunch.
3. Match the original duration. The game keeps its own sound, timing and skip controls. MP4 takes priority over WebM. Live AC1 Undub checks `158787.mp4` before `157932.mp4` for the intro.

To extract your own movies, select the BIN or CUE under **Game**, then use **Custom FMVs → Dump FMVs → Open dumps**. The output goes to `dump/fmv/`. Choose **Original STR instead of MP4** to keep original sectors.

## Music

Under **Audio**, enable **Custom Soundtrack**, choose an **Original track** and select a replacement. MP3, FLAC, Ogg Vorbis and WAV are supported. See `music/TRACKS.txt` for slot names.

For **Automatic**, put a file such as `BGM00_00.mp3` in `music/`. To rotate multiple songs for that slot, put them in `music/BGM00_00/`. The Nest and garage use `BGM02_00` in AC1 and Project Phantasma, or `BGM04_00` in Master of Arena. Their original music plays in game.

Use **Live reload** to pick up changed files. Keep a state’s `.pst.music` companion and the same music library to resume replacement playback.
