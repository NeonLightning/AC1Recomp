<a id="making-a-local-mod"></a>

# Mod loader reference

[AC1Recomp](../README.md) · [All 25 mods](mods.md) · [How to make a mod](making-mods.md) · [Installation](setup.md#standalone-launcher)

Start with [Hangar Clock](making-mods.md#hangar-clock) for a HUD or [Solstice](making-mods.md#solstice) for a model. This reference covers the format 11 packages supported by AC1Recomp 0.4.6. When upgrading, run **Set Up** once per game.

| Hook | Required data | Reference |
| --- | --- | --- |
| `ac.hud.v1` | `hud.json` | [Labels, conditions and tokens](#hud-reference) |
| `ac.model.head.v1` | `head.glb` | [Player head](#replace-the-player-head) |
| `ac.model.parts.v1` | Named GLBs | [Slots and filenames](#replace-other-ac-parts) · [Export and fit](#glb-export-settings) |
| `ac.textures.v1` | `textures/<disc>/` | [Images](#movie-and-texture-mods) · [Detail patches](#texture-detail-patches) |
| `ac.fmv.v1` | `fmv.json` and `fmv/` | [Movie slots](#movie-and-texture-mods) |

[Game targets](#target-a-game) · [Priority and compatibility](#keep-existing-mods-working) · [Packaging](#package-for-recomplauncher-and-gamebanana)

## Movie and texture mods

The two host-only media hooks introduced in 0.4.3 still accept format 11 packs. Keep movie and texture packs separate from HUD and model ZIPs. Use format 11, `resolver = "declarative"`, `save_compatibility = "shared"` and one enabled feature. Set `netplay = "host_only"` in the plugin. The manifest targets a title, and the files select a [disc folder](replacements.md#capture-your-own-files).

| Manifest target | Disc folder names |
| --- | --- |
| `SCUS-94182` | `armored-core-1.0`, `armored-core-1.1` |
| `SLUS-00670` | `project-phantasma` |
| `SLUS-01030` | `master-of-arena` for both discs |

- **`ac.fmv.v1`** reads `fmv.json` at the package root and numeric MP4 or WebM filenames under `fmv/`. Map each starting sector to its filename. Multiple slots may share a video. Keep the source duration and aspect ratio. Use up to 256 slots per disc and a 64 KiB index. This example uses one video for two disc revisions.

```json
{
  "format": 1,
  "movies": {
    "armored-core-1.0": {"157932": "157932.mp4"},
    "armored-core-1.1": {"157932": "157932.mp4"}
  }
}
```

- **`ac.textures.v1`** reads PNG, JPEG and WebP images directly inside `textures/<disc>/`. Keep the complete `texpage-` or `texupload-` name from the dump. Preserve transparent pixels and use integer scale factors. The player combines up to 64 matching directories. The highest enabled package wins each shared key. Captures always go outside the mod.

The standalone media installer accepts a standard ZIP up to 1.5 GiB, 2 GiB expanded and 32,768 entries. Use only the required media, manifest, index for movies, and optional plain text or Markdown notes. Keep individual textures under 64 MiB. Test enable, disable, conflicts, missing entries and every targeted disc. Share only original or authorized material on GameBanana. Keep disc dumps and upscales of them local.

### Texture detail patches

Use a detail patch for an edit that needs the original texture. The player applies the changes in memory to a matching upload or page and palette. Players install the ZIP normally. They need no image tools.

1. Keep the original dump in a private folder. For indexed textures, use a verified `P0-N` range that includes every color in use. Changing a filename alone cannot widen a palette hash.
2. Prepare a PNG enlarged uniformly by 2×, 3× or 4×. Choose `detail-` for color changes with the original transparency, up to 1024 pixels per side. Choose `detaila-` on 0.4.6 or newer for changed transparency or larger textures, up to 2048 pixels per side.
3. Build the authoring tool with C++17 and libpng, then write the patch into your pack. Replace the example filenames with the complete names of your files.

```sh
c++ -O2 -std=c++17 scripts/make_texture_detail.cpp -lpng -o make-detail
dump=texpage-C16-0123456789ABCDEF-256x256-0-0-64x64.png
mkdir -p art
./make-detail "private/$dump" improved.png "art/detail-$dump"
```

For an RGBA patch change the output to `"art/detaila-$dump"`. Keep all four channels intact. Optimizers that discard RGB where alpha is zero corrupt the patch.

Package the `art` folder with the [texture packer](#pack-an-existing-folder). Keep both inputs private. Use only one full image or detail patch per key in a package. You can put an override in a separate, higher-priority package. Test normal loading and a savestate restore on both renderers.

For alternative tools, write an opaque RGB PNG for `detail-` or an 8-bit RGBA PNG for `detaila-`. Store `(improved − native + 128) mod 256` in every encoded channel relative to the nearest native pixel. Expand five-bit colors with `(value × 255 + 15) ÷ 31` using integer division. Native alpha is 0 for a zero pixel, 143 for a semitransparent draw with the ST bit set and 255 otherwise. The RGB format always retains native alpha.

### Pack an existing folder

From the source checkout or packaged `runtime/` folder, use Python 3.11 or later. The installed tools also include Python. Point the builder at the folder containing the edited files. It writes a new ZIP and leaves its inputs alone.

```sh
python3 scripts/pack_media.py fmv armored-core-1.0 ./movies ./intro.zip --id local.intro --name "My intro"
python3 scripts/pack_media.py textures project-phantasma ./art ./garage.zip --id local.garage --name "Garage art"
```

Use `--author` and `--version` to set the credit and version. For a cross-revision pack, unpack the ZIP, add the matching disc table or image folder, and zip its contents again. Keep separate packs for material that differs. The original files are never needed by the installer.

## Keep existing mods working

**Local Mods** saves `mod_order` as an ordered array of package IDs in `runtime/features/state.toml`. The first matching enabled package wins a movie sector, texture key or model slot. A second claim inside the same package is still ambiguous. Keep one definition per key. Mod authors do not need to add a priority field or change their manifests.

The launcher keeps the first occurrence of each saved ID, remembers disabled or absent packages and appends unlisted packages in ID order. Check both orders and disable the higher package to test fallback.

Keep the package, feature and option IDs stable across releases. Keep previously published hook versions working when adding a new hook. The launcher supports both `mods/installed/<folder>/manifest.toml` and `mods/installed/<id>/<version>/manifest.toml`. If the player has pinned a version, keep that selection. User choices stay in `runtime/features/state.toml`.

Before changing the loader or shipping a build, run `python3 -B scripts/test_mod_compatibility.py --archives /path/to/mod-zips` against the eleven unmodified [0.4.2 ZIPs](https://github.com/NeonLightning/AC1Recomp/releases/tag/0.4.2). The check verifies release hashes, both layouts, title selection, saved choices, HUD output and model parsing. Run `scripts/test_gamebanana.py` and `scripts/test_media_mods.py` with Python for installer and media changes.

## Try a change without rebuilding

The [walkthrough](making-mods.md) covers editing, installing and packaging both working examples. For a quick local change, edit the accent color in [Hangar Clock](making-mods.md#hangar-clock) or a material on the [Solstice helmet](making-mods.md#solstice), then restart the game.

Keep `resolver = "declarative"`, `save_compatibility = "shared"` and `netplay = "host_only"` for a cosmetic overlay. For a HUD mod, the `[[plugin]]` entry names the owning feature and uses `id = "ac.hud.v1"`. Its option IDs are local to that feature. A folder can be renamed without changing its package ID. Built-in IDs are reserved. When an option has a boolean `disabled_by` switch turned on, the HUD receives its default. Turning the switch off restores the player's saved choice.

## Target a game

Use the title ID in each `[[target]]` block. A HUD that works in all three games can use `game_id = "*"`.

| Title | `game_id` |
| --- | --- |
| Armored Core 1.0 and 1.1 | `SCUS-94182` |
| Project Phantasma | `SLUS-00670` |
| Master of Arena, both discs | `SLUS-01030` |

The ID stays the same when the player changes discs. Use `disc_sha256` to identify a specific disc image for a data overlay. Swapping discs does not activate a different overlay plan.

## HUD reference

The player reads the enabled feature's options and the UTF-8 file `hud.json` beside its manifest at startup. A document has `format` set to `1` and one to eight entries in `labels`. Each label needs an anchor and plain, single-line text.

| Field | Values |
| --- | --- |
| `anchor` | Combine `top` or `bottom` with `-left`, `-center` or `-right`. Use `$corner` to read the selected value of an option named `corner`. |
| `when` | All listed conditions must hold. Use `paused`, `loading`, `movie`, `combat`, `focused` or `error`. Prefix one with `!` to invert it. Omit the list to draw on every frame. |
| `text` | Up to 192 characters. Tokens include `{width}`, `{height}`, `{package}`, `{feature}`, `{uptime.hours}`, `{uptime.minutes}`, `{uptime.seconds}`, `{local.hour}`, `{local.minute}` and `{local.second}`. Elapsed time uses real seconds from the first picture. |
| `variants` | Each entry has `option`, `equals` and `text` strings. The first matching entry overrides the base text. |
| `color`, `background`, `accent` | Use `#RRGGBB` or `#RRGGBBAA`. Defaults are white text, clear background and no accent stripe. |
| `fontSize`, `margin` | Font size is 8–36 at 720p, default 14. Margin is 0–128 pixels. |
| `avoid` | Up to eight rules, applied in order. Each specifies a `target`, an `edge` and a `gap` of 0–128 pixels. |

Rules act only on overlap. Choose `cache-slot` for the icon's reserved space, `cache` for a visible status or warning, `fps` for the counter and `labels` for earlier visible labels. Choose `left`, `right`, `above` or `below` for the edge. The player clamps the final position to the screen. Hangar Clock puts its bottom-right layout to the left of the icon and moves up for larger warnings. All these choices live in the mod.

The hook accepts up to 16 active HUD features, 32 labels in total and 32 options per feature. Keep each JSON file under 16 KiB and at most eight levels deep. Check the Unity player log for `HUD mod loaded` or `HUD mod skipped` when diagnosing a package. The hook reads data only. It cannot run scripts, load libraries or modify game memory.

## Replace the player head

Use **Solstice** as a starting point. It puts a turquoise, finned helmet on the player's AC in single-player missions, AC Test and Arena. The selection follows the pilot across equipment changes. The garage, opponents, replays and Link VS keep their original appearance. The fitted head still determines AP, weight and functions.

1. Copy [examples/solstice](../examples/solstice) to a fresh folder. Give it a unique package ID, name and author in `manifest.toml`. Keep the `ac.model.head.v1` plugin ID and the title IDs you support.
2. Replace `head.glb` with an original rigid [binary glTF 2.0](https://www.khronos.org/gltf/) model. Position the neck at the origin with +Y up and +Z forward. Work in metres. Solstice is about 1.74 m high and 3.42 m wide including the fins.
3. Put the folder in `mods/installed/`, refresh Local Mods and enable one head replacement. Start a mission. Use the chase camera to check the silhouette and turn the AC to check alignment. Restart the game after changing files.

## Replace other AC parts

The nine additional Solstice packs work independently. To build your own pack, copy a matching example, such as [Solstice Arms](../examples/solstice-arms). In `manifest.toml`, change the package ID, title and author. If you change the feature ID, update `[[plugin]].feature` to match. Keep the plugin ID `ac.model.parts.v1`, `netplay = "host_only"` and `save_compatibility = "shared"`. Use only the GLBs you want to replace. Put them beside the manifest.

To give a full model one on/off switch, declare one feature and assign its ID to both `[[plugin]]` entries, `ac.model.head.v1` and `ac.model.parts.v1`. The launcher shows one checkbox. Both hooks follow it on the next game start.

For **paired** names, append `-left.glb` and `-right.glb` to each stem. Either side can be used alone. Left and right follow the pilot.

| Pack | Files or paired stems | When you see it |
| --- | --- | --- |
| Core | `torso.glb` | The chest and back shell |
| Arms | Paired `shoulder`, `upper-arm`, `forearm` and a single `hand-left.glb` | Each section follows its own joint on ordinary arms |
| [Weapon Arms](../examples/solstice-weapon-arms) | Paired `weapon-arm` | One-piece guns mounted directly on the core |
| Weapon Arms | Paired `weapon-shoulder`, `weapon-upper-arm`, `weapon-forearm` | Jointed guns. The forearm includes the barrel. |
| Legs | `pelvis.glb`, paired `thigh`, `shin`, `foot` | Two-legged chassis |
| Legs | `pelvis.glb`, paired `quad-upper-front`, `quad-lower-front`, `quad-upper-rear`, `quad-lower-rear` | Four-legged chassis |
| Legs | `tank-base.glb` | A single body for both tracks |
| Boosters | Paired `booster` | Fitted thrusters, with the original exhaust effects |
| Rifle | `rifle-right.glb` | Separate right-hand weapon and glove. Weapon arms have no separate rifle. |
| Blade | `blade-left.glb` | Active beam during a compatible left-arm swing |
| Left back weapon | `back-weapon-left.glb`, `back-secondary-left.glb` | Main mount and its optional moving section |
| Right back weapon | `back-weapon-right.glb`, `back-secondary-right.glb` | Main mount and its optional moving section |

The player fits each rigid body mesh to the equipped part on each axis. Give it depth, remove stray vertices and keep the example’s proportions to avoid stretching. The head keeps its neck origin and fixed scale of 54 game units per metre. For a blade, put the base at zero, point the tip along −Y and set its width relative to its length. The beam scales uniformly. Empty slots stay empty. When different mods provide the same piece, the highest enabled mod with a valid model wins that slot. If one package claims the same piece twice, the slot keeps the game’s model.

In Blender, use metres at unit scale 1. Face the model toward −Y with +Z up, apply transforms and export with **+Y Up**. Check normals after mirroring. For a quick preview, open `Solstice.html` beside the sample ZIPs in a browser. It works offline. Select a pack, choose **See on rig**, then switch chassis and arm types. Weapon arms replace the ordinary arms, rifle and blade. The pose is illustrative. Check the fit on your loadout in AC Test.

## GLB export settings

- Apply transforms, join the geometry into a single mesh on one root node and export indexed triangles. Use float32 positions, unsigned 8-, 16- or 32-bit indices and one embedded binary buffer.
- Give each material an opaque `baseColorFactor` for flat rendering. Bake the transforms. Omit embedded images, texture references, animation, skins, morph targets, compression and required extensions.
- Stay within 1 MiB, 128 KiB of JSON, 32 material groups, 4,096 positions and 4,096 triangles. Keep each coordinate within ±8 metres. Remove degenerate faces.

Missing or unsupported replacements can leave the original appearance. Avoid duplicate claims for one slot inside a package. Put your preferred replacement first in Local Mods. Check `runtime/logs/unity-game.log` for `Player model loaded`, `Player model rejected` or `Player model conflict`. The file is read when you start a game. No model code runs from the mod.

### Optional artwork and fit

Use the same `ac.model.head.v1` and `ac.model.parts.v1` hooks. Existing solid-color packs work unchanged. Rebuild the game with 0.4.5 or newer to enable artwork, fit and floor shadows.

- **Paint a part.** Put an opaque PNG beside its GLB, for example `torso.albedo.png` with `torso.glb`. Export one float32 `TEXCOORD_0` pair per position in the range 0–1, with the origin at the upper left. Both renderers use the artwork directly. Leave a solid color on every material for primitives without valid UVs or artwork.
- **Keep it small.** Use at most 1024 × 1024 pixels, 5 MiB per PNG and 32 MiB of decoded RGBA across active models. A 512 × 512 map uses 1 MiB decoded. Linked files and images with translucent pixels are ignored.
- **Adjust the fit.** On a body mesh, `meshes[0].extras.ac1Fit` can specify three-component `scale`, `extend` and `pivot` arrays in X, Y, Z order. Use at least one of `scale` (1/16–1.5) or `extend` (0–1.5 metres added after scaling). The pivot is a fraction of the original bounds, from 0 to 1, and defaults to the center. Final dimensions stay within 1/16–1.5 times the equipped part. Heads and blades retain their own fitting rules.
- **Check the tank joint.** The center of the tread assembly can sit ahead of or behind the torso. Give the turntable enough overlap for the shortest and longest chassis. Check a hard turn in combat with more than one core. Keep unused vertices close to the visible mesh, since even a hidden corner can cross the near plane and bring back the original part.
- **Check shadows in motion.** In AC1 US 1.0 and 1.1, the player projects a simplified outline for each recognized replacement onto the game's floor. It draws the near side of the treads over the shadow. Missing or unrecognized floor passes and other games keep the original behavior.

<a id="package-a-mod-for-gamebanana"></a>

## Package for RecompLauncher and GameBanana

Put one mod in each ZIP. Place `manifest.toml`, the data files and a short `README.txt` at its root. Use a unique lowercase package ID, a three-part version and the format 11 declarative manifest from one of the [examples](making-mods.md#get-the-examples). Set the supported [game targets](#target-a-game).

The standalone launcher accepts one mod at the root or in a single wrapper folder. For model and HUD packs use standard ZIP compression, up to 32 MiB compressed, 64 MiB expanded and 256 entries. Include only the manifest, GLBs, JSON, text or Markdown notes, and optional JPEG or PNG images. Scripts, native libraries and symbolic links are unsupported. Test the same ZIP with **Mods → Install ZIP** before publishing. [Installation and updates](setup.md#standalone-launcher)

Run this from the project root, substituting your own source folder and archive name.

```sh
python3 psxrecomp/tools/psxmod_pack.py examples/hangar-clock HangarClock-1.0.0.zip
python3 psxrecomp/tools/psxmod_pack.py examples/solstice Solstice-1.0.0.zip
python3 psxrecomp/tools/psxmod_pack.py examples/solstice-arms SolsticeArms-1.0.0.zip
python3 psxrecomp/tools/psxmod_pack.py examples/solstice-weapon-arms SolsticeWeaponArms-1.0.0.zip
```

Give updates a higher semantic version. Test installation, disabling, updating and uninstalling with a clean profile. Keep backups of local edits outside the install folder because an update can replace that folder.

The [RecompLauncher folder loader](https://github.com/elripalda/RecompLauncher/blob/main/docs/DEVELOPERS.md#mods) looks for `manifest.toml`. The main release sets `mods.stores.gamebanana` to [Armored Core game ID 26866](https://gamebanana.com/games/26866). Individual mods do not need launcher changes. Players using the store will need its GameBanana plugin and a scan-approved download.

## Other replacement formats

A [disc overlay](../psxrecomp/psxmod.md#replace-disc-data-with-an-overlay) replaces a fixed range of bytes. It needs the right disc digest, original-range check and matching layout. A retail overlay cannot be applied to a live Undub mount. The player model hook works without a disc overlay.

Keep textures and movies inside the installed package. The [replacement folders](replacements.md#capture-your-own-files) hold local captures and [custom music](replacements.md#music).
