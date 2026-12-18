// TaeSpeedSet <in.tae> <plan.json> <out.tae> <report.json>   (copy of the PBZ TaeSpeed with an absolute mode)
// Set playback speed of planned animations via TAE 608 AnimSpeedGradient (f32 SpeedAtStart, f32 SpeedAtEnd).
//   {"scale": k, "templateAnim": id, "animations": [id, ...]}
// Existing 608 events: both speeds SET to k (not multiplied). No 608: add one [0, 100] at speed k, group cloned from
// templateAnim's 608 group. Readback: planned animations equal the edit, all others the input.
using SoulsFormats;
using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Nodes;

if (args.Length != 4) { Console.Error.WriteLine("TaeSpeedSet <in.tae> <plan.json> <out.tae> <report.json>"); return 2; }
string inPath = args[0], planPath = args[1], outPath = args[2], repPath = args[3];
if (File.Exists(outPath)) throw new IOException("output exists");
byte[] inBytes = File.ReadAllBytes(inPath);
TAE tae = TAE.Read(inBytes);
TAE orig = TAE.Read(inBytes);
var plan = JsonNode.Parse(File.ReadAllText(planPath))!;
float k = (float)plan["scale"]!;
var ids = plan["animations"]!.AsArray().Select(x => (long)x!).ToHashSet();
var tplAnim = tae.Animations.Single(a => a.ID == (long)plan["templateAnim"]!);
var tplEv = tplAnim.Events.First(e => e.Type == 608);   // only used for entries without any 608
float F(byte[] p, int o) => BinaryPrimitives.ReadSingleLittleEndian(p.AsSpan(o));
var reps = new JsonArray();
foreach (var id in ids)
{
    var anim = tae.Animations.Single(a => a.ID == id);
    var evs = anim.Events.Where(e => e.Type == 608).ToList();
    if (evs.Count == 0)
    {
        if (tplEv.Group == null) throw new InvalidDataException("template 608 has no group");
        byte[] p = tplEv.GetParameterBytes(false).ToArray();
        BinaryPrimitives.WriteSingleLittleEndian(p.AsSpan(0), k);
        BinaryPrimitives.WriteSingleLittleEndian(p.AsSpan(4), k);
        var g = tplEv.Group.GetClone(); anim.EventGroups.Add(g);
        anim.Events.Add(new TAE.Event(0f, 100f, 608, tplEv.Unk04, p, false) { Group = g });
        reps.Add(new JsonObject { ["id"] = id, ["before"] = "none (1.0)", ["after"] = $"{k}" });
        continue;
    }
    foreach (var e in evs)
    {
        byte[] p = e.GetParameterBytes(false).ToArray();
        string before = $"{F(p, 0)}/{F(p, 4)}";
        BinaryPrimitives.WriteSingleLittleEndian(p.AsSpan(0), k);
        BinaryPrimitives.WriteSingleLittleEndian(p.AsSpan(4), k);
        var ne =new TAE.Event(e.StartTime, e.EndTime, 608, e.Unk04, p, false) { Group = e.Group };
        anim.Events[anim.Events.IndexOf(e)] = ne;
        reps.Add(new JsonObject { ["id"] = id, ["before"] = before, ["after"] = $"{F(p, 0)}/{F(p, 4)}" });
    }
}
string tmp = outPath + ".tmp";
File.WriteAllBytes(tmp, tae.Write());
TAE back = TAE.Read(File.ReadAllBytes(tmp));
if (back.Animations.Count != orig.Animations.Count) throw new InvalidDataException("animation count changed");
int other = 0;
for (int i = 0; i < orig.Animations.Count; i++)
{
    var a = orig.Animations[i]; var b = back.Animations[i]; var want = ids.Contains(a.ID) ? tae.Animations[i] : a;
    if (want.ID != b.ID || want.AnimFileName != b.AnimFileName || want.Events.Count != b.Events.Count) throw new InvalidDataException($"anim {a.ID} shape");
    var key = (TAE.Event e) => (e.StartTime, e.EndTime, e.Type, Convert.ToHexString(e.GetParameterBytes(false)).TrimEnd('0'));
    var ws = want.Events.Select(key).OrderBy(x => x).ToList(); var bs = b.Events.Select(key).OrderBy(x => x).ToList();
    for (int j = 0; j < ws.Count; j++) if (ws[j] != bs[j]) throw new InvalidDataException($"anim {a.ID} event {j}: want {ws[j]} got {bs[j]}");
    if (!ids.Contains(a.ID)) other++;
}
File.Move(tmp, outPath);
var rep = new JsonObject { ["input"] = inPath, ["inputSha256"] = Convert.ToHexString(SHA256.HashData(inBytes)), ["scale"] = k,
    ["output"] = outPath, ["outputSha256"] = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(outPath))), ["unchangedAnimationsChecked"] = other, ["animations"] = reps };
File.WriteAllText(repPath, rep.ToJsonString(new JsonSerializerOptions { WriteIndented = true, TypeInfoResolver = new System.Text.Json.Serialization.Metadata.DefaultJsonTypeInfoResolver() }));
Console.WriteLine($"OK planned={ids.Count} other={other} sha={rep["outputSha256"]}");
return 0;
