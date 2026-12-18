using SoulsFormats;
using System.Security.Cryptography;
using System.Text.Json;

if (args.Length != 4)
{
    Console.Error.WriteLine("Usage: TaeEventPatch <target.tae> <source.tae> <plan.json> <output.tae>");
    return 2;
}

string targetPath = Path.GetFullPath(args[0]);
string sourcePath = Path.GetFullPath(args[1]);
string planPath = Path.GetFullPath(args[2]);
string outPath = Path.GetFullPath(args[3]);

if (string.Equals(targetPath, outPath, StringComparison.OrdinalIgnoreCase) ||
    string.Equals(sourcePath, outPath, StringComparison.OrdinalIgnoreCase))
    throw new InvalidDataException("Output must differ from both inputs.");
if (File.Exists(outPath))
    throw new IOException($"Output already exists: {outPath}");

byte[] targetBytes = File.ReadAllBytes(targetPath);
byte[] sourceBytes = File.ReadAllBytes(sourcePath);
string targetHash = Convert.ToHexString(SHA256.HashData(targetBytes));
string sourceHash = Convert.ToHexString(SHA256.HashData(sourceBytes));

TAE target = TAE.Read(targetBytes);
TAE source = TAE.Read(sourceBytes);
using JsonDocument doc = JsonDocument.Parse(File.ReadAllText(planPath));
JsonElement root = doc.RootElement;
CheckOptionalHash(root, "expectedTargetSha256", targetHash);
CheckOptionalHash(root, "expectedSourceSha256", sourceHash);

var clonedGroups = new Dictionary<(long TargetAnimation, long SourceAnimation, int SourceGroupIndex), TAE.EventGroup>();
var expectedAdds = new List<(long AnimationId, int Type, int StartBits, int EndBits, int Unk04, string Hex)>();
int operationCount = 0;
int clonedGroupCount = 0;

foreach (JsonElement op in root.GetProperty("operations").EnumerateArray())
{
    operationCount++;
    string kind = op.GetProperty("op").GetString()!;
    long targetAnimId = op.GetProperty("targetAnimation").GetInt64();
    TAE.Animation dst = target.Animations.Single(a => a.ID == targetAnimId);

    if (kind.Equals("clone", StringComparison.OrdinalIgnoreCase))
    {
        long sourceAnimId = op.GetProperty("sourceAnimation").GetInt64();
        TAE.Animation src = source.Animations.Single(a => a.ID == sourceAnimId);
        TAE.Event ev = Find(src, op.GetProperty("match"), source.BigEndian);
        string eventHex = Convert.ToHexString(ev.GetParameterBytes(source.BigEndian));
        int startBits = BitConverter.SingleToInt32Bits(ev.StartTime);
        int endBits = BitConverter.SingleToInt32Bits(ev.EndTime);

        int existing = dst.Events.Count(e =>
            e.Type == ev.Type &&
            e.Unk04 == ev.Unk04 &&
            BitConverter.SingleToInt32Bits(e.StartTime) == startBits &&
            BitConverter.SingleToInt32Bits(e.EndTime) == endBits &&
            Convert.ToHexString(e.GetParameterBytes(target.BigEndian)).Equals(eventHex, StringComparison.OrdinalIgnoreCase));
        if (existing != 0)
            throw new InvalidDataException($"Target animation {targetAnimId} already contains {existing} exact event(s) selected for cloning.");

        byte[] p = ev.GetParameterBytes(source.BigEndian).ToArray();
        var clone = new TAE.Event(ev.StartTime, ev.EndTime, ev.Type, ev.Unk04, p, target.BigEndian);

        if (op.TryGetProperty("targetGroupIndex", out JsonElement gi))
        {
            int index = gi.GetInt32();
            if (index < 0 || index >= dst.EventGroups.Count)
                throw new InvalidDataException($"targetGroupIndex {index} is invalid for animation {targetAnimId}.");
            clone.Group = dst.EventGroups[index];
        }
        else if (op.TryGetProperty("groupMode", out JsonElement groupModeElement))
        {
            string groupMode = groupModeElement.GetString() ?? string.Empty;
            if (!groupMode.Equals("clone-source", StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException($"Unsupported groupMode '{groupMode}'.");
            if (ev.Group is null)
                throw new InvalidDataException($"Source event in animation {sourceAnimId} has no group to clone.");
            int sourceGroupIndex = src.EventGroups.IndexOf(ev.Group);
            if (sourceGroupIndex < 0)
                throw new InvalidDataException($"Source event group is not owned by animation {sourceAnimId}.");
            var key = (targetAnimId, sourceAnimId, sourceGroupIndex);
            if (!clonedGroups.TryGetValue(key, out TAE.EventGroup? group))
            {
                group = ev.Group.GetClone();
                dst.EventGroups.Add(group);
                clonedGroups.Add(key, group);
                clonedGroupCount++;
            }
            clone.Group = group;
        }

        int insertIndex = op.TryGetProperty("insertIndex", out JsonElement ii) ? ii.GetInt32() : dst.Events.Count;
        if (insertIndex < 0 || insertIndex > dst.Events.Count)
            throw new InvalidDataException($"insertIndex {insertIndex} is invalid for animation {targetAnimId} with {dst.Events.Count} events.");
        dst.Events.Insert(insertIndex, clone);
        expectedAdds.Add((targetAnimId, ev.Type, startBits, endBits, ev.Unk04, eventHex));
    }
    else if (kind.Equals("remove", StringComparison.OrdinalIgnoreCase))
    {
        TAE.Event ev = Find(dst, op.GetProperty("match"), target.BigEndian);
        dst.Events.Remove(ev);
    }
    else
    {
        throw new InvalidDataException($"Unknown op {kind}");
    }
}

Directory.CreateDirectory(Path.GetDirectoryName(outPath)!);
string tempPath = outPath + ".tmp-" + Guid.NewGuid().ToString("N");
try
{
    target.Write(tempPath);
    TAE verified = TAE.Read(tempPath);
    foreach (var add in expectedAdds)
    {
        TAE.Animation animation = verified.Animations.Single(a => a.ID == add.AnimationId);
        int count = animation.Events.Count(e =>
            e.Type == add.Type &&
            e.Unk04 == add.Unk04 &&
            BitConverter.SingleToInt32Bits(e.StartTime) == add.StartBits &&
            BitConverter.SingleToInt32Bits(e.EndTime) == add.EndBits &&
            Convert.ToHexString(e.GetParameterBytes(verified.BigEndian)).Equals(add.Hex, StringComparison.OrdinalIgnoreCase));
        if (count != 1)
            throw new InvalidDataException($"Readback expected one cloned event in animation {add.AnimationId}, found {count}.");
    }
    File.Move(tempPath, outPath);
}
finally
{
    if (File.Exists(tempPath)) File.Delete(tempPath);
}

Console.WriteLine($"Wrote|{outPath}|SHA256={Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(outPath))).ToLowerInvariant()}|Operations={operationCount}|ClonedGroups={clonedGroupCount}");
return 0;

static void CheckOptionalHash(JsonElement root, string property, string actual)
{
    if (!root.TryGetProperty(property, out JsonElement expectedElement)) return;
    string expected = expectedElement.GetString() ?? string.Empty;
    if (!actual.Equals(expected, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException($"{property} mismatch. Expected {expected}, actual {actual}.");
}

static TAE.Event Find(TAE.Animation animation, JsonElement match, bool bigEndian)
{
    int type = match.GetProperty("type").GetInt32();
    string? hex = match.TryGetProperty("parametersHex", out JsonElement ph) ? ph.GetString() : null;
    int? startBits = match.TryGetProperty("startTimeBits", out JsonElement sb) ? sb.GetInt32() : null;
    int? endBits = match.TryGetProperty("endTimeBits", out JsonElement eb) ? eb.GetInt32() : null;
    int? unk04 = match.TryGetProperty("unk04", out JsonElement u) ? u.GetInt32() : null;
    TAE.Event[] found = animation.Events.Where(e =>
        e.Type == type &&
        (!unk04.HasValue || e.Unk04 == unk04.Value) &&
        (!startBits.HasValue || BitConverter.SingleToInt32Bits(e.StartTime) == startBits.Value) &&
        (!endBits.HasValue || BitConverter.SingleToInt32Bits(e.EndTime) == endBits.Value) &&
        (hex is null || Convert.ToHexString(e.GetParameterBytes(bigEndian)).Equals(hex, StringComparison.OrdinalIgnoreCase))).ToArray();
    if (found.Length != 1)
        throw new InvalidDataException($"Expected one event in animation {animation.ID}, found {found.Length} for type {type}.");
    return found[0];
}