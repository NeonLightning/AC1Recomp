#!/usr/bin/env python3
"""Wrap existing, edited footage or a texture dump as one data-only Local Mod."""
import argparse
import json
from pathlib import Path
import re
import sys
import zipfile

# The embedded launcher Python runs in isolated mode. Only import the sibling
# validator from the installed SDK, never Python from the input directory.
sys.path.insert(0, str(Path(__file__).resolve().parent))
import gamebanana as gb


def build(source, output, kind, disc, package, name, author, version):
    gb.require(gb.manifest_id(package), "Use a lowercase package ID such as local.my-movies.")
    gb.require(re.fullmatch(r"[0-9]{1,9}(?:\.[0-9]{1,9}){2}", version), "Use a three-part version.")
    gb.require(all(0 < len(v.strip()) <= 120 and v.isprintable() for v in (name, author)),
               "Enter a short, single-line name and author.")
    gb.require(not gb.link(source) and source.is_dir(), "Choose a folder of edited files.")
    gb.require(output.suffix.lower() == ".zip", "Choose a .zip output filename.")
    movies = kind == "fmv"
    files = {}
    texture_kinds = {}
    for path in sorted(source.iterdir()):
        if gb.link(path) or not path.is_file():
            continue
        if movies:
            if not re.fullmatch(gb.SECTOR + r"\.(?:mp4|webm)", path.name):
                continue
            # As in the previous standalone format, MP4 wins over WebM.
            if path.stem in files and path.suffix == ".webm":
                continue
            files[path.stem] = path
        elif gb.register_texture(texture_kinds, disc, path.name):
            gb.require(path.stem.casefold() not in files, "Use one image per texture name.")
            files[path.stem.casefold()] = path
    gb.require(files, "No compatible files found directly in the input folder.")
    gb.require(len(files) <= (256 if movies else gb.MEDIA_FILES - 2), "Too many files in the pack.")
    gb.require(sum(path.stat().st_size for path in files.values()) < gb.ARCHIVE_LIMIT,
               "Split the assets into packs smaller than 1.5 GiB.")
    hook = gb.MOVIES if movies else gb.TEXTURES
    manifest = f'''format_version = 11
id = "{package}"
version = "{version}"
name = {json.dumps(name, ensure_ascii=False)}
author = {json.dumps(author, ensure_ascii=False)}
description = "Local {kind} pack for {disc}."
resolver = "declarative"
save_compatibility = "shared"

[[target]]
game_id = "{gb.DISCS[disc]}"

[[feature]]
id = "{kind}"
name = {json.dumps(name, ensure_ascii=False)}
group = "Video"
default_enabled = true

[[plugin]]
feature = "{kind}"
id = "{hook}"
netplay = "host_only"
'''
    note = (f"{name} {version} by {author}\nFor AC1Recomp by NeonLightning, {disc}.\n"
            "Requires the media mod hooks. Choose Game > Local Mods > Install ZIP, then enable this mod.\n"
            "To remove it, close the game and move the package out of mods/installed.\n"
            "Keep any files derived from game discs private.\n")
    if not movies and any(path.name.startswith(("detail-", "detaila-")) for path in files.values()):
        note += "Detail patches require a compatible player and the matching local texture on your disc.\n"
    with output.open("xb") as dest:
        try:
            with zipfile.ZipFile(dest, "w", compression=zipfile.ZIP_STORED) as zipped:
                zipped.writestr("manifest.toml", manifest)
                zipped.writestr("README.txt", note)
                if movies:
                    table = {key: path.name for key, path in files.items()}
                    zipped.writestr("fmv.json", json.dumps({"format": 1, "movies": {disc: table}}, indent=2))
                for path in files.values():
                    with path.open("rb") as src:
                        gb.check_header(kind + "/" + path.name, src.read(16), path.stat().st_size)
                    if not movies:
                        gb.require(path.stat().st_size <= gb.EXPANDED_LIMIT, "Texture exceeds 64 MiB.")
                    zipped.write(path, ("fmv/" if movies else f"textures/{disc}/") + path.name)
            gb.require(dest.tell() <= gb.ARCHIVE_LIMIT, "Pack exceeds the 1.5 GiB ZIP limit.")
        except BaseException:
            dest.close()
            output.unlink(missing_ok=True)
            raise
    return len(files)


def main():
    parser = argparse.ArgumentParser(
        description=__doc__,
        epilog="For a detail patch, prepend detail- (RGB) or detaila- (RGBA, 0.4.6+) to the complete texpage- or texupload- PNG dump name. "
               "For P4/P8, calculate the CLUT hash from P0 through the highest used color. "
               "Keep originals outside the input folder. Use one image or patch per key and disc.")
    parser.add_argument("kind", choices=("fmv", "textures"))
    parser.add_argument("disc", choices=tuple(gb.DISCS))
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--id", required=True)
    parser.add_argument("--name", required=True)
    parser.add_argument("--author", default="Local user")
    parser.add_argument("--version", default="1.0.0")
    args = parser.parse_args()
    try:
        count = build(args.source, args.output, args.kind, args.disc, args.id, args.name, args.author, args.version)
    except (OSError, gb.Problem, ValueError, zipfile.LargeZipFile) as exc:
        parser.error(str(exc))
    print(f"Packed {count} files in {args.output}. Install with Game > Local Mods > Install ZIP.")


if __name__ == "__main__":
    main()
