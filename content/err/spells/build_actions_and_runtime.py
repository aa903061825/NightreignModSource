import collections
import copy
import json
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

P = Path(__file__).resolve().parents[3]
W = Path(__file__).resolve().parent
sys.path.insert(0, str(P / "tools/EldenNR-PortKit"))
sys.path.insert(0, str(P / "tools/EldenNR-PortKit/weaponport"))
sys.path.insert(0, str(P / "tools/HksSemanticAdapter"))

import portkit as pk
import port_gates as pg
import SourceFunctionPatch as sf
from assemble import physical_binder
from core import BINDER, CACHE, ER, ERR, FX_EVENTS, Batch, link, load, save, sha

from local_batch import LocalBatch
b = LocalBatch(W)
A = W / "actions"
R = W / "runtime"
A.mkdir(exist_ok=True)
(A / "hkx").mkdir(exist_ok=True)
R.mkdir(exist_ok=True)

TAE_BUILD = P / "tools/EldenNR-TaeSourceAdapter/Invoke-TaePlannedBuild.ps1"
TAE_TOOL = P / "tools/TaeMergeTool/bin/Release/net8.0/TaeMergeTool.exe"
NET = P / "tools/BinderMergeTool/bin/Release/net8.0"
ROUTE_TOOL = P / "tools/EldenNR-HavokExactCmsgRouteTool/bin/Release/net8.0/EldenNR-HavokExactCmsgRouteTool.exe"
GRAPH_TOOL = P / "tools/HavokGraphMergeTool/bin/Release/net8.0/HavokGraphMergeTool.exe"
REENCODE_PS1 = P / "tools/EldenNR-PortKit/weaponport/reencode-motion.ps1"
TAE_HEADERS_PS1 = P / "tools/EldenNR-PortKit/weaponport/tae-headers.ps1"

# ---------------------------------------------------------------------------
# 1. Extract & Re-encode ALL 38 Private Physical .hkx Clips to Self-Contained NR TYPE
# ---------------------------------------------------------------------------
hkx_avail = load(W / "inspect/hkx-availability.json")

# Map (target_group, target_aid) -> (side, binder_path, member_name)
a9x_nr = str(b.effective("chr/c0000_a9x.anibnd.dcx"))
dlc01_er = hkx_avail["527"][0]["in_err"][1]  # cached unpacked ER c0000_dlc01.anibnd.dcx
a7x_err = hkx_avail["411"][0]["in_err"][1]

CLIP_SOURCES = {}
# Group 192: Gravitational Missile (520) -> NR a520_045000 & a414_045010/011
for aid, src_nm in ((45000, "a520_045000.hkx"), (45010, "a414_045010.hkx"), (45011, "a414_045011.hkx"),
                    (45100, "a520_045000.hkx"), (45110, "a414_045010.hkx"), (45111, "a414_045011.hkx")):
    CLIP_SOURCES[(192, aid)] = ("nr", a9x_nr, src_nm)

# Group 199: Eclipsed Blade (411) -> ERR a411_045000 for 45000/45010, NR a411_045100/110 for 45100/45110
CLIP_SOURCES[(199, 45000)] = ("er", a7x_err, "a411_045000.hkx")
CLIP_SOURCES[(199, 45010)] = ("er", a7x_err, "a411_045000.hkx")
CLIP_SOURCES[(199, 45100)] = ("nr", a9x_nr, "a411_045100.hkx")
CLIP_SOURCES[(199, 45110)] = ("nr", a9x_nr, "a411_045110.hkx")

# Group 11: Silver Attunement (413) -> NR a413_045000..110
for aid in (45000, 45010, 45100, 45110):
    CLIP_SOURCES[(11, aid)] = ("nr", a9x_nr, f"a413_{aid:06d}.hkx")

# Group 18: Miriam's Vanishing (527) -> ALL 12 clips from ER SOTE c0000_dlc01.anibnd.dcx!
for aid in (45000, 45010, 45090, 45091, 45092, 45093, 45100, 45110, 45190, 45191, 45192, 45193):
    CLIP_SOURCES[(18, aid)] = ("er", dlc01_er, f"a527_{aid:06d}.hkx")

# Group 19: Minor Erdtree (528) -> BOTH clips from ER SOTE c0000_dlc01.anibnd.dcx!
for aid, src_aid in ((45000, 45000), (45010, 45010), (45100, 45000), (45110, 45010)):
    CLIP_SOURCES[(19, aid)] = ("er", dlc01_er, f"a528_{src_aid:06d}.hkx")

# Group 74: Lord's Aid (434) -> ALL 8 clips from NR a434
for aid in (45000, 45010, 45011, 45012, 45100, 45110, 45111, 45112):
    CLIP_SOURCES[(74, aid)] = ("nr", a9x_nr, f"a434_{aid:06d}.hkx")

raw_dir = A / "raw-hkx"
conv_dir = A / "conv-hkx"
raw_dir.mkdir(exist_ok=True)
conv_dir.mkdir(exist_ok=True)

# Extract unique (side, binder_path, member_name) + each binder's compendium
by_binder = collections.defaultdict(set)
for side, bpath, mname in CLIP_SOURCES.values():
    by_binder[(side, bpath)].add(mname)

compendiums = {}
extracted_raw = {}
for (side, bpath), mnames in by_binder.items():
    ml = pg.memberlist(Path(bpath), A / ("ml-" + sha(bpath)[:12]))
    comp_names = [k for k in ml if k.lower().endswith(".compendium")]
    out_sub = raw_dir / sha(bpath)[:12]
    out_sub.mkdir(exist_ok=True)
    need_ext = [m for m in sorted(mnames) + comp_names if not (out_sub / m).exists()]
    if need_ext:
        b.run([BINDER, "extractmembers", bpath, out_sub, out_sub / "extract.json", *need_ext], "actions/extract-" + Path(bpath).stem)
    compendiums[bpath] = str(out_sub / comp_names[0]) if comp_names else None
    for m in mnames:
        extracted_raw[(side, bpath, m)] = out_sub / m

# Convert ER clips with reencode-motion.ps1, and expand NR TCRF clips to self-contained NR TYPE!
er_items = []
nr_items = []
unique_sources = sorted(set(CLIP_SOURCES.values()))
for side, bpath, mname in unique_sources:
    inp = extracted_raw[(side, bpath, mname)]
    outp = conv_dir / f"{side}-{mname}"
    if outp.exists():
        continue
    item = dict(input=str(inp), output=str(outp), compendium=compendiums[bpath])
    if side == "er":
        er_items.append(item)
    else:
        nr_items.append(item)

if er_items:
    er_plan = A / "er-conversion-plan.json"
    save(er_plan, dict(items=er_items, report=str(A / "er-conversion-report.json")))
    b.run(["pwsh", "-NoProfile", "-File", REENCODE_PS1, "-PlanPath", er_plan], "actions/reencode-er")
    er_rep = load(A / "er-conversion-report.json")
    er_rep = er_rep if isinstance(er_rep, list) else [er_rep]
    bad = [x for x in er_rep if x["status"] != "PASS"]
    if bad:
        raise SystemExit(f"ER HKX reencode failed: {bad}")

if nr_items:
    nr_plan = A / "nr-expand-plan.json"
    save(nr_plan, dict(items=nr_items, report=str(A / "nr-expand-report.json")))
    # Same HKLib roundtrip as reencode-motion.ps1, reading with Nightreign registry + a9x compendium -> self-contained TYPE!
    nr_ps = f"""
$ErrorActionPreference='Stop'
$lib='{P}/tools/HKLib.CLI-0.13'
foreach($n in @('HKLib.dll','HKLib.Reflection.dll','HKLib.Serialization.dll')) {{[System.Reflection.Assembly]::LoadFrom((Join-Path $lib $n)) | Out-Null}}
$reg=[HKLib.Reflection.hk2018.HavokTypeRegistry]::Load((Join-Path $lib 'Res/HavokTypeRegistry20180100_Nightreign.xml'))
$xml=[HKLib.Serialization.hk2018.Xml.HavokXmlSerializer]::new($reg)
function GraphHash($r){{$ms=[System.IO.MemoryStream]::new();try{{$xml.Write($r,$ms);return [Convert]::ToHexString([System.Security.Cryptography.SHA256]::HashData($ms.ToArray())).ToLowerInvariant()}}finally{{$ms.Dispose()}}}}
$plan=Get-Content -LiteralPath '{nr_plan}' -Raw -Encoding utf8 | ConvertFrom-Json
$res=@()
foreach($item in $plan.items){{
  $reader=[HKLib.Serialization.hk2018.Binary.HavokBinarySerializer]::new($reg)
  if($item.compendium){{$s=[IO.File]::OpenRead($item.compendium);try{{$reader.LoadCompendium($s)}}finally{{$s.Dispose()}}}}
  $s=[IO.File]::OpenRead($item.input);try{{$objs=@($reader.ReadAllObjects($s))}}finally{{$s.Dispose()}}
  $root=$objs|Where-Object{{$_.GetType().Name -eq 'hkRootLevelContainer'}}|Select-Object -First 1
  $before=GraphHash $root
  $writer=[HKLib.Serialization.hk2018.Binary.HavokBinarySerializer]::new($reg)
  $s=[IO.File]::Create($item.output);try{{$writer.Write($root,$s)}}finally{{$s.Dispose()}}
  $rr=[HKLib.Serialization.hk2018.Binary.HavokBinarySerializer]::new($reg)
  $s=[IO.File]::OpenRead($item.output);try{{$aobjs=@($rr.ReadAllObjects($s))}}finally{{$s.Dispose()}}
  $aroot=$aobjs|Where-Object{{$_.GetType().Name -eq 'hkRootLevelContainer'}}|Select-Object -First 1
  $after=GraphHash $aroot
  $ascii=[Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($item.output))
  if($before -ne $after -or $ascii.Contains('TCRF') -or -not $ascii.Contains('TYPE')){{throw "NR HKX expand failed on $($item.input)"}}
  $res+=@{{input=$item.input;output=$item.output;status='PASS'}}
}}
$res|ConvertTo-Json -Depth 5|Set-Content -LiteralPath $plan.report -Encoding utf8
"""
    subprocess.run(["pwsh", "-NoProfile", "-Command", nr_ps], check=True)

# Populate actions/hkx/a<G:03d>_<aid:06d>.hkx via hardlink
for old_f in (A / "hkx").glob("*.hkx"):
    old_f.unlink()

carriers = []
for (grp, aid), (side, bpath, mname) in sorted(CLIP_SOURCES.items()):
    conv_f = conv_dir / f"{side}-{mname}"
    dst_f = A / "hkx" / f"a{grp:03d}_{aid:06d}.hkx"
    link(conv_f, dst_f)
    carriers.append(dict(targetGroup=grp, targetAction=aid, sourcePhysical=mname, path=str(dst_f), sha256=sha(dst_f)))
save(A / "carriers.json", carriers)
print(f"Prepared {len(carriers)} self-contained NR physical HKX clips!")

# ---------------------------------------------------------------------------
# 2. Build 6 Private a<G>.tae Files via Invoke-TaePlannedBuild.ps1
# ---------------------------------------------------------------------------
fxmap = load(W / "fxr/mapping.json")
spmap = load(W / "idmap.json")["params"]["SpEffectParam"]
header_tae = pg.extract(b.effective("chr/c0000.anibnd.dcx"), "a00.tae", A / "header")

tae_sources = [dict(id="nr-header", path=str(header_tae), sha256=sha(header_tae))]
for sid, tpath in (
    ("nr-411", W / "base-tae/a411.tae"),
    ("nr-413", W / "base-tae/a413.tae"),
    ("nr-434", W / "base-tae/a434.tae"),
    ("nr-520", W / "base-tae/a520.tae"),
    ("err-411", W / "source-tae/a411.tae"),
    ("err-527", W / "source-tae/a527.tae"),
    ("err-528", W / "source-tae/a528.tae"),
):
    tae_sources.append(dict(id=sid, path=str(tpath), sha256=sha(tpath)))

# Load event archives
ev_archives = {
    "nr-411": {a["id"]: a for a in load(W / "base-a411-events.json")["documents"][0]["animations"]},
    "nr-413": {a["id"]: a for a in load(W / "base-a413-events.json")["documents"][0]["animations"]},
    "nr-434": {a["id"]: a for a in load(W / "base-a434-events.json")["documents"][0]["animations"]},
    "nr-520": {a["id"]: a for a in load(W / "base-a520-events.json")["documents"][0]["animations"]},
    "err-411": {a["id"]: a for a in load(W / "source-a411-events.json")["documents"][0]["animations"]},
    "err-527": {a["id"]: a for a in load(W / "source-a527-events.json")["documents"][0]["animations"]},
    "err-528": {a["id"]: a for a in load(W / "source-a528-events.json")["documents"][0]["animations"]},
}

def build_action_events(src_id, aid, drop_slots=()):
    anim = ev_archives[src_id][aid]
    out_evs = []
    is_err = src_id.startswith("err-")
    for ev in anim["events"]:
        t = ev["type"]
        raw = bytes.fromhex(ev["rawHex"])
        if t == 64 and len(raw) >= 9:
            slot = raw[8]
            if slot in drop_slots or (is_err and slot in (8, 9)):
                continue
            ref = dict(source=src_id, action=aid, index=ev["index"], type=t, parameterSha256=ev["rawSha256"])
            out_evs.append(ref)
            continue
        ref = dict(source=src_id, action=aid, index=ev["index"], type=t, parameterSha256=ev["rawSha256"])
        if is_err and t in (66, 67, 302) and len(raw) >= 4:
            val = struct.unpack_from("<i", raw, 0)[0]
            tgt = spmap.get(str(val), val)
            if tgt != val:
                ref["patches"] = [dict(offset=0, before=val, after=tgt)]
        elif is_err and t in FX_EVENTS and len(raw) >= 4:
            val = struct.unpack_from("<i", raw, 0)[0]
            tgt = fxmap.get(str(val), val)
            if tgt != val:
                ref["patches"] = [dict(offset=0, before=val, after=tgt)]
        elif is_err and t == 605 and len(raw) >= 8:
            var_id = struct.unpack_from("<i", raw, 4)[0]
            if var_id in (0, 28, 29):
                ref["nrPose605"] = True
        out_evs.append(ref)
    return anim, out_evs

GROUP_PLANS = [
    # (target_group, [(aid, src_id, drop_slots), ...])
    (192, [(aid, "nr-520", (1, 5, 9)) for aid in (45000, 45010, 45011, 45100, 45110, 45111)]),
    (199, [(45000, "err-411", (1, 2, 3, 8, 9)), (45010, "err-411", (1, 2, 3, 8, 9)), (45100, "nr-411", (9,)), (45110, "nr-411", (9,))]),
    (11,  [(aid, "nr-413", (9,)) for aid in (45000, 45010, 45100, 45110)]),
    (18,  [(aid, "err-527", (8, 9)) for aid in (45000, 45010, 45090, 45091, 45092, 45093, 45100, 45110, 45190, 45191, 45192, 45193)]),
    (19,  [(aid, "err-528", (1, 8, 9)) for aid in (45000, 45010, 45100, 45110)]),
    (74,  [(aid, "nr-434", (9,)) for aid in (45000, 45010, 45011, 45012, 45100, 45110, 45111, 45112)]),
]

tae_outputs = []
for grp, alist in GROUP_PLANS:
    acts = []
    for aid, src_id, dslots in alist:
        anim, evs = build_action_events(src_id, aid, dslots)
        acts.append(dict(
            id=aid,
            animationFileName=anim.get("animFileName") or f"a{grp:03d}_{aid:06d}.hkt",
            physicalAnimationId=grp * 1000000 + aid,
            importsHKX=False,
            loop=bool(anim["miniHeader"].get("isLoopByDefault", False)) or (aid in (45012, 45112)),
            events=evs,
        ))
    out_tae = A / f"a{grp}.tae"
    out_tae.unlink(missing_ok=True)
    tae_outputs.append(dict(path=str(out_tae), headerSource="nr-header", internalId=grp * 1000000, actions=acts))

save(A / "tae-request.json", dict(
    schemaVersion=1,
    soulsFormatsAssembly=str(NET / "SoulsFormats.dll"),
    oodlePath=str(NET / "oo2core_9_win64.dll"),
    reportPath=str(A / "tae-build-report.json"),
    sources=tae_sources,
    outputs=tae_outputs,
))
b.run(["pwsh", "-NoProfile", "-File", TAE_BUILD, "-RequestPath", A / "tae-request.json"], "actions/build-tae")
for o in tae_outputs:
    b.run([TAE_TOOL, "inventory", o["path"], Path(o["path"]).with_suffix(".inventory.json")], "actions/inv-" + Path(o["path"]).stem)
b.run(["pwsh", "-NoProfile", "-File", TAE_HEADERS_PS1, "-Dir", A], "actions/headers")
print("Built all 6 private TAE files!")

# ---------------------------------------------------------------------------
# 3. Build BEHAVIOR_ROUTE_RECIPE on chr/c0000.behbnd.dcx (7000500, IndexMagicType)
# ---------------------------------------------------------------------------
beh_extract = R / "base-beh"
beh_extract.mkdir(exist_ok=True)
beh_ml = pg.memberlist(b.effective("chr/c0000.behbnd.dcx"), R / "ml-beh")
beh_full_7000500 = next(m["FullName"] for m in beh_ml.values() if m["ID"] == 7000500)
base_hkx = beh_extract / "c0000.hkx"
if not base_hkx.exists():
    # Extract exact member 7000500 via SoulsFormats so there is zero ambiguity
    ext_ps = (
        f'[Reflection.Assembly]::LoadFrom("{NET}/SoulsFormats.dll")|Out-Null;'
        f'[void][Runtime.InteropServices.NativeLibrary]::Load("{NET}/oo2core_9_win64.dll");'
        f'$b=[SoulsFormats.BND4]::Read("{b.effective("chr/c0000.behbnd.dcx")}");'
        f'$f=($b.Files|Where-Object{{$_.ID -eq 7000500}})[0];'
        f'[IO.File]::WriteAllBytes("{base_hkx}",$f.Bytes)'
    )
    subprocess.run(["pwsh", "-NoProfile", "-Command", ext_ps], check=True)

cmsg_full_path = W / "base-cmsg-full.json"
if not cmsg_full_path.exists():
    b.run([ROUTE_TOOL, "inspect", pg.NRREG, base_hkx, cmsg_full_path], "runtime/inspect-cmsg")
G = load(cmsg_full_path)
nodes_by_name = {n["Name"]: n for n in G["Nodes"]}

clip_map = {(c["targetGroup"], c["targetAction"]): Path(c["path"]) for c in carriers}

def pick_template_clip(node_name, preferred_groups):
    n = nodes_by_name[node_name]
    counts = collections.Counter(c["m_name"] for c in n["Children"])
    for pg_id in preferred_groups:
        pref = f"a{pg_id:03d}_"
        for c in n["Children"]:
            if counts[c["m_name"]] == 1 and c.get("m_animationName", "").startswith(pref) and not c.get("HasVariableBindings", False):
                return c["m_name"]
    for c in n["Children"]:
        if counts[c["m_name"]] == 1 and not c.get("HasVariableBindings", False):
            return c["m_name"]
    raise SystemExit(f"No clean unbound template clip on {node_name}")

def mk_route(sel, grp, aid, node_name, pref_groups):
    f = clip_map[(grp, aid)]
    tc = pick_template_clip(node_name, pref_groups)
    return dict(
        Selector=sel,
        LogicalAnimation=f"a{grp:03d}_{aid:06d}",
        PhysicalAnimation=f.stem,
        TemplateNode=node_name,
        TemplateClip=tc,
        PhysicalPath="asset:" + sha(f),
        PhysicalSha256=sha(f),
    )

# Build node route policies across all 8 CMSG pairs (16 nodes total!)
CMSG_ROUTE_SPECS = {
    "MagicLaunchRight_CMSG": [
        (1, 192, 45000, [520, 414, 413]),
        (2, 199, 45000, [411, 413]),
        (3, 11,  45000, [413]),
        (4, 18,  45000, [527, 413]),
        (5, 19,  45000, [528, 434, 413]),
        (6, 74,  45000, [434]),
        (7, 18,  45000, [527, 413]),
        (8, 18,  45000, [527, 413]),
        (9, 18,  45000, [527, 413]),
        (10, 18, 45000, [527, 413]),
    ],
    "MagicLaunchLeft_CMSG": [
        (1, 192, 45100, [520, 414, 413]),
        (2, 199, 45100, [411, 413]),
        (3, 11,  45100, [413]),
        (4, 18,  45100, [413]),
        (5, 19,  45100, [520, 434, 413]),
        (6, 74,  45100, [434]),
        (7, 18,  45100, [413]),
        (8, 18,  45100, [413]),
        (9, 18,  45100, [413]),
        (10, 18, 45100, [413]),
    ],
    "MagicFireRight_CMSG": [
        (1, 192, 45010, [520, 414, 413]),
        (2, 199, 45010, [411, 413]),
        (3, 11,  45010, [413]),
        (4, 18,  45010, [527, 413]),
        (5, 19,  45010, [528, 434, 413]),
        (6, 74,  45010, [434]),
        (7, 18,  45090, [527, 413]),
        (8, 18,  45091, [527, 413]),
        (9, 18,  45092, [527, 413]),
        (10, 18, 45093, [527, 413]),
    ],
    "MagicFireLeft_CMSG": [
        (1, 192, 45110, [520, 414, 413]),
        (2, 199, 45110, [411, 413]),
        (3, 11,  45110, [413]),
        (4, 18,  45110, [413]),
        (5, 19,  45110, [520, 434, 413]),
        (6, 74,  45110, [434]),
        (7, 18,  45190, [413]),
        (8, 18,  45191, [413]),
        (9, 18,  45192, [413]),
        (10, 18, 45193, [413]),
    ],
    "MagicFireRightCancel_CMSG": [
        (1, 192, 45011, [520, 414, 434]),
        (6, 74,  45011, [434]),
    ],
    "MagicFireLeftCancel_CMSG": [
        (1, 192, 45111, [520, 414, 434]),
        (6, 74,  45111, [434]),
    ],
    "MagicLoopRight_CMSG": [
        (6, 74,  45012, [434]),
    ],
    "MagicLoopLeft_CMSG": [
        (6, 74,  45112, [434]),
    ],
}

suffix = "_Spells7"
policy_nodes = []
sel_names = []
for base_cmsg, rlist in CMSG_ROUTE_SPECS.items():
    for cname in (base_cmsg, base_cmsg + "_Upper"):
        n = nodes_by_name[cname]
        aid_exp = n["m_animId"]
        off_exp = n["OffsetType"]
        routes = [mk_route(sel, grp, aid, cname, pgrps) for sel, grp, aid, pgrps in rlist]
        permit_remap = any(int(rt["LogicalAnimation"].split("_")[1]) != aid_exp for rt in routes)
        entry = dict(
            Name=cname,
            ExpectedOffsetType=off_exp,
            ExpectedAnimationId=aid_exp,
            Routes=routes,
            **({"PermitStageRemap": True} if permit_remap else {}),
        )
        policy_nodes.append(entry)
        sel_names.extend([cname, cname + suffix + "_ExactRouteSwitch"] + [f"{cname}{suffix}_ExactRoute_{rt['Selector']}" for rt in routes])

const_policy = dict(
    Schema="EldenNR.CmsgConstantRoutes.v1",
    ExpectedRegistrySha256=sha(pg.NRREG),
    ExpectedInputSha256=G["Graph"]["Sha256"],
    VariableName="IndexMagicType",
    VariableTemplate="NRCurvedArtRoute",
    ManualTemplate="SwordArtsOneShot Selector",
    SelectorCount=10,
    NameSuffix=suffix,
    Nodes=policy_nodes,
    ReuseExistingVariable=True,
)
steps = [dict(kind="constant", policy=const_policy)]
amb = set(G["DuplicateNames"])
selection = dict(
    Nodes=sorted(set(sel_names) - amb),
    NodeGroups=sorted(set(sel_names) & amb),
    Variables=["IndexMagicType"],
    States=[],
    IncomingNodes=[],
)
save(R / "selection.json", selection)

b.run([GRAPH_TOOL, "inspect-route-contract", pg.NRREG, base_hkx, R / "selection.json", R / "before.json"], "runtime/before")

assets_by_sha = {sha(f): str(f) for f in (A / "hkx").glob("*.hkx")}
exec_policy = copy.deepcopy(const_policy)
exec_policy["ExpectedInputSha256"] = sha(base_hkx)
for n_pol in exec_policy["Nodes"]:
    for rt in n_pol["Routes"]:
        rt["PhysicalPath"] = assets_by_sha[rt["PhysicalSha256"]]
save(R / "stage-0.json", exec_policy)
out_hkx = R / "stage-0.hkx"
out_hkx.unlink(missing_ok=True)
b.run([GRAPH_TOOL, "constant-cmsg-routes", pg.NRREG, base_hkx, R / "stage-0.json", out_hkx, R / "stage-0-report.json"], "runtime/route-0")
b.run([GRAPH_TOOL, "inspect-route-contract", pg.NRREG, out_hkx, R / "selection.json", R / "after.json"], "runtime/after")

save(R / "recipe.json", dict(
    schema="EldenNR.BehaviorRouteRecipe.v1",
    carriers=[],
    selection=selection,
    before=load(R / "before.json"),
    after=load(R / "after.json"),
    steps=steps,
))
ext_owner_paths = sorted({physical_binder(b, grp) for grp, _ in GROUP_PLANS})
save(R / "behavior-spec.json", dict(
    memberId=7000500,
    payload=str(R / "recipe.json"),
    externalOwnerPaths=ext_owner_paths,
    stagePhysicalAssets=[dict(sha256=h, payload=p) for h, p in sorted(assets_by_sha.items())],
))
print("Built BEHAVIOR_ROUTE_RECIPE! External owner paths:", ext_owner_paths)
