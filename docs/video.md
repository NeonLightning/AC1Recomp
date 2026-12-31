# Video and audio

[AC1Recomp](../README.md) · [Replacement packs](replacements.md) · [Troubleshooting](troubleshooting.md)

## Choose a renderer

Start with **Video → Display → Renderer → Vulkan** and **4× internal resolution**. OpenGL is also available. The Unity player needs a Vulkan-capable GPU and driver even when the game renderer is OpenGL.

| Goal | Setting |
| --- | --- |
| Sharper 3D graphics | Open **Video → Resolution & PGXP** and raise **Internal resolution**. The limit is 12×, subject to GPU memory and hardware limits. |
| Smoother demanding scenes | Enable **Dynamic resolution** and choose a lower minimum. Window size controls the output dimensions separately. |
| Less geometry wobble | Enable **PGXP Precision**. Use **Perspective textures** for warped surfaces. |
| Less distant shimmer | Enable **Mipmap emulation**. Try 4× or 8× anisotropic filtering for angled surfaces. |
| Wider view | Choose 16:9 or 21:9. AC1 keeps some menus at 4:3. On either AC1 revision try **Camera distance** at 150% for a wider chase view. |
| Borders and scanlines | Choose **Video → Textures & Bezels** and a preset or custom PNG/JPEG. Under **Video → Filters & CRT**, choose a screen model and adjust scanline strength. |

Vulkan and OpenGL support bezels, HD replacements and movie filters. The **xBR** texture filter requires OpenGL.

## Frame pacing

- **Lock to 30 FPS** limits presentation while simulation and audio continue at normal speed. Turn it off for full-rate presentation.
- **Frame interpolation** blends recent pictures. Disable it if you see trails.
- **Dynamic frame skipping**, where available, can reuse an unchanged Vulkan picture or skip a late threaded OpenGL frame in offline combat. Turn it off if motion looks uneven.

The 30 FPS lock disables interpolation and dynamic frame skipping. Use **Esc → Display** to try changes for the current session.

## Original movie scaling

Enable **Video → Filters & CRT → Image Filtering**, choose **Smoothing → Smooth**, then set **FMV filtering**. Try **Nearest** for pixel edges, **Bilinear** for softness, **Sharp bilinear** for crisp detail or **Bicubic** for smoother curves. **Smoothing → Sharp** forces nearest-neighbor scaling. Use **Esc → Movies** to adjust the original movie filter in play.

## Audio

**Enhanced Audio** raises the precision of the game’s audio mix at 44.1 kHz. Use **Audio** for levels and **Music** for custom soundtrack playback. **Playback** controls audio during fast-forward.
