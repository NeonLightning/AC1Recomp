# Saves and upgrades

[AC1Recomp](../README.md) · [Setup](setup.md) · [Undub](undub.md)

**Imports from the original AC1Recomp are one-way.** Keep your original installation and a separate backup. A state written by the newer player may be unreadable in the older one.

## Find your save folder

In each standalone launcher check **System → Memory card folder**. A custom selection overrides these common locations.

| Installation | Save folder |
| --- | --- |
| Extracted ZIP or tarball | `saves/` beside the launcher in 0.4.2 and later, or `runtime/saves/` in the original 0.4.1 release |
| RecompLauncher | `recompdata/saves/` under its installation |
| Standalone AppImage | `~/.config/ACRecomp/project-<version>-<build>/source/saves/` |
| Standalone AppImage with reusable preview storage | `~/.config/ACRecomp/preview-data/saves/` |

On Linux, use `$XDG_CONFIG_HOME` in place of `~/.config` when set. A versioned AppImage can create a new folder after an update. Check the active folder in the launcher before copying anything.

For [Link VS](../LINK-VS.md#cards-and-profiles) on one PC, the first launcher uses the selected card folder. When the other seat selects that same folder, it gets a separate copy. Changes to the copy stay in its session folder.

## Import a copy

1. Finish setup for the same game in the new installation. Locate both save folders, close both players and launchers, then back up each folder separately.
2. Copy `card1.mcd` and `card2.mcd` to the new save folder. Use an empty folder if you have progress in both installations. Each file contains a whole raw PlayStation memory card. Replacing one overwrites every save on that card. All three games share the cards. Each game determines which data it can import.
3. For offline savestates, copy the matching BIOS subfolder such as `openbios/`. Preserve filenames, disc and slot numbers and file modification times. Copy each `.pst` with its `.thumb`, `.hdres`, `.pst.music` and `.pst.ra` companions when present. Skip any existing files you want to keep.
4. Start the same title, disc, revision and BIOS with the same **Undub** setting. For memory cards use the game’s **Load** command. For a state, press **Esc → System → State slot**, choose the slot and select **Load state**.
5. Check your progress. Use **Save state** in a different slot to keep the imported copy intact. **F7** opens the state menu.

The optional `.pst.ra` file restores in-progress [achievement](cheats.md#retroachievements) counters when the game and the state’s modification time match. A missing or mismatched file resets those counters.

Cosmetic models come from the enabled mods when a scene redraws. A state thumbnail may still show the appearance you had when you saved. Changing a model doesn't change which parts you own or have equipped.

Compatible legacy states are converted in memory. The player still checks the game, BIOS and state format. If it refuses a state, restore the original settings or use the older player to save to a memory card. Use a card when changing the disc layout or switching between English and Japanese voices. Copy only your save files to keep the new installation’s settings and build files.
