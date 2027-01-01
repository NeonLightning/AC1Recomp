# Video and audio

[AC1Recomp](../README.md) · [Replacement packs](replacements.md) · [Troubleshooting](troubleshooting.md)

## Choose a renderer

Start with **Video → Display → Renderer → Vulkan** and **4× internal resolution**. OpenGL is also available. The Unity player needs a Vulkan-capable GPU and driver even when the game renderer is OpenGL.

| Goal | Setting |
| --- | --- |
| Window and output size | **Video → Display → Window/Output** sets the game picture size. Borderless and fullscreen scale it up or down to fit the screen, preserving its shape. |
| Sharper 3D graphics | Open **Video → Resolution & PGXP** and raise **Render scale**. The limit is 12×, subject to GPU memory and hardware limits. |
| Smoother demanding scenes | Enable **Dynamic resolution** and choose a lower minimum. **Window/Output** stays independent. |
| Less geometry wobble | Enable **PGXP Precision**. Use **Perspective textures** for warped surfaces. |
| Less distant shimmer | Enable **Mipmap emulation**. Try 4× or 8× anisotropic filtering for angled surfaces. |
| Wider view | Choose 16:9 or 21:9. AC1 keeps some menus at 4:3. On either AC1 revision try **Camera distance** at 150% for a wider chase view. |
| Borders and scanlines | Choose **Video → Textures & Bezels** and a preset or custom PNG/JPEG. Under **Video → Filters & CRT**, choose a screen model and adjust scanline strength. |

Press **Esc → Display → Window/Output** to see the width and height for your aspect ratio. The same 1280-pixel width gives 1280×720 at 16:9 and 1280×960 at 4:3. **Esc → Graphics → Internal resolution** lists render multipliers with their reference heights, such as **4x (960p)**. The FPS counter shows the internal render size and the delivered output separately.

A 1280×720 output fills a 1920×1080 screen in fullscreen. A 1920×1080 output scales down to fit a 1280×720 screen. In windowed mode, **Window/Output** shows the size as you drag the window. **Ctrl+F** or **Alt+Enter** switches modes. A shortcut or drag leaves your saved preset intact. Match output to your display for the cleanest text.

Vulkan and OpenGL support bezels, HD replacements and movie filters. The **xBR** texture filter requires OpenGL.

Both US revisions of AC1 use the wide combat view for tank and quad legs as well as walkers. The radar grid, contact markers and the red and yellow mission boundary lines share a right-edge anchor. The targeting box stays centered. In Project Phantasma and Master of Arena, the left-hand meter keeps its label, colored fill and translucent empty section together as you spend energy. Arena opponents’ readouts stay below your AP digits. Camera distance changes how much of the AC you see and has no effect on HUD alignment. Startup dialogs and menus retain their original framing.

If road markings break up as the camera turns, try **Video → Resolution & PGXP → PGXP Precision** with **Geometry correction** and **Precise culling** enabled. These options change how the game draws polygons. A texture pack alone cannot close a gap between them.

## Frame pacing

- **Lock to 30 FPS** limits presentation while simulation and audio continue at normal speed. Turn it off for full-rate presentation.
- **Frame interpolation** blends recent pictures. Disable it if you see trails.
- **Dynamic frame skipping**, where available, can reuse an unchanged Vulkan picture or skip a late threaded OpenGL frame in offline combat. Turn it off if motion looks uneven.

The 30 FPS lock disables interpolation and dynamic frame skipping. Use **Esc → Display** to try changes for the current session.

## Original movie scaling

Enable **Video → Filters & CRT → Image Filtering**, choose **Smoothing → Smooth**, then set **FMV filtering**. Try **Nearest** for pixel edges, **Bilinear** for softness, **Sharp bilinear** for crisp detail or **Bicubic** for smoother curves. **Smoothing → Sharp** forces nearest-neighbor scaling. Use **Esc → Movies** to adjust the original movie filter in play.

## Audio

**Enhanced Audio** raises the precision of the game’s audio mix at 44.1 kHz. Use **Audio** for levels and **Music** for custom soundtrack playback. **Playback** controls audio during fast-forward.
