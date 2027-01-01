#!/usr/bin/env python3
"""On-demand GameBanana catalog and offline ZIP import for AC1Recomp."""
from __future__ import annotations

import argparse
import hashlib
import io
import json
from pathlib import Path
import re
import shutil
import stat
import struct
import sys
import tempfile
import time
import tomllib
import urllib.error
import urllib.parse
import urllib.request
import zipfile
import zlib


GAME = 26866
SITE = "https://gamebanana.com"
API = SITE + "/apiv11/Mod/"
ARCHIVE_LIMIT = 1536 * 1024 * 1024
SMALL_ARCHIVE = 32 * 1024 * 1024
MEDIA_EXPANDED = 2048 * 1024 * 1024
MEDIA_FILES = 32768
CHUNK = 1024 * 1024
EXPANDED_LIMIT = 64 * 1024 * 1024
FILES_LIMIT = 256
PAGE_SIZE = 15
PLUGINS = {"ac.hud.v1", "ac.model.head.v1", "ac.model.parts.v1"}
MOVIES = "ac.fmv.v1"
TEXTURES = "ac.textures.v1"
MEDIA = {MOVIES, TEXTURES}
DISCS = {"armored-core-1.0": "SCUS-94182", "armored-core-1.1": "SCUS-94182",
         "project-phantasma": "SLUS-00670", "master-of-arena": "SLUS-01030"}
SECTOR = r"(?:0|[1-9][0-9]{0,5})"
TEXTURE_KEY = (r"tex(upload|page)-(ST)?(C16|P[48])-([a-fA-F0-9]{16})-(?:([a-fA-F0-9]{16})-)?"
               r"(\d+)x(\d+)-(\d+)-(\d+)-(\d+)x(\d+)(?:-P(\d+)-(\d+))?")
IMAGE = re.compile(TEXTURE_KEY + r"\.(?:png|jpe?g|webp)", re.ASCII | re.I)
DETAIL_PREFIXES = ("detail-", "detaila-")
DETAIL_IMAGE = re.compile("detaila?-" + TEXTURE_KEY + r"\.(?i:png)", re.ASCII)
ALLOWED = {".toml", ".glb", ".json", ".txt", ".md", ".png", ".jpg", ".jpeg"}
DEVICE = re.compile(r"(?:aux|con|nul|prn|com[1-9¹²³]|lpt[1-9¹²³]|conin\$|conout\$)(?:\.|$)", re.I)


class Problem(Exception):
    """Message safe to show verbatim in the launcher."""


def require(test, why):
    if not test:
        raise Problem(why)


def display(value, length=115):
    return " ".join(str(value).split()).replace("##", "# #")[:length]


def row(*fields):
    # Tabs delimit a single short record on the SDL process pipe.
    print("\t".join(display(field) for field in fields), flush=True)


def good_id(value):
    return type(value) is int and 0 < value <= 2147483647


def check_url(url):
    p = urllib.parse.urlsplit(url)
    require(p.scheme == "https" and p.port in (None, 443) and p.username is None
            and re.fullmatch(r"(?:[a-z0-9-]+\.)*gamebanana\.com", p.hostname or ""),
            "Unexpected download host. Open the mod page for details.")


class StoreRedirects(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        check_url(urllib.parse.urljoin(req.full_url, newurl))
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def fetch(url, limit, output=None, progress=False):
    check_url(url)
    headers = {"User-Agent": "AC1Recomp/0.4.6 (+https://github.com/NeonLightning/AC1Recomp)"}
    offset = output.tell() if output is not None else 0
    if offset:
        require(0 < offset < limit, "Download size does not match the listing.")
        headers["Range"] = f"bytes={offset}-"
    request = urllib.request.Request(url, headers=headers)
    timeout = 45 if output is not None else 15
    with urllib.request.build_opener(StoreRedirects()).open(request, timeout=timeout) as response:
        check_url(response.geturl())
        if offset:
            require(response.status == 206 and response.headers.get("Content-Range") ==
                    f"bytes {offset}-{limit - 1}/{limit}", "GameBanana could not resume this download.")
        else:
            require(response.status == 200, "GameBanana did not return the requested file.")
        if output is not None:
            digest = hashlib.md5(usedforsecurity=False)
            if offset:
                output.seek(0)
                for prefix in iter(lambda: output.read(CHUNK), b""):
                    digest.update(prefix)
                require(output.tell() == offset, "Download size does not match the listing.")
            left = limit - offset
            last = 0.0
            while left:
                chunk = response.read1(min(CHUNK, left))
                if not chunk:
                    break
                digest.update(chunk)
                output.write(chunk)
                left -= len(chunk)
                if progress and (not left or time.monotonic() - last >= 1.0):
                    last = time.monotonic()
                    done = limit - left
                    row("progress", f"Downloading {100 * done // limit}%  ({done / CHUNK:.1f} of {limit / CHUNK:.1f} MiB)")
            require(not left and not response.read(1), "Download size does not match the listing.")
            output.seek(0)
            return digest.hexdigest()
        data = response.read(limit + 1)
    require(len(data) <= limit, "The download is too large for the built-in installer.")
    return data


def query(resource):
    result = json.loads(fetch(API + resource, 2 * 1024 * 1024))
    require(isinstance(result, dict) and "_sErrorCode" not in result,
            "GameBanana returned an unexpected response. Try again later.")
    return result


def listed(item):
    return (isinstance(item, dict) and good_id(item.get("_idRow"))
            and item.get("_aGame", {}).get("_idRow") == GAME
            and item.get("_sModelName", "Mod") == "Mod"
            and item.get("_sInitialVisibility", "show") == "show"
            and not any(item.get(k) for k in ("_bIsTrashed", "_bIsWithheld", "_bIsPrivate",
                                               "_bIsObsolete")))


def catalog(page):
    require(1 <= page <= 1000, "Invalid catalog page.")
    query_args = urllib.parse.urlencode({"_aFilters[Generic_Game]": GAME, "_nPage": page, "_nPerpage": PAGE_SIZE})
    data = query("Index?" + query_args)
    require(isinstance(data.get("_aRecords"), list), "Unable to read the GameBanana catalog.")
    for item in data["_aRecords"][:PAGE_SIZE]:
        if listed(item):
            # The index indicates whether there is a rating. Only the full
            # profile provides its labels. Keep browsing to one request per page.
            name = item.get("_sName") or "Unnamed mod"
            if item.get("_bHasContentRatings") or item.get("_aContentRatings"):
                name = f"[Content warning] {name}"
            row("mod", item["_idRow"], name,
                item.get("_aSubmitter", {}).get("_sName") or "Unknown", item.get("_sVersion") or "-")
    if not data.get("_aMetadata", {}).get("_bIsComplete", True):
        row("more", page + 1)


def profile(mod):
    require(good_id(mod), "Invalid submission.")
    item = query(f"{mod}/ProfilePage")
    require(listed(item) and item["_idRow"] == mod, "This listing is unavailable for Armored Core.")
    return item


def blocked(file):
    if not (file.get("_sAvState") == "done" and file.get("_sAvResult") == "clean"):
        return "Waiting for scan" if file.get("_sAvState") == "pending" else "Scan did not pass"
    if file.get("_sAnalysisResult") not in (None, "ok"):
        return "Analysis pending or unavailable"
    if not str(file.get("_sFile", "")).lower().endswith(".zip"):
        return "ZIP required"
    if not good_id(file.get("_nFilesize")) or file["_nFilesize"] > ARCHIVE_LIMIT:
        return "Size unsupported"
    if not re.fullmatch(r"[0-9a-fA-F]{32}", file.get("_sMd5Checksum") or ""):
        return "Checksum unavailable"
    return ""


def active_files(record):
    return [item for item in (record.get("_aFiles") or [])
            if isinstance(item, dict) and good_id(item.get("_idRow")) and not item.get("_bIsArchived")]


def choices(mod):
    record = profile(mod)
    ratings = record.get("_aContentRatings")
    if ratings or record.get("_bHasContentRatings"):
        labels = ratings.values() if isinstance(ratings, dict) else ()
        text = ", ".join(v.strip() for v in labels if isinstance(v, str) and v.strip())
        row("rating", text if text and len(text) <= 115 else "See the mod page for all content warnings.")
    for file in active_files(record)[:32]:
        row("file", file["_idRow"], file.get("_sFile") or "Download", file.get("_sVersion") or "-",
            blocked(file) or "ready")


def download(mod, number, output, progress=False):
    # Large files can outlast several mirror connections. Retry one stall
    # without progress and bound the total. Recheck scan, file and range.
    original = None
    reconnects = 0
    stalled = False
    while True:
        start = output.tell()
        try:
            file = next((f for f in active_files(profile(mod)) if f["_idRow"] == number), None)
            require(file, "That file is no longer available. Refresh the list.")
            reason = blocked(file)
            require(not reason, reason)
            identity = file["_nFilesize"], file["_sMd5Checksum"].lower()
            require(original in (None, identity), "That file changed. Refresh the list.")
            original = identity
            digest = fetch(f"{SITE}/dl/{number}", identity[0], output, progress)
            require(digest == identity[1], "The download does not match the file listed on GameBanana.")
            return output
        except (urllib.error.URLError, TimeoutError, ConnectionError) as error:
            transient = (isinstance(error, (TimeoutError, ConnectionError))
                         or isinstance(getattr(error, "reason", None), (TimeoutError, ConnectionError))
                         or getattr(error, "code", None) in (408, 502, 504))
            advanced = output.tell() > start
            if not transient or reconnects >= 8 or (stalled and not advanced):
                raise
            stalled = not advanced
            reconnects += 1
            if progress:
                row("progress", "Reconnecting to GameBanana...")


def component(name):
    # Apply Windows naming rules even on Linux, including when /mods is shared.
    return (0 < len(name) <= 128 and name[-1] not in ". " and not DEVICE.match(name)
            and not re.search(r'[\x00-\x1f\x7f<>:"/\\|?*]', name))


def manifest_id(value):
    return (isinstance(value, str) and re.fullmatch(r"[a-z0-9_-][a-z0-9._-]{0,95}", value)
            and component(value))


def archive_files(zipped):
    entries = zipped.infolist()
    require(0 < len(entries) <= MEDIA_FILES, "ZIP has too many entries or is empty.")
    size, seen, contents = 0, set(), {}
    for info in entries:
        name = info.filename[:-1] if info.is_dir() else info.filename
        parts = tuple(name.split("/"))
        kind = stat.S_IFMT(info.external_attr >> 16)
        require(info.orig_filename == info.filename and len(parts) <= 8 and len(name) <= 225
                and all(component(p) for p in parts) and name.casefold() not in seen
                and kind in (0, stat.S_IFDIR if info.is_dir() else stat.S_IFREG),
                "Unsafe or duplicate path in ZIP.")
        seen.add(name.casefold())
        if info.is_dir():
            require(not info.file_size, "Invalid directory in ZIP.")
            continue
        size += info.file_size
        require(size <= MEDIA_EXPANDED and not info.flag_bits & 1
                and info.compress_type in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED),
                "Use a ZIP under 2 GiB expanded, with standard compression and no password.")
        require(Path(name).suffix.lower() in ALLOWED | {".mp4", ".webm", ".webp"}, "ZIP contains unsupported file types.")
        contents[parts] = info

    roots = [p[:-1] for p in contents if p[-1].casefold() == "manifest.toml"]
    require(len(roots) == 1 and len(roots[0]) <= 1, "Choose a single mod ZIP with one manifest.toml.")
    root = roots[0]
    require(all(path[:len(root)] == root and len(path) > len(root) for path in contents),
            "ZIP includes files outside the mod folder.")
    result = {"/".join(path[len(root):]): info for path, info in contents.items()}
    require("manifest.toml" in result and result["manifest.toml"].file_size <= 128 * 1024,
            "Missing or oversized manifest.toml.")
    return result


def validate(info, names, serial, builtins):
    identifier = info.get("id")
    require(manifest_id(identifier) and not (builtins / identifier).exists(),
            "Invalid package ID or conflict with a built-in feature.")
    require(info.get("format_version") == 11 and info.get("resolver") == "declarative"
            and info.get("save_compatibility") == "shared"
            and isinstance(info.get("name"), str) and info["name"].strip()
            and re.fullmatch(r"[0-9]{1,18}(?:\.[0-9]{1,18}){2}(?:-[\w.-]+)?", info.get("version", "")),
            "Choose a format 11 declarative AC1Recomp mod with a version number.")
    require(not info.keys() - {"format_version", "id", "name", "author", "version", "description",
                              "resolver", "save_compatibility", "target", "feature", "option", "plugin"},
            "Only data-only presentation mods can be installed here.")
    require(serial in {"SCUS-94182", "SLUS-00670", "SLUS-01030"}
            and any(t.get("game_id") in ("*", serial) for t in info.get("target", [])),
            "This package does not target the selected game.")
    features = set()
    for f in info.get("feature", []):
        require(manifest_id(f.get("id")) and f["id"] not in features
                and isinstance(f.get("name"), str) and f["name"].strip(),
                "The mod has an invalid feature.")
        features.add(f["id"])
    plugins = set()
    for plugin in info.get("plugin", []):
        require(plugin.get("netplay") == "host_only" and plugin.get("id") in PLUGINS | MEDIA
                and plugin.get("feature") in features and set(plugin) == {"id", "netplay", "feature"},
                "Only supported host-only presentation hooks can be installed here.")
        plugins.add(plugin["id"])
    require(plugins, "The mod needs at least one supported hook.")
    if "ac.hud.v1" in plugins:
        require("hud.json" in names, "Missing hud.json.")
    if "ac.model.head.v1" in plugins:
        require("head.glb" in names, "Missing head.glb.")
    if "ac.model.parts.v1" in plugins:
        require(any(n.endswith(".glb") and n != "head.glb" and "/" not in n for n in names),
                "No part models included.")
    return identifier, plugins


def link(path):
    return path.is_symlink() or (hasattr(path, "is_junction") and path.is_junction())


def installed_ids(folder):
    for mod in folder.iterdir():
        if link(mod) or not mod.is_dir():
            continue
        manifest = mod / "manifest.toml"
        candidates = [manifest] if manifest.exists() else (v / "manifest.toml" for v in mod.iterdir()
                                                          if not link(v) and v.is_dir())
        for candidate in candidates:
            if link(candidate) or not candidate.is_file() or candidate.stat().st_size > 512 * 1024:
                continue
            try:
                with candidate.open("rb") as f:
                    yield tomllib.load(f).get("id")
            except (ValueError, RecursionError):
                continue


def install_root(folder):
    require(folder.name == "installed" and folder.parent.name == "mods", "Invalid mods folder.")
    if link(folder.parent):
        # The AppImage retains user mods in preview-data across builds. Accept
        # only that exact link, with the same slot marker as preview_project.py.
        slot = folder.parent.parent.parent
        target = slot.parent / "preview-data/mods"
        require(slot.name == "project-preview" and folder.parent.parent.name == "source"
                and not link(target.parent) and not link(target)
                and folder.parent.is_symlink() and folder.parent.readlink() == target
                and (slot / ".owner").read_bytes() == b"AC1Recomp standalone preview v1\n",
                "Invalid link to the preview mods folder.")
        folder = target / "installed"
    require(not link(folder), "Choose a writable local mods folder.")
    return folder


def check_zip_size(source):
    size = source.seek(0, io.SEEK_END)
    require(0 < size <= ARCHIVE_LIMIT, "Select a ZIP no larger than 1.5 GiB.")
    # Bound the central directory before ZipFile allocates its member list.
    source.seek(max(0, size - 65557))
    tail = source.read(65557)
    at = tail.rfind(b"PK\x05\x06")
    require(at >= 0 and len(tail) - at >= 22, "Invalid ZIP directory.")
    disk, first, local, total, length, _, comment = struct.unpack_from("<HHHHIIH", tail, at + 4)
    require(not disk and not first and 0 < local == total <= MEDIA_FILES and length <= 16 * 1024 * 1024
            and len(tail) - at == 22 + comment and tail[max(0, at - 20):max(0, at - 16)] != b"PK\x06\x07",
            "Use one standard ZIP with up to 32,768 entries.")
    source.seek(0)
    return size


def read_json(zipped, entry, limit):
    require(entry and 0 < entry.file_size <= limit, "Missing or oversized mod data.")
    value = json.loads(zipped.read(entry).decode("utf-8"))
    require(isinstance(value, dict) and type(value.get("format")) is int and value["format"] == 1,
            "Invalid mod data format.")
    return value


def texture_key(name):
    """Return a normalized native key, so zero-padded crops still identify the same texture."""
    detail = name.startswith(DETAIL_PREFIXES)
    if detail and not component(name):
        return None
    match = (DETAIL_IMAGE if detail else IMAGE).fullmatch(name)
    if not match:
        return None
    kind, st, mode, source, palette, sw, sh, x, y, w, h, low, high = match.groups()
    sw, sh, x, y, w, h = map(int, (sw, sh, x, y, w, h))
    if low is not None:
        low, high = int(low), int(high)
    # Keep legacy imports permissive. A detail patch needs the precise
    # footprint and CLUT accepted by valid_key in duckstation_texture_pack.cpp.
    if detail:
        # Source width is in 16-bit VRAM words. Crops are in pixels.
        ppw = {"P4": 4, "P8": 2, "C16": 1}[mode]
        if not (0 < sw <= 1024 and 0 < sh <= 512 and w and h
                and x % ppw == w % ppw == 0 and x + w <= sw * ppw and y + h <= sh):
            return None
        if kind == "page" and (sw * ppw != 256 or sh != 256):
            return None
        if mode == "C16":
            if palette is not None or low is not None:
                return None
        # The player hashes high-low+1 words starting at CLUT entry zero.
        # A nonzero low would leave some of the patch's colors unguarded.
        elif palette is None or low != 0 or high >= (16 if mode == "P4" else 256):
            return None
    return (kind.lower(), bool(st), mode.upper(), source.lower(), palette and palette.lower(),
            sw, sh, x, y, w, h, low, high)


def register_texture(seen, disc, name):
    """Recognize a texture and reject ambiguous detail selectors within one disc."""
    key = texture_key(name)
    if key is None:
        if re.match(r"(?:detaila?-)+tex(?:page|upload)-", name, re.I | re.ASCII):
            raise Problem("Use detail- or detaila- with a PNG dump name. Indexed patches need a palette hash "
                          "covering P0 through the highest used color.")
        return False
    # Retain legacy full-image handling in both the importer and the packer.
    detail = name.startswith(DETAIL_PREFIXES)
    if (disc, key) in seen:
        require(not (detail or seen[disc, key]), "Use one image or detail patch per texture key and disc.")
    seen[disc, key] = detail
    return True


def media_files(zipped, names, info, plugins):
    require(plugins <= MEDIA, "Package movie and texture mods separately from models and HUDs.")
    targets = {target.get("game_id") for target in info["target"]}
    expected = {"manifest.toml"}

    def disc_ok(disc):
        return disc in DISCS and ("*" in targets or DISCS[disc] in targets)

    if MOVIES in plugins:
        movies = read_json(zipped, names.get("fmv.json"), 65536).get("movies")
        require(isinstance(movies, dict) and movies, "Invalid movie map.")
        expected.add("fmv.json")
        for disc, table in movies.items():
            require(disc_ok(disc) and isinstance(table, dict) and 0 < len(table) <= 256,
                    "Movie map does not match the target disc.")
            for key, value in table.items():
                require(re.fullmatch(SECTOR, key) and isinstance(value, str)
                        and re.fullmatch(SECTOR + r"\.(?:mp4|webm)", value),
                        "Use numeric sector keys and MP4 or WebM filenames in fmv.json.")
                expected.add("fmv/" + value)
        require(expected <= names.keys(), "A video referenced by fmv.json is missing.")
    if TEXTURES in plugins:
        images = {}
        for name in names:
            if not name.startswith("textures/"):
                continue
            parts = name.split("/")
            require(len(parts) == 3 and disc_ok(parts[1]) and register_texture(images, parts[1], parts[2]),
                    "Use textures/<disc>/<dump filename> with PNG, JPEG or WebP images.")
            require(names[name].file_size <= EXPANDED_LIMIT, "Texture exceeds 64 MiB.")
            expected.add(name)
        require(images, "Missing texture files.")
    for name, entry in names.items():
        if name not in expected:
            require("/" not in name and Path(name).suffix.lower() in {".md", ".txt"}
                    and entry.file_size <= 128 * 1024, "Unreferenced file in media pack.")


def check_header(name, data, size):
    ext = Path(name).suffix.lower()
    if ext == ".glb":
        require(size >= 20 and data[:8] == b"glTF\x02\x00\x00\x00"
                and int.from_bytes(data[8:12], "little") == size, "Invalid GLB model.")
    if ext == ".mp4":
        require(size >= 16 and data[4:8] == b"ftyp", "Invalid MP4 video.")
    if ext == ".webm":
        require(data.startswith(b"\x1a\x45\xdf\xa3"), "Invalid WebM video.")
    if name.startswith("textures/"):
        require((ext == ".png" and data.startswith(b"\x89PNG\r\n\x1a\n"))
                or (ext in {".jpg", ".jpeg"} and data.startswith(b"\xff\xd8\xff"))
                or (ext == ".webp" and data[:4] == b"RIFF" and data[8:12] == b"WEBP"),
                "Texture does not match the image file type.")


def install(data, folder, serial):
    source = io.BytesIO(data) if isinstance(data, bytes) else data
    size = check_zip_size(source)
    folder = install_root(folder)
    builtins = Path(__file__).resolve().parents[1] / "features" / "bundled"
    with zipfile.ZipFile(source) as zipped:
        names = archive_files(zipped)
        info = tomllib.loads(zipped.read(names["manifest.toml"]).decode("utf-8"))
        identifier, plugins = validate(info, names, serial, builtins)
        if plugins & MEDIA:
            media_files(zipped, names, info, plugins)
        else:
            require(size <= SMALL_ARCHIVE and len(zipped.infolist()) <= FILES_LIMIT
                    and sum(entry.file_size for entry in names.values()) <= EXPANDED_LIMIT
                    and all(Path(name).suffix.lower() in ALLOWED for name in names),
                    "Use a model or HUD ZIP up to 32 MiB, 64 MiB expanded and 256 entries.")
        dest = folder / identifier
        folder.mkdir(parents=True, exist_ok=True)
        conflict = "Already installed. Move the old mod out of mods/installed before replacing it."
        require(not link(dest) and not dest.exists() and identifier not in installed_ids(folder), conflict)
        # Stage entirely outside the scanned directory. Never hold an entire movie in memory.
        with tempfile.TemporaryDirectory(prefix=".import-", dir=folder.parent) as work:
            staged = Path(work) / identifier
            for name, entry in names.items():
                path = staged / name
                path.parent.mkdir(parents=True, exist_ok=True)
                if name == "hud.json":
                    read_json(zipped, entry, 16384)
                with zipped.open(entry) as inp, path.open("xb") as output:
                    header = inp.read(16)
                    check_header(name, header, entry.file_size)
                    output.write(header)
                    shutil.copyfileobj(inp, output, CHUNK)
                    require(output.tell() == entry.file_size, "Incomplete file in ZIP.")
            require(not link(dest) and not dest.exists(), conflict)
            staged.rename(dest)
    return info["name"]


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_subparsers(required=True, dest="command")
    modes.add_parser("list").add_argument("page", type=int)
    modes.add_parser("files").add_argument("mod", type=int)
    remote = modes.add_parser("install")
    remote.add_argument("mod", type=int)
    remote.add_argument("file", type=int)
    remote.add_argument("--progress", action="store_true")
    local = modes.add_parser("local")
    local.add_argument("archive", type=Path)
    for sub in (local, remote):
        sub.add_argument("folder", type=Path)
        sub.add_argument("serial")
    args = parser.parse_args(argv)
    try:
        if args.command == "list":
            catalog(args.page)
        elif args.command == "files":
            choices(args.mod)
        else:
            if args.command == "install":
                parent = install_root(args.folder).parent
                parent.mkdir(parents=True, exist_ok=True)
                with tempfile.TemporaryFile(dir=parent) as temp:
                    download(args.mod, args.file, temp, args.progress)
                    if args.progress:
                        row("checking", "Verifying and installing ZIP...")
                    name = install(temp, args.folder, args.serial)
            else:
                require(args.archive.is_file() and args.archive.suffix.lower() == ".zip", "Select a mod ZIP file.")
                with args.archive.open("rb") as f:
                    name = install(f, args.folder, args.serial)
            row("ok", "Installed " + name + ". Check the settings below.")
        return 0
    except Problem as e:
        row("error", str(e))
    except urllib.error.HTTPError as e:
        row("error", f"GameBanana returned HTTP {e.code}. Try again later.")
    except (urllib.error.URLError, TimeoutError, ConnectionError):
        row("error", "Could not reach GameBanana. Check your connection or install a local ZIP.")
    except OSError:
        row("error", "Could not read or write the mod. Check file permissions and free space.")
    except (AttributeError, TypeError, KeyError, ValueError, RuntimeError, OverflowError, zlib.error, zipfile.BadZipFile, EOFError):
        row("error", "The file or response is invalid. Use a single AC1Recomp mod ZIP.")
    return 1


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", newline="\n")
    sys.exit(main())
