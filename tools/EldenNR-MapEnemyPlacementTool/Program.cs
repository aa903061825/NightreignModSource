using System.Numerics;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;
using SoulsFormats;

static string Sha256File(string path) => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path)));
static string Sha256Bytes(byte[] data) => Convert.ToHexString(SHA256.HashData(data));

static string CanonicalMapEntry(MSB_NR.Entry entry)
{
    var options = new JsonSerializerOptions
    {
        IncludeFields = true,
        NumberHandling = JsonNumberHandling.AllowNamedFloatingPointLiterals,
        ReferenceHandler = ReferenceHandler.IgnoreCycles,
    };
    return JsonSerializer.Serialize(entry, entry.GetType(), options);
}

static void AddMapParamEntries<T>(
    List<MapSemanticEntry> output,
    SortedDictionary<string, int> versions,
    SortedDictionary<string, int> counts,
    string param,
    int version,
    IReadOnlyList<T> entries) where T : MSB_NR.Entry
{
    versions[param] = version;
    counts[param] = entries.Count;
    for (int index = 0; index < entries.Count; index++)
    {
        T entry = entries[index];
        string canonical = CanonicalMapEntry(entry);
        output.Add(new MapSemanticEntry
        {
            Param = param,
            Index = index,
            RuntimeType = entry.GetType().FullName ?? entry.GetType().Name,
            Name = entry.Name,
            Sha256 = Sha256Bytes(Encoding.UTF8.GetBytes(canonical)),
        });
    }
}

static MapSemanticInventory BuildMapSemanticInventory(MSB_NR map)
{
    var entries = new List<MapSemanticEntry>();
    var versions = new SortedDictionary<string, int>(StringComparer.Ordinal);
    var counts = new SortedDictionary<string, int>(StringComparer.Ordinal);
    AddMapParamEntries(entries, versions, counts, "Models", map.Models.Version, map.Models.GetEntries());
    AddMapParamEntries(entries, versions, counts, "Events", map.Events.Version, map.Events.GetEntries());
    AddMapParamEntries(entries, versions, counts, "Regions", map.Regions.Version, map.Regions.GetEntries());
    AddMapParamEntries(entries, versions, counts, "Routes", map.Routes.Version, map.Routes.GetEntries());
    AddMapParamEntries(entries, versions, counts, "Layers", map.Layers.Version, map.Layers.GetEntries());
    AddMapParamEntries(entries, versions, counts, "Parts", map.Parts.Version, map.Parts.GetEntries());

    string canonical = JsonSerializer.Serialize(new { Versions = versions, Counts = counts, Entries = entries });
    return new MapSemanticInventory
    {
        ParamVersions = versions,
        EntryCounts = counts,
        Entries = entries,
        AggregateSha256 = Sha256Bytes(Encoding.UTF8.GetBytes(canonical)),
    };
}

static void RequireSameMapSemantics(MapSemanticInventory expected, MapSemanticInventory actual, string label)
{
    if (!expected.ParamVersions.SequenceEqual(actual.ParamVersions))
        throw new InvalidDataException($"{label}: MSB param versions changed.");
    if (!expected.EntryCounts.SequenceEqual(actual.EntryCounts))
        throw new InvalidDataException($"{label}: MSB entry counts changed.");
    if (expected.Entries.Count != actual.Entries.Count)
        throw new InvalidDataException($"{label}: semantic inventory size changed.");
    for (int i = 0; i < expected.Entries.Count; i++)
    {
        MapSemanticEntry left = expected.Entries[i];
        MapSemanticEntry right = actual.Entries[i];
        if (left.Param != right.Param
            || left.Index != right.Index
            || left.RuntimeType != right.RuntimeType
            || left.Name != right.Name
            || left.Sha256 != right.Sha256)
        {
            throw new InvalidDataException(
                $"{label}: semantic entry changed at inventory index {i}: " +
                $"expected={left.Param}[{left.Index}]/{left.RuntimeType}/{left.Name}/{left.Sha256}, " +
                $"actual={right.Param}[{right.Index}]/{right.RuntimeType}/{right.Name}/{right.Sha256}");
        }
    }
    if (expected.AggregateSha256 != actual.AggregateSha256)
        throw new InvalidDataException($"{label}: aggregate semantic hash changed.");
}

static string InstructionHash(EMEVD.Instruction instruction)
{
    var canonical = JsonSerializer.Serialize(new
    {
        instruction.Bank,
        instruction.ID,
        instruction.Layer,
        ArgData = Convert.ToHexString(instruction.ArgData),
    });
    return Sha256Bytes(Encoding.UTF8.GetBytes(canonical));
}

static string EventHash(EMEVD.Event evt)
{
    var canonical = JsonSerializer.Serialize(new
    {
        evt.ID,
        RestBehavior = (uint)evt.RestBehavior,
        Instructions = evt.Instructions.Select(instruction => new
        {
            instruction.Bank,
            instruction.ID,
            instruction.Layer,
            ArgData = Convert.ToHexString(instruction.ArgData),
        }),
        Parameters = evt.Parameters.Select(parameter => new
        {
            parameter.InstructionIndex,
            parameter.TargetStartByte,
            parameter.SourceStartByte,
            parameter.ByteCount,
            parameter.UnkID,
        }),
    });
    return Sha256Bytes(Encoding.UTF8.GetBytes(canonical));
}

static int ParseInstanceId(string partName)
{
    int underscore = partName.LastIndexOf('_');
    if (underscore < 0 || underscore == partName.Length - 1 || !int.TryParse(partName[(underscore + 1)..], out int value))
        throw new InvalidDataException($"Part name must end in _<numeric instance id>: {partName}");
    return value;
}

static Vector3 Vec(float[] values, string label)
{
    if (values.Length != 3) throw new InvalidDataException($"{label} must contain exactly 3 numbers.");
    return new Vector3(values[0], values[1], values[2]);
}

if (args.Length == 3 && args[0].Equals("patch-enemies", StringComparison.OrdinalIgnoreCase))
{
    string planPath = Path.GetFullPath(args[1]), reportFile = Path.GetFullPath(args[2]);
    using JsonDocument planDoc = JsonDocument.Parse(File.ReadAllText(planPath));
    JsonElement plan = planDoc.RootElement;
    string input = Path.GetFullPath(plan.GetProperty("sourceMap").GetString()!), output = Path.GetFullPath(plan.GetProperty("outputMap").GetString()!);
    if (input.Equals(output, StringComparison.OrdinalIgnoreCase) || File.Exists(output)) throw new InvalidDataException("Output must be new and different from input.");
    if (!Sha256File(input).Equals(plan.GetProperty("expectedSourceSha256").GetString(), StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("Source map hash mismatch.");
    Directory.SetCurrentDirectory(AppContext.BaseDirectory);
    var patchMap = MSB_NR.Read(input);
    var before = BuildMapSemanticInventory(patchMap);
    var originals = new Dictionary<int, MSB_NR.Part.Enemy>();
    var desired = new Dictionary<int, string>();
    foreach (var edit in plan.GetProperty("edits").EnumerateArray())
    {
        foreach (var field in edit.EnumerateObject())
            if (!new[] { "entityId", "partName", "expectedNpcParamId", "npcParamId", "position", "scale", "displayGroups", "expectedDisplayGroups", "drawGroups", "expectedDrawGroups" }.Contains(field.Name)) throw new InvalidDataException($"Unsupported enemy patch field {field.Name}");
        uint entity = edit.GetProperty("entityId").GetUInt32();
        string? partName = edit.TryGetProperty("partName", out var namedPart) ? namedPart.GetString() : null;
        if (edit.TryGetProperty("partName", out _) && string.IsNullOrWhiteSpace(partName)) throw new InvalidDataException("partName must be nonempty when supplied.");
        var matches = patchMap.Parts.Enemies.Select((part, index) => (part, index)).Where(x => x.part.EntityData.EntityID == entity && (partName == null || x.part.Name == partName)).ToArray();
        if (matches.Length != 1) throw new InvalidDataException($"Expected one entity {entity}, found {matches.Length}");
        var (part, index) = matches[0];
        if (part.NpcParamId != edit.GetProperty("expectedNpcParamId").GetInt32() || originals.ContainsKey(index)) throw new InvalidDataException($"Stale or repeated entity {entity}");
        originals[index] = (MSB_NR.Part.Enemy)part.DeepCopy();
        if (edit.TryGetProperty("npcParamId", out var npc)) part.NpcParamId = npc.GetInt32();
        if (edit.TryGetProperty("position", out var pos)) part.Position = Vec(pos.EnumerateArray().Select(x => x.GetSingle()).ToArray(), "position");
        if (edit.TryGetProperty("scale", out var scale)) part.Scale = Vec(scale.EnumerateArray().Select(x => x.GetSingle()).ToArray(), "scale");
        // Explicit map-local visibility groups; eight-word masks and preimages are required.
        foreach (var (key, expectedKey) in new[] { ("displayGroups", "expectedDisplayGroups"), ("drawGroups", "expectedDrawGroups") })
        {
            bool hasValue = edit.TryGetProperty(key, out var value);
            bool hasExpected = edit.TryGetProperty(expectedKey, out var expected);
            if (hasValue != hasExpected) throw new InvalidDataException($"{key} requires its exact preimage.");
            if (!hasValue) continue;
            uint[] values = value.EnumerateArray().Select(x => x.GetUInt32()).ToArray();
            uint[] preimage = expected.EnumerateArray().Select(x => x.GetUInt32()).ToArray();
            uint[] current = key == "displayGroups" ? part.DisplayData.DisplayGroups : part.DisplayData.DrawGroups;
            if (values.Length != 8 || preimage.Length != 8 || !current.SequenceEqual(preimage))
                throw new InvalidDataException($"Invalid length or stale {key} for {entity}.");
            if (key == "displayGroups") part.DisplayData.DisplayGroups = values;
            else part.DisplayData.DrawGroups = values;
        }
        desired[index] = CanonicalMapEntry(part);
    }
    if (originals.Count == 0) throw new InvalidDataException("No selected enemies.");
    Directory.CreateDirectory(Path.GetDirectoryName(output)!);
    patchMap.Write(output);
    var readback = MSB_NR.Read(output);
    foreach (var (index, original) in originals)
    {
        if (CanonicalMapEntry(readback.Parts.Enemies[index]) != desired[index]) throw new InvalidDataException($"Enemy readback mismatch at {index}");
        readback.Parts.Enemies[index] = original;
    }
    RequireSameMapSemantics(before, BuildMapSemanticInventory(readback), "Enemy patch rollback");
    Directory.CreateDirectory(Path.GetDirectoryName(reportFile)!);
    File.WriteAllText(reportFile, JsonSerializer.Serialize(new { Schema = "EldenNR.MapEnemyPatch.v1", Source = input, SourceSha256 = Sha256File(input), Output = output, OutputSha256 = Sha256File(output), SelectedEnemies = originals.Count, SelectedFieldsReadbackVerified = true, AllUnselectedMapSemanticsPreserved = true, Pass = true }, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"PASS|PatchedEnemies={originals.Count}|Report={reportFile}");
    return 0;
}
if (args.Length == 3 && args[0].Equals("inventory", StringComparison.OrdinalIgnoreCase))
{
    string input = Path.GetFullPath(args[1]), output = Path.GetFullPath(args[2]);
    Directory.SetCurrentDirectory(AppContext.BaseDirectory);
    var document = MSB_NR.Read(input);
    Directory.CreateDirectory(Path.GetDirectoryName(output)!);
    File.WriteAllText(output, JsonSerializer.Serialize(new { Input = input, Sha256 = Sha256File(input), Enemies = document.Parts.Enemies.Select(e => new { e.Name, e.ModelName, e.NpcParamId, e.NpcThinkParamId, e.TalkID, e.HitPartName, e.PatrolRouteName, EntityId = e.EntityData.EntityID, EntityGroups = e.EntityData.EntityGroupIDs, e.EntityData, e.DisplayData, e.Unk15, e.Unk78Data, Position = new[] { e.Position.X, e.Position.Y, e.Position.Z }, Rotation = new[] { e.Rotation.X, e.Rotation.Y, e.Rotation.Z }, Scale = new[] { e.Scale.X, e.Scale.Y, e.Scale.Z } }), Semantics = BuildMapSemanticInventory(document) }, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"PASS|Inventory={output}");
    return 0;
}
if (args.Length != 3 || !args[0].Equals("apply", StringComparison.OrdinalIgnoreCase))
{
    Console.Error.WriteLine("Usage: EldenNR-MapEnemyPlacementTool apply <config.json> <report.json>");
    return 2;
}

string invocationDirectory = Directory.GetCurrentDirectory();
var configPath = Path.GetFullPath(args[1], invocationDirectory);
var reportPath = Path.GetFullPath(args[2], invocationDirectory);
var options = new JsonSerializerOptions { PropertyNameCaseInsensitive = true };
var config = JsonSerializer.Deserialize<Config>(File.ReadAllText(configPath), options)
    ?? throw new InvalidDataException("Could not parse config.");

string sourceMap = Path.GetFullPath(config.SourceMap, invocationDirectory);
string outputMap = Path.GetFullPath(config.OutputMap, invocationDirectory);
string sourceEvent = Path.GetFullPath(config.SourceEvent, invocationDirectory);
string templateMapPath = config.TemplateMap is null ? sourceMap : Path.GetFullPath(config.TemplateMap, invocationDirectory);
string outputEvent = Path.GetFullPath(config.OutputEvent, invocationDirectory);
if (!File.Exists(sourceMap)) throw new FileNotFoundException("Source map missing.", sourceMap);
if (!File.Exists(sourceEvent)) throw new FileNotFoundException("Source event missing.", sourceEvent);
if (Path.GetFullPath(sourceMap).Equals(Path.GetFullPath(outputMap), StringComparison.OrdinalIgnoreCase))
    throw new InvalidDataException("Source and output map paths must differ.");
if (Path.GetFullPath(sourceEvent).Equals(Path.GetFullPath(outputEvent), StringComparison.OrdinalIgnoreCase))
    throw new InvalidDataException("Source and output event paths must differ.");
if (config.Targets.Count == 0) throw new InvalidDataException("targets must not be empty.");
if (config.Targets.Select(t => t.PartName).Distinct(StringComparer.OrdinalIgnoreCase).Count() != config.Targets.Count)
    throw new InvalidDataException("Target part names must be unique.");
if (config.Targets.Select(t => t.EntityId).Distinct().Count() != config.Targets.Count)
    throw new InvalidDataException("Target entity IDs must be unique.");

Directory.CreateDirectory(Path.GetDirectoryName(outputMap)!);
Directory.CreateDirectory(Path.GetDirectoryName(outputEvent)!);
if (!config.Overwrite && (File.Exists(outputMap) || File.Exists(outputEvent)))
    throw new IOException("Output already exists; set overwrite=true explicitly.");
if (config.Overwrite)
{
    if (File.Exists(outputMap)) File.Delete(outputMap);
    if (File.Exists(outputEvent)) File.Delete(outputEvent);
}

// SoulsFormats 2.2.4 resolves Oodle from the process working directory.
// All user paths are already absolute at this point, so use the executable's bundled runtime directory.
Directory.SetCurrentDirectory(AppContext.BaseDirectory);

string sourceMapHashBefore = Sha256File(sourceMap);
string sourceEventHashBefore = Sha256File(sourceEvent);

// Prove that this SoulsFormats build preserves every parsed MSB semantic entry before editing it.
// Some author-produced NR maps use a byte layout that canonicalizes on the first SoulsFormats write,
// so byte identity remains a reported fast path rather than an unconditional compatibility gate.
var sourceMapDoc = MSB_NR.Read(sourceMap);
var sourceMapSemantics = BuildMapSemanticInventory(sourceMapDoc);
string noopMap = Path.Combine(Path.GetDirectoryName(outputMap)!, $".{Guid.NewGuid():N}.noop.msb.dcx");
string noopMapHash;
MapSemanticInventory noopMapSemantics;
try
{
    sourceMapDoc.Write(noopMap);
    noopMapHash = Sha256File(noopMap);
    noopMapSemantics = BuildMapSemanticInventory(MSB_NR.Read(noopMap));
    RequireSameMapSemantics(sourceMapSemantics, noopMapSemantics, "MSB no-op roundtrip");
}
finally
{
    if (File.Exists(noopMap)) File.Delete(noopMap);
}
bool byteIdenticalNoOpRoundtrip = noopMapHash.Equals(sourceMapHashBefore, StringComparison.OrdinalIgnoreCase);

var map = MSB_NR.Read(sourceMap);
var templateMapDoc = templateMapPath == sourceMap ? map : MSB_NR.Read(templateMapPath);
if (config.ExpectedTemplateSha256 is not null && !Sha256File(templateMapPath).Equals(config.ExpectedTemplateSha256, StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("Template map hash mismatch.");
var templateMatches = templateMapDoc.Parts.Enemies.Where(p => p.Name.Equals(config.TemplatePartName, StringComparison.OrdinalIgnoreCase)).ToArray();
if (templateMatches.Length != 1)
    throw new InvalidDataException($"Expected exactly one template enemy part '{config.TemplatePartName}', found {templateMatches.Length}.");
var template = templateMatches[0];

var sourceEnemyNames = map.Parts.Enemies.Select(p => p.Name).ToHashSet(StringComparer.OrdinalIgnoreCase);
var sourceEntityIds = map.Parts.Enemies.Select(p => p.EntityData.EntityID).Where(id => id > 0).ToHashSet();
var sourceModelNames = map.Models.Enemies.Select(m => m.Name).ToHashSet(StringComparer.OrdinalIgnoreCase);
var addedModels = new List<string>();
var targetRecords = new List<object>();

foreach (TargetConfig target in config.Targets)
{
    if (sourceEnemyNames.Contains(target.PartName))
        throw new InvalidDataException($"Target part name already exists: {target.PartName}");
    if (target.EntityId <= 0 || sourceEntityIds.Contains(target.EntityId))
        throw new InvalidDataException($"Target entity ID is invalid or already exists: {target.EntityId}");
    if (target.TalkId < 0)
        throw new InvalidDataException($"{target.Label}: talkId must be zero or a positive integer.");
    if (target.SpEffectSetParamIds.Length != 4)
        throw new InvalidDataException($"{target.Label}: spEffectSetParamIds must contain exactly 4 integers.");

    if (!map.Models.Enemies.Any(m => m.Name.Equals(target.ModelName, StringComparison.OrdinalIgnoreCase)))
    {
        var model = new MSB_NR.Model.Enemy
        {
            Name = target.ModelName,
            SibPath = $"W:\\CL\\data\\Model\\chr\\{target.ModelName}\\sib\\{target.ModelName}.sib",
        };
        map.Models.Enemies.Add(model);
        addedModels.Add(target.ModelName);
    }

    var part = (MSB_NR.Part.Enemy)template.DeepCopy();
    if (templateMapPath != sourceMap)
    {
        // Standalone actors cannot retain donor-map collision or patrol references.
        part.HitPartName = null;
        part.PatrolRouteName = null;
    }
    part.Name = target.PartName;
    part.InstanceID = target.InstanceId ?? ParseInstanceId(target.PartName);
    part.ModelName = target.ModelName;
    part.SibPath = "";
    part.Position = Vec(target.Position, $"{target.Label}.position");
    part.Rotation = Vec(target.Rotation, $"{target.Label}.rotation");
    part.Scale = Vec(target.Scale, $"{target.Label}.scale");
    part.NpcParamId = target.NpcParamId;
    part.NpcThinkParamId = target.NpcThinkParamId;
    part.TalkID = target.TalkId;
    part.PlatoonId = 0;
    part.CharaInitParamId = -1;
    part.ScenarioPlacementParamID = -1;
    part.BackupEventAnimID = -1;
    part.Unk3C = -1;
    part.Unk3E = -1;
    part.CondemnedSpEffectSetParamIds = new int[4];
    part.SpEffectSetParamIds = target.SpEffectSetParamIds.ToArray();
    part.EntityData.EntityID = target.EntityId;
    map.Parts.Enemies.Add(part);

    sourceEnemyNames.Add(target.PartName);
    sourceEntityIds.Add(target.EntityId);
    targetRecords.Add(new
    {
        target.Label,
        target.PartName,
        target.ModelName,
        target.NpcParamId,
        target.NpcThinkParamId,
        target.TalkId,
        target.EntityId,
        target.Position,
        target.Rotation,
        target.SpEffectSetParamIds,
        AiDisabled = config.DisableAiInEvent0,
    });
}

map.Write(outputMap);
var mapReadback = MSB_NR.Read(outputMap);
foreach (TargetConfig target in config.Targets)
{
    var matches = mapReadback.Parts.Enemies.Where(p => p.Name.Equals(target.PartName, StringComparison.OrdinalIgnoreCase)).ToArray();
    if (matches.Length != 1) throw new InvalidDataException($"Readback target count mismatch: {target.PartName}");
    var part = matches[0];
    if (!part.ModelName.Equals(target.ModelName, StringComparison.OrdinalIgnoreCase)
        || part.NpcParamId != target.NpcParamId
        || part.NpcThinkParamId != target.NpcThinkParamId
        || part.TalkID != target.TalkId
        || part.EntityData.EntityID != target.EntityId
        || part.Position != Vec(target.Position, $"{target.Label}.position")
        || part.Rotation != Vec(target.Rotation, $"{target.Label}.rotation")
        || part.Scale != Vec(target.Scale, $"{target.Label}.scale")
        || (templateMapPath != sourceMap && (part.HitPartName is not null || part.PatrolRouteName is not null)))
        throw new InvalidDataException($"Readback target mismatch: {target.PartName}");
}

// Strong preservation proof: remove only the newly-added parts/models from readback and require
// exact canonical bytes plus a complete semantic inventory match with the parsed source.
foreach (TargetConfig target in config.Targets)
    mapReadback.Parts.Enemies.RemoveAll(p => p.Name.Equals(target.PartName, StringComparison.OrdinalIgnoreCase));
foreach (string modelName in addedModels)
    mapReadback.Models.Enemies.RemoveAll(m => m.Name.Equals(modelName, StringComparison.OrdinalIgnoreCase));
string strippedMap = Path.Combine(Path.GetDirectoryName(outputMap)!, $".{Guid.NewGuid():N}.stripped.msb.dcx");
mapReadback.Write(strippedMap);
string strippedMapHash = Sha256File(strippedMap);
var strippedMapSemantics = BuildMapSemanticInventory(MSB_NR.Read(strippedMap));
File.Delete(strippedMap);
if (!strippedMapHash.Equals(noopMapHash, StringComparison.OrdinalIgnoreCase))
    throw new InvalidDataException($"Map preservation check failed after stripping additions: expected canonical {noopMapHash}, got {strippedMapHash}");
RequireSameMapSemantics(sourceMapSemantics, strippedMapSemantics, "Map preservation after stripping additions");

var sourceEmevd = EMEVD.Read(sourceEvent);
var targetEmevd = EMEVD.Read(sourceEvent);
bool createdRoot = false;
if (!sourceEmevd.Events.Any(evt => evt.ID == 0) && config.AllowCreateConstructor)
{
    sourceEmevd.Events.Insert(0, new EMEVD.Event(0));
    targetEmevd.Events.Insert(0, new EMEVD.Event(0));
    createdRoot = true;
}
var sourceRoots = sourceEmevd.Events.Where(evt => evt.ID == 0).ToArray();
var targetRoots = targetEmevd.Events.Where(evt => evt.ID == 0).ToArray();
if (sourceRoots.Length != 1 || targetRoots.Length != 1)
    throw new InvalidDataException($"Expected exactly one event 0, found source={sourceRoots.Length}, target={targetRoots.Length}.");
var sourceRoot = sourceRoots[0];
var targetRoot = targetRoots[0];
var appendedInstructions = new List<object>();

if (config.DisableAiInEvent0)
{
    foreach (TargetConfig target in config.Targets)
    {
        byte[] argsBytes = new byte[8];
        BitConverter.GetBytes((uint)target.EntityId).CopyTo(argsBytes, 0);
        BitConverter.GetBytes(0u).CopyTo(argsBytes, 4); // Disabled = 0, verified against native NR 2004[01] samples.
        if (sourceRoot.Instructions.Any(i => i.Bank == 2004 && i.ID == 1 && i.ArgData.SequenceEqual(argsBytes)))
            throw new InvalidDataException($"AI-disable instruction already exists for entity {target.EntityId}.");
        targetRoot.Instructions.Add(new EMEVD.Instruction(2004, 1, argsBytes));
        appendedInstructions.Add(new { Bank = 2004, ID = 1, target.EntityId, State = 0, ArgHex = Convert.ToHexString(argsBytes) });
    }
}

targetEmevd.Write(outputEvent);
var eventReadback = EMEVD.Read(outputEvent);
var readbackRoot = eventReadback.Events.Single(evt => evt.ID == 0);
if (readbackRoot.Instructions.Count != sourceRoot.Instructions.Count + appendedInstructions.Count)
    throw new InvalidDataException("Event0 instruction count mismatch after write/readback.");
for (int i = 0; i < sourceRoot.Instructions.Count; i++)
{
    if (InstructionHash(readbackRoot.Instructions[i]) != InstructionHash(sourceRoot.Instructions[i]))
        throw new InvalidDataException($"Existing event0 instruction changed at index {i}.");
}
for (int i = 0; i < config.Targets.Count && config.DisableAiInEvent0; i++)
{
    TargetConfig target = config.Targets[i];
    var ins = readbackRoot.Instructions[sourceRoot.Instructions.Count + i];
    uint entity = BitConverter.ToUInt32(ins.ArgData, 0);
    uint state = BitConverter.ToUInt32(ins.ArgData, 4);
    if (ins.Bank != 2004 || ins.ID != 1 || entity != target.EntityId || state != 0)
        throw new InvalidDataException($"AI-disable readback mismatch for {target.Label}.");
}
if (!sourceRoot.Parameters.Select(p => JsonSerializer.Serialize(new { p.InstructionIndex, p.TargetStartByte, p.SourceStartByte, p.ByteCount, p.UnkID }))
    .SequenceEqual(readbackRoot.Parameters.Select(p => JsonSerializer.Serialize(new { p.InstructionIndex, p.TargetStartByte, p.SourceStartByte, p.ByteCount, p.UnkID }))))
    throw new InvalidDataException("Event0 parameters changed.");

var sourceEventsByKey = sourceEmevd.Events.Where(evt => evt.ID != 0).Select((evt, index) => new { index, evt, hash = EventHash(evt) }).ToArray();
var readbackEventsByKey = eventReadback.Events.Where(evt => evt.ID != 0).Select((evt, index) => new { index, evt, hash = EventHash(evt) }).ToArray();
if (sourceEventsByKey.Length != readbackEventsByKey.Length)
    throw new InvalidDataException("Non-root event count changed.");
for (int i = 0; i < sourceEventsByKey.Length; i++)
{
    if (sourceEventsByKey[i].evt.ID != readbackEventsByKey[i].evt.ID || sourceEventsByKey[i].hash != readbackEventsByKey[i].hash)
        throw new InvalidDataException($"Non-root event changed at ordered index {i}: source={sourceEventsByKey[i].evt.ID}, readback={readbackEventsByKey[i].evt.ID}");
}
if (!sourceEmevd.StringData.SequenceEqual(eventReadback.StringData))
    throw new InvalidDataException("EMEVD StringData changed.");
if (!sourceEmevd.LinkedFileOffsets.SequenceEqual(eventReadback.LinkedFileOffsets))
    throw new InvalidDataException("EMEVD linked-file offsets changed.");

if (Sha256File(sourceMap) != sourceMapHashBefore) throw new InvalidDataException("Source map changed.");
if (Sha256File(sourceEvent) != sourceEventHashBefore) throw new InvalidDataException("Source event changed.");

var report = new
{
    Schema = "EldenNR.MapEnemyPlacement.v3",
    CreatedConstructor = createdRoot,
    Tool = "EldenNR-MapEnemyPlacementTool",
    Config = configPath,
    Source = new
    {
        Map = new
        {
            Path = sourceMap,
            Sha256 = sourceMapHashBefore,
            NoOpRoundtripSha256 = noopMapHash,
            ByteIdenticalNoOpRoundtrip = byteIdenticalNoOpRoundtrip,
            SemanticNoOpRoundtrip = true,
            SemanticInventorySha256 = sourceMapSemantics.AggregateSha256,
            ParamVersions = sourceMapSemantics.ParamVersions,
            EntryCounts = sourceMapSemantics.EntryCounts,
        },
        Event = new { Path = sourceEvent, Sha256 = sourceEventHashBefore, Events = sourceEmevd.Events.Count, RootInstructions = sourceRoot.Instructions.Count },
        TemplatePart = config.TemplatePartName,
    },
    Output = new
    {
        Map = new { Path = outputMap, Sha256 = Sha256File(outputMap), AddedParts = config.Targets.Count, AddedModels = addedModels.Count },
        Event = new { Path = outputEvent, Sha256 = Sha256File(outputEvent), AppendedRootInstructions = appendedInstructions.Count },
    },
    Targets = targetRecords,
    AddedModels = addedModels,
    Event0AppendedInstructions = appendedInstructions,
    Verification = new
    {
        ParsedMapReadback = true,
        TargetReadbackVerified = config.Targets.Count,
        TargetTalkIdsVerified = config.Targets.Count,
        MapSourceSemanticsRestoredAfterStrippingAdditions = true,
        StrippedMapMatchesCanonicalNoOpBytes = true,
        StrippedMapSha256 = strippedMapHash,
        StrippedMapSemanticInventorySha256 = strippedMapSemantics.AggregateSha256,
        ParsedEventReadback = true,
        ExistingEvent0InstructionPrefixPreserved = sourceRoot.Instructions.Count,
        ExistingEvent0ParametersPreserved = true,
        NonRootEventsPreserved = sourceEventsByKey.Length,
        StringDataPreserved = true,
        LinkedFileOffsetsPreserved = true,
        SourceInputsUnchanged = true,
    },
    Pass = true,
};
Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }), new UTF8Encoding(false));
Console.WriteLine($"PASS|Targets={config.Targets.Count}|ModelsAdded={addedModels.Count}|AIInstructions={appendedInstructions.Count}|Report={reportPath}");
return 0;

sealed class Config
{
    public string? TemplateMap { get; set; }
    public string? ExpectedTemplateSha256 { get; set; }
    public string SourceMap { get; set; } = "";
    public string OutputMap { get; set; } = "";
    public string SourceEvent { get; set; } = "";
    public string OutputEvent { get; set; } = "";
    public string TemplatePartName { get; set; } = "";
    public bool DisableAiInEvent0 { get; set; } = true;
    public bool AllowCreateConstructor { get; set; } = false;
    public bool Overwrite { get; set; } = false;
    public List<TargetConfig> Targets { get; set; } = new();
}

sealed class TargetConfig
{
    public string Label { get; set; } = "";
    public string PartName { get; set; } = "";
    public int? InstanceId { get; set; }
    public string ModelName { get; set; } = "";
    public int NpcParamId { get; set; }
    public int NpcThinkParamId { get; set; }
    public int TalkId { get; set; } = 0;
    public uint EntityId { get; set; }
    public float[] Position { get; set; } = Array.Empty<float>();
    public float[] Rotation { get; set; } = Array.Empty<float>();
    public float[] Scale { get; set; } = new[] { 1f, 1f, 1f };
    public int[] SpEffectSetParamIds { get; set; } = new[] { 0, 0, 0, 0 };
}

sealed class MapSemanticEntry
{
    public string Param { get; set; } = "";
    public int Index { get; set; }
    public string RuntimeType { get; set; } = "";
    public string Name { get; set; } = "";
    public string Sha256 { get; set; } = "";
}

sealed class MapSemanticInventory
{
    public SortedDictionary<string, int> ParamVersions { get; set; } = new(StringComparer.Ordinal);
    public SortedDictionary<string, int> EntryCounts { get; set; } = new(StringComparer.Ordinal);
    public List<MapSemanticEntry> Entries { get; set; } = new();
    public string AggregateSha256 { get; set; } = "";
}
