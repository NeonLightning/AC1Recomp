"""Master of Arena setup inputs. Only the verified Disc 1 image supplies code.

Both retail and Undub layouts on both discs were checked for each whole
region. Only the runtime chooses read coordinates, after a separate check
of the actual mounted view. No game data or private scan is required here.
"""
import hashlib
import json
from pathlib import Path
import re
import sys

SERIAL = "SLUS-01030"
STEM = "moa-missions-v1"
PLAN = Path(__file__).with_name("moa_overlay_plan.json")
PLAN_HASH = "7d60242fb3336b7dd7e8b7c067c55f1b28244282547c229ea93e7ccc5edfe828"
MISSION_HASH = "a2ff1885798ea92706c43ad1d454bbade65b5b336ad127ca0ecd54262c0854eb"
FOCUS_HASH = "270a71664d398c5894a21bcf14ff819c6de3b413a9a66466103ab342d024ed69"
IMAGE_SIZE = 700507920
IMAGE_SHA1 = "96f5fcc9513ca47b19fd44bd72ee51c65a55cd43"
ARCHIVE = [132530, 8650, "87756a25216f62873627d10a03a1fb563c4cf7c8e1b8efd6a4175c806753bb13"]
UNDUB_SIZE = 701865024
UNDUB_SHA1 = "ffe2d8d2493ff953a53f3db02718f42761e93af9"
UNDUB_ARCHIVE = [133106, 8801, "6bb3f5d89f7e7d2a6be0d751794582718d77f8e4743cd860cab3ca7834975c0f"]
# Relative sectors where the retail and Undub archive tables change their
# displacement, plus the end of each archive. Identical on both discs.
UNDUB_EXTENTS = (
    (1, 1), (372, 394), (560, 579), (915, 961), (1211, 1277),
    (2010, 2087), (2358, 2449), (2682, 2780), (3012, 3124), (3309, 3426),
    (3804, 3918), (4672, 4800), (5183, 5325), (5399, 5550), (8650, 8801),
)
EXECUTION = "81739d13d75d35beeb8b85897c1982706b913222e3015c069b1fc9e6d12fe1cb"
MANIFEST = "650ade8b06d89849a8b492cf6d2125390b822a4077afe2b2661f39f73b2f5f6b"
# Model-enabled Linux builds change GPU submission. Pair each reviewed
# execution identity with its own full manifest, even with the same compiler.
MODEL_EXECUTION = "a887647a4ae05b76ee2cea37ae08aa4416b26a1efe06d7e4897ed7632cf78f14"
MODEL_MANIFEST = "68c56ace8a2ba7b24e9fe08edf1b5c8b706627ee1c649107beae17e5a4902b5e"
# Windows uses its own execution contract. Verify both the identity and
# the full canonical manifest before a setup or live job can use this plan.
WINDOWS_EXECUTION = "b6b393b82e4a6a170cde752983c97a863cb15038cabce51f9f59e123b06aaa9f"
WINDOWS_MANIFEST = "b0bd55080aa9530a41a6f737bd7784dc47df3f0344e2d25d0ab1b06cf05bee31"
# The widescreen HUD changes GPU submission only. Keep the full pair
# platform-specific so a modified manifest still falls back safely.
HUD_EXECUTION = "f5bee3df6cc970e447c112e56d6520fd1b41e9377d0d667a803a8e944fd21e1d"
HUD_MANIFEST = "42528a17ff1a578acbfbe0c5d64b3cf5a73306e70284464a940c9a533c5681cb"
WINDOWS_HUD_EXECUTION = "0a2a1c64bb7f6a209eb6e9ed72246091b96ad492e2a3dc4482cc7cc38d93dc66"
WINDOWS_HUD_MANIFEST = "1576abf85848240e59e2ffbc696f7a820189786619ff1cbcdbf7051362cda286"
# Moving the translucent energy gauge changes only GPU submission.
# The same combat/CD plan applies to these exact player manifests.
ENERGY_EXECUTION = "f832164a0392598d3343ef9f1568edd7d230714c6284d9015276bc49a8b21123"
ENERGY_MANIFEST = "60ed652bfb874fc06f89e046fdeb41f9bc9865a462d2c28cb767dd8dac9ef7bb"
WINDOWS_ENERGY_EXECUTION = "c2f8033c2ea3e953c07952747d194fedaca21b4a35c2ca47bec038e82fab581b"
WINDOWS_ENERGY_MANIFEST = "af75fbb93905af473b33737721c6634363374124afd0d0a8769663c556133b29"
# Stock GPU submission now batches descriptor binds and projection resets.
# Only the reviewed renderer changed. Retain both compiler and full manifest checks.
BATCH_EXECUTION = "c11df0da0c5e84317159b2342d1caf1eec1e2d62df41f8fa2b64815ec669bf8d"
BATCH_MANIFEST = "396ecb8f737829cf6c42fc328f736b3ca2128541470c272fb2289184aeac7ae2"
WINDOWS_BATCH_EXECUTION = "dd0c27f49dcf322b0a5fececacdbfe2ee3150762089f0694ee52d567f9b7616f"
WINDOWS_BATCH_MANIFEST = "91385ce11dc1e9f8a46adb865bd0025b77caaa3f6ec2e083d23b2013c28085b3"
CACHE_TAG = "cg18_b6d419d7_gcc15c8ed0_f2"
MAPS = (10, 12, 14, 15, 17, 18, 19, 21, 23, 26, 27, 29)
REQUESTS = frozenset(range(33))
KEY = re.compile(r"[0-9A-F]{8}_[0-9A-F]{8}")


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def verify_player(manifest, folder, flavor, cps):
    require(manifest.is_file() and not manifest.is_symlink() and manifest.stat().st_size <= 65536,
            "Missing Master of Arena execution manifest")
    require(sys.platform.startswith("linux") or sys.platform == "win32", "Unsupported player platform")
    arch = "win-x64" if sys.platform == "win32" else "linux-x64"
    data = json.loads(manifest.read_bytes())
    canonical = json.dumps(data, sort_keys=True, separators=(",", ":")).encode("ascii")
    if sys.platform == "win32":
        reviewed = ((WINDOWS_EXECUTION, WINDOWS_MANIFEST),
                    (WINDOWS_HUD_EXECUTION, WINDOWS_HUD_MANIFEST),
                    (WINDOWS_ENERGY_EXECUTION, WINDOWS_ENERGY_MANIFEST),
                    (WINDOWS_BATCH_EXECUTION, WINDOWS_BATCH_MANIFEST))
    else:
        reviewed = ((EXECUTION, MANIFEST), (MODEL_EXECUTION, MODEL_MANIFEST),
                    (HUD_EXECUTION, HUD_MANIFEST),
                    (ENERGY_EXECUTION, ENERGY_MANIFEST),
                    (BATCH_EXECUTION, BATCH_MANIFEST))
    require(isinstance(data, dict) and data.get("schema") == 1 and data.get("profile") == "ENHANCED"
            and (data.get("identity"), hashlib.sha256(canonical).hexdigest()) in reviewed
            and flavor == 2 and cps and folder.parts[-4:] == (SERIAL, "gcc", arch, CACHE_TAG),
            "No verified Master of Arena plan for this player and compiler")


def read_plan(path=PLAN):
    require(path.is_file() and not path.is_symlink() and 0 < path.stat().st_size < 512 * 1024,
            "Missing Master of Arena combat plan")
    raw = path.read_bytes()
    require(hashlib.sha256(raw).hexdigest() == PLAN_HASH, "Unknown Master of Arena combat plan")
    plan = json.loads(raw)
    require(set(plan) == {"version", "game", "archive", "regions", "targets", "maps", "missions", "focused", "intro"}
            and plan["version"] == 1 and plan["game"] == SERIAL
            and plan["archive"] == ARCHIVE and plan["maps"] == list(MAPS),
            "Unexpected Master of Arena revision")
    targets, intro = plan["targets"], plan["intro"]
    require(len(targets) == len(plan["regions"]) == 91 and targets == sorted(set(targets))
            and len(intro) == 7 and not set(targets).intersection(intro)
            and all(KEY.fullmatch(k) and 0x3C000 <= int(k[:8], 16) < 0x200000 for k in (*targets, *intro))
            and sum(row[3] for row in (*plan["regions"], *intro.values())) <= 8 * 1024 * 1024,
            "Invalid Master of Arena primary set")
    for name in ("missions", "focused"):
        table = plan[name]
        require(set(table) == set(map(str, REQUESTS)) and
                all(0 < len(keys) <= 80 and keys == sorted(set(keys)) and set(keys) <= set(targets)
                    and set(plan["focused"][n]) <= set(keys) for n, keys in table.items()),
                "Invalid Master of Arena schedule")
    return plan


def undub_plan(plan):
    # Only the source offset moves. The regular compiler validates the same
    # region digest, entry list and module identity against the new bytes.
    def relocate(row):
        offset, size = row[2:4]
        for (src, dst), (end, limit) in zip(UNDUB_EXTENTS, UNDUB_EXTENTS[1:]):
            if src * 2048 <= offset < end * 2048:
                at = offset + (dst - src) * 2048
                require(offset + size <= end * 2048 and at + size <= limit * 2048,
                        "Master of Arena region crosses a relocated extent")
                return [*row[:2], at, *row[3:]]
        raise ValueError("Master of Arena region outside relocated archive")

    return {**plan, "archive": UNDUB_ARCHIVE,
            "regions": [relocate(row) for row in plan["regions"]],
            "intro": {key: relocate(row) for key, row in plan["intro"].items()}}


def read_archive(stream, undub=False):
    first, count, expected = UNDUB_ARCHIVE if undub else ARCHIVE
    stream.seek(first * 2352)
    data = bytearray()
    for _ in range(count):
        raw = stream.read(2352)
        require(len(raw) == 2352 and raw[:12] == b"\0" + b"\xff" * 10 + b"\0" and raw[15] == 2
                and raw[16:20] == raw[20:24] and not raw[18] & 32,
                "Expected a prepared Mode 2 data track")
        data.extend(raw[24:2072])
    require(hashlib.sha256(data).hexdigest() == expected, "Different Master of Arena archive")
    return data


def select(image, mode, request, setup_combat):
    require(mode in ("quick", "combat", "load", "full"), "Unknown cache mode")
    require(not setup_combat or mode == "combat" and request is None, "Unexpected combat setup request")
    require(request is None or type(request) is int and request in REQUESTS,
            "No such Master of Arena request")
    size = image.stat().st_size
    undub = size == UNDUB_SIZE
    if size != IMAGE_SIZE and not undub:
        return None
    with image.open("rb") as stream:
        expected = UNDUB_SHA1 if undub else IMAGE_SHA1
        if hashlib.file_digest(stream, "sha1").hexdigest() != expected:
            return None
        plan = read_plan()
        if setup_combat:
            targets = sorted(set().union(*plan["focused"].values()))
        elif request is not None and mode != "quick":
            targets = plan["focused" if mode == "combat" else "missions"][str(request)]
        elif mode == "full":
            targets = plan["targets"]
        else:
            return plan, [], None
        archive = read_archive(stream, undub)
        if undub:
            plan = undub_plan(plan)
        return plan, targets, archive


def phase(request):
    if request == 0:
        return "A.C. Test"
    if request <= 20:
        return f"Mission {request}"
    return f"Arena map {MAPS[request-21]}"
