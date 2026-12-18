using SoulsFormats;
using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text.Json;

if (args.Length != 4)
{
    Console.Error.WriteLine("Usage: TaeExactEventEditTool <target.tae> <source.tae> <plan.json> <output.tae>");
    return 2;
}

string targetPath = Path.GetFullPath(args[0]);
string sourcePath = Path.GetFullPath(args[1]);
string planPath = Path.GetFullPath(args[2]);
string outputPath = Path.GetFullPath(args[3]);
if (string.Equals(targetPath, outputPath, StringComparison.OrdinalIgnoreCase) ||
    string.Equals(sourcePath, outputPath, StringComparison.OrdinalIgnoreCase))
    throw new InvalidDataException("Output must differ from both input files.");
if (File.Exists(outputPath)) throw new IOException($"Output already exists: {outputPath}");

byte[] targetBytes = File.ReadAllBytes(targetPath);
byte[] sourceBytes = File.ReadAllBytes(sourcePath);
string targetSha = Sha(targetBytes);
string sourceSha = Sha(sourceBytes);
TAE target = TAE.Read(targetBytes);
TAE source = TAE.Read(sourceBytes);
using JsonDocument planDoc = JsonDocument.Parse(File.ReadAllText(planPath));
JsonElement root = planDoc.RootElement;
CheckOptionalHash(root, "expectedTargetSha256", targetSha);
CheckOptionalHash(root, "expectedSourceSha256", sourceSha);

var groupClones = new Dictionary<(long TargetAnimation, long SourceAnimation, int SourceGroupIndex), TAE.EventGroup>();
var operations = new List<object>();
var expected = new List<ExpectedEvent>();

foreach (JsonElement op in root.GetProperty("operations").EnumerateArray())
{
    string kind = op.GetProperty("op").GetString() ?? string.Empty;
    long targetAnimationId = op.GetProperty("targetAnimation").GetInt64();
    TAE.Animation targetAnimation = target.Animations.Single(a => a.ID == targetAnimationId);

    if (kind.Equals("patchInt32", StringComparison.OrdinalIgnoreCase))
    {
        TAE.Event oldEvent = Find(targetAnimation, op.GetProperty("match"), target.BigEndian);
        int byteOffset = op.GetProperty("byteOffset").GetInt32();
        int expectedValue = op.GetProperty("expected").GetInt32();
        int newValue = op.GetProperty("value").GetInt32();
        byte[] parameters = oldEvent.GetParameterBytes(target.BigEndian).ToArray();
        if (byteOffset < 0 || byteOffset + 4 > parameters.Length)
            throw new InvalidDataException($"Int32 byteOffset {byteOffset} is invalid for {parameters.Length}-byte event payload.");
        int before = BinaryPrimitives.ReadInt32LittleEndian(parameters.AsSpan(byteOffset, 4));
        if (target.BigEndian)
            before = BinaryPrimitives.ReadInt32BigEndian(parameters.AsSpan(byteOffset, 4));
        if (before != expectedValue)
            throw new InvalidDataException($"Expected Int32 mismatch in animation {targetAnimationId}: expected {expectedValue}, found {before}.");
        if (target.BigEndian)
            BinaryPrimitives.WriteInt32BigEndian(parameters.AsSpan(byteOffset, 4), newValue);
        else
            BinaryPrimitives.WriteInt32LittleEndian(parameters.AsSpan(byteOffset, 4), newValue);
        var replacement = new TAE.Event(oldEvent.StartTime, oldEvent.EndTime, oldEvent.Type, oldEvent.Unk04, parameters, target.BigEndian)
        {
            Group = oldEvent.Group
        };
        int index = targetAnimation.Events.IndexOf(oldEvent);
        if (index < 0) throw new InvalidDataException("Matched event is not owned by target animation.");
        targetAnimation.Events[index] = replacement;
        string afterHex = Convert.ToHexString(parameters);
        expected.Add(ExpectedEvent.From(replacement, targetAnimationId, target.BigEndian));
        operations.Add(new
        {
            Op = "patchInt32",
            TargetAnimation = targetAnimationId,
            EventIndex = index,
            EventType = oldEvent.Type,
            StartTimeBits = BitConverter.SingleToInt32Bits(oldEvent.StartTime),
            EndTimeBits = BitConverter.SingleToInt32Bits(oldEvent.EndTime),
            ByteOffset = byteOffset,
            Before = before,
            After = newValue,
            BeforeParametersHex = Convert.ToHexString(oldEvent.GetParameterBytes(target.BigEndian)),
            AfterParametersHex = afterHex
        });
    }
    else if (kind.Equals("retime", StringComparison.OrdinalIgnoreCase))
    {
        TAE.Event oldEvent = Find(targetAnimation, op.GetProperty("match"), target.BigEndian);
        int startBits = op.GetProperty("startTimeBits").GetInt32();
        int endBits = op.GetProperty("endTimeBits").GetInt32();
        float startTime = BitConverter.Int32BitsToSingle(startBits);
        float endTime = BitConverter.Int32BitsToSingle(endBits);
        if (!float.IsFinite(startTime) || !float.IsFinite(endTime) || endTime < startTime)
            throw new InvalidDataException($"Invalid retime range {startTime}..{endTime}.");
        int index = targetAnimation.Events.IndexOf(oldEvent);
        byte[] parameters = oldEvent.GetParameterBytes(target.BigEndian).ToArray();
        var replacement = new TAE.Event(startTime, endTime, oldEvent.Type, oldEvent.Unk04, parameters, target.BigEndian)
        {
            Group = oldEvent.Group
        };
        targetAnimation.Events[index] = replacement;
        expected.Add(ExpectedEvent.From(replacement, targetAnimationId, target.BigEndian));
        operations.Add(new
        {
            Op = "retime",
            TargetAnimation = targetAnimationId,
            EventIndex = index,
            EventType = oldEvent.Type,
            SourceStartTimeBits = BitConverter.SingleToInt32Bits(oldEvent.StartTime),
            SourceEndTimeBits = BitConverter.SingleToInt32Bits(oldEvent.EndTime),
            TargetStartTimeBits = startBits,
            TargetEndTimeBits = endBits,
            ParametersHex = Convert.ToHexString(parameters)
        });
    }
    else if (kind.Equals("zeroPad", StringComparison.OrdinalIgnoreCase))
    {
        // NR Type1 attack payloads are 32 bytes; a 16-byte ER payload makes +0x10 read the next event (enchant offset flag).
        TAE.Event oldEvent = Find(targetAnimation, op.GetProperty("match"), target.BigEndian);
        int length = op.GetProperty("length").GetInt32();
        byte[] before = oldEvent.GetParameterBytes(target.BigEndian).ToArray();
        if (length <= before.Length || length > 256)
            throw new InvalidDataException($"zeroPad length {length} must exceed the {before.Length}-byte payload and be at most 256.");
        byte[] parameters = new byte[length];
        before.CopyTo(parameters, 0);
        var replacement = new TAE.Event(oldEvent.StartTime, oldEvent.EndTime, oldEvent.Type, oldEvent.Unk04, parameters, target.BigEndian)
        {
            Group = oldEvent.Group
        };
        int index = targetAnimation.Events.IndexOf(oldEvent);
        if (index < 0) throw new InvalidDataException("Matched event is not owned by target animation.");
        targetAnimation.Events[index] = replacement;
        expected.Add(ExpectedEvent.From(replacement, targetAnimationId, target.BigEndian));
        operations.Add(new
        {
            Op = "zeroPad",
            TargetAnimation = targetAnimationId,
            EventIndex = index,
            EventType = oldEvent.Type,
            StartTimeBits = BitConverter.SingleToInt32Bits(oldEvent.StartTime),
            EndTimeBits = BitConverter.SingleToInt32Bits(oldEvent.EndTime),
            BeforeParametersHex = Convert.ToHexString(before),
            AfterParametersHex = Convert.ToHexString(parameters)
        });
    }
    else if (kind.Equals("clone", StringComparison.OrdinalIgnoreCase))
    {
        long sourceAnimationId = op.GetProperty("sourceAnimation").GetInt64();
        TAE.Animation sourceAnimation = source.Animations.Single(a => a.ID == sourceAnimationId);
        TAE.Event sourceEvent = Find(sourceAnimation, op.GetProperty("match"), source.BigEndian);
        int startBits = op.TryGetProperty("startTimeBits", out JsonElement startElement)
            ? startElement.GetInt32()
            : BitConverter.SingleToInt32Bits(sourceEvent.StartTime);
        int endBits = op.TryGetProperty("endTimeBits", out JsonElement endElement)
            ? endElement.GetInt32()
            : BitConverter.SingleToInt32Bits(sourceEvent.EndTime);
        float startTime = BitConverter.Int32BitsToSingle(startBits);
        float endTime = BitConverter.Int32BitsToSingle(endBits);
        if (!float.IsFinite(startTime) || !float.IsFinite(endTime) || endTime < startTime)
            throw new InvalidDataException($"Invalid clone time range {startTime}..{endTime}.");
        byte[] parameters = sourceEvent.GetParameterBytes(source.BigEndian).ToArray();
        var clone = new TAE.Event(startTime, endTime, sourceEvent.Type, sourceEvent.Unk04, parameters, target.BigEndian);

        if (op.TryGetProperty("targetGroupIndex", out JsonElement groupIndexElement))
        {
            int groupIndex = groupIndexElement.GetInt32();
            if (groupIndex < 0 || groupIndex >= targetAnimation.EventGroups.Count)
                throw new InvalidDataException($"targetGroupIndex {groupIndex} invalid for animation {targetAnimationId}.");
            clone.Group = targetAnimation.EventGroups[groupIndex];
        }
        else if (op.TryGetProperty("groupMode", out JsonElement groupModeElement))
        {
            string groupMode = groupModeElement.GetString() ?? string.Empty;
            if (!groupMode.Equals("clone-source", StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException($"Unsupported groupMode '{groupMode}'.");
            if (sourceEvent.Group is null)
                throw new InvalidDataException("Source event has no group to clone.");
            int sourceGroupIndex = sourceAnimation.EventGroups.IndexOf(sourceEvent.Group);
            if (sourceGroupIndex < 0) throw new InvalidDataException("Source event group is not owned by source animation.");
            var key = (targetAnimationId, sourceAnimationId, sourceGroupIndex);
            if (!groupClones.TryGetValue(key, out TAE.EventGroup? targetGroup))
            {
                targetGroup = sourceEvent.Group.GetClone();
                targetAnimation.EventGroups.Add(targetGroup);
                groupClones.Add(key, targetGroup);
            }
            clone.Group = targetGroup;
        }

        string cloneHex = Convert.ToHexString(parameters);
        int existing = targetAnimation.Events.Count(e =>
            e.Type == clone.Type && e.Unk04 == clone.Unk04 &&
            BitConverter.SingleToInt32Bits(e.StartTime) == startBits &&
            BitConverter.SingleToInt32Bits(e.EndTime) == endBits &&
            Convert.ToHexString(e.GetParameterBytes(target.BigEndian)).Equals(cloneHex, StringComparison.OrdinalIgnoreCase));
        if (existing != 0)
            throw new InvalidDataException($"Target animation {targetAnimationId} already contains {existing} exact clone event(s).");
        int insertIndex = op.TryGetProperty("insertIndex", out JsonElement insertElement)
            ? insertElement.GetInt32()
            : targetAnimation.Events.Count;
        if (insertIndex < 0 || insertIndex > targetAnimation.Events.Count)
            throw new InvalidDataException($"insertIndex {insertIndex} invalid for animation {targetAnimationId}.");
        targetAnimation.Events.Insert(insertIndex, clone);
        bool explicitSerializedPadding = op.TryGetProperty("expectedSerializationZeroPaddingBytes", out JsonElement serializationPadding);
        if (explicitSerializedPadding && op.TryGetProperty("expectedTerminalZeroPaddingBytes", out _))
            throw new InvalidDataException("Specify only one exact zero-alignment declaration.");
        int serializedPadding = explicitSerializedPadding ? serializationPadding.GetInt32()
            : op.TryGetProperty("expectedTerminalZeroPaddingBytes", out JsonElement paddingElement)
                ? paddingElement.GetInt32() : 0;
        if (serializedPadding < 0 || serializedPadding > 15)
            throw new InvalidDataException("Terminal zero padding must be an exact count in 0..15.");
        if (!explicitSerializedPadding && serializedPadding != 0 && (target.Animations[^1] != targetAnimation || insertIndex != targetAnimation.Events.Count - 1))
            throw new InvalidDataException("Declared zero padding is allowed only for the terminal event of the last animation.");
        expected.Add(ExpectedEvent.From(clone, targetAnimationId, target.BigEndian, serializedPadding));
        operations.Add(new
        {
            Op = "clone",
            TargetAnimation = targetAnimationId,
            SourceAnimation = sourceAnimationId,
            SourceType = sourceEvent.Type,
            SourceStartTimeBits = BitConverter.SingleToInt32Bits(sourceEvent.StartTime),
            SourceEndTimeBits = BitConverter.SingleToInt32Bits(sourceEvent.EndTime),
            TargetStartTimeBits = startBits,
            TargetEndTimeBits = endBits,
            ParametersHex = cloneHex,
            InsertIndex = insertIndex,
            GroupMode = op.TryGetProperty("groupMode", out JsonElement gm) ? gm.GetString() : null
        });
    }
    else
    {
        throw new InvalidDataException($"Unsupported operation '{kind}'.");
    }
}

Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
string tempPath = outputPath + ".tmp-" + Guid.NewGuid().ToString("N");
try
{
    if (root.TryGetProperty("preserveExactParameterBytes", out JsonElement exactLayout) && exactLayout.GetBoolean())
        File.WriteAllBytes(tempPath, EldenNR.ExactTaeParameterLayout.Write(target));
    else
        target.Write(tempPath);
    TAE readback = TAE.Read(tempPath);
    // Diagnostics never authorize a write. The plan must explicitly declare every added zero byte.
    var alignmentDiagnostic = expected.Select((check, index) => new {
        ExpectedIndex = index, check.AnimationId, check.Type, check.StartBits, check.EndBits,
        ExpectedHex = check.ParametersHex,
        Candidates = readback.Animations.Single(a => a.ID == check.AnimationId).Events
            .Where(e => e.Type == check.Type && e.Unk04 == check.Unk04 &&
                BitConverter.SingleToInt32Bits(e.StartTime) == check.StartBits &&
                BitConverter.SingleToInt32Bits(e.EndTime) == check.EndBits)
            .Select(e => Convert.ToHexString(e.GetParameterBytes(readback.BigEndian))).ToArray()
    }).ToArray();
    File.WriteAllText(outputPath + ".readback-diagnostic.json", JsonSerializer.Serialize(new {
        Schema = "EldenNR.TaeExactReadbackDiagnostic.v1", TargetSha256 = targetSha,
        SourceSha256 = sourceSha, PlanSha256 = Sha(File.ReadAllBytes(planPath)),
        Checks = alignmentDiagnostic
    }, new JsonSerializerOptions { WriteIndented = true }));
    foreach (ExpectedEvent check in expected)
    {
        TAE.Animation animation = readback.Animations.Single(a => a.ID == check.AnimationId);
        int count = animation.Events.Count(e =>
            e.Type == check.Type && e.Unk04 == check.Unk04 &&
            BitConverter.SingleToInt32Bits(e.StartTime) == check.StartBits &&
            BitConverter.SingleToInt32Bits(e.EndTime) == check.EndBits &&
            Convert.ToHexString(e.GetParameterBytes(readback.BigEndian)).Equals(check.ParametersHex, StringComparison.OrdinalIgnoreCase));
        if (count != 1)
            throw new InvalidDataException($"Readback expected exactly one edited event in animation {check.AnimationId}; found {count}.");
    }
    File.Move(tempPath, outputPath);
}
finally
{
    if (File.Exists(tempPath)) File.Delete(tempPath);
}

var report = new
{
    Schema = "EldenNR.TaeExactEventEditTool.Report.v1",
    Target = new { Path = targetPath, Length = targetBytes.Length, Sha256 = targetSha },
    Source = new { Path = sourcePath, Length = sourceBytes.Length, Sha256 = sourceSha },
    Plan = new { Path = planPath, Sha256 = Sha(File.ReadAllBytes(planPath)) },
    Output = new { Path = outputPath, Length = new FileInfo(outputPath).Length, Sha256 = Sha(File.ReadAllBytes(outputPath)) },
    Operations = operations,
    Verification = new
    {
        ReadbackParsed = true,
        ExpectedEventCount = expected.Count,
        ClonedGroupCount = groupClones.Count,
        TargetInputUnchanged = Sha(File.ReadAllBytes(targetPath)).Equals(targetSha, StringComparison.OrdinalIgnoreCase),
        SourceInputUnchanged = Sha(File.ReadAllBytes(sourcePath)).Equals(sourceSha, StringComparison.OrdinalIgnoreCase)
    },
    StaticStatus = "PASS"
};
string reportPath = root.TryGetProperty("reportPath", out JsonElement reportElement)
    ? Path.GetFullPath(reportElement.GetString() ?? throw new InvalidDataException("reportPath is empty."))
    : outputPath + ".report.json";
Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
Console.WriteLine($"TaeExactEventEdit|Operations={operations.Count}|Output={outputPath}|SHA256={report.Output.Sha256}|Report={reportPath}");
return 0;

static string Sha(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();

static void CheckOptionalHash(JsonElement root, string property, string actual)
{
    if (!root.TryGetProperty(property, out JsonElement element)) return;
    string expected = element.GetString() ?? string.Empty;
    if (!actual.Equals(expected, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException($"{property} mismatch: expected {expected}, actual {actual}.");
}

static TAE.Event Find(TAE.Animation animation, JsonElement match, bool bigEndian)
{
    int type = match.GetProperty("type").GetInt32();
    string? hex = match.TryGetProperty("parametersHex", out JsonElement hexElement) ? hexElement.GetString() : null;
    int? startBits = match.TryGetProperty("startTimeBits", out JsonElement startElement) ? startElement.GetInt32() : null;
    int? endBits = match.TryGetProperty("endTimeBits", out JsonElement endElement) ? endElement.GetInt32() : null;
    int? unk04 = match.TryGetProperty("unk04", out JsonElement unkElement) ? unkElement.GetInt32() : null;
    TAE.Event[] matches = animation.Events.Where(e =>
        e.Type == type &&
        (!unk04.HasValue || e.Unk04 == unk04.Value) &&
        (!startBits.HasValue || BitConverter.SingleToInt32Bits(e.StartTime) == startBits.Value) &&
        (!endBits.HasValue || BitConverter.SingleToInt32Bits(e.EndTime) == endBits.Value) &&
        (hex is null || Convert.ToHexString(e.GetParameterBytes(bigEndian)).Equals(hex, StringComparison.OrdinalIgnoreCase))).ToArray();
    if (matches.Length != 1)
        throw new InvalidDataException($"Expected exactly one matching event in animation {animation.ID}, found {matches.Length} for type {type}.");
    return matches[0];
}

readonly record struct ExpectedEvent(long AnimationId, int Type, int Unk04, int StartBits, int EndBits, string ParametersHex)
{
    public static ExpectedEvent From(TAE.Event e, long animationId, bool bigEndian, int terminalZeroPaddingBytes = 0) => new(
        animationId,
        e.Type,
        e.Unk04,
        BitConverter.SingleToInt32Bits(e.StartTime),
        BitConverter.SingleToInt32Bits(e.EndTime),
        Convert.ToHexString(e.GetParameterBytes(bigEndian)) + new string('0', checked(terminalZeroPaddingBytes * 2)));
}
