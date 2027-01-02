# How mods work and how to make one

[AC1Recomp](../README.md) · [All 25 mods](mods.md) · [Hangar Clock](#hangar-clock) · [Solstice](#solstice) · [Package and share](#package-and-share) · [Loader reference](modding.md)

**Hangar Clock** is the HUD example. You can change it with a text editor. **Solstice** is the model example. Start with the helmet, then use the other nine packs to see how parts attach to the AC. Both examples work in all three games.

## How the loader works

A mod is a folder containing `manifest.toml` and the files it describes. The launcher reads the manifest to find the mod’s name, supported games, switches and options. When the game starts, each enabled feature asks the player to use a built-in **hook**. A hook reads one kind of data, such as a HUD layout or a helmet model. These hooks read data only. They cannot run scripts or load code from a mod. You can make either example without compiling code or opening Unity.

| In the manifest | What it controls | Hangar Clock | Solstice helmet |
| --- | --- | --- | --- |
| Package `id` | Identifies the installed mod across updates | `ac1.hangar-clock` | `example.solstice` |
| `[[target]]` | Which games list it | `*` for all games | Three explicit [title IDs](modding.md#target-a-game) |
| `[[feature]]` | The switch the player sees | `clock` | `player-head` |
| `[[option]]` | Choices for that switch | `mode` and `corner` | No extra choices |
| `[[plugin]]` | The hook that reads the files | `ac.hud.v1` reads `hud.json` | `ac.model.head.v1` reads `head.glb` |

The `feature` field connects a hook to a switch. In Solstice, the following lines tell the player to read `head.glb` when the feature with `id = "player-head"` is on.

```toml
[[plugin]]
feature = "player-head"
id = "ac.model.head.v1"
netplay = "host_only"
```

The launcher remembers choices by ID in `runtime/features/state.toml`. The player checks enabled packs in [Local Mods order](mods.md#install-and-set-priority) for each model slot, texture or movie. HUD labels can appear together. Hangar Clock includes its own rules to move out of the way.

## Get the examples

1. [Download the example collection](https://github.com/NeonLightning/AC1Recomp/releases/download/0.4.6/AC1Recomp-0.4.6-mod-source.zip) and extract it. Use `examples/` for editable files, `packages/` for ready-to-install ZIPs and `Solstice.html` to preview the supplied models offline. You can also browse the [example folders on GitHub](https://github.com/NeonLightning/AC1Recomp/tree/master/examples).
2. Copy **one** example folder to a working directory outside `mods/installed/`. Keep the original for comparison. Open the copy’s `manifest.toml` in a plain-text editor.
3. Change the package `id`, `name` and `author` at the top. Give `[[feature]]` a distinct display `name` too. Keep its `id` and the matching `feature` values in the options and plugins. These IDs are local to your package. Leave the hook IDs as supplied.

Use a unique lowercase package ID for a new mod. If you are updating your own mod, keep its existing ID. The names below are for local practice. Keep `format_version = 11`, `resolver = "declarative"`, `save_compatibility = "shared"` and `netplay = "host_only"` in their original sections.

## Hangar Clock

Copy [examples/hangar-clock](https://github.com/NeonLightning/AC1Recomp/tree/master/examples/hangar-clock) to `my-clock/`. In [manifest.toml](https://github.com/NeonLightning/AC1Recomp/blob/master/examples/hangar-clock/manifest.toml), use `id = "local.my-clock"` and set both display names to `My Clock`.

**Make the clock show seconds in local time.** Open [hud.json](https://github.com/NeonLightning/AC1Recomp/blob/master/examples/hangar-clock/hud.json) in your copy. Find the first item in `variants`, where `equals` is `local`. Replace that object with the one below. Leave the comma between the two objects in place.

```json
{ "option": "mode", "equals": "local", "text": "LOCAL  {local.hour}:{local.minute}:{local.second}" }
```

Change `accent` from `"#ffa629"` to `"#30d2ff"` for a blue stripe. Save the file as UTF-8.

- **Show** sets `mode`. The player fills `{local.hour}`, `{local.minute}` and `{local.second}` from the computer’s clock. The original session timer uses real seconds since the first picture, including time spent paused. Fast-forward leaves its speed alone.
- **Position** sets `corner`. The label reads it through `"anchor": "$corner"`.
- **Visibility** comes from `when`. The `!loading`, `!paused` and `!error` conditions hide the clock during those states. The `avoid` rules move it around the cache icon, messages, FPS counter and other labels.

[Install your copy](#try-it-locally) and choose **Show → Local time (24h)**. Look for a blue stripe and a clock like `LOCAL  21:04:07`. Change **Position**, then pause. The clock should move to your chosen corner and hide while paused. The **Session timer** and **Timer and local time** choices still use their original text. [HUD fields and tokens](modding.md#hud-reference)

## Solstice

Copy [examples/solstice](https://github.com/NeonLightning/AC1Recomp/tree/master/examples/solstice) to `my-helmet/`. In [manifest.toml](https://github.com/NeonLightning/AC1Recomp/blob/master/examples/solstice/manifest.toml), use `id = "local.my-helmet"` and set both display names to `My Helmet`.

1. Import `head.glb` in Blender. For a first edit, change the **Turquoise** material’s base color and leave its alpha at 1. Keep the neck at the origin so the head stays on the body.
2. Export the selected helmet as binary glTF 2.0 with **+Y Up**. Save it as `head.glb` beside the manifest. Use a single rigid mesh, applied transforms, indexed triangles and opaque material colors. Omit animation, image textures and compression. Check the [GLB export limits](modding.md#glb-export-settings) before making a larger model.
3. [Install your copy](#try-it-locally). Put **My Helmet** above any other head replacement, save and restart. Check the color and neck alignment from the chase camera in AC Test or a mission. The Garage shows the equipped part. AP, weight and radar still come from that part.

**Try a different slot.** Start with [Solstice Arms](https://github.com/NeonLightning/AC1Recomp/tree/master/examples/solstice-arms) and keep just `shoulder-left.glb` alongside its manifest and README. Give the copy its own ID and names. The `ac.model.parts.v1` hook uses filenames to pick the slot, so only the left shoulder changes on ordinary arms. Left and right follow the pilot.

[Solstice Legs](https://github.com/NeonLightning/AC1Recomp/tree/master/examples/solstice-legs) shows the separate biped, quad and tank files. [Solstice Weapon Arms](https://github.com/NeonLightning/AC1Recomp/tree/master/examples/solstice-weapon-arms) covers integrated guns. The [slot list](modding.md#replace-other-ac-parts) also covers the core, boosters, rifle, blade, back weapons and how to put a whole AC on one switch.

## Try it locally

1. Close the game. In **Mods → Local Mods**, choose **Open Mods Folder**. Copy the whole working folder there. The manifest and data file should sit side by side.

   ```text
   mods/installed/
     my-clock/
       manifest.toml
       hud.json
       README.txt
     my-helmet/
       manifest.toml
       head.glb
       README.txt
   ```

2. Choose **Refresh**, enable your copy and disable the original while comparing. Choose **Save & Close** and launch the game. For [RecompLauncher](setup.md#recomplauncher), enable **Show before Play** and choose **Save & Play**.
3. After an edit, update the installed copy and restart the game. Once the game is set up with the current player, changing these files needs no rebuild. Disable the mod and restart to check that the original appearance returns.

| Problem | Check |
| --- | --- |
| Missing from the list | Check the selected game, the target ID and the location of `manifest.toml`. Choose **Refresh** after manual edits. |
| My clock looks unchanged | Select **Local time (24h)** and check the installed `hud.json`. Look for `HUD mod loaded` or `HUD mod skipped` in `runtime/logs/unity-game.log`. |
| I still see the old model | Check the equipped slot in combat, load order and filename. Look for `Player model loaded`, `Player model rejected` or `Player model conflict` in the log. |
| Already installed | Move the previous copy out of `mods/installed/` before importing a ZIP with the same package ID. Keep your working files elsewhere. |

## Package and share

Update `README.txt` with the mod name, version, credits, supported games, installation, how to see the change and how to remove it. Mention **AC1Recomp by NeonLightning**. Keep the original creators’ credits and include any required licenses. Share only material you have permission to distribute. Keep disc files, extracted art, game code and saves private.

ZIP the **contents** of one mod folder. When you open the ZIP, you should immediately see `manifest.toml` and its data files. With a source checkout you can use the [included packer](../psxrecomp/tools/psxmod_pack.py) instead. Run the command for your folder from the project root, with your working copy beside `examples/`.

```sh
python3 psxrecomp/tools/psxmod_pack.py my-clock MyClock-1.0.0.zip
python3 psxrecomp/tools/psxmod_pack.py my-helmet MyHelmet-1.0.0.zip
```

Move your manual install out of the mods folder, then use **Mods → Install ZIP** on the exact archive you plan to share. Check each supported game, saved settings, load order and disabling the mod. For updates, keep the same package, feature and option IDs and increase `version` in the manifest, for example from `1.0.0` to `1.0.1`. [RecompLauncher and GameBanana packaging](modding.md#package-for-recomplauncher-and-gamebanana)

## Textures, movies and music

For a texture pack, keep the full name from [Dump textures](replacements.md#capture-your-own-files). For a movie, match the original starting sector. The [media packer](modding.md#pack-an-existing-folder) writes the manifest and the correct disc folders for `ac.textures.v1` or `ac.fmv.v1`. Use a separate ZIP for each kind. [Custom music](replacements.md#music) uses the Audio settings and `replacements/`.
