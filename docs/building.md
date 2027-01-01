# Building AC1Recomp packages

[AC1Recomp](../README.md) · [Technical reference](../scripts/REFERENCE.md)

For a normal installation, use the [prebuilt packages](setup.md). The following commands are for maintainers working from the repository root on Linux.

Set `UNITY_EDITOR` to the Unity 6000.0.85f2 Editor binary. Use matching player modules and clean, separate output directories for Linux and Windows. Keep game discs, generated game code and personal data out of release packages.

## Linux

Install the Linux build dependencies and `glslc`. Build the player and regenerate the shader and file indexes.

~~~sh
xvfb-run -a bash unity/scripts/build-player.sh
python3 unity/shader.py
python3 unity/index.py
~~~

Review `unity/player.json` and `unity/sources.json`. Choose a fresh output folder, then create the AppImage and tarball.

~~~sh
AC1RECOMP_DIST_DIR="$PWD/dist/candidate" bash scripts/build_linux_packages.sh both /tmp
~~~

Run `python3 scripts/check_unity_install.py PATH` on the extracted tarball directory containing `ArmoredCoreLauncher`.

The Linux packaging tools use `$XDG_CACHE_HOME/recomp-appimage-tools` (normally `~/.cache/recomp-appimage-tools`). The first packaging run fetches missing tools and the [AppImage startup runtime](https://github.com/AppImage/type2-runtime/releases/tag/20251108). The builder verifies their hashes and passes the cached runtime to `appimagetool`. The finished AppImage embeds it along with the offline game compiler. Players supply their discs and can generate and play offline.

## Windows from Linux

Install the Windows Mono player module and the MinGW x64 toolchain. Keep the Linux player in `unity/build` and the Windows player in `unity/build-win`.

~~~sh
xvfb-run -a bash unity/scripts/build-windows-player.sh
python3 unity/index.py
~~~

Review `unity/windows-player.json`, then run `bash scripts/build_windows.sh`.

## Check offline setup

Use your own US AC1 1.0 CUE with matching BIN, or a CHD. Use fresh output directories outside the checkout. Each command needs exactly one matching package.

~~~sh
docker build -t ac1-jammy-runtime -f scripts/jammy/Runtime.Dockerfile scripts/jammy
disc="/path/to/Armored Core.cue"
bash scripts/test_cleanroom_build.sh dist/candidate/*.AppImage "$disc" "$HOME/ac1-appimage-test"
bash scripts/test_cleanroom_build.sh dist/candidate/*.tar.gz "$disc" "$HOME/ac1-tar-test"
~~~

These checks run game setup with networking disabled and verify the generated executable and its dependencies. Keep the test outputs private.

## Stock renderer checks

Run `bash scripts/test_stock_renderer.sh` on Linux with a C/C++ compiler and Python 3. It checks projection fallback, texture command order, Vulkan copy guards and PGXP with synthetic data. It does not measure gameplay FPS. Use the same save, camera, speed and graphics settings when timing a change in the player.

Thanks to [Aftonstjarna](https://github.com/Aftonstjarna/Armored-Core-PC/blob/624293d95a2a43fa8ca735d8268baaf64e384dfb/backend/psxgpu_hw.c#L1328-L1364), [Wyrelade](https://github.com/Rivarux/dw2_pc_port/blob/572ba29c7d7bcec527bd21ed1c63c3b0ac7ba8f3/backend/psxgpu_hw.c) and [nin9ball](https://github.com/nin9ball/Armored-Core-PC) for the renderer and replay references. Reviewing their projects led us to check redundant work in our own renderer. AC1Recomp now resets perspective once per textured triangle and binds both Vulkan texture sets together in the Unity player. These are local changes to PSXRecomp and the Unity integration.
