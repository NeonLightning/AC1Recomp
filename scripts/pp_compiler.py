"""Verified US Project Phantasma combat inputs for the offline overlay compiler.

Live Undub uses the original installed track. On a verified prepatched track,
the archive and its entries move, but the selected images have identical bytes.
This plan contains only identifiers, source extents and observed PC runs.
"""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import re
import sys

SERIAL = "SLUS-00670"
STEM = "pp-missions-v1"
PLAN = Path(__file__).with_name("pp_overlay_plan.json")
PLAN_HASH = "7d65a11da4d943c17b826b37245d78fab1ff79805dcb79bb34512775b39420da"
MISSION_HASH = "472cc244a215b01c6fa75a4187fda098ff809a72b0cd04a41b3986344b15d7dd"
FOCUS_HASH = "ba56ba72732114c508bafdbfd6f880d9a3b4360ee3e276301a525dcbc7e592cf"
IMAGE_SIZE = 454072416
IMAGE_SHA1 = "0d3b5bbf3f860fad1482c242566b2ba890f314e2"
ARCHIVE = [71793, 9497, "3d65aa148ebf438a2a497380a70f3aa90431a9770974857040a65090982fa1d7"]
UNDUB_SIZE = 461544720
UNDUB_SHA1 = "3975c9bac127803e99202221524c3c8e56f88740"
UNDUB_ARCHIVE = [75073, 9543, "7dd885c9fcae394c08136909dbf80210ed7c8253e1672adc92e09c3deec61b9e"]
# Verified FDAT-relative sectors (start, exclusive end, shift). Only the
# ranges with known compiler inputs are mapped. The offsets are not uniform.
UNDUB_EXTENTS = ((4075, 4080, 45), (4440, 4744, 34), (5660, 5671, 1), (8714, 9347, 46))
EXECUTION = "c867b7a9655cbcaf0cb4236d4d490f7ca747d2baad68ae25a0bd0a4c88a28a9a"
# Linux opening-window build uses the same clock and codegen. Pin the
# complete reviewed manifest as well as the execution identity.
OPENING_EXECUTION = "b79a1726db3f7fb1dc17df7f46930034acb261f05edaccac473dc865d38b2025"
OPENING_MANIFEST = "f29cb1730a09f75c7802737864a90cc9f6e675e21e72dbb609cf905006d55588"
# Model-enabled Linux builds change GPU submission. Pair each reviewed
# execution identity with its own full manifest, even with the same compiler.
MODEL_EXECUTION = "9e7fbbcaaceb3a0b21ef40a261b05ce4ced81efd9e68814ac5138c02885087e6"
MODEL_MANIFEST = "302133c24b1ce9a0f561b6bba22d10546dc8f5b800dcb1cfdcda5267470fb2c8"
# Windows uses its own execution contract. Verify both the identity and
# the full canonical manifest before a setup or live job can use this plan.
WINDOWS_EXECUTION = "b6b393b82e4a6a170cde752983c97a863cb15038cabce51f9f59e123b06aaa9f"
WINDOWS_MANIFEST = "b0bd55080aa9530a41a6f737bd7784dc47df3f0344e2d25d0ab1b06cf05bee31"
# The widescreen HUD changes GPU submission only. Keep the full pair
# platform-specific so a modified manifest still falls back safely.
HUD_EXECUTION = "e7a0ca91e7ce2ff11bb8deafbf90d96b4fca7d8b0e5e6adf543a98b7613313cb"
HUD_MANIFEST = "7ee585e8f1676c95ccaea5bff8556c96aeee96ca40434a722b6a7c16a71dbf09"
WINDOWS_HUD_EXECUTION = "0a2a1c64bb7f6a209eb6e9ed72246091b96ad492e2a3dc4482cc7cc38d93dc66"
WINDOWS_HUD_MANIFEST = "1576abf85848240e59e2ffbc696f7a820189786619ff1cbcdbf7051362cda286"
# Moving the translucent energy gauge changes only GPU submission.
# The same combat/CD plan applies to these exact player manifests.
ENERGY_EXECUTION = "bc8c1ea73b524af3432f4c806f8901bc5669df2979d7adf7e40bd1abf5413433"
ENERGY_MANIFEST = "e888b28355c458d173b3d0d15a1250e2d3cb70c2e2cf74106206d890e126fa76"
WINDOWS_ENERGY_EXECUTION = "c2f8033c2ea3e953c07952747d194fedaca21b4a35c2ca47bec038e82fab581b"
WINDOWS_ENERGY_MANIFEST = "af75fbb93905af473b33737721c6634363374124afd0d0a8769663c556133b29"
# Stock GPU submission now batches descriptor binds and projection resets.
# Only the reviewed renderer changed. Retain both compiler and full manifest checks.
BATCH_EXECUTION = "23055889347ce3b2085e462b827660044727fcd6512f9d8d5c9cb49f5797a145"
BATCH_MANIFEST = "c72193e87fd6856d6c2a97b8d0053a084e7fd5a80bbf57b979a3fac62e84b717"
WINDOWS_BATCH_EXECUTION = "dd0c27f49dcf322b0a5fececacdbfe2ee3150762089f0694ee52d567f9b7616f"
WINDOWS_BATCH_MANIFEST = "91385ce11dc1e9f8a46adb865bd0025b77caaa3f6ec2e083d23b2013c28085b3"
CACHE_TAG = "cg18_b6d419d7_gcc15c8ed0_f2"
MAPS = (52, 55, 56, 57, 60, 61, 62, 64, 65, 66, 67, 68, 71)
# Zero is A.C. Test. Story IDs are one-based. Arena IDs follow map order.
REQUESTS = frozenset(range(18)) | frozenset(range(21, 21 + len(MAPS)))
KEY = re.compile("[0-9A-F]{8}_[0-9A-F]{8}")


# Opening FMV, FDAT record 201. Build these in a separate pass so
# movie inputs cannot change the combat call graph. Only source
# offsets, digests, and runs of observed word indices belong here.
INTRO_REGIONS = {
    "0009E000_1A867C72": [1, 0x9e000, 17848112, 12292,
        "9b6355ab149b7dfae1140eb83a38f562f39abc29ff6306e5fc5377ffd06b0a3b",
        [
            194, 26, 223, 19, 258, 24, 289, 2, 295, 9, 306, 47, 356, 29, 439, 60,
            1447, 268, 1717, 16, 1742, 31, 1791, 78, 1886, 52, 1939, 202, 2143, 19, 2164, 24,
            2215, 43, 2273, 35,
        ],
        [
            321, 1, 325, 1, 1557, 1, 1561, 1, 1564, 1, 1567, 1, 1569, 1, 1615, 1,
            1617, 1, 1636, 1, 1647, 1, 1653, 1, 1655, 1, 1657, 1, 1713, 1, 1834, 1,
            1913, 1, 1915, 1, 1917, 1, 1919, 1, 1921, 1, 1935, 1, 1943, 1, 1946, 1,
            1952, 1, 1956, 1, 1962, 1, 2022, 1, 2029, 1, 2036, 1, 2050, 1, 2112, 1,
            2290, 1, 2296, 1, 2300, 1, 2302, 1,
        ],
    ],
    "000B3000_EFBE1B93": [1, 0xb3000, 17934128, 4100,
        "c609dd57c4eddd253d8fd7e8002c7bfe6213cd458ae3e7953d8deee27a309183",
        [
            286, 13, 375, 19, 398, 16, 453, 13, 471, 24, 518, 86, 626, 15, 663, 4,
            718, 8, 740, 82, 836, 81,
        ],
        [
            293, 1, 458, 1,
        ],
    ],
}


def require(condition, detail):
    if not condition:
        raise ValueError(detail)


def verify_player(manifest, folder, flavor, cps):
    require(manifest.is_file() and not manifest.is_symlink() and manifest.stat().st_size <= 65536,
            "Missing Project Phantasma execution manifest")
    require(sys.platform.startswith("linux") or sys.platform == "win32", "Unsupported player platform")
    arch = "win-x64" if sys.platform == "win32" else "linux-x64"
    data = json.loads(manifest.read_bytes())
    identity = data.get("identity") if isinstance(data, dict) else None
    if sys.platform == "win32" or identity != EXECUTION:
        canonical = json.dumps(data, sort_keys=True, separators=(",", ":")).encode("ascii")
        if sys.platform == "win32":
            reviewed = ((WINDOWS_EXECUTION, WINDOWS_MANIFEST),
                        (WINDOWS_HUD_EXECUTION, WINDOWS_HUD_MANIFEST),
                        (WINDOWS_ENERGY_EXECUTION, WINDOWS_ENERGY_MANIFEST),
                        (WINDOWS_BATCH_EXECUTION, WINDOWS_BATCH_MANIFEST))
        else:
            reviewed = ((OPENING_EXECUTION, OPENING_MANIFEST), (MODEL_EXECUTION, MODEL_MANIFEST),
                        (HUD_EXECUTION, HUD_MANIFEST),
                        (ENERGY_EXECUTION, ENERGY_MANIFEST),
                        (BATCH_EXECUTION, BATCH_MANIFEST))
        require((identity, hashlib.sha256(canonical).hexdigest()) in reviewed,
                "Unverified Project Phantasma player manifest")
    require(isinstance(data, dict) and data.get("schema") == 1 and data.get("profile") == "ENHANCED"
            and flavor == 2 and cps
            and folder.parts[-4:] == (SERIAL, "gcc", arch, CACHE_TAG),
            "No verified Project Phantasma plan for this player and compiler")


def read_plan(path=PLAN):
    require(path.is_file() and not path.is_symlink() and 0 < path.stat().st_size < 512 * 1024,
            "Missing Project Phantasma combat plan")
    raw = path.read_bytes()
    require(hashlib.sha256(raw).hexdigest() == PLAN_HASH, "Unknown Project Phantasma combat plan")
    plan = json.loads(raw)
    require(set(plan) == {"version", "game", "archive", "regions", "targets", "maps", "missions", "focused"}
            and plan["version"] == 1 and plan["game"] == SERIAL
            and plan["archive"] == ARCHIVE and plan["maps"] == list(MAPS),
            "Unexpected Project Phantasma revision")
    targets = plan["targets"]
    require(len(targets) == len(plan["regions"]) == 73 and targets == sorted(set(targets))
            and all(KEY.fullmatch(k) and 0x3C000 <= int(k[:8], 16) < 0x200000 for k in targets)
            and sum(row[3] for row in plan["regions"]) <= 8 * 1024 * 1024,
            "Invalid Project Phantasma primary set")
    for name in ("missions", "focused"):
        table = plan[name]
        require(set(table) == set(map(str, REQUESTS)) and
                all(0 < len(keys) <= 80 and keys == sorted(set(keys)) and set(keys) <= set(targets)
                    and set(plan["focused"][n]) <= set(keys) for n, keys in table.items()),
                "Invalid Project Phantasma schedule")
    return plan


def undub_plan(plan):
    def relocate(row):
        offset, size = row[2:4]
        for start, end, shift in UNDUB_EXTENTS:
            if start * 2048 <= offset < end * 2048:
                at = offset + shift * 2048
                require(0 < size and offset + size <= end * 2048 and at + size <= UNDUB_ARCHIVE[1] * 2048,
                        "Project Phantasma region crosses a relocated extent")
                return [*row[:2], at, *row[3:]]
        raise ValueError("Project Phantasma region outside verified extents")

    return {**plan, "archive": UNDUB_ARCHIVE,
            "regions": [relocate(row) for row in plan["regions"]],
            "intro": {key: relocate(row) for key, row in INTRO_REGIONS.items()}}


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
    require(hashlib.sha256(data).hexdigest() == expected, "Different Project Phantasma archive")
    return data


def select(image, mode, request, setup_combat):
    """Select only proven primaries. The caller retains all donors for the cross-image index."""
    require(mode in ("quick", "combat", "load", "full"), "Unknown cache mode")
    require(not setup_combat or mode == "combat" and request is None, "Unexpected combat setup request")
    require(request is None or type(request) is int and request in REQUESTS,
            "No such Project Phantasma request")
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
            table = plan["focused" if mode == "combat" else "missions"]
            targets = table[str(request)]
        elif mode == "full":
            # Includes opponent-specific images seen in ladder matches.
            # A map by itself cannot safely predict those opponents.
            targets = plan["targets"]
        else:
            return plan, [], None
        archive = read_archive(stream, undub)
        plan = undub_plan(plan) if undub else {**plan, "intro": INTRO_REGIONS}
        return plan, targets, archive


def phase(request):
    if request == 0:
        return "A.C. Test"
    if request <= 17:
        return f"Mission {request}"
    return f"Arena map {MAPS[request-21]}"
