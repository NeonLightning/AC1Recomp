# Troubleshooting

[AC1Recomp](../README.md) · [Installation](setup.md) · [Save imports](saves.md)

## Setup fails

- **Set Up brings you back to Game** — Check that each image is a readable file. Master of Arena needs two distinct paths, with Disc 1 first even when you want to play Disc 2.
- **Setup pauses before building** — Check the disc and BIOS messages in the individual launcher. Correct the highlighted field and choose **Generate & rebuild**. Opening the disc tools directly always waits for your input.
- **Unrecognized disc** — Check the US revision and choose the CUE if your image uses multiple tracks. Keep all referenced files together. Use a raw 2,352-byte image or CHD with the audio intact.
- **Missing tools** — Extract the entire archive again in a fresh writable folder. Keep `runtime/toolchain/` beside the other runtime files.
- **Path too long on Windows or Wine** — Shorten both the install path and data path. Try `C:\AC1` and `C:\ACData`.
- **AppImage fails to start** — Enable execution in file properties or use the Linux tarball. Close running copies before switching builds.

## A game skips its launcher

Run the game's executable with `--launcher` to show its settings, even if you normally skip the menu. For example, run `./AC1 --launcher` on Linux or `.\AC1.exe --launcher` in PowerShell. Use `--no-launcher` for direct play. RecompLauncher uses its own settings and launch flow.

## Undub

**Missing patch** means the launcher needs the extracted v1.1-beta Xdelta for that game and disc. Import each Master of Arena patch separately. If import stalls in Wine, close the launcher and use `bash runtime/Launcher-Wine.sh` from the extracted folder.

**Undub unavailable** can mean an unrecognized disc or missing patch. Select the original US image again and check for **Imported**. AC1 US 1.0 and 1.1 both support [live Undub](undub.md). Leave Undub off for an already patched image.

For an original AC1 BIN, the expected CRC32 is `F0E0806D` for US 1.0 or `32D117F3` for US 1.1. CHD files have different checksums.

## A save is missing or stalls at a briefing

Check **System → Memory card folder**, the enabled card slots and the BIOS subfolder. Restore the same revision, disc and Undub setting used to make the state. If the layout changed, load a memory card save from the game menu. [Import instructions](saves.md).

## A model mod is missing

Rebuild each game once after updating to 0.4.5. Open **Mods** in the launcher, choose **Open Mods Folder** and check that each mod has its own folder with `manifest.toml` beside the GLBs. Choose **Refresh**, enable one replacement per part, save and restart. Test in AC Test, a mission or Arena. The garage shows the equipped part. Ordinary arms and arms with built-in weapons have separate packs.

Look for `Player model loaded`, `Player model rejected` or `Player model conflict` in `runtime/logs/unity-game.log`. The standalone AppImage keeps the log under `~/.config/ACRecomp/project-0.4.5-<build>/source/` or your configured XDG config directory. RecompLauncher uses `recompdata/`.

## Black screen or stutter

Start from the title screen with Vulkan at native resolution and replacement packs off. Try OpenGL next. Add graphics options back one at a time. For slow replacement movies try 720p. Keep compatible cached files between runs.

If the problem continues, report the package version, OS, GPU and driver, disc revision, renderer, affected screen and steps to reproduce it. Note whether the BIOS or game logo appeared. Review `logs/unity-game.log` and `logs/unity-player.log` in the active data folder. For managed setup, check `logs/setup.log`. Share relevant lines after removing personal information. Keep disc data, generated code, caches and saves private.
