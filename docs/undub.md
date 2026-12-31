# Japanese voices with Undub

[AC1Recomp](../README.md) · [Disc setup](setup.md) · [Save compatibility](saves.md)

**The Armored Core US 1.1 Undub patch works with an original US 1.0 disc through the standalone launcher's live Undub feature.** The launcher adapts the 1.1 patch while the game reads the disc. Your image stays unchanged.

## Import the patch

1. Finish normal setup with your original US image. For AC1, either **1.0 (SCUS-94182)** or **1.1 (SLUS-01323)** works.
2. Extract the relevant Xdelta from [swosho’s UNDUB v1.1-beta patches](https://www.reddit.com/r/armoredcore/comments/pm8j6f/undub_patches_for_the_entire_1st_gen/). The importer checks the contents of the patch.
3. In **Armored Core Launcher**, select the game and open **System → General & Undub → Import Xdelta**. Select the extracted `.xdelta` file. Let indexing finish.
4. Check for **Imported** beside the correct disc. Enable **Undub**, then press **Play**. To return to English, turn it off and relaunch with your original image.

| Game | Files to import |
| --- | --- |
| Armored Core 1.0 or 1.1 | The same AC1 US 1.1 patch, once |
| Project Phantasma | The Project Phantasma patch |
| Master of Arena | Import the Disc 1 and Disc 2 patches separately. Check **Imported** on both before swapping discs. |

## External patching and prepatched images

Applying the AC1 Xdelta directly with an external patcher requires the **US 1.1 rerelease**. For US 1.0 use the live import above.

If you already have a supported prepatched image, select it during setup and leave **Undub** off. To switch back to the original image, select it and rerun setup. Project Phantasma and both Master of Arena discs support read-ahead with either live Undub or the recognized prepatched images.

**Save to a memory card before changing voices.** A savestate expects the same disc layout it was created with. Restoring it under a different layout can stall at a briefing. [Troubleshoot patch and restore errors](troubleshooting.md#undub).
