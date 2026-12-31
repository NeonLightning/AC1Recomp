Hangar Clock 1.0.0
==================
For AC1Recomp by NeonLightning

Use AC1Recomp 0.4.2 or later with the ac.hud.v1 loader. The original
0.4.1 release predates this loader. No game rebuild is needed to add,
update or remove a HUD mod once you have a loader-enabled build.

Install
-------
When available in RecompLauncher’s GameBanana catalog, install Hangar
Clock once from the Mods tab. Let the launcher manage updates and removal.

For a manual install, use Open Mods Folder. Extract this ZIP into a new
Hangar Clock folder. Keep manifest.toml and hud.json side by side. The
resulting path under your data folder is

    mods/installed/Hangar Clock/manifest.toml

For the extracted Windows or Linux package, use the same path beside
ArmoredCoreLauncher. For the standalone AppImage, run it once,
then use Game > Local Mods > Open Mods Folder. The usual path is

    ~/.config/ACRecomp/project-0.4.2-<build>/source/mods/installed/Hangar Clock/

If you set XDG_CONFIG_HOME, use that directory in place of ~/.config.

Play
----
Start any of the three games. The session timer appears at the bottom
left. It starts with the first picture and includes pauses. Fast-forward
does not change its speed. The clock hides during the pause overlay
and custom loading screens.

In RecompLauncher choose Settings > Mods > Local Mods menu > Show before
Play. Choose elapsed time, 24-hour local time or both. Move the clock to
another corner if it covers a HUD element. Save & Play applies the choice.

For standalone play, select the game and choose Game > Local Mods.
Open Mods Folder and Refresh let you add this mod before you play.
Choose Save & Close to return to the launcher. Esc cancels changes.

You can also open the editor directly from a terminal

    ./ArmoredCoreLauncher --edit-local-mods armored-core

On Windows use .\ArmoredCoreLauncher.exe in PowerShell. For the AppImage,
use ./AC1Recomp-0.4.2-x86_64.AppImage as the command. Keep the arguments.
Use project-phantasma or master-of-arena to edit the other games.

To turn it off, clear Hangar Clock and save. To uninstall a manual copy,
close the game and remove only its Hangar Clock folder. Removing it leaves
your cards, states and other mods in place.

How it works
------------
manifest.toml defines the choices. hud.json selects the text, visibility,
style and layout. The bottom-right layout leaves room for the cache icon.
The clock moves above a warning if they would overlap.

To try a change, edit the accent color or the labels in hud.json and
relaunch the game. Keep a separate copy of your edits before updating.
This mod contains no game assets, patches, scripts or executables.
