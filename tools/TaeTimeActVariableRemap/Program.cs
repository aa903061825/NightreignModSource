using SoulsFormats;
using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text.Json;

if (args.Length != 4)
{
    Console.Error.WriteLine("Usage: TaeTimeActVariableRemap <input.tae> <config.json> <output.tae> <report.json>");
    return 2;
}

string inputPath = Path.GetFullPath(args[0]);
string configPath = Path.GetFullPath(args[1]);
string outputPath = Path.GetFullPath(args[2]);
string reportPath = Path.GetFullPath(args[3]);
if (string.Equals(inputPath, outputPath, StringComparison.OrdinalIgnoreCase))
    throw new InvalidDataException("Output must differ from input.");
if (File.Exists(outputPath)) throw new IOException($"Output already exists: {outputPath}");

byte[] inputBytes = File.ReadAllBytes(inputPath);
string inputSha = Sha(inputBytes);
TAE tae = TAE.Read(inputBytes);
using JsonDocument configDoc = JsonDocument.Parse(File.ReadAllText(configPath));
JsonElement root = configDoc.RootElement;
if (root.TryGetProperty("expectedInputSha256", out JsonElement expectedHashElement))
{
    string expectedHash = expectedHashElement.GetString() ?? string.Empty;
    if (!inputSha.Equals(expectedHash, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException($"expectedInputSha256 mismatch: expected {expectedHash}, actual {inputSha}.");
}
int eventType = root.TryGetProperty("eventType", out JsonElement eventTypeElement) ? eventTypeElement.GetInt32() : 605;
int byteOffset = root.TryGetProperty("byteOffset", out JsonElement byteOffsetElement) ? byteOffsetElement.GetInt32() : 4;

var before = Snapshot(tae);
var touched = new Dictionary<(long AnimationId, int EventIndex), RemapEvidence>();
var ruleReports = new List<object>();
int ruleIndex = 0;
foreach (JsonElement rule in root.GetProperty("rules").EnumerateArray())
{
    string label = rule.TryGetProperty("label", out JsonElement labelElement)
        ? labelElement.GetString() ?? $"rule-{ruleIndex}"
        : $"rule-{ruleIndex}";
    int from = rule.GetProperty("from").GetInt32();
    int to = rule.GetProperty("to").GetInt32();
    int expectedCount = rule.GetProperty("expectedCount").GetInt32();
    long[] animationIds = rule.GetProperty("animations").EnumerateArray().Select(e => e.GetInt64()).Distinct().ToArray();
    int actualCount = 0;
    var edits = new List<object>();
    foreach (long animationId in animationIds)
    {
        TAE.Animation animation = tae.Animations.Single(a => a.ID == animationId);
        for (int eventIndex = 0; eventIndex < animation.Events.Count; eventIndex++)
        {
            TAE.Event oldEvent = animation.Events[eventIndex];
            if (oldEvent.Type != eventType) continue;
            byte[] parameters = oldEvent.GetParameterBytes(tae.BigEndian).ToArray();
            if (byteOffset < 0 || byteOffset + 4 > parameters.Length)
                throw new InvalidDataException($"Rule {label}: byteOffset {byteOffset} invalid for event payload length {parameters.Length}.");
            int value = tae.BigEndian
                ? BinaryPrimitives.ReadInt32BigEndian(parameters.AsSpan(byteOffset, 4))
                : BinaryPrimitives.ReadInt32LittleEndian(parameters.AsSpan(byteOffset, 4));
            if (value != from) continue;
            var key = (animationId, eventIndex);
            if (touched.ContainsKey(key))
                throw new InvalidDataException($"Rule {label}: event {animationId}[{eventIndex}] is targeted by more than one rule.");
            string beforeHex = Convert.ToHexString(parameters);
            if (tae.BigEndian)
                BinaryPrimitives.WriteInt32BigEndian(parameters.AsSpan(byteOffset, 4), to);
            else
                BinaryPrimitives.WriteInt32LittleEndian(parameters.AsSpan(byteOffset, 4), to);
            var replacement = new TAE.Event(oldEvent.StartTime, oldEvent.EndTime, oldEvent.Type, oldEvent.Unk04, parameters, tae.BigEndian)
            {
                Group = oldEvent.Group
            };
            animation.Events[eventIndex] = replacement;
            string afterHex = Convert.ToHexString(parameters);
            var evidence = new RemapEvidence(
                label,
                animationId,
                eventIndex,
                oldEvent.Type,
                oldEvent.Unk04,
                BitConverter.SingleToInt32Bits(oldEvent.StartTime),
                BitConverter.SingleToInt32Bits(oldEvent.EndTime),
                from,
                to,
                beforeHex,
                afterHex);
            touched.Add(key, evidence);
            edits.Add(evidence);
            actualCount++;
        }
    }
    if (actualCount != expectedCount)
        throw new InvalidDataException($"Rule {label}: expected {expectedCount} remaps, found {actualCount}.");
    ruleReports.Add(new { RuleIndex = ruleIndex, Label = label, From = from, To = to, ExpectedCount = expectedCount, ActualCount = actualCount, Animations = animationIds, Edits = edits });
    ruleIndex++;
}
if (touched.Count == 0) throw new InvalidDataException("No events were remapped.");

Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
string tempPath = outputPath + ".tmp-" + Guid.NewGuid().ToString("N");
try
{
    tae.Write(tempPath);
    TAE readback = TAE.Read(tempPath);
    var after = Snapshot(readback);
    if (before.Count != after.Count) throw new InvalidDataException("Animation count changed after write/readback.");
    for (int animationIndex = 0; animationIndex < before.Count; animationIndex++)
    {
        AnimationSnapshot left = before[animationIndex];
        AnimationSnapshot right = after[animationIndex];
        if (left.AnimationId != right.AnimationId || left.AnimationName != right.AnimationName || left.Events.Count != right.Events.Count)
            throw new InvalidDataException($"Animation structure changed at ordered index {animationIndex}.");
        for (int eventIndex = 0; eventIndex < left.Events.Count; eventIndex++)
        {
            EventSnapshot oldEvent = left.Events[eventIndex];
            EventSnapshot newEvent = right.Events[eventIndex];
            if (oldEvent.Type != newEvent.Type || oldEvent.Unk04 != newEvent.Unk04 || oldEvent.StartBits != newEvent.StartBits || oldEvent.EndBits != newEvent.EndBits || oldEvent.GroupIndex != newEvent.GroupIndex)
                throw new InvalidDataException($"Event structure changed at animation {left.AnimationId}, index {eventIndex}.");
            if (touched.TryGetValue((left.AnimationId, eventIndex), out RemapEvidence edit))
            {
                if (!newEvent.ParametersHex.Equals(edit.AfterParametersHex, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException($"Remapped event readback mismatch at animation {left.AnimationId}, index {eventIndex}.");
                byte[] oldBytes = Convert.FromHexString(oldEvent.ParametersHex);
                byte[] newBytes = Convert.FromHexString(newEvent.ParametersHex);
                if (oldBytes.Length != newBytes.Length) throw new InvalidDataException("Remapped payload length changed.");
                for (int i = 0; i < oldBytes.Length; i++)
                {
                    bool allowed = i >= byteOffset && i < byteOffset + 4;
                    if (!allowed && oldBytes[i] != newBytes[i])
                        throw new InvalidDataException($"Unexpected payload change at animation {left.AnimationId}, event {eventIndex}, byte {i}.");
                }
            }
            else if (!oldEvent.ParametersHex.Equals(newEvent.ParametersHex, StringComparison.OrdinalIgnoreCase))
            {
                throw new InvalidDataException($"Untargeted event payload changed at animation {left.AnimationId}, index {eventIndex}.");
            }
        }
    }
    File.Move(tempPath, outputPath);
}
finally
{
    if (File.Exists(tempPath)) File.Delete(tempPath);
}

string outputSha = Sha(File.ReadAllBytes(outputPath));
if (!Sha(File.ReadAllBytes(inputPath)).Equals(inputSha, StringComparison.OrdinalIgnoreCase))
    throw new InvalidDataException("Input TAE changed during operation.");

var report = new
{
    Schema = "EldenNR.TaeTimeActVariableRemap.Report.v1",
    Input = new { Path = inputPath, Length = inputBytes.Length, Sha256 = inputSha, Animations = before.Count, Events = before.Sum(a => a.Events.Count) },
    Config = new { Path = configPath, Sha256 = Sha(File.ReadAllBytes(configPath)), EventType = eventType, ByteOffset = byteOffset },
    Output = new { Path = outputPath, Length = new FileInfo(outputPath).Length, Sha256 = outputSha },
    Rules = ruleReports,
    Verification = new
    {
        ParsedReadback = true,
        AnimationOrderAndIdentityPreserved = true,
        EventOrderAndStructurePreserved = true,
        UntargetedPayloadsPreserved = true,
        OnlyDeclaredInt32BytesChanged = true,
        RemappedEvents = touched.Count,
        InputUnchanged = true
    },
    StaticStatus = "PASS"
};
Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
Console.WriteLine($"TaeTimeActVariableRemap|Events={touched.Count}|Output={outputPath}|SHA256={outputSha}|Report={reportPath}");
return 0;

static string Sha(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes));

static List<AnimationSnapshot> Snapshot(TAE tae)
{
    return tae.Animations.Select(animation => new AnimationSnapshot(
        animation.ID,
        animation.AnimFileName ?? string.Empty,
        animation.Events.Select(e => new EventSnapshot(
            e.Type,
            e.Unk04,
            BitConverter.SingleToInt32Bits(e.StartTime),
            BitConverter.SingleToInt32Bits(e.EndTime),
            e.Group is null ? -1 : animation.EventGroups.IndexOf(e.Group),
            Convert.ToHexString(e.GetParameterBytes(tae.BigEndian)))).ToList())).ToList();
}

readonly record struct RemapEvidence(
    string Label,
    long AnimationId,
    int EventIndex,
    int Type,
    int Unk04,
    int StartTimeBits,
    int EndTimeBits,
    int BeforeValue,
    int AfterValue,
    string BeforeParametersHex,
    string AfterParametersHex);
readonly record struct EventSnapshot(int Type, int Unk04, int StartBits, int EndBits, int GroupIndex, string ParametersHex);
readonly record struct AnimationSnapshot(long AnimationId, string AnimationName, List<EventSnapshot> Events);
