// TaeWarp <in.tae> <plan.json> <out.tae> <report.json>
// Per planned animation: optional mini-header change (own physical HKX, or import another ID) and a piecewise-linear
// time warp of every event (infinite ends >= 99 kept), snapped to 1/snap s. Everything else must read back unchanged.
// Optional multi-hit: "hit": {"from": [a, b], "maxEnd": c, "native": hs, "starts": [h1, h2, ...]}. Finite events with
// a <= start < b and end <= c form the native hit cluster; they are moved to h1 (+ their offset from hs) instead of being
// warped, and cloned (same type, payload, group) to h2, h3, ... All other events use the knots.
// Optional "sfx": [{"start", "end", "ffx", "dmy", "follow"?: true, "ignoreDmyAngle"?: false}] adds Type 96 (SpawnFFX)
// events after the warp; the event shape (Unk04, group data, payload length) comes from the first Type 96 event in the
// plan's top-level "sfxTemplateTae" (e.g. a376.tae). Added events go through the same readback.
using SoulsFormats;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Nodes;

if (args.Length != 4) { Console.Error.WriteLine("TaeWarp <in.tae> <plan.json> <out.tae> <report.json>"); return 2; }
string inPath = args[0], planPath = args[1], outPath = args[2], repPath = args[3];
if (File.Exists(outPath)) throw new IOException("output exists");
byte[] inBytes = File.ReadAllBytes(inPath);
TAE tae = TAE.Read(inBytes);
TAE orig = TAE.Read(inBytes);
var plan = JsonNode.Parse(File.ReadAllText(planPath))!;
var report = new JsonObject { ["input"] = inPath, ["inputSha256"] = Convert.ToHexString(SHA256.HashData(inBytes)) };
var planned = new Dictionary<long, JsonNode>();
TAE.Event sfxTmpl = null; bool sfxBig = false;
if (plan["sfxTemplateTae"] is JsonNode tp)
{
    var tt = TAE.Read(File.ReadAllBytes((string)tp!));
    sfxBig = tt.BigEndian;
    sfxTmpl = tt.Animations.SelectMany(a => a.Events).FirstOrDefault(e => e.Type == 96)
              ?? throw new InvalidDataException("sfxTemplateTae has no Type 96 event");
}
foreach (var a in plan["animations"]!.AsArray()) planned[(long)a!["id"]!] = a;

float Snap(double v, int snap) => (float)(Math.Round(Math.Max(0, v) * snap) / snap);
float Warp(float t, double[] xf, double[] xt, int snap)
{
    if (t >= 99f) return t;
    double v;
    if (t <= xf[0]) v = xt[0] + (t - xf[0]);
    else if (t >= xf[^1]) v = xt[^1] + (t - xf[^1]) * ((xt[^1] - xt[^2]) / (xf[^1] - xf[^2]));
    else { int k = 0; while (t > xf[k + 1]) k++; v = xt[k] + (t - xf[k]) * (xt[k + 1] - xt[k]) / (xf[k + 1] - xf[k]); }
    return Snap(v, snap);
}

var animReports = new JsonArray();
foreach (var (id, spec) in planned)
{
    var hits = tae.Animations.Where(a => a.ID == id).ToList();
    if (hits.Count != 1) throw new InvalidDataException($"animation {id}: {hits.Count} matches");
    var anim = hits[0];
    if (anim.MiniHeader is not TAE.Animation.AnimMiniHeader.Standard std) throw new InvalidDataException($"{id} not Standard");
    var rec = new JsonObject { ["id"] = id, ["before"] = $"imports={std.ImportsHKX} src={std.ImportHKXSourceAnimID}" };
    if (spec["ownHkx"] is JsonNode own) { std.ImportsHKX = false; std.ImportHKXSourceAnimID = (int)own; }
    if (spec["importSource"] is JsonNode src) { std.ImportsHKX = true; std.ImportHKXSourceAnimID = (int)src; }
    rec["after"] = $"imports={std.ImportsHKX} src={std.ImportHKXSourceAnimID}";
    var xf = spec["knotsFrom"]!.AsArray().Select(x => (double)x!).ToArray();
    var xt = spec["knotsTo"]!.AsArray().Select(x => (double)x!).ToArray();
    int snap = (int?)spec["snap"] ?? 60;
    double ca = -1, cb = -1, cmax = -1, hs = 0; double[] starts = Array.Empty<double>(); var skip = new HashSet<int>();
    if (spec["hit"] is JsonNode hit)
    {
        skip = hit["noClone"]?.AsArray().Select(x => (int)x!).ToHashSet() ?? new HashSet<int>();
        ca = (double)hit["from"]![0]!; cb = (double)hit["from"]![1]!; cmax = (double)hit["maxEnd"]!;
        hs = (double)hit["native"]!; starts = hit["starts"]!.AsArray().Select(x => (double)x!).ToArray();
        if (starts.Length < 1) throw new InvalidDataException($"{id}: hit.starts empty");
    }
    var evs = new JsonArray(); var clones = new List<TAE.Event>(); int clusterCount = 0;
    foreach (var e in anim.Events)
    {
        float s0 = e.StartTime, e0 = e.EndTime;
        bool cluster = starts.Length > 0 && e0 < 99f && s0 >= ca - 1e-4 && s0 < cb - 1e-4 && e0 <= cmax + 1e-4;
        if (cluster)
        {
            clusterCount++;
            e.StartTime = Snap(starts[0] + (s0 - hs), snap); e.EndTime = Snap(starts[0] + (e0 - hs), snap);
            for (int k = 1; k < starts.Length && !skip.Contains(e.Type); k++)
            {
                var c = new TAE.Event(Snap(starts[k] + (s0 - hs), snap), Snap(starts[k] + (e0 - hs), snap), e.Type, e.Unk04,
                                      e.GetParameterBytes(false), false) { Group = e.Group };
                clones.Add(c);
                evs.Add($"{e.Type} clone {s0:0.###}-{e0:0.###} -> {c.StartTime:0.###}-{c.EndTime:0.###}");
            }
        }
        else { e.StartTime = Warp(s0, xf, xt, snap); e.EndTime = Warp(e0, xf, xt, snap); }
        if (e.EndTime < 99f && e.EndTime <= e.StartTime) e.EndTime = e.StartTime + 1f / snap;
        evs.Add($"{e.Type}{(cluster ? " hit" : "")} {s0:0.###}-{e0:0.###} -> {e.StartTime:0.###}-{e.EndTime:0.###}");
    }
    anim.Events.AddRange(clones);
    int added = 0;
    if (spec["sfx"] is JsonArray sfx && sfx.Count > 0)
    {
        if (sfxTmpl == null) throw new InvalidDataException($"{id}: sfx needs sfxTemplateTae");
        byte[] tb = sfxTmpl.GetParameterBytes(sfxBig);
        var grp = anim.EventGroups.FirstOrDefault(g => g.GroupType == 96);
        if (grp == null) { grp = new TAE.EventGroup(96) { GroupData = sfxTmpl.Group.GroupData }; anim.EventGroups.Add(grp); }
        foreach (var it in sfx)
        {
            var p = new byte[tb.Length];
            BitConverter.GetBytes((int)it!["ffx"]!).CopyTo(p, 0);
            BitConverter.GetBytes((int)it["dmy"]!).CopyTo(p, 4);
            BitConverter.GetBytes(-1).CopyTo(p, 8);
            p[12] = (byte)(((bool?)it["ignoreDmyAngle"] ?? false) ? 1 : 0);
            p[13] = (byte)(((bool?)it["follow"] ?? true) ? 1 : 0);
            p[14] = (byte)(((bool?)it["follow"] ?? true) ? 1 : 0);
            var ev = new TAE.Event(Snap((double)it["start"]!, snap), Snap((double)it["end"]!, snap), 96, sfxTmpl.Unk04, p, tae.BigEndian) { Group = grp };
            anim.Events.Add(ev); added++;
            evs.Add($"96 add ffx={(int)it["ffx"]!} dmy={(int)it["dmy"]!} {ev.StartTime:0.###}-{ev.EndTime:0.###}");
        }
    }
    rec["clusterEvents"] = clusterCount; rec["clonedEvents"] = clones.Count; rec["addedSfx"] = added;
    rec["events"] = evs;
    animReports.Add(rec);
}
report["animations"] = animReports;
string tmp = outPath + ".tmp";
tae.Write(tmp);
// readback: planned animations must equal the in-memory edit; all others must equal the input.
TAE back = TAE.Read(File.ReadAllBytes(tmp));
if (back.Animations.Count != orig.Animations.Count) throw new InvalidDataException("animation count changed");
int checkedOther = 0;
for (int i = 0; i < orig.Animations.Count; i++)
{
    var a = orig.Animations[i]; var b = back.Animations[i]; var c = tae.Animations[i];
    bool isPlanned = planned.ContainsKey(a.ID);
    var want = isPlanned ? c : a;
    if (want.ID != b.ID || want.AnimFileName != b.AnimFileName || want.Events.Count != b.Events.Count) throw new InvalidDataException($"anim {a.ID} shape");
    var sortKey = (TAE.Event e) => (e.StartTime, e.EndTime, e.Type, Convert.ToHexString(e.GetParameterBytes(false)).TrimEnd('0'));  // writer pads payloads with zeros
    var ws = want.Events.Select(sortKey).OrderBy(x => x).ToList();
    var bs = b.Events.Select(sortKey).OrderBy(x => x).ToList();
    for (int j = 0; j < ws.Count; j++)
        if (ws[j] != bs[j]) throw new InvalidDataException($"anim {a.ID} event {j} differs: want {ws[j]} got {bs[j]}");
    if (b.Events.Any(e => e.Group == null) != want.Events.Any(e => e.Group == null)) throw new InvalidDataException($"anim {a.ID} group");
    var hw = want.MiniHeader as TAE.Animation.AnimMiniHeader.Standard; var hb = b.MiniHeader as TAE.Animation.AnimMiniHeader.Standard;
    if (hw != null && (hb == null || hw.ImportsHKX != hb.ImportsHKX || hw.ImportHKXSourceAnimID != hb.ImportHKXSourceAnimID)) throw new InvalidDataException($"anim {a.ID} header");
    if (!isPlanned) checkedOther++;
}
File.Move(tmp, outPath);
report["unchangedAnimationsChecked"] = checkedOther;
report["output"] = outPath;
report["outputSha256"] = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(outPath)));
File.WriteAllText(repPath, report.ToJsonString(new JsonSerializerOptions { WriteIndented = true, TypeInfoResolver = new System.Text.Json.Serialization.Metadata.DefaultJsonTypeInfoResolver() }));
Console.WriteLine($"OK planned={planned.Count} other={checkedOther} sha={report["outputSha256"]}");
return 0;
