"""Build native overlay cache files offline, before starting the player.

Only numeric read hints ship with AC1. All compiler inputs are reconstructed
from the installed disc or the selected game's own existing capture store.
"""
from __future__ import annotations

import argparse
import base64
import contextlib
import hashlib
import importlib.util
from functools import cache as memoize
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import threading
import time
import tomllib

PLAN=Path(__file__).with_name("ac1_cache.json")
MAPPED_PLAN=Path(__file__).with_name("ac1_overlay_plan.json")
ORIGINAL_SHA1="13ca2ba5279ddf6cef410bea1d2184d5afb1c284"
REPRINT_SHA1="9b4c1b5115804e16df7d254128594017857f3653"
PILOT_HASH="5007ee94bce49f92101ce28d02cfa0f9e1f5111cf4d0b5db6ec5e84873129d06"
ORIGINAL_STEM="ac1-missions-v3"
REPRINT_STEM="ac1-us11-pilot-v1"
TITLES={"armored-core":("AC1","SCUS-94182"),
        "project-phantasma":("ArmoredCoreProjectPhantasma","SLUS-00670"),
        "master-of-arena":("ArmoredCoreMasterOfArena","SLUS-01030")}
PP_SERIAL=TITLES["project-phantasma"][1]
PP_STEM="pp-missions-v1"
MOA_SERIAL=TITLES["master-of-arena"][1]
MOA_STEM="moa-missions-v1"
RESULT=re.compile(r"PSX_SHARD_RESULT ok=(\d+) failed=(\d+) skipped=(\d+)(?: capacity_fastpath=(\d+))?")
SUFFIX=".exe" if os.name=="nt" else ""
SCHEMA="psxrecomp overlay capture v3"
LIMIT=8*1024*1024
SHA=re.compile("[0-9a-f]{64}")
START=0x80000000
# The boot extent is a separate source. Never substitute a capture for
# bytes here. Only the explicitly selected optional plan uses this source.
BOOT_SOURCE=(39,83,"3854544c8ed1b357b0b49760f2b93b18f1b1f20658c07a689324a11cc53ddf63")
BOOT_LOAD=0x11000


def require(test,detail):
    if not test:raise ValueError(detail)


def progress(done,total,message):
    print(f"AC1CACHE {done} {total} {message}",flush=True)


def addresses(base,length,runs,*,emit=True):
    require(isinstance(runs,list) and runs and len(runs)%2==0 and len(runs)<=length//2,
            "Invalid function position list")
    previous=-1
    result=[]
    for offset,count in zip(runs[::2],runs[1::2]):
        require(type(offset)==type(count)==int and offset>previous and count>=1 and
                (offset+count)*4<=length,"Invalid or overlapping function positions")
        previous=offset+count
        if emit:
            result.extend(f"0x{START+base+4*i:08X}" for i in range(offset,previous))
    return result


def read_archive(image,reference,*,boot=False):
    first,count,expected=reference
    require(type(first)==type(count)==int and isinstance(expected,str) and SHA.fullmatch(expected)
            and (tuple(reference)==BOOT_SOURCE if boot else (first,count)==(72189,13142)),
            "Incompatible archive reference")
    stream=bytearray()
    with image.open("rb") as f:
        f.seek(first*2352)
        for _ in range(count):
            raw=f.read(2352)
            require(len(raw)==2352 and raw[:12]==b"\0"+b"\xff"*10+b"\0" and raw[15]==2 and
                    raw[16:20]==raw[20:24] and not raw[18]&32,"Expected a prepared Mode 2 data track")
            stream.extend(raw[24:2072])
    require(hashlib.sha256(stream).hexdigest()==expected,"Different AC1 data archive")
    return stream


def from_region(entry,archive,*,primary=None,emit=True):
    category,base,offset,size,expected,executed,dispatch=entry
    require(all(type(n)==int for n in (category,base,offset,size)) and category in (0,1,2)
            and 0<=base<0x200000 and base%4096==0 and 4100<=size<=0x200000-base and
            size%4096==4 and 0<=offset<=len(archive)-size and offset%4==0,
            "Invalid overlay extent")
    data=archive[offset:offset+size]
    require(hashlib.sha256(data).hexdigest()==expected,"Different overlay bytes")
    if primary is not None:
        import binascii
        require(f"{base:08X}_{binascii.crc32(data):08X}"==primary,"Different combat module")
    pcs=addresses(base,size,executed,emit=emit)
    entries=[] if dispatch==[] else addresses(base,size,dispatch,emit=emit)
    return dict(schema=SCHEMA,load_addr=f"0x{START+base:08X}",size=size,guard_bytes=4,
                bytes_b64=base64.b64encode(data).decode("ascii"),executed_pcs=pcs,
                dispatch_entry_pcs=entries,function_entry_pcs=[],seeds=entries,
                dispatch_entry_segments=dict(kuseg=[],kseg0=entries,kseg1=[]))


def from_disc(image,scope,plan=PLAN):
    # The currently verified US revision and archive layout are independent
    # gates. Never treat an arbitrary data track as executable input.
    require(image.stat().st_size==524759424,"Unexpected prepared AC1 image size")
    with image.open("rb") as f:
        identity=hashlib.file_digest(f,"sha1").hexdigest()
    require(identity==ORIGINAL_SHA1,
            "This disc has no verified mission plan. Use the recorded cache option.")
    require(plan.stat().st_size<512*1024,"Oversized cache plan")
    return read_regions(image,json.loads(plan.read_bytes()),scope)


def read_regions(image,info,scope):
    boot=info["version"]==2 and info.get("source")=="boot"
    require(info["game"]=="SCUS-94182" and type(info["version"])==int and
            (info["version"]==1 and "source" not in info or boot) and
            0<len(info["regions"])<=512,"Unknown AC1 cache plan")
    archive=read_archive(image,info["archive"],boot=boot)
    if boot:
        require(int.from_bytes(archive[24:28],"little")==START+BOOT_LOAD and
                int.from_bytes(archive[28:32],"little")==len(archive)-2048,
                "Unexpected executable layout")
    seen=set()
    total=0
    inputs=[]
    for row in info["regions"]:
        if scope=="startup" and row[0]!=0:continue
        if scope=="exact" and row[0]==2:continue
        if boot:
            require(row[0]==0 and row[1]>=BOOT_LOAD and row[2]==2048+row[1]-BOOT_LOAD,
                    "Unexpected boot input")
        ref=tuple(row[1:4])
        require(ref not in seen,"Repeated cache region")
        seen.add(ref)
        capture=from_region(row,archive)
        total+=capture["size"]
        require(total<=LIMIT,"Cache input exceeds the size limit")
        inputs.append(capture)
    require(inputs,"No eligible inputs")
    return inputs


OPENBIOS_SHA="fabe498fbf224e4721f12f31b6f5fe0659205e341dc4e5c5f91b9bd1a1011c57"
KERNEL_SHA="646021aaa082f6abe4e08cca49bf671ce4e96e4f2207f296536db26901974f09"


def kernel_region(boot,bios,row):
    """Recreate the verified first low-memory page from installed inputs.

    The base and one patch are in OpenBIOS. The other two patches are
    sections of the user's boot program. Never serialize this temporary
    image into the release or substitute a recorded memory dump.
    """
    require(len(bios)==524288 and hashlib.sha256(bios).hexdigest()==OPENBIOS_SHA,
            "Unexpected OpenBIOS for first-boot overlays")
    require(row[:5]==[0,8192,0,8196,KERNEL_SHA],"Unknown first-boot region")
    data=bytearray(bios[131028:131028+8196])
    data[1972:2020]=boot[99668:99716]
    data[2076:2088]=bios[30452:30464]
    data[5500:5516]=boot[26644:26660]
    record=from_region(row,data)
    aliases=[f"0x{int(pc,16)-START:08X}" for pc in record["dispatch_entry_pcs"]]
    record["dispatch_entry_segments"]=dict(kuseg=aliases,kseg0=[],kseg1=[])
    return record


# The first two executable pages are fetched again after OpenBIOS has
# redirected two calls. Each pair gives the source and destination offset
# within that page. Neither page is serialized into the SDK.
REDIRECTS={0x17000:(320,368),0x2a000:(260,312)}


def redirected_region(boot,bios,row):
    """Derive one reviewed post-initialization page only from local inputs."""
    require(len(bios)==524288 and hashlib.sha256(bios).hexdigest()==OPENBIOS_SHA,
            "Unexpected OpenBIOS for an initial redirect")
    group,base,pos,size=row[:4]
    require(group==0 and type(base)==int and base in REDIRECTS and size==4100 and
            type(pos)==int and pos==2048+base-BOOT_LOAD and pos+size<=len(boot),
            "Unknown initial redirect")
    start,target=REDIRECTS[base]
    # Relocate the local OpenBIOS branch in the zero-filled redirect slot.
    # The displacement is relative to the instruction following the branch.
    slot=bytearray(16)
    slot[8:12]=bios[34640:34644]
    slot[8:10]=((target-start-12)//4).to_bytes(2,"little",signed=True)
    image=bytearray(boot)
    image[pos+start:pos+start+16]=slot
    record=from_region(row,image)
    require(all(f"0x{START+base+p:08X}" in record["dispatch_entry_pcs"]
                for p in (start,target)),"Missing redirect entries")
    return record


# The opening movie and pilot registration run before the first map. The
# mount group is shared by the startup menus, including New Game and Load.
PILOT_KEYS=frozenset(("0006C000_EBC5D09C","00073000_214A5202","00081000_F6F0DB08"))
COMBAT_VARIANTS=["00050000_68194F25","00050000_ED2AEE53"]
MISSION_HASH="c37cbdccc13eaf1b580131fc4fa60b2fefa7c0ff26c62110f0c833e02543a269"
COMBAT_LIST=Path(__file__).with_name("ac1_combat.txt")
COMBAT_HASH="f229c209b24cb53f52dfae673a1c67e4b305954644b27229a63d01c4c67d8b7b"
MODES=("quick","combat","load","full")


def combat_keys(path=COMBAT_LIST):
    """Only pre-existing mission identifiers are eligible for focused builds."""
    require(not path.is_symlink() and path.is_file() and path.stat().st_size==216,
            "Missing combat priorities")
    data=path.read_bytes()
    require(hashlib.sha256(data).hexdigest()==COMBAT_HASH,"Unknown combat priorities")
    keys=data.decode("ascii").splitlines()
    require(len(keys)==12 and keys==sorted(set(keys)) and all(MODULE_KEY.fullmatch(k) for k in keys),
            "Invalid combat priorities")
    return frozenset(keys)


def combat_for_setup(*, reprint):
    """Select shared primaries once during Generate, independently of live misses."""
    # These positions refer to the sorted, digest-pinned ac1_combat.txt.
    # The five additional US 1.0 primaries work together across calls.
    # Keep the reprint on the smaller set until its campaign is mapped.
    priority=sorted(combat_keys())
    indices=(0,1,3,8)
    if not reprint and (sys.platform.startswith("linux") or sys.platform=="win32"):
        indices=(0,1,3,5,6,8,9,10,11)
    return [priority[i] for i in indices]


def combat_for_request(priorities, request):
    """Match MissionTable::focus after validation of the ordered manifest."""
    # Use the high-traffic 58000 image where available, plus the hot
    # pilot (5B000) or campaign (67000) image. Never expand a mission.
    ordered=sorted(priorities)
    return {ordered[1],ordered[3 if request==0 else 8]}


def primary_key(row):
    import binascii
    region=int(row["load_addr"],16)&0x1fffffff
    crc=binascii.crc32(base64.b64decode(row["bytes_b64"]))
    return f"{region:08X}_{crc:08X}"


def combat_inputs(rows,targets):
    """Retain the bytes of every donor for the normal cross-image call index.

    The focused list contains only primary modules. An unselected donor
    contributes calls but requests no primary or interior dispatch entries.
    The original on-load and Full inputs never pass through this function.
    """
    selected=set(targets)
    found=set()
    result=[]
    for row in rows:
        key=primary_key(row)
        if key in selected:
            found.add(key)
            result.append(row)
        else:
            result.append(dict(row,executed_pcs=[],dispatch_entry_pcs=[],seeds=[],
                               dispatch_entry_segments=dict(kuseg=[],kseg0=[],kseg1=[])))
    require(selected and found==selected,"Missing primary combat image")
    return result
PLAN_HASH="94b393e35a95886286d5744c7697edacff7f906cc130e41e7a0b4d8589732c9e"


def partition(meta,mode,request):
    require(mode in MODES,"Unknown cache mode")
    by_request=meta["missions"]
    # Zero is the qualification fight, not a missing mission ID.
    ids={str(i) for i in range(51) if i not in (16,29,39)}
    require(isinstance(by_request,dict) and set(by_request)==ids,"Wrong mission list")
    sources=meta["sources"]
    require(isinstance(sources,dict) and set(sources)==ids|{"mount"},"Wrong mission source list")
    available=set(meta["targets"])
    hosted=meta["hosted"]
    require(isinstance(hosted,list) and len(hosted)==83 and
            all(type(k)==str and k.startswith("001C") and k in available for k in hosted) and
            hosted==sorted(set(hosted)),"Invalid full-only supplements")
    usable=available-set(hosted)
    for n,keys in {**by_request,"mount":meta["mount"]}.items():
        # A pair may belong to many destinations. Only a duplicate within
        # one destination is invalid. The player checks for each ready pair.
        require(isinstance(keys,list) and 1<=len(keys)<=80 and
                all(type(k)==str and k in usable and not k.startswith(("00002000_","00017000_","0002A000_"))
                    for k in keys) and keys==sorted(set(keys)),"Unknown or duplicate mission module")
        rows=sources[n]
        require(isinstance(rows,list) and 1<=len(rows)<=96 and
                all(type(i)==int and 0<=i<len(meta["inputs"][0]["regions"]) for i in rows) and
                rows==sorted(set(rows)),"Invalid mission donor indices")
    require(hashlib.sha256(mission_table(by_request)).hexdigest()==MISSION_HASH and
            len(meta["mount"])==15 and len(meta["combat"])==9 and meta["variants"]==COMBAT_VARIANTS and
            all(type(k)==str and MODULE_KEY.fullmatch(k) and k not in available for k in meta["variants"]),
            "Invalid load schedule")
    if mode=="combat":
        priority=combat_keys()
        require(priority<=set(by_request["0"]) and all(
                combat_for_request(priority,int(n)).intersection(keys)
                for n,keys in by_request.items()),"Invalid combat schedule")
    if request is not None:
        require(type(request)==int and str(request) in ids,"No such mission")
        keys=by_request[str(request)]
        if mode!="combat":
            return keys
        wanted=combat_for_request(priority,request)
        return [key for key in keys if key in wanted]
    full=meta["full"]
    require(len(full)==269 and full==sorted(set(full)) and set(full)<=available and
            set().union(*map(set,by_request.values()))<=set(full) and
            not any(k.startswith(("00002000_","00017000_","0002A000_")) or k in PILOT_KEYS for k in full),
            "Invalid mission-only selection")
    return full if mode=="full" else []


def compiler_selection(targets,request):
    """Include build dependencies without scheduling extra runtime opens."""
    if request is None:
        return targets
    selected=set(targets)
    if request==0:
        # Existing optimized roots can cover these conditional variants.
        selected.update(COMBAT_VARIANTS)
    if "00068000_1FF50079" in selected:
        # The hosted owner needs both sibling manifests as evidence. An
        # empty cache must be able to create them during this same pass.
        selected.update(("00068000_866A2528","00068000_362C64C0"))
    return sorted(selected)


def mission_table(missions):
    return "".join(f"{n} {key}\n" for n in sorted(missions,key=int)
                   for key in missions[n]).encode("ascii")


def publish_file(marker,payload):
    if not marker.is_symlink() and marker.is_file() and marker.stat().st_size==len(payload):
        if marker.read_bytes()==payload:return
    with tempfile.TemporaryDirectory(dir=marker.parent,prefix=".ac1-hint-") as tmp:
        ready=Path(tmp)/marker.name
        ready.write_bytes(payload)
        ready.replace(marker)


# Two movie modules dominate the interpreted work in both AC1 opening
# streams. The same module can serve another screen with different entries.
# Combine the measured word positions with the existing archive plan. No
# captured code is needed. Reject incomplete or unrecognised disc layouts.
AC1_OPENING={
    "000A2000_A68D6624": (130,
        [835,34,873,53,929,104,1035,41,1080,53,1137,71,1222,25,1248,7,1259,6,
         1294,6,1329,21,1353,31,1385,77,1535,131,1711,3,1768,20,1810,22,1862,6,
         1943,33,2010,10,2205,288,2495,18,2522,34,2575,52,2628,207,2837,20,2859,22,
         2899,36,2950,37],
        [936,1,965,1,1012,1,1024,1,1043,1,1050,1,1058,1,1063,1,1068,1,
         1071,1,1082,1,1091,1,1128,1,1229,1,1239,1,1365,1,1369,1,1378,1,
         1401,1,1414,1,1433,1,1436,1,1439,1,1448,1,1457,1,1587,1,1594,1,
         1654,1,1784,1,1943,1,1967,1,2349,1,2353,1,2356,1,2360,1,2362,1,
         2399,1,2401,1,2428,1,2439,1,2445,1,2447,1,2449,1,2491,1,2579,1,
         2598,1,2611,1,2613,1,2615,1,2624,1,2632,1,2635,1,2641,1,2645,1,
         2651,1,2703,1,2709,1,2717,1,2725,1,2805,1,2968,1,2974,1,2978,1,
         2980,1],
    ),
    "000B4000_2BEFA0AE": (132,
        [929,14,1020,9,1032,7,1043,16,1098,13,1116,25,1166,88,1277,15,1315,4,
         1414,8,1436,77,1527,82,1631,30],
        [929,1,936,1,938,1,1020,1,1047,1,1103,1,1414,1,1631,1],
    ),
}


def ac1_opening_rows(meta,archive,data):
    indices=meta["sources"]["mount"]
    updates={}
    for key,(i,executed,dispatch) in AC1_OPENING.items():
        require(i in indices and key in meta["mount"] and key not in meta["full"],
                "Unknown AC1 opening region")
        region=archive["regions"][i]
        row=from_region(region[:5]+[executed,dispatch],data)
        require(primary_key(row)==key,"Incorrect AC1 movie module")
        for code,field in zip(region[5:],("executed_pcs","dispatch_entry_pcs"),strict=True):
            require(not code or set(addresses(region[1],region[3],code))<=set(row[field]),
                    "AC1 movie coverage regressed")
        updates[i]=row
    donors=[updates[i] if i in updates else from_region(archive["regions"][i],data)
            for i in indices]
    return combat_inputs(donors,AC1_OPENING)


def mapped_inputs(image,project,plan=MAPPED_PLAN,*,mode="full",request=None,setup_combat=False):
    """Validate the reviewed AC1 revision before reading any target IDs."""
    if setup_combat:
        require(mode=="combat" and request is None,"Unexpected combat setup request")
    if image.stat().st_size!=524759424:
        return None
    with image.open("rb") as stream:
        identity=hashlib.file_digest(stream,"sha1").hexdigest()
    if identity not in (ORIGINAL_SHA1,REPRINT_SHA1):
        return None
    pilot=identity==REPRINT_SHA1
    if pilot and request is not None:
        require(type(request)==int and request==0,"Only the US 1.1 pilot test is mapped")
    require(0<plan.stat().st_size<512*1024,"Invalid mapped plan size")
    content=plan.read_bytes()
    require(hashlib.sha256(content).hexdigest()==PLAN_HASH, "Unknown offline load plan")
    meta=json.loads(content)
    require(set(meta)=={"version","inputs","kernel","redirects","targets","selector","missions","sources","hosted",
                        "mount","combat","variants","full"} and
            type(meta["version"])==int and meta["version"]==9 and len(meta["inputs"])==2,
            "Invalid mapped plan")
    targets=meta["targets"]
    require(isinstance(targets,list) and len(targets)==319 and
            all(isinstance(key,str) and MODULE_KEY.fullmatch(key) for key in targets) and
            targets==sorted(set(targets)),"Invalid movie and mission target list")
    archive,boot=meta["inputs"]
    require(archive["version"]==1 and boot["version"]==2 and boot.get("source")=="boot"
            and [row[1] for row in meta["redirects"]]==list(REDIRECTS),
            "Expected the reviewed archive and boot inputs")
    bios=project/"bios/openbios.bin"
    if not bios.is_file():
        bios=project/"psxrecomp/bios/openbios.bin"
    if not bios.is_file() or bios.stat().st_size!=524288:
        return None
    raw=bios.read_bytes()
    if hashlib.sha256(raw).hexdigest()!=OPENBIOS_SHA:
        return None
    # Both verified tracks have identical code in this archive. Only the
    # qualifier has a verified trigger on the reprint. Always read the
    # staged track from this installation, including for a Full build.
    selection=0 if pilot and mode=="full" else request
    targets=partition(meta,mode,selection)
    missions=meta["missions"]
    if pilot:
        missions={"0":missions["0"]}
        require(hashlib.sha256(mission_table(missions)).hexdigest()==PILOT_HASH,
                "Unknown US 1.1 pilot inputs")
    if setup_combat:
        # Prepare only verified qualifier primaries. The shared 4C000 image
        # is expensive, so never require it on a live cache miss. The full
        # donor list below is still needed to establish cross-image calls.
        selection=0
        targets=combat_for_setup(reprint=pilot)
        require(set(targets)<=set(missions["0"]),"Missing combat setup image")
    elif request is None and mode!="full":
        return [],targets,missions
    data=read_archive(image,archive["archive"])
    def rows_for(name):
        return [from_region(archive["regions"][i],data) for i in meta["sources"][name]]
    def completed(groups):
        if request is None and (setup_combat or mode=="full") and (sys.platform.startswith("linux") or sys.platform=="win32"):
            require(not set(targets).intersection(AC1_OPENING),"Duplicate AC1 opening tag")
            return groups+[ac1_opening_rows(meta,archive,data)], targets+list(AC1_OPENING), missions
        return groups,targets,missions
    if selection is not None:
        # Preserve the reviewed archive order within each capture. The
        # shorter combat window has different dispatch evidence.
        rows=rows_for(str(selection))
        if mode=="combat":
            return completed([combat_inputs(rows,targets)])
        groups=[rows]
        if selection==0:
            groups.append([from_region(row,data) for row in meta["combat"]])
        return completed(groups)
    # Archive images can prove one another's mission roots. Only selected
    # mission modules and their required donors may be published.
    groups=[[from_region(row,data) for row in archive["regions"]],
            [from_region(row,data) for row in meta["combat"]]]
    return completed(groups)


MODULE_KEY=re.compile("[0-9A-F]{8}_[0-9A-F]{8}")
# The paired Linux startup snapshots have the same capture_file_sig. A
# receipt only permits skipping this exact check, never a different mission.
INTRO_SIG="892F5D27646FEC74"


def verify_selection(folder,targets,*,intro=True):
    """Check required outputs in the compiler's own active namespace."""
    require(folder is not None and folder.is_dir() and not folder.is_symlink(),
            "Missing active compiler cache")
    receipt=[]
    suffix=".dll" if os.name=="nt" else ".so"
    for key in targets:
        require(MODULE_KEY.fullmatch(key),"Invalid module identifier")
        base=int(key[:8],16)
        parent=folder/"seg-kuseg" if base==8192 else folder
        paths=[parent/(key+ext) for ext in (suffix,".ranges")]
        require(not parent.is_symlink() and
                all(not p.is_symlink() and p.is_file() and p.stat().st_size>0 for p in paths),
                f"Missing prebuilt module {key}")
        if base in (8192,*REDIRECTS):
            hashes=[]
            for path in paths:
                with path.open("rb") as stream:
                    hashes.append(hashlib.file_digest(stream,"sha256").hexdigest())
            receipt.append(" ".join([key,*hashes]))
    if not intro:return
    require(len(receipt)==11,"Incomplete intro prebuild")
    marker=folder/"ac1-intro-v1.ready"
    payload=("\n".join([INTRO_SIG,*receipt])+"\n").encode("ascii")
    publish_file(marker,payload)


@memoize
def compiler_planner(serial):
    # The bundled interpreter uses -I. Load only a packaged planner for the
    # selected title. AC1 installations do not depend on either extra plan.
    require(serial in (PP_SERIAL,MOA_SERIAL),"Unknown mission planner")
    name="pp_compiler" if serial==PP_SERIAL else "moa_compiler"
    script=Path(__file__).with_name(name+".py")
    require(script.is_file() and not script.is_symlink(),"Missing mission planner")
    spec=importlib.util.spec_from_file_location(name,script)
    require(spec and spec.loader,"Invalid mission planner")
    planner=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(planner)
    require(planner.SERIAL==serial,"Incorrect mission planner")
    return planner


def pp_planner():
    return compiler_planner(PP_SERIAL)


def moa_planner():
    return compiler_planner(MOA_SERIAL)


def pp_inputs(image,mode,request,setup_combat):
    return combat_plan_inputs(pp_planner(),image,mode,request,setup_combat)


def moa_inputs(image,mode,request,setup_combat):
    return combat_plan_inputs(moa_planner(),image,mode,request,setup_combat)


def combat_plan_inputs(planner,image,mode,request,setup_combat):
    selected=planner.select(image,mode,request,setup_combat)
    if selected is None:
        return None
    plan,targets,archive=selected
    if not targets:
        return [],[],plan["missions"]
    # Every image contributes bytes to the cross-image call index. Validate
    # all position runs but materialize dispatch lists for requested code only.
    required=set(targets)
    require(required and required<=set(plan["targets"]),"Missing primary combat image")
    rows=[from_region(entry,archive,primary=key,emit=key in required)
          for key,entry in zip(plan["targets"],plan["regions"],strict=True)]
    groups=[rows]
    # Keep Quick, policy-only changes, and on-demand requests unchanged.
    # The planner supplies the opening offsets for the verified installed track.
    if setup_combat or (request is None and mode=="full"):
        intro=plan["intro"]
        require(not set(intro).intersection(plan["targets"]),"Movie and combat lists overlap")
        movie=[]
        for key,entry in intro.items():
            row=from_region(entry,archive)
            require(primary_key(row)==key,"Different intro module")
            movie.append(row)
        groups.append(movie)
        targets=[*targets,*intro]
    return groups,targets,plan["missions"]


def schedule_stem(missions,serial=None):
    if serial==PP_SERIAL:
        require(hashlib.sha256(mission_table(missions)).hexdigest()==pp_planner().MISSION_HASH,
                "Invalid Project Phantasma schedule")
        return PP_STEM
    if serial==MOA_SERIAL:
        require(hashlib.sha256(mission_table(missions)).hexdigest()==moa_planner().MISSION_HASH,
                "Invalid Master of Arena schedule")
        return MOA_STEM
    if set(missions)=={"0"}:
        require(hashlib.sha256(mission_table(missions)).hexdigest()==PILOT_HASH,
                "Invalid US 1.1 pilot list")
        return REPRINT_STEM
    return ORIGINAL_STEM


def publish_missions(folder,missions,mode,serial=None):
    require(mode in MODES,"Unknown mission policy")
    name=schedule_stem(missions,serial)
    if name in (PP_STEM,MOA_STEM):
        planner=compiler_planner(serial)
        focus=mission_table(planner.read_plan()["focused"])
        require(hashlib.sha256(focus).hexdigest()==planner.FOCUS_HASH,
                "Invalid combat priorities")
        publish_file(folder/(name+".focus"),focus)
    publish_file(folder/(name+".mode"),(mode+"\n").encode("ascii"))
    publish_file(folder/(name+".plan"),mission_table(missions))


def mission_folder(tool,cfg,cache,serial,flavor):
    # Use the bundled compiler's single authoritative naming functions.
    # Querying the configuration digest does not build any game module.
    import runpy
    names=runpy.run_path(str(tool/"compile_overlays.py"))
    emitter=str(tool/("psxrecomp-game"+SUFFIX))
    tag=names["cache_tag"](str(tool/"include"),emitter,str(cfg),flavor)
    arch=names["cache_arch_abi"]()
    if sys.platform=="win32":
        # A mismatched runtime override must not publish a plan or a single pair.
        require(arch=="win-x64" and os.environ.get("PSX_OVERLAY_ARCH_ABI") in (None,"",arch),
                "No mapped cache for this Windows compiler architecture")
    require(re.fullmatch(r"cg[0-9]+_[0-9a-f]{8}_gc[0-9a-f]{8}_f[0-9]+",tag)
            and re.fullmatch(r"[a-z0-9_-]+",arch),"Bad compiler namespace")
    return cache/serial/"gcc"/arch/tag


def full_receipt(folder,targets,tool,cfg,clang,cps,stem=ORIGINAL_STEM):
    """Record a successful local pass. The game still checks every loaded pair."""
    digest=hashlib.sha256()
    identity=(pp_planner().PLAN_HASH if stem==PP_STEM else
              moa_planner().PLAN_HASH if stem==MOA_STEM else PLAN_HASH)
    digest.update(f"v1 {identity} {folder.parent.name} {folder.name} {int(cps)}\n".encode())
    # A new movie scan can require more entry points on unchanged bytes.
    # Keep receipts scoped to both the disc plan and the actual demand.
    movie=(pp_planner().INTRO_REGIONS if stem==PP_STEM else
           moa_planner().read_plan()["intro"] if stem==MOA_STEM else AC1_OPENING)
    if any(key in movie for key in targets):
        digest.update(json.dumps(movie,sort_keys=True,separators=(",",":")).encode("ascii"))
    def add(path):
        with path.open("rb") as stream:
            digest.update(hashlib.file_digest(stream,"sha256").digest())
    for path in (cfg,tool/"compile_overlays.py",tool/("psxrecomp-game"+SUFFIX),clang):
        add(path)
    suffix=".dll" if os.name=="nt" else ".so"
    for key in targets:
        require(MODULE_KEY.fullmatch(key),"Invalid mission receipt key")
        digest.update(key.encode("ascii"))
        for ext in (suffix,".ranges"):
            path=folder/(key+ext)
            require(not path.is_symlink() and path.is_file() and path.stat().st_size>0,
                    f"Incomplete pair {key}")
            add(path)
    return digest.hexdigest().encode("ascii")+b"\n"


def full_ready(folder,targets,tool,cfg,clang,cps,stem=ORIGINAL_STEM):
    marker=folder/(stem+".full")
    try:
        if (folder.is_symlink() or marker.is_symlink() or not marker.is_file()
                or marker.stat().st_size!=65):return False
        return marker.read_bytes()==full_receipt(folder,targets,tool,cfg,clang,cps,stem)
    except (OSError,ValueError):
        return False


def publish_schedule(project,tool,cfg,cache,serial,flavor,missions,mode):
    with build_lock(cache,serial):
        folder=mission_folder(tool,cfg,cache,serial,flavor)
        folder.mkdir(parents=True,exist_ok=True)
        require(not folder.is_symlink(),"Bad mission cache directory")
        publish_missions(folder,missions,mode,serial)


def build_mapped(project,tool,cfg,image,cache,serial,flavor,cps,check,controlled,mode="full",request=None,
                 *,setup_combat=False):
    # The selection controls scheduling only. The compiler still verifies
    # identity and all coverage and ABI checks on the normal cache path.
    planner=compiler_planner(serial) if serial in (PP_SERIAL,MOA_SERIAL) else None
    if planner:
        inputs=pp_inputs if serial==PP_SERIAL else moa_inputs
        selection=inputs(image,mode,request,setup_combat)
    else:
        selection=mapped_inputs(image,project,mode=mode,request=request,setup_combat=setup_combat)
    if selection is None:
        progress(0,0,"No verified plan for this disc and BIOS. Using recorded overlays.")
        return
    groups,targets,missions=selection
    stem=schedule_stem(missions,serial)
    pilot=stem==REPRINT_STEM
    if request is not None and not targets:
        print("PSX_SHARD_RESULT ok=0 failed=0 skipped=0",flush=True)
        return
    total=sum(map(len,groups))
    if check:
        progress(0,total,f"Validated {total} inputs and {len(targets)} targets. Flavor {flavor}, CPS {int(cps)}.")
        return
    offset=built=skipped=0
    folders=set()
    started=time.monotonic()
    if setup_combat:
        phases=["Shared combat code"]
    elif planner and request is not None:
        phases=[planner.phase(request)]
    elif request is not None:
        if mode=="combat":
            phases=["Pilot combat" if request==0 else f"Mission {request} combat"]
        else:
            phases=["Pilot test","Pilot test combat"] if request==0 else [f"Mission {request}"]
    else:
        if mode!="full":
            require(not targets and not groups,"Unexpected work in quick or on-load setup")
            publish_schedule(project,tool,cfg,cache,serial,flavor,missions,mode)
            label="US 1.1 pilot schedule ready. " if pilot else "Mission schedule ready. "
            progress(1,1,label + (
                "Combat code builds on first use." if mode=="combat" else
                "Missing code builds on mission load." if mode=="load" else
                "Map data will preload without a compiler wait."))
            return
        phases=(["Project Phantasma combat" if serial==PP_SERIAL else "Master of Arena combat"] if planner else
                ["Pilot test" if pilot else "Mission code","Pilot test combat"])
    movie=[]
    if request is None:
        if planner and len(groups)==2:
            movie=list(planner.INTRO_REGIONS if serial==PP_SERIAL else planner.read_plan()["intro"])
        elif not planner and len(groups)==len(phases)+1:
            movie=list(AC1_OPENING)
    if movie:
        require(targets[-len(movie):]==movie,"Unexpected opening module order")
        phases.append("Opening movie")
    require(len(phases)==len(groups),"Unexpected build stages")
    progress(0,len(targets),f"Preparing {phases[0].lower()} with Clang")
    with build_lock(cache,serial),tempfile.TemporaryDirectory(prefix="ac1-disc-") as tmp:
        if setup_combat:
            # A missing optional build must not send the setup adapter to
            # the unrelated recorded-overlay pass. Register only the plan
            # already verified above. No Full receipt is created here.
            expected=mission_folder(tool,cfg,cache,serial,flavor)
            expected.mkdir(parents=True,exist_ok=True)
            require(not expected.is_symlink(),"Bad mission cache directory")
            publish_missions(expected,missions,mode,serial)
        elif request is None:
            # The disc and selected inputs have already been verified. Do
            # not rediscover every function in a byte-identical Full build.
            expected=mission_folder(tool,cfg,cache,serial,flavor)
            clang=compiler_path(project,tool)
            if full_ready(expected,targets,tool,cfg,clang,cps,stem):
                publish_missions(expected,missions,mode,serial)
                progress(len(targets),len(targets),f"Verified all {len(targets)} cached mission modules.")
                return
        captures=Path(tmp)/"overlay_captures.json"
        keys=Path(tmp)/"targets.json"
        # Count only the requested outputs in the player's progress bar.
        selected=targets if planner or mode=="combat" else compiler_selection(targets,0 if pilot else request)
        selections=[selected]*len(groups)
        if movie:
            # An opening uses its own donor set. The pilot pass can sort
            # targets and add variants, so split by identity, never position.
            ordinary=[key for key in selected if key not in movie]
            require(len(ordinary)+len(movie)==len(selected),"Incomplete opening targets")
            selections=[ordinary]*(len(groups)-1)+[movie]
        for phase,rows,selection in zip(phases,groups,selections,strict=True):
            keys.write_text(json.dumps(selection),encoding="ascii")
            captures.write_text(json.dumps(rows,separators=(",",":")),encoding="ascii")
            try:
                result=run_compiler(tool,cfg,cache,captures,project,flavor,cps,len(rows),
                                    controlled,window=(offset,total),selection=keys,folders=folders,
                                    live=request is not None, parallel_pilot=pilot or setup_combat,
                                    stage=(targets,phase,started),primary_only=bool(planner) or mode=="combat" or selection is movie,
                                    **({"serial":serial} if planner else {}))
            except (OSError,RuntimeError,subprocess.SubprocessError) as exc:
                if not setup_combat:
                    raise
                print(f"WARNING: optional combat compilation failed: {exc}",flush=True)
                progress(1,1,"Mission schedule ready. Combat prebuild incomplete. First use may take longer.")
                return
            built+=result[0]
            skipped+=result[1]
            offset+=len(rows)
        require(len(folders)==1,"Compiler changed cache namespace")
        folder=folders.pop()
        if request is not None:
            if planner:
                require(folder==mission_folder(tool,cfg,cache,serial,flavor),"Incorrect combat mission namespace")
            verify_selection(folder,targets,intro=False)
            print(f"PSX_SHARD_RESULT ok={built} failed=0 skipped={skipped}",flush=True)
            return
        require(folder==expected,"Incorrect mission build namespace")
        verify_selection(folder,targets,intro=False)
        if not setup_combat:
            publish_file(folder/(stem+".full"),full_receipt(folder,targets,tool,cfg,clang,cps,stem))
            publish_missions(folder,missions,mode,serial)
    unit="module" if built==1 else "modules"
    progress(len(targets),len(targets),f"Disc overlay cache ready. Built {built} new {unit}. Verified {len(targets)} modules.")


def configured(name,project,fallback):
    path=os.getenv(name)
    return (project/path).resolve() if path else fallback


def compiler_path(project,tool):
    cfg=tool/"compiler.txt"
    if cfg.is_file():
        path=cfg.read_text(encoding="utf-8").strip()
        if path and (tool/path).is_file():return (tool/path).absolute()
    candidates=[tool/"clang-sdk"]
    for key in ("RETCOMM_TOOLCHAIN_DIR","RETCOMM_TOOLCHAIN_CACHE"):
        if os.getenv(key):candidates.append(Path(os.environ[key]))
    candidates.append(project/"toolchain")
    for root in candidates:
        clang=root/"bin"/("clang"+SUFFIX)
        if clang.is_file():return clang.resolve()
    raise ValueError("Bundled compiler not ready. Complete game setup first.")


def installed(project,runtime,title):
    game,serial=TITLES[title]
    cfg=project/"games"/title/"game.toml"
    require(cfg.is_file() and (runtime/(game+SUFFIX)).is_file() and
            (runtime/(game+".execution.json")).is_file(),"Finish setup for this game first.")
    with cfg.open("rb") as stream:meta=tomllib.load(stream)
    require(meta["game"]["id"]==serial,"Wrong installed game")
    require(meta["runtime"]["overlay_cache"],"This build has no overlay cache")
    out=project/meta["recompiler"]["out_dir"]
    boot=meta["prepare_disc"]["boot_exe"]
    dispatch=out/(boot+"_dispatch.c")
    require(dispatch.is_file(),"Missing generated game information. Complete setup first.")
    cps=b"psx_cps_mark_game" in dispatch.read_bytes()
    flavor="psxrecomp_overlay_flavor-psx-"+title+".txt"
    markers=[runtime/flavor,project/"cache/build"/flavor,project/"build-release"/flavor]
    marker=next((p for p in markers if p.is_file()),None)
    require(marker is not None,"No overlay build configuration. Rebuild this title first.")
    value=int(marker.read_text().strip(),0)
    require(0<=value<=65535,"Invalid game build flavor")
    game_meta=meta["game"]
    disc=project/(game_meta["discs"][0] if "discs" in game_meta else game_meta["disc"])
    return cfg,disc.with_suffix(".bin"),value,cps

def build_lock(cache,serial):
    cache.mkdir(parents=True,exist_ok=True)
    f=(cache/(".precompile-"+serial+".lock")).open("a+b")
    try:
        if os.name=="nt":
            import msvcrt
            f.seek(0)
            msvcrt.locking(f.fileno(),msvcrt.LK_NBLCK,1)
        else:
            import fcntl
            fcntl.flock(f,fcntl.LOCK_EX|fcntl.LOCK_NB)
        return f
    except OSError as exc:
        f.close()
        raise RuntimeError("Another cache build is active for this game.") from exc


def count_pairs(folder,targets=None):
    """For progress only. The compiler validates the actual cache entries."""
    suffix=".dll" if os.name=="nt" else ".so"
    total=0
    for directory in (folder,folder/"seg-kuseg",folder/"seg-kseg1"):
        if directory.is_symlink():
            continue
        try:
            names=set(os.listdir(directory))
        except OSError:
            continue
        if targets is None:
            total+=sum(name.endswith(suffix) and name[:-len(suffix)]+".ranges" in names
                       for name in names)
        elif directory==folder or directory.name=="seg-kuseg":
            total+=sum(key+suffix in names and key+".ranges" in names for key in targets
                       if key.startswith("00002000_") == (directory!=folder))
    return total


class LinkProgress:
    """Report long supplemental compilation even when the compiler is silent."""

    def __init__(self,cache,current,whole,stage=None):
        self.stage=stage
        self.cache=cache
        self.current=current
        self.whole=whole
        self.stopped=threading.Event()
        self.folder=None
        self.thread=None

    def start(self):
        if self.thread is None and self.folder is not None:
            self.thread=threading.Thread(target=self.report,daemon=True)
            self.thread.start()

    def observe(self,line):
        if line.startswith("Cache dir: ") and "  (codegen ver " in line:
            path=Path(line[11:].rsplit("  (codegen ver ",1)[0])
            if path.is_relative_to(self.cache) and ".." not in path.parts:
                self.folder=path

    def report(self):
        if self.stage is not None:
            targets,phase,started=self.stage
            total=len(targets)
            while not self.stopped.is_set():
                ready=count_pairs(self.folder,targets)
                elapsed=int(time.monotonic()-started)
                # Only verification can finish the progress bar.
                progress(min(ready,total-1),total,
                         f"{phase}. {ready} of {total} modules ready ({elapsed//60}:{elapsed%60:02d}).")
                if self.stopped.wait(1):
                    return
            return
        seconds=0
        while not self.stopped.wait(5):
            seconds+=5
            count=count_pairs(self.folder)
            progress(self.current,self.whole,
                     f"Preparing extra overlays. {count} modules on disk. {seconds//60}:{seconds%60:02d} elapsed.")

    def close(self):
        self.stopped.set()
        if self.thread is not None:
            self.thread.join()


class BuildStopped(Exception):
    pass


# Only the pinned Linux mission build uses these scratch objects. A directory
# descriptor keeps the scope to this invocation, even when the game is killed.
MISSION_OBJECT_FD="AC1_MISSION_OBJECT_FD"
LARGE_COMMON="0009B000_7C45563E"


def mission_batches(rows,selection,folder,jobs,*,primary_only=False):
    """Predict work on later primary images. The normal compiler owns all output."""
    if jobs<4 or len(rows)<3:
        return []
    primary=set()
    for row in rows:
        key=primary_key(row)
        if key in selection and not (folder/(key+".so")).is_file():
            primary.add(key)
    # Two independent combat primaries can prepare objects concurrently.
    # The foreground pass still admits both in the original order.
    if len(primary)<(2 if primary_only else 3):
        return []
    # One generated unit in this common module dominates a serial build.
    # Start it immediately. Split the rest in the compiler's traversal order.
    # The foreground worker always runs the entire, unmodified selection.
    batches=[]
    if LARGE_COMMON in primary:
        primary.remove(LARGE_COMMON)
        batches.append([LARGE_COMMON])
    remaining=sorted(primary)
    count=min(len(remaining),3 if jobs>=6 else 2)
    for i in range(1,count):
        batch=remaining[len(remaining)*i//count:len(remaining)*(i+1)//count]
        if batch:
            batches.append(batch)
    return batches


def prepare_later(cmd,project,env,fd,root,keys):
    """Run the regular generator with full cross-image evidence in an isolated folder."""
    root.mkdir(mode=0o700)
    subset=root/"primary.json"
    subset.write_text(json.dumps(keys),encoding="ascii")
    args=cmd+["--stop-on-input"]
    args[args.index("--out-dir")+1]=str(root)
    args[args.index("--prewarm-list")+1]=str(subset)
    # No worker can publish to the real cache or change the order in which
    # fragment dependencies, capacity checks and primary pairs are admitted.
    private=dict(env,PSX_OVERLAY_CACHE_DIR=str(root))
    with subprocess.Popen(args,cwd=project,env=private,pass_fds=(fd,),
                          stdin=subprocess.PIPE,stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT,encoding="utf-8",errors="replace") as child:
        stop=child.stdin.close
        for line in child.stdout:
            # The stop is cooperative at the *next* capture. Do not let
            # lookahead rediscover every unselected fragment after the last
            # primary. Any skipped or failed speculative work is a cache miss.
            if line.startswith("  seeds: ") and line.rstrip().endswith("/"+keys[-1]+".so"):
                stop()


# A single per-title limit covers all revisions, compiler updates and flavors.
# Evict only optional object files. Finished module pairs are independent.
MISSION_OBJECT_LIMIT=96*1024*1024
MISSION_OBJECT_ID="AC1_MISSION_OBJECT_ID"


def mission_objects(tool,folder,compiler,env):
    """Return a private cross-run object cache or let this pass use scratch."""
    import runpy
    import stat
    try:
        title=folder.parents[2]
        title.mkdir(exist_ok=True,mode=0o700)
        info=title.lstat()
        if (not stat.S_ISDIR(info.st_mode) or info.st_uid!=os.geteuid()
                or info.st_mode&0o022):
            return None
        space=os.statvfs(title)
        if space.f_bavail*space.f_frsize<4*MISSION_OBJECT_LIMIT:
            return None
        root=title/".ac1-mission-objects-v1"
        root.mkdir(exist_ok=True,mode=0o700)
        info=root.lstat()
        if (not stat.S_ISDIR(info.st_mode) or info.st_uid!=os.geteuid()
                or info.st_mode&0o077):
            return None
        # Fingerprint the offline tools and expanded headers. Also include
        # the entire runtime include tree, including conditional headers not
        # reached by the standalone preprocessing probe.
        helpers=runpy.run_path(str(tool/"aot_compiler_cache.py"))
        include=tool/"include"
        driver=helpers["toolchain_identity"](compiler,env,[],include)
        digest=hashlib.sha256(f"{folder.parent.name} {folder.name} {driver}".encode())
        for path in sorted(include.rglob("*")):
            if path.is_file():
                digest.update(os.fsencode(path.relative_to(include))+b"\0")
                digest.update(hashlib.sha256(path.read_bytes()).digest())
        return root,digest.hexdigest()
    except (OSError,KeyError,ValueError,subprocess.SubprocessError):
        return None


def trim_objects(root):
    """Called with the title build lock held and all compiler children joined."""
    try:
        objects=[]
        for path in root.iterdir():
            if not SHA.fullmatch(path.stem) or path.is_symlink():
                continue
            if path.suffix==".lock":
                path.unlink(missing_ok=True)
            elif path.suffix==".obj":
                info=path.stat()
                objects.append((info.st_mtime_ns,info.st_size,path))
        remaining=MISSION_OBJECT_LIMIT
        for _,size,path in sorted(objects,reverse=True):
            if size>remaining:
                path.unlink(missing_ok=True)
            else:
                remaining-=size
    except OSError:
        pass  # Never block a verified mission on housekeeping.


@contextlib.contextmanager
def mission_workers(tool,config,cache,inputs,selection,project,flavor,jobs,cmd,env,
                    *,serial=TITLES["armored-core"][1]):
    """The foreground compiler reuses only exact matches and verifies every pair."""
    from concurrent.futures import ThreadPoolExecutor
    supported=False
    try:
        helper=tool/"aot_compiler_cache.py"
        if jobs>=2 and MISSION_OBJECT_ID.encode() in helper.read_bytes():
            folder=mission_folder(tool,config,cache,serial,flavor)
            batches=mission_batches(json.loads(inputs.read_bytes()),set(json.loads(selection.read_bytes())),
                                    folder,jobs,primary_only="--prewarm-primaries" in cmd)
            supported=True
    except (OSError,KeyError,TypeError,ValueError):
        pass
    if not supported:
        yield ()
        return
    with contextlib.ExitStack() as stack:
        try:
            work=Path(stack.enter_context(tempfile.TemporaryDirectory(
                dir=inputs.parent,prefix="parallel-",ignore_cleanup_errors=True)))
            store=mission_objects(tool,folder,cmd[cmd.index("--gcc")+1],env)
            if store is None:
                objects=work/"objects"
                objects.mkdir(mode=0o700)
            else:
                objects,identity=store
                env[MISSION_OBJECT_ID]=identity
                stack.callback(env.pop,MISSION_OBJECT_ID,None)
                stack.callback(trim_objects,objects)
            fd=os.open(objects,os.O_RDONLY|os.O_DIRECTORY|os.O_CLOEXEC|os.O_NOFOLLOW)
            stack.callback(os.close,fd)
            env[MISSION_OBJECT_FD]=str(fd)
            stack.callback(env.pop,MISSION_OBJECT_FD,None)
            pool=stack.enter_context(ThreadPoolExecutor(max_workers=max(1,len(batches))))
            futures=[pool.submit(prepare_later,cmd,project,env,fd,work/str(i),keys)
                     for i,keys in enumerate(batches)]
        except (OSError,RuntimeError,ValueError):
            stack.close()
            yield ()
            return
        yield (fd,)
    if any(job.exception() for job in futures):
        print("Optional parallel work was unavailable. Used the normal compiler.",flush=True)


def run_compiler(tool,config,cache,inputs,project,flavor,cps,total,controlled=False,budget=0,window=None,
                 selection=None,folders=None,live=False,stage=None,parallel_pilot=False,primary_only=False,
                 serial=TITLES["armored-core"][1]):
    python=tool/("python/python.exe" if os.name=="nt" else "python/bin/python3")
    recompiler=tool/("psxrecomp-game"+SUFFIX)
    script=tool/"compile_overlays.py"
    include=tool/"include"
    compiler=compiler_path(project,tool)
    require(all(p.is_file() for p in (python,script,recompiler,compiler)) and include.is_dir(),
            "Missing offline tools. Complete game setup first.")
    # Give large independent translation units the same allowance as the
    # compiler's Linux split path. Keep ordinary live fallback at its
    # existing priority and leave capacity for input and presentation.
    jobs=2
    if selection is not None and (sys.platform.startswith("linux") or sys.platform=="win32"):
        try:
            available=len(os.sched_getaffinity(0))
        except (AttributeError,OSError):
            available=os.cpu_count() or 2
        jobs=max(1,min(6,available-1))
    cmd=[str(python),"-E","-s","-B","-u","-X","utf8",str(script),
         "--captures",str(inputs),"--game-toml",str(config),
         "--recompiler",str(recompiler),"--runtime-include",str(include),
         "--project-root",str(tool),"--out-dir",str(cache),
         "--jobs",str(jobs),"--flavor",str(flavor),"--compiler","gcc","--gcc",str(compiler)]
    if cps:cmd.append("--cps")
    if controlled:cmd.append("--stop-on-input")
    if budget:cmd.extend(["--prewarm-seconds",str(budget)])
    if selection is not None:
        cmd.extend(["--prewarm-list",str(selection)])
        # The pinned combat list contains only primary libraries. Older offline
        # SDKs can still build it with the original, more expensive search.
        if primary_only:
            if b"--prewarm-primaries" in script.read_bytes():
                cmd.append("--prewarm-primaries")
        elif stage is not None and not live and (sys.platform.startswith("linux") or sys.platform=="win32"):
            cmd.append("--prewarm-extend")
    env=os.environ.copy()
    env.update(PSX_OVERLAY_CACHE_DIR=str(cache),PSX_OVERLAY_CAPTURES=str(inputs),
               PSX_OVERLAY_FLAVOR=str(flavor))
    env.pop("PSX_OVERLAY_LIVE_AUTOCOMPILE",None)
    env.pop(MISSION_OBJECT_FD,None)
    env.pop(MISSION_OBJECT_ID,None)
    workers=contextlib.nullcontext(())
    # The reprint Full option has exactly the same two source batches as
    # the on-load pilot build. Keep Full extension and receipt checks, but
    # prepare the large common unit before the foreground pass reaches it.
    if ((live or parallel_pilot) and selection is not None and stage is not None and not controlled
            and not budget and sys.platform.startswith("linux")):
        workers=mission_workers(tool,config,cache,inputs,selection,project,flavor,jobs,cmd,env,serial=serial)
    results=[]
    seen=0
    last=""
    start,whole=window or (0,total)
    if stage is None:
        progress(start,whole,"Compiling offline with two workers")
    pulse=LinkProgress(cache,start+total-1,whole,stage)
    with workers as fds, subprocess.Popen(
            cmd,cwd=project,env=env,pass_fds=fds,
            stdin=None if controlled else subprocess.DEVNULL,stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,encoding="utf-8",errors="replace") as child, contextlib.closing(pulse):
        for line in child.stdout:
            text=line.strip()
            if live and (text.startswith(("compile: ","PSX_SHARD_PUBLISHED ")) or
                         (text.startswith("compiling ") and " overlay units with " in text)):
                # Announce real work once. Never forward child paths or tool output.
                print("  compile: mapped mission",flush=True)
                live=False
            if window:
                pulse.observe(text)
                if stage is not None:
                    pulse.start()
            if text.startswith("Overlay ") and "load=" in text:
                seen+=1
                if stage is None and seen<=total:
                    progress(start+seen-1,whole,f"Preparing recorded overlay {start+seen} of {whole}")
                if window and stage is None and seen==total:
                    pulse.start()
            if match:=RESULT.fullmatch(text):
                results.append(tuple(int(v or 0) for v in match.groups()))
            if text and any(s in text.lower() for s in ("error","failure","not found","exception")):
                last=text[:240]
        rc=child.wait()
    if (rc==3 and controlled) or (rc==4 and budget):
        reason="Stopped" if rc==3 else "Setup time budget reached"
        progress(min(seen,total),total,reason+". Completed modules kept. Remaining work can run later.")
        if rc==3:raise BuildStopped
        return
    if rc or len(results)!=1 or results[0][1]:
        raise RuntimeError(f"Compiler failed (exit {rc}). "+(last or "No successful completion record."))
    if folders is not None:
        require(pulse.folder is not None,"Compiler did not report its cache")
        folders.add(pulse.folder)
    done,_,skipped,limited=results[0]
    unit="module" if done==1 else "modules"
    finished=min(start+total,whole-1) if selection is not None else start+total
    if stage is None:
        progress(finished,whole,f"Built {done} {unit}. Skipped {skipped}. "+
                 ("Capacity limit reached. " if limited else "")+"Live fallback stays available.")
    return done,skipped,limited


def build(project,runtime,title,scope,check=False,controlled=False,setup_dir=None,mode="full",request=None):
    # Managed setup installs the generated player only after the rebuild. Its
    # SDK and persistent cache are already at the destination.
    cfg,image,flavor,cps=installed(project,setup_dir or runtime,title)
    tool=runtime/"overlay_toolchain"
    game,serial=TITLES[title]
    cache=configured("PSX_OVERLAY_CACHE_DIR",project,runtime/"cache")
    if scope=="mapped":
        require(title in ("armored-core","project-phantasma","master-of-arena"),"No mapped overlays for this title")
        if sys.platform=="win32":
            require(os.environ.get("PSX_OVERLAY_ARCH_ABI") in (None,"","win-x64"),
                    "Unsupported Windows overlay architecture")
            require(mode in MODES and (request is None or
                    (setup_dir is None and not controlled and mode in ("load","combat"))),
                    "Invalid mapped cache request")
            if serial==TITLES["armored-core"][1]:
                require(cps and flavor==2, "Unsupported Windows AC1 compiler profile")
        if serial in (PP_SERIAL,MOA_SERIAL):
            require(sys.platform.startswith("linux") or sys.platform=="win32","No verified combat plan on this platform")
            manifest=(setup_dir or runtime)/(game+".execution.json")
            require(manifest.is_file(),"Missing execution manifest")
            compiler_planner(serial).verify_player(manifest,mission_folder(tool,cfg,cache,serial,flavor),flavor,cps)
        progress(0,0,"Checking the installed disc for mapped overlays")
        # Only Generate and an explicit setup prebuild supply --setup-dir.
        # Registering a policy or entering a mission must not run the setup batch.
        prepare=(setup_dir is not None and (sys.platform.startswith("linux") or sys.platform=="win32")
                 and mode=="combat" and request is None)
        return build_mapped(project,tool,cfg,image,cache,serial,flavor,cps,check,controlled,
                            mode,request,setup_combat=prepare)
    if scope=="recorded":
        folder=configured("PSX_OVERLAY_CAPTURE_ROOT",project,None)
        captures=configured("PSX_OVERLAY_CAPTURES",project,
                            (folder/serial/"overlay_captures.json") if folder else None)
        require(captures is not None and captures.parent.name==serial and captures.is_file()
                and not captures.is_symlink() and captures.resolve().parent.name==serial,
                "No title-specific gameplay captures for this title yet.")
        rows=json.loads(captures.read_bytes())
        require(isinstance(rows,list) and rows,"No recorded overlays yet.")
    else:
        require(title=="armored-core","Use recorded overlays for this game.")
        progress(0,0,"Checking the locally prepared disc")
        rows=from_disc(image,scope)
    if check:
        progress(0,len(rows),f"Validated {len(rows)} local inputs. Flavor {flavor}, CPS {int(cps)}.")
        return
    with build_lock(cache,serial),tempfile.TemporaryDirectory(prefix="ac1-build-") as tmp:
        # Always compile a private snapshot, including the recorded path.
        captures=Path(tmp)/"overlay_captures.json"
        captures.write_text(json.dumps(rows,separators=(",",":")),encoding="ascii")
        run_compiler(tool,cfg,cache,captures,project,flavor,cps,len(rows),controlled,
                     60 if setup_dir and scope=="startup" else 0)


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--project-root",type=Path,default=Path(__file__).resolve().parents[1])
    p.add_argument("--runtime-dir",type=Path)
    p.add_argument("--game",choices=TITLES,default="armored-core")
    p.add_argument("--scope",choices=["startup","exact","full","mapped","recorded"],
                   default="full" if PLAN.is_file() else "mapped")
    p.add_argument("--check",action="store_true",help="Verify the game and source inputs without compiling")
    p.add_argument("--controlled",action="store_true",help=argparse.SUPPRESS)
    p.add_argument("--setup-dir",type=Path,help=argparse.SUPPRESS)
    p.add_argument("--mode",choices=MODES,default=os.getenv("AC1_MISSION_CACHE","combat"),
                   help="Prepare shared combat code at setup (default), preload data only, build missing mission code on load or prebuild everything at setup.")
    p.add_argument("--mission",type=int,help=argparse.SUPPRESS)
    args=p.parse_args()
    if args.mission is not None and (args.scope!="mapped" or args.setup_dir or args.controlled):
        p.error("A mission requires the installed mapped cache")
    project=args.project_root.resolve()
    runtime=args.runtime_dir or (project/"build-release" if (project/"build-release"/(TITLES[args.game][0]+SUFFIX)).is_file() else project)
    try:
        build(project,runtime.resolve(),args.game,args.scope,args.check,args.controlled,
              args.setup_dir.resolve() if args.setup_dir else None,args.mode,args.mission)
    except BuildStopped:
        return 3
    except (OSError,RuntimeError,ValueError,KeyError,TypeError,IndexError) as exc:
        progress(0,0," ".join(str(exc).split())[:300])
        return 1
    return 0


if __name__=="__main__":
    if os.name!="nt":os.umask(0o077)
    else:
        for stream in (sys.stdout,sys.stderr):
            if stream is not None:stream.reconfigure(encoding="utf-8",errors="replace")
    raise SystemExit(main())
