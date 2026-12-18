using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using SoulsFormats;

if (args.Length == 7 && args[0] == "rehome")
    return Rehome(args[1], args[2], args[3], args[4], args[5], args[6]);

if (args.Length == 6 && args[0] == "replace-selected-events")
    return ReplaceSelectedEvents(args[1], args[2], args[3], args[4], args[5]);

if (args.Length == 4 && args[0] == "rootdiff")
{
    return RootDiff(args[1], args[2], args[3]);
}

if (args.Length == 7 && args[0] == "add-selected-closure")
{
    return AddSelectedClosure(args[1], args[2], args[3], args[4], args[5], args[6]);
}

if (args.Length == 7 && args[0] == "prepend-selected-closure")
    return AddSelectedClosure(args[1], args[2], args[3], args[4], args[5], args[6], true);

if (args.Length == 6 && args[0] == "add-closure")
{
    return AddClosure(args[1], args[2], args[3], args[4], args[5]);
}

if (args.Length is < 5 or > 6 || (args[0] != "audit" && args[0] != "merge"))
{
    Console.Error.WriteLine("Usage: EmevdThreeWay <audit|merge> <base.emevd> <mod.emevd> <current.emevd> <report.json> [output.emevd]");
    Console.Error.WriteLine("       EmevdThreeWay add-closure <provider.emevd> <target.emevd> <eventIdsCsv> <report.json> <output.emevd>");
    Console.Error.WriteLine("       EmevdThreeWay rootdiff <provider.emevd> <target.emevd> <report.json>");
    Console.Error.WriteLine("       EmevdThreeWay add-selected-closure <provider.emevd> <target.emevd> <eventIdsCsv|-> <providerRootIndexCsv|-> <report.json> <output.emevd>");
    return 2;
}

string mode = args[0];
string basePath = Path.GetFullPath(args[1]);
string modPath = Path.GetFullPath(args[2]);
string currentPath = Path.GetFullPath(args[3]);
string reportPath = Path.GetFullPath(args[4]);
string? outputPath = args.Length == 6 ? Path.GetFullPath(args[5]) : null;
if (mode == "merge" && outputPath is null)
    throw new ArgumentException("Merge mode requires an output path.");

EMEVD vanilla = EMEVD.Read(basePath);
EMEVD mod = EMEVD.Read(modPath);
EMEVD current = EMEVD.Read(currentPath);
if (vanilla.Format != mod.Format || current.Format != mod.Format)
    throw new InvalidDataException($"EMEVD format mismatch: base={vanilla.Format}, mod={mod.Format}, current={current.Format}");

List<EventRecord> baseEvents = Records(vanilla);
List<EventRecord> modEvents = Records(mod);
List<EventRecord> currentEvents = Records(current);
Dictionary<EventKey, EventRecord> baseMap = baseEvents.ToDictionary(record => record.Key);
Dictionary<EventKey, EventRecord> modMap = modEvents.ToDictionary(record => record.Key);
Dictionary<EventKey, EventRecord> currentMap = currentEvents.ToDictionary(record => record.Key);
var deltas = new List<EventDelta>();
var conflicts = new List<EventConflict>();

foreach (EventKey key in baseMap.Keys.Union(modMap.Keys).OrderBy(key => key.ID).ThenBy(key => key.Occurrence))
{
    baseMap.TryGetValue(key, out EventRecord? before);
    modMap.TryGetValue(key, out EventRecord? after);
    if (before?.Sha256 == after?.Sha256) continue;
    string kind = before is null ? "Added" : after is null ? "Removed" : "Changed";
    currentMap.TryGetValue(key, out EventRecord? currentRecord);
    string resolution;
    if (before is null)
    {
        if (currentRecord is null) resolution = "ApplyMod";
        else if (currentRecord.Sha256 == after!.Sha256) resolution = "AlreadyApplied";
        else resolution = "Conflict";
    }
    else if (after is null)
    {
        if (currentRecord is null) resolution = "AlreadyApplied";
        else if (currentRecord.Sha256 == before.Sha256) resolution = "ApplyMod";
        else resolution = "Conflict";
    }
    else
    {
        if (currentRecord?.Sha256 == after.Sha256) resolution = "AlreadyApplied";
        else if (currentRecord?.Sha256 == before.Sha256) resolution = "ApplyMod";
        else resolution = "Conflict";
    }
    deltas.Add(new EventDelta(key.ID, key.Occurrence, kind, before?.Sha256, after?.Sha256, currentRecord?.Sha256, resolution,
        before?.Event.Instructions.Count, after?.Event.Instructions.Count, currentRecord?.Event.Instructions.Count));
    if (resolution == "Conflict")
        conflicts.Add(new EventConflict(key.ID, key.Occurrence, kind));
}

bool stringDataChanged = !vanilla.StringData.SequenceEqual(mod.StringData);
bool linkedFilesChanged = !vanilla.LinkedFileOffsets.SequenceEqual(mod.LinkedFileOffsets);
bool currentStringMatchesBase = vanilla.StringData.SequenceEqual(current.StringData);
bool currentLinkedMatchesBase = vanilla.LinkedFileOffsets.SequenceEqual(current.LinkedFileOffsets);
if ((stringDataChanged && !currentStringMatchesBase) || (linkedFilesChanged && !currentLinkedMatchesBase))
    conflicts.Add(new EventConflict(-1, 0, "SharedStringOrLinkedFileData"));

if (mode == "merge")
{
    if (conflicts.Count > 0)
        throw new InvalidDataException($"Refusing EMEVD merge with {conflicts.Count} unresolved conflicts. Run audit and inspect the report.");

    foreach (EventDelta delta in deltas.Where(delta => delta.Resolution == "ApplyMod"))
    {
        var key = new EventKey(delta.ID, delta.Occurrence);
        int currentIndex = IndexOf(current.Events, key);
        if (delta.Kind == "Removed")
        {
            current.Events.RemoveAt(currentIndex);
            continue;
        }

        EMEVD.Event sourceEvent = modMap[key].Event;
        if (delta.Kind == "Changed")
            current.Events[currentIndex] = sourceEvent;
        else
            InsertAddedEvent(current.Events, sourceEvent, key, modEvents, currentEvents);
    }
    if (stringDataChanged) current.StringData = mod.StringData.ToArray();
    if (linkedFilesChanged) current.LinkedFileOffsets = mod.LinkedFileOffsets.ToList();

    Directory.CreateDirectory(Path.GetDirectoryName(outputPath!)!);
    current.Write(outputPath!);
    EMEVD readback = EMEVD.Read(outputPath!);
    List<EventRecord> readbackEvents = Records(readback);
    foreach (EventDelta delta in deltas)
    {
        var key = new EventKey(delta.ID, delta.Occurrence);
        EventRecord? expected = delta.Kind == "Removed" ? null : modMap[key];
        EventRecord? actual = readbackEvents.FirstOrDefault(record => record.Key == key);
        if (expected?.Sha256 != actual?.Sha256)
            throw new InvalidDataException($"Readback mismatch for event {key.ID} occurrence {key.Occurrence}.");
    }
}

var report = new
{
    Schema = "EldenNR.EmevdThreeWay.v1",
    Mode = mode,
    Base = FileRecord(basePath, vanilla),
    Mod = FileRecord(modPath, mod),
    Current = FileRecord(currentPath, current),
    Output = outputPath is null || !File.Exists(outputPath) ? null : FileRecord(outputPath, EMEVD.Read(outputPath)),
    SourceDelta = new
    {
        Added = deltas.Count(delta => delta.Kind == "Added"),
        Removed = deltas.Count(delta => delta.Kind == "Removed"),
        Changed = deltas.Count(delta => delta.Kind == "Changed"),
        StringDataChanged = stringDataChanged,
        LinkedFilesChanged = linkedFilesChanged,
    },
    Applied = deltas.Count(delta => delta.Resolution == "ApplyMod"),
    AlreadyApplied = deltas.Count(delta => delta.Resolution == "AlreadyApplied"),
    ConflictCount = conflicts.Count,
    Deltas = deltas,
    Conflicts = conflicts,
    ConflictInstructionAudits = conflicts
        .Where(conflict => conflict.ID >= 0)
        .Select(conflict => InstructionAudit(
            baseMap[new EventKey(conflict.ID, conflict.Occurrence)].Event,
            modMap[new EventKey(conflict.ID, conflict.Occurrence)].Event,
            currentMap[new EventKey(conflict.ID, conflict.Occurrence)].Event))
        .ToList(),
    ReadbackVerified = mode == "merge" && conflicts.Count == 0,
};
Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }), new UTF8Encoding(false));
Console.WriteLine($"EmevdThreeWay|Mode={mode}|Added={report.SourceDelta.Added}|Removed={report.SourceDelta.Removed}|Changed={report.SourceDelta.Changed}|Conflicts={conflicts.Count}");
Console.WriteLine($"Report|{reportPath}");
if (outputPath is not null) Console.WriteLine($"Wrote|{outputPath}");
return conflicts.Count == 0 ? 0 : 1;

static List<(int ProviderIndex, EMEVD.Instruction Instruction)> ProviderExclusiveRootInstructions(EMEVD provider, EMEVD target)
{
    EMEVD.Event providerRoot = provider.Events.Single(evt => evt.ID == 0);
    EMEVD.Event targetRoot = target.Events.Single(evt => evt.ID == 0);
    var remainingTargetInstructions = targetRoot.Instructions.Select(InstructionHash)
        .GroupBy(hash => hash, StringComparer.Ordinal)
        .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);
    var result = new List<(int ProviderIndex, EMEVD.Instruction Instruction)>();
    for (int index = 0; index < providerRoot.Instructions.Count; index++)
    {
        EMEVD.Instruction instruction = providerRoot.Instructions[index];
        string hash = InstructionHash(instruction);
        int available = remainingTargetInstructions.GetValueOrDefault(hash);
        if (available > 0)
        {
            remainingTargetInstructions[hash] = available - 1;
            continue;
        }
        result.Add((index, instruction));
    }
    return result;
}

static int ReplaceSelectedEvents(string providerPath, string targetPath, string planPath, string reportPath, string outputPath)
{
    using var document = JsonDocument.Parse(File.ReadAllText(planPath));
    var cfg = document.RootElement;
    foreach (var pair in new[] { (providerPath, "expectedProviderSha256"), (targetPath, "expectedTargetSha256") })
        if (!Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(pair.Item1))).Equals(cfg.GetProperty(pair.Item2).GetString(), StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("Selected-event input hash mismatch.");
    if (File.Exists(outputPath) || new[] { providerPath, targetPath }.Any(p => Path.GetFullPath(p).Equals(Path.GetFullPath(outputPath), StringComparison.OrdinalIgnoreCase))) throw new InvalidDataException("Output must be new and distinct.");
    long[] ids = cfg.GetProperty("eventIds").EnumerateArray().Select(e => e.GetInt64()).ToArray();
    if (ids.Length == 0 || ids.Contains(0) || ids.Distinct().Count() != ids.Length) throw new InvalidDataException("Invalid selected event IDs.");
    var provider = EMEVD.Read(providerPath); var target = EMEVD.Read(targetPath);
    if (provider.Format != target.Format || (provider.StringData.Length != 0 && !provider.StringData.SequenceEqual(target.StringData))) throw new InvalidDataException("Incompatible event provider.");
    var before = Records(target);
    foreach (long id in ids)
    {
        var replacement = provider.Events.Single(e => e.ID == id);
        var old = target.Events.Single(e => e.ID == id);
        target.Events[target.Events.IndexOf(old)] = replacement;
    }
    var expected = Records(target);
    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(outputPath))!);
    target.Write(outputPath);
    var read = EMEVD.Read(outputPath); var actual = Records(read);
    if (!expected.Select(e => (e.Key, e.Sha256)).SequenceEqual(actual.Select(e => (e.Key, e.Sha256)))) throw new InvalidDataException("Complete event readback differs.");
    if (!before.Where(e => !ids.Contains(e.Key.ID)).Select(e => (e.Key, e.Sha256)).SequenceEqual(actual.Where(e => !ids.Contains(e.Key.ID)).Select(e => (e.Key, e.Sha256)))) throw new InvalidDataException("Unselected event changed.");
    if (!target.StringData.SequenceEqual(read.StringData) || !target.LinkedFileOffsets.SequenceEqual(read.LinkedFileOffsets)) throw new InvalidDataException("String or link readback differs.");
    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(new { Schema = "EldenNR.EmevdSelectedReplacement.v1", Provider = FileRecord(providerPath, provider), Target = FileRecord(targetPath, EMEVD.Read(targetPath)), Output = FileRecord(outputPath, read), EventIds = ids, VerifiedEvents = actual.Count, UnselectedEventsPreserved = true, StringDataAndLinksPreserved = true }, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"PASS|ReplacedEvents={ids.Length}|CompleteEventReadback={actual.Count}");
    return 0;
}

static int Rehome(string sourcePath, string targetPath, string planPath, string reportPath, string sourceOutput, string targetOutput)
{
    using JsonDocument plan = JsonDocument.Parse(File.ReadAllText(planPath));
    JsonElement cfg = plan.RootElement;
    foreach (var pair in new[] { (sourcePath, "expectedSourceSha256"), (targetPath, "expectedTargetSha256") })
        if (!Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(pair.Item1))).Equals(cfg.GetProperty(pair.Item2).GetString(), StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"Hash mismatch: {pair.Item1}");
    foreach (string output in new[] { sourceOutput, targetOutput })
        if (File.Exists(output) || new[] { sourcePath, targetPath }.Any(input => Path.GetFullPath(input).Equals(Path.GetFullPath(output), StringComparison.OrdinalIgnoreCase)))
            throw new InvalidDataException($"Output must be new and distinct: {output}");
    if (Path.GetFullPath(sourceOutput).Equals(Path.GetFullPath(targetOutput), StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException("Outputs must be distinct.");
    long[] ids = cfg.GetProperty("eventIds").EnumerateArray().Select(x => x.GetInt64()).ToArray();
    int[] indices = cfg.GetProperty("rootIndices").EnumerateArray().Select(x => x.GetInt32()).ToArray();
    if (ids.Length == 0 || ids.Contains(0) || ids.Distinct().Count() != ids.Length || indices.Distinct().Count() != indices.Length)
        throw new InvalidDataException("Invalid event or root selection.");
    EMEVD source = EMEVD.Read(sourcePath);
    EMEVD target = EMEVD.Read(targetPath);
    var root = source.Events.Single(e => e.ID == 0);
    if (root.Parameters.Count != 0) throw new InvalidDataException("Parameterized root requires explicit parameter remapping.");
    var originalSource = source.Events.ToDictionary(e => e.ID, EventHash);
    var originalTarget = target.Events.ToDictionary(e => e.ID, EventHash);
    if (indices.Any(i => i < 0 || i >= root.Instructions.Count)) throw new InvalidDataException("Invalid root index.");
    // Every selected event must be initialized, and no initializer may be left behind.
    var initializers = root.Instructions.Select((ins, i) => (ins, i)).Where(x => x.ins.Bank == 2000 && x.ins.ID == 0 && x.ins.ArgData.Length >= 8 && ids.Contains(BitConverter.ToInt32(x.ins.ArgData, 4))).Select(x => x.i).ToArray();
    if (initializers.Length == 0 || initializers.Any(i => !indices.Contains(i))) throw new InvalidDataException("Selected event initializer would remain in source.");
    foreach (long id in ids)
        if (!initializers.Any(i => BitConverter.ToInt32(root.Instructions[i].ArgData, 4) == id)) throw new InvalidDataException($"Event {id} has no selected root initializer.");
    string addReport = reportPath + ".add.json";
    AddSelectedClosure(sourcePath, targetPath, string.Join(',', ids), string.Join(',', indices), addReport, targetOutput);
    foreach (int index in indices.OrderDescending()) root.Instructions.RemoveAt(index);
    source.Events.RemoveAll(e => ids.Contains(e.ID));
    string expectedRoot = EventHash(root);
    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(sourceOutput))!);
    source.Write(sourceOutput);
    EMEVD sourceRead = EMEVD.Read(sourceOutput), targetRead = EMEVD.Read(targetOutput);
    if (sourceRead.Events.Count != originalSource.Count - ids.Length || sourceRead.Events.Any(e => ids.Contains(e.ID))) throw new InvalidDataException("Source event removal mismatch.");
    foreach (var e in sourceRead.Events)
        if (EventHash(e) != (e.ID == 0 ? expectedRoot : originalSource[e.ID])) throw new InvalidDataException($"Source changed outside selection: {e.ID}");
    foreach (var e in targetRead.Events.Where(e => originalTarget.ContainsKey(e.ID) && e.ID != 0))
        if (EventHash(e) != originalTarget[e.ID]) throw new InvalidDataException($"Target changed outside selection: {e.ID}");
    var targetRoot = targetRead.Events.Single(e => e.ID == 0);
    var priorRoot = target.Events.Single(e => e.ID == 0);
    if (!targetRoot.Instructions.Take(priorRoot.Instructions.Count).Select(InstructionHash).SequenceEqual(priorRoot.Instructions.Select(InstructionHash))) throw new InvalidDataException("Target root prefix changed.");
    File.WriteAllText(reportPath, JsonSerializer.Serialize(new { Schema = "EldenNR.EmevdRehome.v1", Source = FileRecord(sourcePath, EMEVD.Read(sourcePath)), Target = FileRecord(targetPath, target), EventIds = ids, RootIndices = indices, SourceOutput = FileRecord(sourceOutput, sourceRead), TargetOutput = FileRecord(targetOutput, targetRead), Verification = new { ParsedReadback = true, SelectedEventsMoved = ids.Length, SourceInitializersRemoved = initializers.Length, UnselectedEventsPreserved = true, TargetRootPrefixPreserved = true } }, new JsonSerializerOptions { WriteIndented = true }), new UTF8Encoding(false));
    Console.WriteLine($"EmevdRehome|Events={ids.Length}|RootInstructions={indices.Length}|Readback=PASS");
    return 0;
}

static int RootDiff(string providerPath, string targetPath, string reportPath)
{
    providerPath = Path.GetFullPath(providerPath);
    targetPath = Path.GetFullPath(targetPath);
    reportPath = Path.GetFullPath(reportPath);
    EMEVD provider = EMEVD.Read(providerPath);
    EMEVD target = EMEVD.Read(targetPath);
    if (provider.Format != target.Format)
        throw new InvalidDataException($"EMEVD format mismatch: provider={provider.Format}, target={target.Format}");

    var exclusive = ProviderExclusiveRootInstructions(provider, target);
    var report = new
    {
        Schema = "EldenNR.EmevdRootDiff.v1",
        Provider = FileRecord(providerPath, provider),
        Target = FileRecord(targetPath, target),
        ProviderRootInstructionCount = provider.Events.Single(evt => evt.ID == 0).Instructions.Count,
        TargetRootInstructionCount = target.Events.Single(evt => evt.ID == 0).Instructions.Count,
        ProviderExclusiveRootInstructions = exclusive.Select(item => new
        {
            item.ProviderIndex,
            Instruction = InstructionDescription(item.Instruction),
        }).ToArray(),
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }), new UTF8Encoding(false));
    Console.WriteLine($"EmevdRootDiff|ProviderExclusiveRootInstructions={exclusive.Count}");
    Console.WriteLine($"Report|{reportPath}");
    return 0;
}

static int AddSelectedClosure(string providerPath, string targetPath, string eventIdsCsv, string rootIndicesCsv,
    string reportPath, string outputPath, bool prependRoot = false)
{
    providerPath = Path.GetFullPath(providerPath);
    targetPath = Path.GetFullPath(targetPath);
    reportPath = Path.GetFullPath(reportPath);
    outputPath = Path.GetFullPath(outputPath);
    long[] requestedIds = eventIdsCsv == "-"
        ? Array.Empty<long>()
        : eventIdsCsv.Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries)
            .Select(long.Parse).Distinct().Order().ToArray();
    int[] requestedRootIndices = rootIndicesCsv == "-"
        ? Array.Empty<int>()
        : rootIndicesCsv.Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries)
            .Select(int.Parse).Distinct().Order().ToArray();
    if (requestedIds.Length == 0 && requestedRootIndices.Length == 0)
        throw new ArgumentException("At least one event ID or provider root instruction index is required.");

    EMEVD provider = EMEVD.Read(providerPath);
    EMEVD target = EMEVD.Read(targetPath);
    if (provider.Format != target.Format)
        throw new InvalidDataException($"EMEVD format mismatch: provider={provider.Format}, target={target.Format}");
    if (provider.StringData.Length != 0 && !provider.StringData.SequenceEqual(target.StringData))
        throw new InvalidDataException("Provider/target shared string data differs; selected closure copy is not safe.");

    EMEVD.Event providerRoot = provider.Events.Single(evt => evt.ID == 0);
    EMEVD.Event targetRoot = target.Events.Single(evt => evt.ID == 0);
    Dictionary<int, EMEVD.Instruction> exclusiveByIndex = ProviderExclusiveRootInstructions(provider, target)
        .ToDictionary(item => item.ProviderIndex, item => item.Instruction);
    foreach (int index in requestedRootIndices)
    {
        if (index < 0 || index >= providerRoot.Instructions.Count)
            throw new ArgumentOutOfRangeException(nameof(rootIndicesCsv), $"Provider root instruction index out of range: {index}");
        if (!exclusiveByIndex.ContainsKey(index))
            throw new InvalidDataException($"Provider root instruction {index} is not provider-exclusive; refusing ambiguous copy.");
    }

    List<EventRecord> providerOrder = Records(provider);
    List<EventRecord> originalTargetOrder = Records(target);
    var copiedEvents = new List<object>();
    foreach (long eventId in requestedIds)
    {
        EMEVD.Event source = provider.Events.Single(evt => evt.ID == eventId);
        if (target.Events.Any(evt => evt.ID == eventId))
            throw new InvalidDataException($"Target already contains event {eventId}; refusing ambiguous selected closure copy.");
        EventKey key = providerOrder.Single(record => record.Key.ID == eventId).Key;
        InsertAddedEvent(target.Events, source, key, providerOrder, originalTargetOrder);
        copiedEvents.Add(new
        {
            EventId = eventId,
            Instructions = source.Instructions.Count,
            Parameters = source.Parameters.Count,
            Sha256 = EventHash(source),
        });
    }

    if (prependRoot)
    {
        targetRoot.Instructions.InsertRange(0, requestedRootIndices.Select(index => exclusiveByIndex[index]));
        foreach (var parameter in targetRoot.Parameters) parameter.InstructionIndex += requestedRootIndices.Length;
    }
    else
        foreach (int index in requestedRootIndices)
            targetRoot.Instructions.Add(exclusiveByIndex[index]);
    string expectedRootHash = EventHash(targetRoot);

    Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
    target.Write(outputPath);
    EMEVD readback = EMEVD.Read(outputPath);
    EMEVD.Event readbackRoot = readback.Events.Single(evt => evt.ID == 0);
    if (EventHash(readbackRoot) != expectedRootHash) throw new InvalidDataException("Readback root instructions or parameter mapping changed.");
    foreach (long eventId in requestedIds)
    {
        EMEVD.Event expected = provider.Events.Single(evt => evt.ID == eventId);
        EMEVD.Event actual = readback.Events.Single(evt => evt.ID == eventId);
        if (EventHash(expected) != EventHash(actual))
            throw new InvalidDataException($"Readback mismatch for copied event {eventId}.");
    }
    foreach (int index in requestedRootIndices)
    {
        EMEVD.Instruction selected = exclusiveByIndex[index];
        string hash = InstructionHash(selected);
        int expectedCount = targetRoot.Instructions.Count(instruction => InstructionHash(instruction) == hash);
        int actualCount = readbackRoot.Instructions.Count(instruction => InstructionHash(instruction) == hash);
        if (expectedCount != actualCount)
            throw new InvalidDataException($"Readback mismatch for copied root instruction {index}.");
    }

    var report = new
    {
        Schema = "EldenNR.EmevdAddSelectedClosure.v1",
        Provider = FileRecord(providerPath, provider),
        Target = FileRecord(targetPath, EMEVD.Read(targetPath)),
        Output = FileRecord(outputPath, readback),
        RequestedEventIds = requestedIds,
        RootInsertion = prependRoot ? "prepend-with-parameter-index-remap" : "append",
        RequestedProviderRootInstructionIndices = requestedRootIndices,
        CopiedEvents = copiedEvents,
        CopiedRootInstructions = requestedRootIndices.Select(index => new
        {
            ProviderIndex = index,
            Instruction = InstructionDescription(exclusiveByIndex[index]),
        }).ToArray(),
        Verification = new
        {
            ParsedReadback = true,
            CopiedEventsVerified = requestedIds.Length,
            RootInstructionsVerified = requestedRootIndices.Length,
        },
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }), new UTF8Encoding(false));
    Console.WriteLine($"EmevdAddSelectedClosure|Events={requestedIds.Length}|RootInstructions={requestedRootIndices.Length}|Readback=PASS");
    Console.WriteLine($"Report|{reportPath}");
    Console.WriteLine($"Wrote|{outputPath}");
    return 0;
}

static int AddClosure(string providerPath, string targetPath, string eventIdsCsv, string reportPath, string outputPath)
{
    providerPath = Path.GetFullPath(providerPath);
    targetPath = Path.GetFullPath(targetPath);
    reportPath = Path.GetFullPath(reportPath);
    outputPath = Path.GetFullPath(outputPath);
    long[] requestedIds = eventIdsCsv.Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries)
        .Select(long.Parse).Distinct().Order().ToArray();
    if (requestedIds.Length == 0)
        throw new ArgumentException("At least one event ID is required.", nameof(eventIdsCsv));

    EMEVD provider = EMEVD.Read(providerPath);
    EMEVD target = EMEVD.Read(targetPath);
    if (provider.Format != target.Format)
        throw new InvalidDataException($"EMEVD format mismatch: provider={provider.Format}, target={target.Format}");
    if (provider.StringData.Length != 0 && !provider.StringData.SequenceEqual(target.StringData))
        throw new InvalidDataException("Provider/target shared string data differs; closure copy is not safe.");

    EMEVD.Event providerRoot = provider.Events.Single(evt => evt.ID == 0);
    EMEVD.Event targetRoot = target.Events.Single(evt => evt.ID == 0);
    var remainingTargetInstructions = targetRoot.Instructions.Select(InstructionHash)
        .GroupBy(hash => hash, StringComparer.Ordinal)
        .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);
    var providerExclusiveRootInstructions = new List<EMEVD.Instruction>();
    foreach (EMEVD.Instruction instruction in providerRoot.Instructions)
    {
        string hash = InstructionHash(instruction);
        int available = remainingTargetInstructions.GetValueOrDefault(hash);
        if (available > 0)
        {
            remainingTargetInstructions[hash] = available - 1;
            continue;
        }
        providerExclusiveRootInstructions.Add(instruction);
    }
    var requestedIdSet = requestedIds.ToHashSet();
    var exclusiveInitializerIds = new List<long>();
    foreach (EMEVD.Instruction instruction in providerExclusiveRootInstructions)
    {
        if (!TryGetInitializedEventId(instruction, out long initializedEventId) || !requestedIdSet.Contains(initializedEventId))
            throw new InvalidDataException(
                $"Provider has an unrelated or undecodable event-0 instruction outside the requested closure: {JsonSerializer.Serialize(InstructionDescription(instruction))}");
        exclusiveInitializerIds.Add(initializedEventId);
    }

    var copiedEvents = new List<object>();
    var alreadyAppliedEvents = new List<object>();
    foreach (long eventId in requestedIds)
    {
        EMEVD.Event source = provider.Events.Single(evt => evt.ID == eventId);
        EMEVD.Event? existing = target.Events.SingleOrDefault(evt => evt.ID == eventId);
        if (existing is not null)
        {
            if (EventHash(existing) != EventHash(source))
                throw new InvalidDataException($"Target event {eventId} conflicts with the requested provider closure.");
            alreadyAppliedEvents.Add(new
            {
                EventId = eventId,
                Instructions = source.Instructions.Count,
                Parameters = source.Parameters.Count,
                Sha256 = EventHash(source),
            });
        }
        else
        {
            if (!exclusiveInitializerIds.Contains(eventId))
                throw new InvalidDataException($"Provider event {eventId} has no provider-exclusive event-0 initializer instruction.");
            target.Events.Add(source);
            copiedEvents.Add(new
            {
                EventId = eventId,
                Instructions = source.Instructions.Count,
                Parameters = source.Parameters.Count,
                Sha256 = EventHash(source),
            });
        }
    }
    foreach (EMEVD.Instruction instruction in providerExclusiveRootInstructions)
        targetRoot.Instructions.Add(instruction);

    Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
    target.Write(outputPath);
    EMEVD readback = EMEVD.Read(outputPath);
    EMEVD.Event readbackRoot = readback.Events.Single(evt => evt.ID == 0);
    foreach (long eventId in requestedIds)
    {
        EMEVD.Event expected = provider.Events.Single(evt => evt.ID == eventId);
        EMEVD.Event actual = readback.Events.Single(evt => evt.ID == eventId);
        if (EventHash(expected) != EventHash(actual))
            throw new InvalidDataException($"Readback mismatch for copied event {eventId}.");
    }
    foreach (EMEVD.Instruction initializer in providerExclusiveRootInstructions)
    {
        string hash = InstructionHash(initializer);
        int expectedCount = targetRoot.Instructions.Count(instruction => InstructionHash(instruction) == hash);
        int actualCount = readbackRoot.Instructions.Count(instruction => InstructionHash(instruction) == hash);
        if (expectedCount != actualCount)
            throw new InvalidDataException("Readback mismatch for copied event-0 initializer instruction.");
    }

    var report = new
    {
        Schema = "EldenNR.EmevdAddClosure.v1",
        Provider = FileRecord(providerPath, provider),
        Target = FileRecord(targetPath, EMEVD.Read(targetPath)),
        Output = FileRecord(outputPath, readback),
        RequestedEventIds = requestedIds,
        CopiedEvents = copiedEvents,
        AlreadyAppliedEvents = alreadyAppliedEvents,
        CopiedRootInstructions = providerExclusiveRootInstructions.Select(InstructionDescription).ToArray(),
        PreservedTargetEventCount = target.Events.Count - copiedEvents.Count,
        Verification = new { ParsedReadback = true, CopiedEventsVerified = requestedIds.Length, RootInstructionsVerified = providerExclusiveRootInstructions.Count },
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }), new UTF8Encoding(false));
    Console.WriteLine($"EmevdAddClosure|Events={requestedIds.Length}|RootInstructions={providerExclusiveRootInstructions.Count}|Readback=PASS");
    Console.WriteLine($"Report|{reportPath}");
    Console.WriteLine($"Wrote|{outputPath}");
    return 0;
}

static bool TryGetInitializedEventId(EMEVD.Instruction instruction, out long eventId)
{
    eventId = -1;
    if (instruction.Bank != 2000 || instruction.ID != 0 || instruction.ArgData.Length < 8)
        return false;

    eventId = BinaryPrimitives.ReadUInt32LittleEndian(instruction.ArgData.AsSpan(4, 4));
    return true;
}

static string EventHash(EMEVD.Event evt)
{
    string canonical = JsonSerializer.Serialize(new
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
    return Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(canonical)));
}

static List<EventRecord> Records(EMEVD file)
{
    var occurrences = new Dictionary<long, int>();
    var result = new List<EventRecord>();
    foreach (EMEVD.Event evt in file.Events)
    {
        int occurrence = occurrences.GetValueOrDefault(evt.ID);
        occurrences[evt.ID] = occurrence + 1;
        string canonical = JsonSerializer.Serialize(new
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
        result.Add(new EventRecord(new EventKey(evt.ID, occurrence), evt,
            Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(canonical)))));
    }
    return result;
}

static int IndexOf(IReadOnlyList<EMEVD.Event> events, EventKey key)
{
    int occurrence = 0;
    for (int index = 0; index < events.Count; index++)
    {
        if (events[index].ID != key.ID) continue;
        if (occurrence == key.Occurrence) return index;
        occurrence++;
    }
    return -1;
}

static void InsertAddedEvent(List<EMEVD.Event> current, EMEVD.Event sourceEvent, EventKey key,
    IReadOnlyList<EventRecord> providerOrder, IReadOnlyList<EventRecord> originalCurrentOrder)
{
    int sourceIndex = providerOrder.ToList().FindIndex(record => record.Key == key);
    HashSet<EventKey> currentKeys = originalCurrentOrder.Select(record => record.Key).ToHashSet();
    for (int index = sourceIndex + 1; index < providerOrder.Count; index++)
    {
        EventKey next = providerOrder[index].Key;
        if (!currentKeys.Contains(next)) continue;
        int insertionIndex = IndexOf(current, next);
        if (insertionIndex >= 0)
        {
            current.Insert(insertionIndex, sourceEvent);
            return;
        }
    }
    current.Add(sourceEvent);
}

static object FileRecord(string path, EMEVD file) => new
{
    Path = path,
    Length = new FileInfo(path).Length,
    Sha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))),
    Format = file.Format.ToString(),
    EventCount = file.Events.Count,
    StringDataLength = file.StringData.Length,
    StringDataSha256 = Convert.ToHexString(SHA256.HashData(file.StringData)),
    LinkedFileCount = file.LinkedFileOffsets.Count,
};

static object InstructionAudit(EMEVD.Event vanilla, EMEVD.Event mod, EMEVD.Event current)
{
    List<string> baseInstructions = vanilla.Instructions.Select(InstructionHash).ToList();
    List<string> modInstructions = mod.Instructions.Select(InstructionHash).ToList();
    List<string> currentInstructions = current.Instructions.Select(InstructionHash).ToList();
    int commonCount = Math.Min(baseInstructions.Count, Math.Min(modInstructions.Count, currentInstructions.Count));
    var positional = new List<object>();
    for (int index = 0; index < commonCount; index++)
    {
        bool sourceChanged = baseInstructions[index] != modInstructions[index];
        bool currentChanged = baseInstructions[index] != currentInstructions[index];
        if (!sourceChanged && !currentChanged) continue;
        EMEVD.Instruction before = vanilla.Instructions[index];
        EMEVD.Instruction after = mod.Instructions[index];
        EMEVD.Instruction now = current.Instructions[index];
        positional.Add(new
        {
            Index = index,
            SourceChanged = sourceChanged,
            CurrentChanged = currentChanged,
            SameResult = modInstructions[index] == currentInstructions[index],
            Base = InstructionDescription(before),
            Mod = InstructionDescription(after),
            Current = InstructionDescription(now),
        });
    }
    return new
    {
        EventId = vanilla.ID,
        Counts = new { Base = vanilla.Instructions.Count, Mod = mod.Instructions.Count, Current = current.Instructions.Count },
        ParameterCounts = new { Base = vanilla.Parameters.Count, Mod = mod.Parameters.Count, Current = current.Parameters.Count },
        ParameterHashes = new { Base = ParameterHash(vanilla), Mod = ParameterHash(mod), Current = ParameterHash(current) },
        PositionalDifferenceCount = positional.Count,
        PositionalDifferences = positional,
    };
}

static string InstructionHash(EMEVD.Instruction instruction) =>
    Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(JsonSerializer.Serialize(new
    {
        instruction.Bank,
        instruction.ID,
        instruction.Layer,
        ArgData = Convert.ToHexString(instruction.ArgData),
    }))));

static object InstructionDescription(EMEVD.Instruction instruction) => new
{
    instruction.Bank,
    instruction.ID,
    instruction.Layer,
    ArgData = Convert.ToHexString(instruction.ArgData),
};

static string ParameterHash(EMEVD.Event evt) =>
    Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(JsonSerializer.Serialize(evt.Parameters.Select(parameter => new
    {
        parameter.InstructionIndex,
        parameter.TargetStartByte,
        parameter.SourceStartByte,
        parameter.ByteCount,
        parameter.UnkID,
    })))));

record EventKey(long ID, int Occurrence);
record EventRecord(EventKey Key, EMEVD.Event Event, string Sha256);
record EventDelta(long ID, int Occurrence, string Kind, string? BaseSha256, string? ModSha256, string? CurrentSha256,
    string Resolution, int? BaseInstructionCount, int? ModInstructionCount, int? CurrentInstructionCount);
record EventConflict(long ID, int Occurrence, string Kind);
