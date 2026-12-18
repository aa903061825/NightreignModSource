using SoulsFormats;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

static int Usage()
{
    Console.Error.WriteLine("Usage:");
    Console.Error.WriteLine("  TaeMergeTool audit <base.tae> <mod.tae> <current.tae> <report.json>");
    Console.Error.WriteLine("  TaeMergeTool merge <base.tae> <mod.tae> <current.tae> <out.tae> <report.json> [policy.json]");
    Console.Error.WriteLine("  TaeMergeTool normalizeheader <source.tae> <header-template.tae> <out.tae> <report.json>");
    Console.Error.WriteLine("  TaeMergeTool normalizeheaderkeepid <source.tae> <header-template.tae> <out.tae> <report.json>");
    Console.Error.WriteLine("  TaeMergeTool hybridevents <mod.tae> <current.tae> <out.tae> <report.json>");
    Console.Error.WriteLine("  TaeMergeTool selectiveanimations <source.tae> <current.tae> <out.tae> <report.json> <animation-id> [animation-id ...]");
    Console.Error.WriteLine("  TaeMergeTool copyanimations <source.tae> <current.tae> <plan.json> <out.tae> <report.json>");
    Console.Error.WriteLine("  TaeMergeTool subsetanimations <source.tae> <out.tae> <report.json> <animation-id> [animation-id ...]");
    Console.Error.WriteLine("  TaeMergeTool inventory <source.tae> <report.json>");
    Console.Error.WriteLine("  TaeMergeTool relocateid <source.tae> <expected-source-sha256> <expected-source-id> <target-id> <out.tae> <report.json>");
    Console.Error.WriteLine("  TaeMergeTool relocategroup <source.tae> <expected-source-sha256> <expected-source-id> <target-id> <out.tae> <report.json> <old-group> <new-group>");
    Console.Error.WriteLine("  TaeMergeTool relocateeventgroup <source.tae> <expected-source-sha256> <expected-source-id> <target-id> <out.tae> <report.json> <old-group> <new-group>");
    return 2;
}

static string Sha256File(string path)
{
    using FileStream stream = File.OpenRead(path);
    return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
}

static string Sha256Bytes(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();

static void WriteString(BinaryWriter writer, string? value)
{
    if (value is null)
    {
        writer.Write(-1);
        return;
    }
    byte[] bytes = Encoding.UTF8.GetBytes(value);
    writer.Write(bytes.Length);
    writer.Write(bytes);
}

static byte[] CanonicalHeader(TAE tae)
{
    using var stream = new MemoryStream();
    using var writer = new BinaryWriter(stream, Encoding.UTF8, leaveOpen: true);
    writer.Write((int)tae.Format);
    writer.Write(tae.BigEndian);
    writer.Write(tae.ID);
    writer.Write(tae.EventBank);
    writer.Write(tae.Flags.Length);
    writer.Write(tae.Flags);
    WriteString(writer, tae.SkeletonName);
    WriteString(writer, tae.SibName);
    writer.Write(tae.AnimCount2Value.HasValue);
    if (tae.AnimCount2Value.HasValue)
        writer.Write(tae.AnimCount2Value.Value);
    writer.Flush();
    return stream.ToArray();
}

static byte[] TrimTrailingZeroPadding(byte[] bytes)
{
    int length = bytes.Length;
    while (length > 0 && bytes[length - 1] == 0)
        length--;
    return bytes.AsSpan(0, length).ToArray();
}

static byte[] CanonicalAnimation(TAE tae, TAE.Animation animation)
{
    using var stream = new MemoryStream();
    using var writer = new BinaryWriter(stream, Encoding.UTF8, leaveOpen: true);
    writer.Write(animation.ID);
    WriteString(writer, animation.AnimFileName);
    if (animation.MiniHeader is null)
    {
        writer.Write(-1);
    }
    else
    {
        writer.Write((int)animation.MiniHeader.Type);
        writer.Write(animation.MiniHeader.IsNullHeader);
        switch (animation.MiniHeader)
        {
            case TAE.Animation.AnimMiniHeader.Standard standard:
                writer.Write(standard.IsLoopByDefault);
                writer.Write(standard.ImportsHKX);
                writer.Write(standard.AllowDelayLoad);
                writer.Write(standard.ImportHKXSourceAnimID);
                break;
            case TAE.Animation.AnimMiniHeader.ImportOtherAnim import:
                writer.Write(import.ImportFromAnimID);
                writer.Write(import.Unknown);
                break;
            default:
                throw new InvalidDataException($"Unsupported mini-header type on animation {animation.ID}.");
        }
    }

    writer.Write(animation.EventGroups.Count);
    foreach (TAE.EventGroup group in animation.EventGroups)
    {
        writer.Write(group.GroupType);
        writer.Write((long)group.GroupData.DataType);
        writer.Write((ushort)group.GroupData.CutsceneEntityType);
        writer.Write(group.GroupData.CutsceneEntityIDPart1);
        writer.Write(group.GroupData.CutsceneEntityIDPart2);
        writer.Write(group.GroupData.Area);
        writer.Write(group.GroupData.Block);
        int[] members = animation.Events
            .Select((taeEvent, index) => new { taeEvent, index })
            .Where(item => ReferenceEquals(item.taeEvent.Group, group))
            .Select(item => item.index)
            .ToArray();
        writer.Write(members.Length);
        foreach (int member in members)
            writer.Write(member);
    }

    writer.Write(animation.Events.Count);
    foreach (TAE.Event taeEvent in animation.Events)
    {
        writer.Write(taeEvent.Type);
        writer.Write(taeEvent.Unk04);
        writer.Write(BitConverter.SingleToInt32Bits(taeEvent.StartTime));
        writer.Write(BitConverter.SingleToInt32Bits(taeEvent.EndTime));
        int groupIndex = taeEvent.Group is null
            ? -1
            : animation.EventGroups.FindIndex(group => ReferenceEquals(group, taeEvent.Group));
        if (taeEvent.Group is not null && groupIndex < 0)
            throw new InvalidDataException($"Animation {animation.ID} has an event referencing an unlisted event group.");
        writer.Write(groupIndex);
        byte[] parameters = TrimTrailingZeroPadding(taeEvent.GetParameterBytes(tae.BigEndian));
        writer.Write(parameters.Length);
        writer.Write(parameters);
    }
    writer.Flush();
    return stream.ToArray();
}

static string AnimationFingerprint(TAE tae, TAE.Animation animation) => Sha256Bytes(CanonicalAnimation(tae, animation));

static int NormalizeHeader(string sourcePath, string templatePath, string outputPath, string reportPath, bool preserveSourceId = false)
{
    string sourceFull = Path.GetFullPath(sourcePath);
    string templateFull = Path.GetFullPath(templatePath);
    string outputFull = Path.GetFullPath(outputPath);
    string reportFull = Path.GetFullPath(reportPath);
    TAE source = TAE.Read(sourceFull);
    TAE template = TAE.Read(templateFull);
    string sourceHeader = Sha256Bytes(CanonicalHeader(source));
    string templateHeader = Sha256Bytes(CanonicalHeader(template));
    Dictionary<(long Id, int Occurrence), string> expectedAnimations = AnimationMap(source)
        .ToDictionary(pair => pair.Key, pair => AnimationFingerprint(source, pair.Value));

    int sourceId = source.ID;
    source.Format = template.Format;
    source.BigEndian = template.BigEndian;
    source.ID = preserveSourceId ? sourceId : template.ID;
    source.EventBank = template.EventBank;
    source.Flags = template.Flags.ToArray();
    source.SkeletonName = template.SkeletonName;
    source.SibName = template.SibName;
    source.AnimCount2Value = template.AnimCount2Value;

    string expectedOutputHeader = Sha256Bytes(CanonicalHeader(source));
    Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
    source.Write(outputFull);
    TAE verified = TAE.Read(outputFull);
    string outputHeader = Sha256Bytes(CanonicalHeader(verified));
    if (outputHeader != expectedOutputHeader)
        throw new InvalidDataException("Normalized TAE header does not match the expected projected header.");
    Dictionary<(long Id, int Occurrence), TAE.Animation> verifiedAnimations = AnimationMap(verified);
    if (verifiedAnimations.Count != expectedAnimations.Count)
        throw new InvalidDataException("Normalized TAE animation count changed.");
    foreach (KeyValuePair<(long Id, int Occurrence), string> pair in expectedAnimations)
    {
        if (!verifiedAnimations.TryGetValue(pair.Key, out TAE.Animation? animation)
            || AnimationFingerprint(verified, animation) != pair.Value)
            throw new InvalidDataException($"Normalized TAE animation {pair.Key.Id} occurrence {pair.Key.Occurrence} changed semantically.");
    }

    var report = new
    {
        Schema = "EldenNR.TaeMergeTool.NormalizeHeader.v1",
        Source = new { Path = sourceFull, Sha256 = Sha256File(sourceFull), HeaderFingerprint = sourceHeader, Animations = expectedAnimations.Count },
        HeaderTemplate = new { Path = templateFull, Sha256 = Sha256File(templateFull), HeaderFingerprint = templateHeader },
        Output = new { Path = outputFull, Sha256 = Sha256File(outputFull), HeaderFingerprint = outputHeader, Animations = verifiedAnimations.Count },
        HeaderMatchesTemplate = !preserveSourceId,
        PreservedSourceId = preserveSourceId,
        SourceAnimationsSemanticallyPreserved = true,
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
    File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"TaeNormalizeHeader|Animations={verifiedAnimations.Count}|HeaderMatch=PASS|SemanticReadback=PASS");
    Console.WriteLine($"Report|{reportFull}");
    return 0;
}

static byte[] CanonicalEvent(TAE tae, TAE.Animation animation, TAE.Event taeEvent)
{
    using var stream = new MemoryStream();
    using var writer = new BinaryWriter(stream, Encoding.UTF8, leaveOpen: true);
    writer.Write(taeEvent.Type);
    writer.Write(taeEvent.Unk04);
    writer.Write(BitConverter.SingleToInt32Bits(taeEvent.StartTime));
    writer.Write(BitConverter.SingleToInt32Bits(taeEvent.EndTime));
    int groupIndex = taeEvent.Group is null
        ? -1
        : animation.EventGroups.FindIndex(group => ReferenceEquals(group, taeEvent.Group));
    if (taeEvent.Group is not null && groupIndex < 0)
        throw new InvalidDataException($"Animation {animation.ID} has an event referencing an unlisted event group.");
    writer.Write(groupIndex);
    byte[] parameters = TrimTrailingZeroPadding(taeEvent.GetParameterBytes(tae.BigEndian));
    writer.Write(parameters.Length);
    writer.Write(parameters);
    writer.Flush();
    return stream.ToArray();
}

static List<Dictionary<string, object?>> EventDetails(TAE tae, TAE.Animation animation)
{
    var result = new List<Dictionary<string, object?>>(animation.Events.Count);
    for (int index = 0; index < animation.Events.Count; index++)
    {
        TAE.Event taeEvent = animation.Events[index];
        int groupIndex = taeEvent.Group is null
            ? -1
            : animation.EventGroups.FindIndex(group => ReferenceEquals(group, taeEvent.Group));
        byte[] rawParameters = taeEvent.GetParameterBytes(tae.BigEndian);
        byte[] semanticParameters = TrimTrailingZeroPadding(rawParameters);
        result.Add(new Dictionary<string, object?>
        {
            ["Index"] = index,
            ["Fingerprint"] = Sha256Bytes(CanonicalEvent(tae, animation, taeEvent)),
            ["Type"] = taeEvent.Type,
            ["Unk04"] = taeEvent.Unk04,
            ["StartTime"] = taeEvent.StartTime,
            ["EndTime"] = taeEvent.EndTime,
            ["StartTimeBits"] = BitConverter.SingleToInt32Bits(taeEvent.StartTime),
            ["EndTimeBits"] = BitConverter.SingleToInt32Bits(taeEvent.EndTime),
            ["GroupIndex"] = groupIndex,
            ["ParametersHex"] = Convert.ToHexString(semanticParameters).ToLowerInvariant(),
            ["RawParameterLength"] = rawParameters.Length
        });
    }
    return result;
}

static object EventDelta(TAE baseTae, TAE.Animation baseAnimation, TAE sideTae, TAE.Animation sideAnimation)
{
    List<Dictionary<string, object?>> baseEvents = EventDetails(baseTae, baseAnimation);
    List<Dictionary<string, object?>> sideEvents = EventDetails(sideTae, sideAnimation);
    var available = new Dictionary<string, Queue<int>>(StringComparer.Ordinal);
    for (int index = 0; index < baseEvents.Count; index++)
    {
        string fingerprint = (string)baseEvents[index]["Fingerprint"]!;
        if (!available.TryGetValue(fingerprint, out Queue<int>? queue))
        {
            queue = new Queue<int>();
            available.Add(fingerprint, queue);
        }
        queue.Enqueue(index);
    }
    var matchedBase = new bool[baseEvents.Count];
    var added = new List<Dictionary<string, object?>>();
    foreach (Dictionary<string, object?> sideEvent in sideEvents)
    {
        string fingerprint = (string)sideEvent["Fingerprint"]!;
        if (available.TryGetValue(fingerprint, out Queue<int>? queue) && queue.Count > 0)
            matchedBase[queue.Dequeue()] = true;
        else
            added.Add(sideEvent);
    }
    Dictionary<string, object?>[] removed = baseEvents
        .Where((_, index) => !matchedBase[index])
        .ToArray();
    return new { Added = added, Removed = removed };
}

static object AnimationDetail(TAE tae, TAE.Animation animation)
{
    object? miniHeader = animation.MiniHeader switch
    {
        TAE.Animation.AnimMiniHeader.Standard standard => new
        {
            Type = standard.Type.ToString(),
            standard.IsNullHeader,
            standard.IsLoopByDefault,
            standard.ImportsHKX,
            standard.AllowDelayLoad,
            standard.ImportHKXSourceAnimID
        },
        TAE.Animation.AnimMiniHeader.ImportOtherAnim import => new
        {
            Type = import.Type.ToString(),
            import.IsNullHeader,
            import.ImportFromAnimID,
            import.Unknown
        },
        null => null,
        _ => new { Type = animation.MiniHeader.Type.ToString(), animation.MiniHeader.IsNullHeader }
    };
    object[] groups = animation.EventGroups.Select((group, index) => (object)new
    {
        Index = index,
        group.GroupType,
        DataType = (long)group.GroupData.DataType,
        CutsceneEntityType = (ushort)group.GroupData.CutsceneEntityType,
        group.GroupData.CutsceneEntityIDPart1,
        group.GroupData.CutsceneEntityIDPart2,
        group.GroupData.Area,
        group.GroupData.Block
    }).ToArray();
    return new
    {
        animation.ID,
        animation.AnimFileName,
        MiniHeader = miniHeader,
        EventGroups = groups,
        Events = EventDetails(tae, animation)
    };
}

static Dictionary<(long Id, int Occurrence), TAE.Animation> AnimationMap(TAE tae)
{
    var map = new Dictionary<(long Id, int Occurrence), TAE.Animation>();
    var occurrences = new Dictionary<long, int>();
    foreach (TAE.Animation animation in tae.Animations)
    {
        int occurrence = occurrences.TryGetValue(animation.ID, out int count) ? count : 0;
        occurrences[animation.ID] = occurrence + 1;
        map.Add((animation.ID, occurrence), animation);
    }
    return map;
}

static object[] DuplicateAnimationIds(TAE tae) => tae.Animations
    .GroupBy(animation => animation.ID)
    .Where(group => group.Count() > 1)
    .OrderBy(group => group.Key)
    .Select(group => (object)new { AnimationId = group.Key, Count = group.Count() })
    .ToArray();

static TAE.Animation CloneAnimation(TAE sourceTae, TAE.Animation source)
{
    TAE.Animation.AnimMiniHeader? header = source.MiniHeader?.GetClone();
    if (header is not null && source.MiniHeader is not null)
        header.IsNullHeader = source.MiniHeader.IsNullHeader;
    var clone = new TAE.Animation(source.ID, header!, source.AnimFileName)
    {
        EventGroups = source.EventGroups.Select(group => group.GetClone()).ToList(),
        Events = new List<TAE.Event>(source.Events.Count)
    };
    foreach (TAE.Event sourceEvent in source.Events)
    {
        var clonedEvent = new TAE.Event(
            sourceEvent.StartTime,
            sourceEvent.EndTime,
            sourceEvent.Type,
            sourceEvent.Unk04,
            sourceEvent.GetParameterBytes(sourceTae.BigEndian).ToArray(),
            sourceTae.BigEndian);
        if (sourceEvent.Group is not null)
        {
            int groupIndex = source.EventGroups.FindIndex(group => ReferenceEquals(group, sourceEvent.Group));
            if (groupIndex < 0)
                throw new InvalidDataException($"Animation {source.ID} has an event referencing an unlisted event group.");
            clonedEvent.Group = clone.EventGroups[groupIndex];
        }
        clone.Events.Add(clonedEvent);
    }
    return clone;
}

static (
    string DefaultChoice,
    Dictionary<(long Id, int Occurrence), string> ExactRules,
    Dictionary<long, string> IdRules,
    object? Provenance) LoadPolicy(string? policyPath)
{
    if (policyPath is null)
        return ("Block", new Dictionary<(long Id, int Occurrence), string>(), new Dictionary<long, string>(), null);
    string full = Path.GetFullPath(policyPath);
    using JsonDocument document = JsonDocument.Parse(File.ReadAllText(full));
    JsonElement root = document.RootElement;
    string defaultChoice = root.TryGetProperty("DefaultConflict", out JsonElement defaultElement)
        ? defaultElement.GetString() ?? "Block"
        : "Block";
    ValidateChoice(defaultChoice, "DefaultConflict");
    var exactRules = new Dictionary<(long Id, int Occurrence), string>();
    var idRules = new Dictionary<long, string>();
    if (root.TryGetProperty("Rules", out JsonElement rulesElement))
    {
        foreach (JsonElement rule in rulesElement.EnumerateArray())
        {
            long id = rule.GetProperty("AnimationId").GetInt64();
            string choice = rule.GetProperty("Choice").GetString()
                ?? throw new InvalidDataException($"Policy choice is null for animation {id}.");
            ValidateChoice(choice, $"AnimationId {id}");
            if (rule.TryGetProperty("Occurrence", out JsonElement occurrenceElement))
            {
                int occurrence = occurrenceElement.GetInt32();
                if (occurrence < 0)
                    throw new InvalidDataException($"Policy occurrence must be nonnegative for animation {id}.");
                if (!exactRules.TryAdd((id, occurrence), choice))
                    throw new InvalidDataException($"Policy contains duplicate AnimationId/Occurrence {id}/{occurrence}.");
            }
            else if (!idRules.TryAdd(id, choice))
            {
                throw new InvalidDataException($"Policy contains duplicate AnimationId {id}.");
            }
        }
    }
    return (defaultChoice, exactRules, idRules, new { Path = full, Sha256 = Sha256File(full) });
}

static void ValidateChoice(string choice, string label)
{
    if (!new[] { "Current", "Mod", "Block" }.Contains(choice, StringComparer.OrdinalIgnoreCase))
        throw new InvalidDataException($"Unsupported choice '{choice}' for {label}; expected Current, Mod, or Block.");
}

static string ResolveChoice(
    (long Id, int Occurrence) key,
    string defaultChoice,
    Dictionary<(long Id, int Occurrence), string> exactRules,
    Dictionary<long, string> idRules)
{
    if (exactRules.TryGetValue(key, out string? exactChoice))
        return exactChoice;
    return idRules.TryGetValue(key.Id, out string? idChoice) ? idChoice : defaultChoice;
}

static Dictionary<string, object?> Operation(
    string kind,
    long id,
    int occurrence,
    string? baseHash,
    string? modHash,
    string? currentHash,
    string? outputHash,
    string? choice = null)
{
    return new Dictionary<string, object?>
    {
        ["Kind"] = kind,
        ["AnimationId"] = id,
        ["AnimationOccurrence"] = occurrence,
        ["BaseFingerprint"] = baseHash,
        ["ModFingerprint"] = modHash,
        ["CurrentFingerprint"] = currentHash,
        ["OutputFingerprint"] = outputHash,
        ["Choice"] = choice
    };
}

static int Run(
    string basePath,
    string modPath,
    string currentPath,
    string? outputPath,
    string reportPath,
    string? policyPath)
{
    string baseFull = Path.GetFullPath(basePath);
    string modFull = Path.GetFullPath(modPath);
    string currentFull = Path.GetFullPath(currentPath);
    string? outputFull = outputPath is null ? null : Path.GetFullPath(outputPath);
    string reportFull = Path.GetFullPath(reportPath);
    foreach (string input in new[] { baseFull, modFull, currentFull })
        if (!File.Exists(input))
            throw new FileNotFoundException($"TAE input does not exist: {input}");
    if (outputFull is not null && new[] { baseFull, modFull, currentFull }.Contains(outputFull, StringComparer.OrdinalIgnoreCase))
        throw new InvalidDataException("Output path must differ from every input path.");

    TAE baseTae = TAE.Read(baseFull);
    TAE modTae = TAE.Read(modFull);
    TAE currentTae = TAE.Read(currentFull);
    if (baseTae.Format != modTae.Format || baseTae.Format != currentTae.Format
        || baseTae.BigEndian != modTae.BigEndian || baseTae.BigEndian != currentTae.BigEndian
        || baseTae.ID != modTae.ID || baseTae.ID != currentTae.ID)
    {
        throw new InvalidDataException("TAE format, endian, and ID must match across base/mod/current.");
    }

    string baseHeader = Sha256Bytes(CanonicalHeader(baseTae));
    string modHeader = Sha256Bytes(CanonicalHeader(modTae));
    string currentHeader = Sha256Bytes(CanonicalHeader(currentTae));
    bool blockedHeaderChange = modHeader != baseHeader && modHeader != currentHeader;
    var (defaultChoice, exactRules, idRules, policyProvenance) = LoadPolicy(policyPath);
    Dictionary<(long Id, int Occurrence), TAE.Animation> baseMap = AnimationMap(baseTae);
    Dictionary<(long Id, int Occurrence), TAE.Animation> modMap = AnimationMap(modTae);
    Dictionary<(long Id, int Occurrence), TAE.Animation> currentMap = AnimationMap(currentTae);
    var outputMap = new Dictionary<(long Id, int Occurrence), TAE.Animation>(currentMap);
    var operations = new List<Dictionary<string, object?>>();
    var conflicts = new List<Dictionary<string, object?>>();

    string Fingerprint(TAE tae, TAE.Animation animation) => AnimationFingerprint(tae, animation);
    foreach (KeyValuePair<(long Id, int Occurrence), TAE.Animation> pair in modMap
        .OrderBy(pair => pair.Key.Id)
        .ThenBy(pair => pair.Key.Occurrence))
    {
        (long Id, int Occurrence) key = pair.Key;
        long id = key.Id;
        int occurrence = key.Occurrence;
        TAE.Animation modAnimation = pair.Value;
        bool hasBase = baseMap.TryGetValue(key, out TAE.Animation? baseAnimation);
        bool hasCurrent = currentMap.TryGetValue(key, out TAE.Animation? currentAnimation);
        string modFingerprint = Fingerprint(modTae, modAnimation);
        string? baseFingerprint = hasBase ? Fingerprint(baseTae, baseAnimation!) : null;
        string? currentFingerprint = hasCurrent ? Fingerprint(currentTae, currentAnimation!) : null;

        if (hasBase && modFingerprint == baseFingerprint)
            continue;

        if (!hasBase && !hasCurrent)
        {
            outputMap[key] = CloneAnimation(modTae, modAnimation);
            operations.Add(Operation("AddedFromMod", id, occurrence, null, modFingerprint, null, modFingerprint, "Mod"));
            continue;
        }
        if (hasCurrent && modFingerprint == currentFingerprint)
        {
            operations.Add(Operation(hasBase ? "ChangedAlreadyPresent" : "AddedAlreadyPresent", id, occurrence, baseFingerprint, modFingerprint, currentFingerprint, currentFingerprint, "Current"));
            continue;
        }
        if (hasBase && hasCurrent && currentFingerprint == baseFingerprint)
        {
            outputMap[key] = CloneAnimation(modTae, modAnimation);
            operations.Add(Operation("ChangedFromMod", id, occurrence, baseFingerprint, modFingerprint, currentFingerprint, modFingerprint, "Mod"));
            continue;
        }

        string choice = ResolveChoice(key, defaultChoice, exactRules, idRules);
        if (choice.Equals("Mod", StringComparison.OrdinalIgnoreCase))
        {
            outputMap[key] = CloneAnimation(modTae, modAnimation);
            operations.Add(Operation(hasBase ? "ChangedConflictResolved" : "AddedConflictResolved", id, occurrence, baseFingerprint, modFingerprint, currentFingerprint, modFingerprint, "Mod"));
        }
        else if (choice.Equals("Current", StringComparison.OrdinalIgnoreCase))
        {
            operations.Add(Operation(hasBase ? "ChangedConflictResolved" : "AddedConflictResolved", id, occurrence, baseFingerprint, modFingerprint, currentFingerprint, currentFingerprint, "Current"));
        }
        else
        {
            Dictionary<string, object?> conflict = Operation(
                hasBase ? "ChangedAnimationCollision" : "AddedAnimationCollision",
                id,
                occurrence,
                baseFingerprint,
                modFingerprint,
                currentFingerprint,
                null,
                "Block");
            conflict["BaseDetail"] = hasBase ? AnimationDetail(baseTae, baseAnimation!) : null;
            conflict["ModDetail"] = AnimationDetail(modTae, modAnimation);
            conflict["CurrentDetail"] = hasCurrent ? AnimationDetail(currentTae, currentAnimation!) : null;
            conflict["ModEventDeltaFromBase"] = hasBase ? EventDelta(baseTae, baseAnimation!, modTae, modAnimation) : null;
            conflict["CurrentEventDeltaFromBase"] = hasBase && hasCurrent
                ? EventDelta(baseTae, baseAnimation!, currentTae, currentAnimation!)
                : null;
            conflicts.Add(conflict);
        }
    }

    object[] modMissingPreserved = baseMap.Keys
        .Where(key => !modMap.ContainsKey(key) && currentMap.ContainsKey(key))
        .OrderBy(key => key.Id)
        .ThenBy(key => key.Occurrence)
        .Select(key => (object)new { AnimationId = key.Id, AnimationOccurrence = key.Occurrence })
        .ToArray();
    int outputInversions = 0;
    object? outputProvenance = null;
    if (outputFull is not null && !blockedHeaderChange && conflicts.Count == 0)
    {
        currentTae.Animations = outputMap
            .OrderBy(pair => pair.Key.Id)
            .ThenBy(pair => pair.Key.Occurrence)
            .Select(pair => pair.Value)
            .ToList();
        Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
        currentTae.Write(outputFull);

        TAE verified = TAE.Read(outputFull);
        Dictionary<(long Id, int Occurrence), TAE.Animation> verifiedMap = AnimationMap(verified);
        outputInversions = verified.Animations.Zip(verified.Animations.Skip(1), (left, right) => left.ID > right.ID ? 1 : 0).Sum();
        if (Sha256Bytes(CanonicalHeader(verified)) != currentHeader || outputInversions != 0 || verifiedMap.Count != outputMap.Count)
            throw new InvalidDataException("Output TAE header/count/order verification failed.");
        foreach (KeyValuePair<(long Id, int Occurrence), TAE.Animation> pair in outputMap)
        {
            (long Id, int Occurrence) key = pair.Key;
            TAE.Animation expected = pair.Value;
            if (!verifiedMap.TryGetValue(key, out TAE.Animation? actual))
                throw new InvalidDataException($"Output TAE is missing animation {key.Id} occurrence {key.Occurrence}.");
            string expectedFingerprint = Fingerprint(currentTae, expected);
            string actualFingerprint = Fingerprint(verified, actual);
            if (expectedFingerprint != actualFingerprint)
                throw new InvalidDataException($"Output animation {key.Id} occurrence {key.Occurrence} semantic fingerprint mismatch.");
        }
        outputProvenance = new
        {
            Path = outputFull,
            Sha256 = Sha256File(outputFull),
            Animations = verifiedMap.Count,
            AnimationIdInversions = outputInversions,
            HeaderFingerprint = Sha256Bytes(CanonicalHeader(verified))
        };
    }

    var report = new Dictionary<string, object?>
    {
        ["Schema"] = "EldenNR.TaeMergeTool.ThreeWayUnion.v2",
        ["Mode"] = outputFull is null ? "Audit" : "Merge",
        ["Base"] = new { Path = baseFull, Sha256 = Sha256File(baseFull), HeaderFingerprint = baseHeader, Animations = baseMap.Count, DuplicateAnimationIds = DuplicateAnimationIds(baseTae) },
        ["Mod"] = new { Path = modFull, Sha256 = Sha256File(modFull), HeaderFingerprint = modHeader, Animations = modMap.Count, DuplicateAnimationIds = DuplicateAnimationIds(modTae) },
        ["Current"] = new { Path = currentFull, Sha256 = Sha256File(currentFull), HeaderFingerprint = currentHeader, Animations = currentMap.Count, DuplicateAnimationIds = DuplicateAnimationIds(currentTae) },
        ["Policy"] = policyProvenance,
        ["Output"] = outputProvenance ?? (outputFull is null ? null : new { Path = outputFull }),
        ["HeaderChangeBlocked"] = blockedHeaderChange,
        ["DefaultConflict"] = defaultChoice,
        ["Operations"] = operations,
        ["Conflicts"] = conflicts,
        ["ModMissingBaseAnimationsPreserved"] = modMissingPreserved,
        ["Totals"] = new
        {
            ModSemanticChanges = operations.Count + conflicts.Count,
            AppliedOrAlreadyPresent = operations.Count,
            Conflicts = conflicts.Count,
            ModMissingPreserved = modMissingPreserved.Length,
            OutputAnimations = outputMap.Count,
            OutputAnimationIdInversions = outputInversions
        }
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
    File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"TaeThreeWay|Mode={(outputFull is null ? "Audit" : "Merge")}|Changes={operations.Count + conflicts.Count}|Conflicts={conflicts.Count}|ModMissingPreserved={modMissingPreserved.Length}|HeaderBlocked={blockedHeaderChange}");
    Console.WriteLine($"Report|{reportFull}");
    if (blockedHeaderChange || conflicts.Count != 0)
        return 3;
    return 0;
}

static int HybridEvents(string modPath, string currentPath, string outputPath, string reportPath)
{
    string modFull = Path.GetFullPath(modPath);
    string currentFull = Path.GetFullPath(currentPath);
    string outputFull = Path.GetFullPath(outputPath);
    string reportFull = Path.GetFullPath(reportPath);
    if (new[] { modFull, currentFull }.Contains(outputFull, StringComparer.OrdinalIgnoreCase))
        throw new InvalidDataException("Output path must differ from both inputs.");

    TAE mod = TAE.Read(modFull);
    TAE current = TAE.Read(currentFull);
    if (mod.Format != current.Format || mod.BigEndian != current.BigEndian || mod.ID != current.ID)
        throw new InvalidDataException("TAE format, endian, and ID must match for event hybridization.");

    Dictionary<(long Id, int Occurrence), TAE.Animation> modMap = AnimationMap(mod);
    Dictionary<(long Id, int Occurrence), TAE.Animation> currentMap = AnimationMap(current);
    var outputMap = currentMap.ToDictionary(pair => pair.Key, pair => CloneAnimation(current, pair.Value));
    var hybrids = new List<object>();
    foreach (KeyValuePair<(long Id, int Occurrence), TAE.Animation> pair in modMap
        .Where(pair => currentMap.ContainsKey(pair.Key))
        .OrderBy(pair => pair.Key.Id)
        .ThenBy(pair => pair.Key.Occurrence))
    {
        TAE.Animation targetMotion = currentMap[pair.Key];
        TAE.Animation hybrid = CloneAnimation(mod, pair.Value);
        hybrid.AnimFileName = targetMotion.AnimFileName;
        hybrid.MiniHeader = targetMotion.MiniHeader.GetClone();
        hybrid.MiniHeader.IsNullHeader = targetMotion.MiniHeader.IsNullHeader;
        outputMap[pair.Key] = hybrid;
        hybrids.Add(new
        {
            AnimationId = pair.Key.Id,
            AnimationOccurrence = pair.Key.Occurrence,
            MotionSource = new { targetMotion.AnimFileName, MiniHeader = targetMotion.MiniHeader.Type.ToString() },
            EventSourceFingerprint = AnimationFingerprint(mod, pair.Value),
            HybridFingerprint = AnimationFingerprint(current, hybrid)
        });
    }
    if (hybrids.Count == 0)
        throw new InvalidDataException("No matching animation IDs were available for event hybridization.");

    current.Animations = outputMap
        .OrderBy(pair => pair.Key.Id)
        .ThenBy(pair => pair.Key.Occurrence)
        .Select(pair => pair.Value)
        .ToList();
    Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
    current.Write(outputFull);

    TAE verified = TAE.Read(outputFull);
    Dictionary<(long Id, int Occurrence), TAE.Animation> verifiedMap = AnimationMap(verified);
    int inversions = verified.Animations.Zip(verified.Animations.Skip(1), (left, right) => left.ID > right.ID ? 1 : 0).Sum();
    if (Sha256Bytes(CanonicalHeader(verified)) != Sha256Bytes(CanonicalHeader(current))
        || inversions != 0
        || verifiedMap.Count != outputMap.Count)
        throw new InvalidDataException("Hybrid TAE header/count/order verification failed.");
    foreach (KeyValuePair<(long Id, int Occurrence), TAE.Animation> pair in outputMap)
    {
        if (!verifiedMap.TryGetValue(pair.Key, out TAE.Animation? actual)
            || AnimationFingerprint(current, pair.Value) != AnimationFingerprint(verified, actual))
            throw new InvalidDataException($"Hybrid animation {pair.Key.Id} occurrence {pair.Key.Occurrence} failed semantic readback.");
    }

    var report = new
    {
        Schema = "EldenNR.TaeMergeTool.HybridEvents.v1",
        ModEvents = new { Path = modFull, Sha256 = Sha256File(modFull), Animations = modMap.Count },
        CurrentMotion = new { Path = currentFull, Sha256 = Sha256File(currentFull), Animations = currentMap.Count },
        Output = new { Path = outputFull, Sha256 = Sha256File(outputFull), Animations = verifiedMap.Count, AnimationIdInversions = inversions },
        Hybrids = hybrids,
        ModOnlyAnimationsExcluded = modMap.Keys.Count(key => !currentMap.ContainsKey(key)),
        CurrentOnlyAnimationsPreserved = currentMap.Keys.Count(key => !modMap.ContainsKey(key)),
        StaticStatus = "STATIC_PASS"
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
    File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"TaeHybridEvents|Hybridized={hybrids.Count}|ModOnlyExcluded={report.ModOnlyAnimationsExcluded}|CurrentOnlyPreserved={report.CurrentOnlyAnimationsPreserved}|Inversions={inversions}|Readback=PASS");
    Console.WriteLine($"Report|{reportFull}");
    return 0;
}

static int SelectiveAnimations(
    string sourcePath,
    string currentPath,
    string outputPath,
    string reportPath,
    IEnumerable<long> requestedAnimationIds)
{
    string sourceFull = Path.GetFullPath(sourcePath);
    string currentFull = Path.GetFullPath(currentPath);
    string outputFull = Path.GetFullPath(outputPath);
    string reportFull = Path.GetFullPath(reportPath);
    if (new[] { sourceFull, currentFull }.Contains(outputFull, StringComparer.OrdinalIgnoreCase))
        throw new InvalidDataException("Output path must differ from both inputs.");

    long[] requested = requestedAnimationIds.Distinct().Order().ToArray();
    if (requested.Length == 0)
        throw new InvalidDataException("At least one animation ID must be requested.");

    TAE source = TAE.Read(sourceFull);
    TAE current = TAE.Read(currentFull);
    if (source.Format != current.Format || source.BigEndian != current.BigEndian || source.ID != current.ID)
        throw new InvalidDataException("TAE format, endian, and ID must match for selective animation transfer.");

    Dictionary<(long Id, int Occurrence), TAE.Animation> sourceMap = AnimationMap(source);
    Dictionary<(long Id, int Occurrence), TAE.Animation> currentMap = AnimationMap(current);
    long[] missingSourceIds = requested
        .Where(id => !sourceMap.Keys.Any(key => key.Id == id))
        .ToArray();
    if (missingSourceIds.Length != 0)
        throw new InvalidDataException($"Source TAE is missing requested animation IDs: {string.Join(", ", missingSourceIds)}.");

    var requestedSet = requested.ToHashSet();
    var outputMap = currentMap
        .Where(pair => !requestedSet.Contains(pair.Key.Id))
        .ToDictionary(pair => pair.Key, pair => CloneAnimation(current, pair.Value));
    var transfers = new List<object>();
    foreach (KeyValuePair<(long Id, int Occurrence), TAE.Animation> pair in sourceMap
        .Where(pair => requestedSet.Contains(pair.Key.Id))
        .OrderBy(pair => pair.Key.Id)
        .ThenBy(pair => pair.Key.Occurrence))
    {
        currentMap.TryGetValue(pair.Key, out TAE.Animation? before);
        TAE.Animation transferred = CloneAnimation(source, pair.Value);
        outputMap[pair.Key] = transferred;
        transfers.Add(new
        {
            AnimationId = pair.Key.Id,
            AnimationOccurrence = pair.Key.Occurrence,
            Kind = before is null ? "AddedFromSource" : "ReplacedFromSource",
            BeforeFingerprint = before is null ? null : AnimationFingerprint(current, before),
            SourceFingerprint = AnimationFingerprint(source, pair.Value),
            SourceAnimationFileName = pair.Value.AnimFileName,
            SourceMiniHeader = pair.Value.MiniHeader.Type.ToString()
        });
    }

    current.Animations = outputMap
        .OrderBy(pair => pair.Key.Id)
        .ThenBy(pair => pair.Key.Occurrence)
        .Select(pair => pair.Value)
        .ToList();
    Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
    current.Write(outputFull);

    TAE verified = TAE.Read(outputFull);
    Dictionary<(long Id, int Occurrence), TAE.Animation> verifiedMap = AnimationMap(verified);
    int inversions = verified.Animations.Zip(verified.Animations.Skip(1), (left, right) => left.ID > right.ID ? 1 : 0).Sum();
    var readbackErrors = new List<object>();
    foreach (KeyValuePair<(long Id, int Occurrence), TAE.Animation> pair in outputMap)
    {
        if (!verifiedMap.TryGetValue(pair.Key, out TAE.Animation? actual))
        {
            readbackErrors.Add(new { Kind = "MissingAnimation", AnimationId = pair.Key.Id, AnimationOccurrence = pair.Key.Occurrence });
            continue;
        }
        string expectedFingerprint = AnimationFingerprint(current, pair.Value);
        string actualFingerprint = AnimationFingerprint(verified, actual);
        if (!expectedFingerprint.Equals(actualFingerprint, StringComparison.Ordinal))
            readbackErrors.Add(new { Kind = "FingerprintMismatch", AnimationId = pair.Key.Id, AnimationOccurrence = pair.Key.Occurrence, Expected = expectedFingerprint, Actual = actualFingerprint });
    }
    if (Sha256Bytes(CanonicalHeader(verified)) != Sha256Bytes(CanonicalHeader(current))
        || inversions != 0
        || verifiedMap.Count != outputMap.Count
        || readbackErrors.Count != 0)
        throw new InvalidDataException($"Selective animation readback failed: animations={verifiedMap.Count}/{outputMap.Count}, inversions={inversions}, errors={readbackErrors.Count}.");

    var report = new
    {
        Schema = "EldenNR.TaeMergeTool.SelectiveAnimations.v1",
        Source = new { Path = sourceFull, Sha256 = Sha256File(sourceFull), EventBank = source.EventBank, Animations = sourceMap.Count },
        Current = new { Path = currentFull, Sha256 = Sha256File(currentFull), EventBank = current.EventBank, Animations = currentMap.Count },
        RequestedAnimationIds = requested,
        Transfers = transfers,
        CurrentOnlyAnimationsPreserved = currentMap.Keys.Count(key => !requestedSet.Contains(key.Id)),
        Output = new { Path = outputFull, Sha256 = Sha256File(outputFull), EventBank = verified.EventBank, Animations = verifiedMap.Count, AnimationIdInversions = inversions },
        ReadbackErrors = readbackErrors,
        StaticStatus = "STATIC_PASS"
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
    File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"TaeSelectiveAnimations|Transferred={transfers.Count}|Preserved={report.CurrentOnlyAnimationsPreserved}|Inversions={inversions}|Readback=PASS");
    Console.WriteLine($"Report|{reportFull}");
    return 0;
}

static int SubsetAnimations(
    string sourcePath,
    string outputPath,
    string reportPath,
    IEnumerable<long> requestedAnimationIds)
{
    string sourceFull = Path.GetFullPath(sourcePath);
    string outputFull = Path.GetFullPath(outputPath);
    string reportFull = Path.GetFullPath(reportPath);
    if (sourceFull.Equals(outputFull, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException("Output path must differ from the source.");

    long[] requested = requestedAnimationIds.Distinct().Order().ToArray();
    if (requested.Length == 0)
        throw new InvalidDataException("At least one animation ID must be requested.");

    TAE source = TAE.Read(sourceFull);
    Dictionary<(long Id, int Occurrence), TAE.Animation> sourceMap = AnimationMap(source);
    long[] missingSourceIds = requested
        .Where(id => !sourceMap.Keys.Any(key => key.Id == id))
        .ToArray();
    if (missingSourceIds.Length != 0)
        throw new InvalidDataException($"Source TAE is missing requested animation IDs: {string.Join(", ", missingSourceIds)}.");

    var requestedSet = requested.ToHashSet();
    Dictionary<(long Id, int Occurrence), TAE.Animation> outputMap = sourceMap
        .Where(pair => requestedSet.Contains(pair.Key.Id))
        .ToDictionary(pair => pair.Key, pair => CloneAnimation(source, pair.Value));
    source.Animations = outputMap
        .OrderBy(pair => pair.Key.Id)
        .ThenBy(pair => pair.Key.Occurrence)
        .Select(pair => pair.Value)
        .ToList();
    Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
    source.Write(outputFull);

    TAE verified = TAE.Read(outputFull);
    Dictionary<(long Id, int Occurrence), TAE.Animation> verifiedMap = AnimationMap(verified);
    int inversions = verified.Animations.Zip(verified.Animations.Skip(1),
        (left, right) => left.ID > right.ID ? 1 : 0).Sum();
    var readbackErrors = new List<object>();
    foreach (KeyValuePair<(long Id, int Occurrence), TAE.Animation> pair in outputMap)
    {
        if (!verifiedMap.TryGetValue(pair.Key, out TAE.Animation? actual))
        {
            readbackErrors.Add(new
            {
                Kind = "MissingAnimation",
                AnimationId = pair.Key.Id,
                AnimationOccurrence = pair.Key.Occurrence
            });
            continue;
        }
        string expectedFingerprint = AnimationFingerprint(source, pair.Value);
        string actualFingerprint = AnimationFingerprint(verified, actual);
        if (!expectedFingerprint.Equals(actualFingerprint, StringComparison.Ordinal))
            readbackErrors.Add(new
            {
                Kind = "FingerprintMismatch",
                AnimationId = pair.Key.Id,
                AnimationOccurrence = pair.Key.Occurrence,
                Expected = expectedFingerprint,
                Actual = actualFingerprint
            });
    }
    long[] unexpectedReadbackIds = verifiedMap.Keys.Where(key => !requestedSet.Contains(key.Id))
        .Select(key => key.Id).Distinct().Order().ToArray();
    if (Sha256Bytes(CanonicalHeader(verified)) != Sha256Bytes(CanonicalHeader(source))
        || inversions != 0
        || verifiedMap.Count != outputMap.Count
        || unexpectedReadbackIds.Length != 0
        || readbackErrors.Count != 0)
        throw new InvalidDataException($"Subset animation readback failed: animations={verifiedMap.Count}/{outputMap.Count}, inversions={inversions}, unexpected={unexpectedReadbackIds.Length}, errors={readbackErrors.Count}.");

    var report = new
    {
        Schema = "EldenNR.TaeMergeTool.SubsetAnimations.v1",
        Source = new
        {
            Path = sourceFull,
            Sha256 = Sha256File(sourceFull),
            EventBank = source.EventBank,
            Animations = sourceMap.Count
        },
        RequestedAnimationIds = requested,
        Selected = outputMap.OrderBy(pair => pair.Key.Id).ThenBy(pair => pair.Key.Occurrence)
            .Select(pair => new
            {
                AnimationId = pair.Key.Id,
                AnimationOccurrence = pair.Key.Occurrence,
                Fingerprint = AnimationFingerprint(source, pair.Value),
                pair.Value.AnimFileName,
                MiniHeader = pair.Value.MiniHeader.Type.ToString()
            }).ToArray(),
        ExcludedSourceAnimations = sourceMap.Count - outputMap.Count,
        Output = new
        {
            Path = outputFull,
            Sha256 = Sha256File(outputFull),
            EventBank = verified.EventBank,
            Animations = verifiedMap.Count,
            AnimationIdInversions = inversions
        },
        ReadbackErrors = readbackErrors,
        StaticStatus = "STATIC_PASS"
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
    File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"TaeSubsetAnimations|Selected={outputMap.Count}|Excluded={report.ExcludedSourceAnimations}|Inversions={inversions}|Readback=PASS");
    Console.WriteLine($"Report|{reportFull}");
    return 0;
}

static int RelocateId(
    string sourcePath,
    string expectedSourceSha256,
    string expectedSourceIdText,
    string targetIdText,
    string outputPath,
    string reportPath,
    int? oldGroup = null,
    int? newGroup = null,
    bool eventAliasesOnly = false)
{
    string sourceFull = Path.GetFullPath(sourcePath);
    string outputFull = Path.GetFullPath(outputPath);
    string reportFull = Path.GetFullPath(reportPath);
    if (sourceFull.Equals(outputFull, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException("Output path must differ from the source.");
    if (File.Exists(outputFull))
        throw new IOException("Output already exists: " + outputFull);
    if (File.Exists(reportFull))
        throw new IOException("Report already exists: " + reportFull);
    if (!System.Text.RegularExpressions.Regex.IsMatch(expectedSourceSha256, "^[0-9a-fA-F]{64}$"))
        throw new InvalidDataException("Expected source SHA-256 must contain exactly 64 hexadecimal characters.");
    if (!int.TryParse(expectedSourceIdText, out int expectedSourceId))
        throw new InvalidDataException("Expected source TAE ID is not a valid Int32.");
    if (!int.TryParse(targetIdText, out int targetId))
        throw new InvalidDataException("Target TAE ID is not a valid Int32.");
    if (targetId < 0)
        throw new InvalidDataException("Target TAE ID must be non-negative.");
    if (targetId == expectedSourceId)
        throw new InvalidDataException("Target TAE ID must differ from the expected source TAE ID.");

    string sourceHashBefore = Sha256File(sourceFull);
    if (!sourceHashBefore.Equals(expectedSourceSha256, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException($"Source SHA-256 mismatch. Expected {expectedSourceSha256.ToLowerInvariant()}, got {sourceHashBefore}.");

    TAE source = TAE.Read(sourceFull);
    if (source.ID != expectedSourceId)
        throw new InvalidDataException($"Source TAE ID mismatch. Expected {expectedSourceId}, got {source.ID}.");
    string sourceHeader = Sha256Bytes(CanonicalHeader(source));
    Dictionary<(long Id, int Occurrence), string> expectedAnimations = AnimationMap(source)
        .ToDictionary(pair => pair.Key, pair => AnimationFingerprint(source, pair.Value));

    var beforeAnimations = AnimationMap(source).ToDictionary(pair => pair.Key, pair => CloneAnimation(source, pair.Value));
    int renamedAnimations = 0;
    int remappedImports = 0;
    int remappedEventAliases = 0;
    if (oldGroup.HasValue || newGroup.HasValue)
    {
        if (!oldGroup.HasValue || !newGroup.HasValue || oldGroup < 0 || newGroup < 0
            || oldGroup > 1999 || newGroup > 1999
            || targetId - expectedSourceId != newGroup - oldGroup)
            throw new InvalidDataException("Explicit action groups must be valid and match the TAE ID delta.");
        string oldPrefix = $"a{oldGroup.Value:D3}_";
        string newPrefix = $"a{newGroup.Value:D3}_";
        foreach (var animation in source.Animations)
        {
            if (eventAliasesOnly)
            {
                if (animation.MiniHeader is TAE.Animation.AnimMiniHeader.ImportOtherAnim eventAlias
                    && eventAlias.ImportFromAnimID >= 1000000
                    && eventAlias.ImportFromAnimID / 1000000 == oldGroup.Value)
                {
                    long actionId = eventAlias.ImportFromAnimID % 1000000;
                    if (source.Animations.Count(candidate => candidate.ID == actionId) != 1)
                        throw new InvalidDataException("Self-group event alias must resolve to one source action.");
                    eventAlias.ImportFromAnimID = checked(newGroup.Value * 1000000 + (int)actionId);
                    remappedEventAliases++;
                }
                continue;
            }
            if (animation.AnimFileName?.StartsWith(oldPrefix, StringComparison.Ordinal) == true)
            {
                animation.AnimFileName = newPrefix + animation.AnimFileName[oldPrefix.Length..];
                renamedAnimations++;
            }
            if (animation.MiniHeader is TAE.Animation.AnimMiniHeader.Standard standard
                && standard.ImportsHKX && standard.ImportHKXSourceAnimID >= 1000000
                && standard.ImportHKXSourceAnimID / 1000000 == oldGroup.Value)
            {
                standard.ImportHKXSourceAnimID = checked(newGroup.Value * 1000000
                    + standard.ImportHKXSourceAnimID % 1000000);
                remappedImports++;
            }
        }
        expectedAnimations = AnimationMap(source).ToDictionary(pair => pair.Key,
            pair => AnimationFingerprint(source, pair.Value));
    }
    source.ID = targetId;
    string expectedOutputHeader = Sha256Bytes(CanonicalHeader(source));
    Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
    string temp = outputFull + ".tmp-" + Guid.NewGuid().ToString("N");
    try
    {
        source.Write(temp);
        TAE verified = TAE.Read(temp);
        string outputHeader = Sha256Bytes(CanonicalHeader(verified));
        if (verified.ID != targetId)
            throw new InvalidDataException($"Readback TAE ID mismatch. Expected {targetId}, got {verified.ID}.");
        if (outputHeader != expectedOutputHeader)
            throw new InvalidDataException("Readback TAE header differs beyond the declared ID relocation.");
        Dictionary<(long Id, int Occurrence), TAE.Animation> verifiedAnimations = AnimationMap(verified);
        if (verifiedAnimations.Count != expectedAnimations.Count)
            throw new InvalidDataException("Readback TAE animation count changed.");
        foreach (KeyValuePair<(long Id, int Occurrence), string> pair in expectedAnimations)
        {
            if (!verifiedAnimations.TryGetValue(pair.Key, out TAE.Animation? animation)
                || AnimationFingerprint(verified, animation) != pair.Value)
                throw new InvalidDataException($"Readback animation {pair.Key.Id} occurrence {pair.Key.Occurrence} changed semantically.");
            var restored = CloneAnimation(verified, animation);
            restored.AnimFileName = beforeAnimations[pair.Key].AnimFileName;
            restored.MiniHeader = beforeAnimations[pair.Key].MiniHeader.GetClone();
            if (AnimationFingerprint(verified, restored) != AnimationFingerprint(source, beforeAnimations[pair.Key]))
                throw new InvalidDataException("Relocation changed events or non-mapping animation data.");
        }
        if (Sha256File(sourceFull) != sourceHashBefore)
            throw new InvalidDataException("Source TAE changed during relocation.");

        File.Move(temp, outputFull);
        var report = new
        {
            Schema = eventAliasesOnly ? "EldenNR.TaeMergeTool.RelocateEventGroup.v1"
                : oldGroup.HasValue ? "EldenNR.TaeMergeTool.RelocateGroup.v1" : "EldenNR.TaeMergeTool.RelocateId.v1",
            Source = new
            {
                Path = sourceFull,
                Sha256 = sourceHashBefore,
                ID = expectedSourceId,
                HeaderFingerprint = sourceHeader,
                Animations = expectedAnimations.Count
            },
            Relocation = new
            {
                FromId = expectedSourceId,
                ToId = targetId,
                ChangedHeaderFields = new[] { "ID" },
                OldGroup = oldGroup,
                NewGroup = newGroup,
                RenamedAnimations = renamedAnimations,
                RemappedSelfGroupImports = remappedImports,
                RemappedSelfGroupEventAliases = remappedEventAliases,
                PhysicalAnimationMappingPreserved = eventAliasesOnly
            },
            Output = new
            {
                Path = outputFull,
                Sha256 = Sha256File(outputFull),
                ID = verified.ID,
                HeaderFingerprint = outputHeader,
                Animations = verifiedAnimations.Count
            },
            Verification = new
            {
                SourceHashLocked = true,
                SourceIdLocked = true,
                SourceUnchanged = true,
                OnlyHeaderIdChanged = !oldGroup.HasValue,
                AllAnimationFingerprintsPreserved = !oldGroup.HasValue,
                ExactDeclaredMappingVerified = true,
                EventsAndOtherAnimationDataPreserved = true,
                ReadbackParsed = true
            },
            StaticStatus = "STATIC_PASS"
        };
        File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"TaeRelocateId|From={expectedSourceId}|To={targetId}|Animations={expectedAnimations.Count}|Output={outputFull}|Report={reportFull}");
        return 0;
    }
    finally
    {
        if (File.Exists(temp)) File.Delete(temp);
    }
}
static int Inventory(string sourcePath, string reportPath)
{
    string sourceFull = Path.GetFullPath(sourcePath);
    string reportFull = Path.GetFullPath(reportPath);
    TAE source = TAE.Read(sourceFull);
    Dictionary<(long Id, int Occurrence), TAE.Animation> sourceMap = AnimationMap(source);
    int inversions = source.Animations.Zip(source.Animations.Skip(1),
        (left, right) => left.ID > right.ID ? 1 : 0).Sum();
    var report = new
    {
        Schema = "EldenNR.TaeMergeTool.Inventory.v1",
        Source = new
        {
            Path = sourceFull,
            Sha256 = Sha256File(sourceFull),
            source.ID,
            source.EventBank,
            Format = source.Format.ToString(),
            source.BigEndian,
            HeaderFingerprint = Sha256Bytes(CanonicalHeader(source)),
            Animations = sourceMap.Count,
            AnimationIdInversions = inversions
        },
        Animations = sourceMap.OrderBy(pair => pair.Key.Id).ThenBy(pair => pair.Key.Occurrence)
            .Select(pair => new
            {
                AnimationId = pair.Key.Id,
                AnimationOccurrence = pair.Key.Occurrence,
                pair.Value.AnimFileName,
                MiniHeader = pair.Value.MiniHeader.Type.ToString(),
                Events = pair.Value.Events.Count,
                EventGroups = pair.Value.EventGroups.Count,
                Fingerprint = AnimationFingerprint(source, pair.Value)
            }).ToArray(),
        StaticStatus = "STATIC_PASS"
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
    File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"TaeInventory|Animations={sourceMap.Count}|Inversions={inversions}|Report={reportFull}");
    return 0;
}


// Add only absent aliases of an exact source TAE. Native source events remain native.
static int ImportAliases(string sourcePath, string currentPath, string policyPath, string outputPath, string reportPath)
{
    string src = Path.GetFullPath(sourcePath), cur = Path.GetFullPath(currentPath);
    string output = Path.GetFullPath(outputPath), report = Path.GetFullPath(reportPath);
    if (File.Exists(output) || File.Exists(report) || output.Equals(src, StringComparison.OrdinalIgnoreCase) || output.Equals(cur, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException("Alias output/report must be new and separate from input.");
    using var document = JsonDocument.Parse(File.ReadAllText(policyPath));
    var p = document.RootElement;
    if (p.GetProperty("schema").GetString() != "EldenNR.TaeMergeTool.ImportAliases.v1") throw new InvalidDataException("Alias policy schema.");
    string srcHash = Sha256File(src), curHash = Sha256File(cur);
    if (!srcHash.Equals(p.GetProperty("expectedSourceSha256").GetString(), StringComparison.OrdinalIgnoreCase)
        || !curHash.Equals(p.GetProperty("expectedTargetSha256").GetString(), StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException("Alias source or target hash mismatch.");
    TAE source = TAE.Read(src), target = TAE.Read(cur);
    int group = p.GetProperty("sourceGroup").GetInt32();
    if (source.ID != p.GetProperty("sourceTaeId").GetInt32() || target.ID != p.GetProperty("targetTaeId").GetInt32()
        || source.ID != 2000 + group || source.ID == target.ID || source.Format != target.Format || source.BigEndian != target.BigEndian)
        throw new InvalidDataException("Alias TAE identities or formats differ.");
    long[] ids = p.GetProperty("actions").EnumerateArray().Select(v => v.GetInt64()).ToArray();
    if (ids.Length == 0 || ids.Distinct().Count() != ids.Length || ids.Any(v => v < 0 || v >= 1000000))
        throw new InvalidDataException("Exact unique local action IDs required.");
    var before = AnimationMap(target);
    var sourceMap = AnimationMap(source);
    foreach (long id in ids)
        if (before.Keys.Any(k => k.Id == id) || sourceMap.Keys.Count(k => k.Id == id) != 1)
            throw new InvalidDataException("Alias target must be absent and source unique: " + id);
    foreach (long id in ids)
    {
        var header = new TAE.Animation.AnimMiniHeader.ImportOtherAnim { ImportFromAnimID = checked(group * 1000000 + (int)id), Unknown = -1 };
        target.Animations.Add(new TAE.Animation(id, header, $"a{group:D3}_{id:D6}.hkt"));
    }
    target.Animations = target.Animations.OrderBy(a => a.ID).ToList();
    var expected = AnimationMap(target);
    Directory.CreateDirectory(Path.GetDirectoryName(output)!);
    string pending = output + ".pending";
    if (File.Exists(pending)) throw new InvalidDataException("Pending output already exists.");
    target.Write(pending);
    TAE actual = TAE.Read(pending); var readback = AnimationMap(actual);
    if (expected.Count != readback.Count || Sha256Bytes(CanonicalHeader(target)) != Sha256Bytes(CanonicalHeader(actual))
        || expected.Any(pair => !readback.TryGetValue(pair.Key, out var a) || AnimationFingerprint(target, pair.Value) != AnimationFingerprint(actual, a))
        || srcHash != Sha256File(src) || curHash != Sha256File(cur))
        throw new InvalidDataException("Complete alias readback or input preservation failed.");
    File.Move(pending, output);
    Directory.CreateDirectory(Path.GetDirectoryName(report)!);
    File.WriteAllText(report, JsonSerializer.Serialize(new { Schema = "EldenNR.TaeMergeTool.ImportAliases.Report.v1", StaticStatus = "STATIC_PASS",
        Source = new { Path = src, Sha256 = srcHash, Group = group }, Target = new { Path = cur, Sha256 = curHash, target.ID },
        AddedAliases = ids.Select(id => new { Id = id, ImportFromAnimID = group * 1000000L + id }),
        PreservedAnimations = before.Count, AllAnimationsCompared = readback.Count, HeaderPreserved = true,
        OutputSha256 = Sha256File(output), GameplayVerified = false }, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"TaeImportAliases|Added={ids.Length}|Preserved={before.Count}|Readback=PASS");
    return 0;
}

if (args.Length < 1)
    return Usage();

// Complete source records may have different local IDs in a private carrier.
// Existing destinations require exact fingerprints. Explicit absent destinations
// may create private copies, without changing their source/native records.
static int CopyAnimations(string sourcePath, string currentPath, string planPath, string outputPath, string reportPath)
{
    string src = Path.GetFullPath(sourcePath), cur = Path.GetFullPath(currentPath);
    string plan = Path.GetFullPath(planPath), output = Path.GetFullPath(outputPath), report = Path.GetFullPath(reportPath);
    string[] inputs = { src, cur, plan };
    if (File.Exists(output) || File.Exists(report)
        || inputs.Contains(output, StringComparer.OrdinalIgnoreCase)
        || inputs.Contains(report, StringComparer.OrdinalIgnoreCase)
        || output.Equals(report, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException("Copy output/report must be new, distinct and separate from inputs.");
    string srcHash = Sha256File(src), curHash = Sha256File(cur), planHash = Sha256File(plan);
    using var document = JsonDocument.Parse(File.ReadAllText(plan));
    JsonElement policy = document.RootElement;
    if (policy.GetProperty("Schema").GetString() != "EldenNR.TaeMergeTool.CopyAnimations.v1"
        || !srcHash.Equals(policy.GetProperty("ExpectedSourceSha256").GetString(), StringComparison.OrdinalIgnoreCase)
        || !curHash.Equals(policy.GetProperty("ExpectedTargetSha256").GetString(), StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException("Copy policy schema or input hash mismatch.");
    TAE source = TAE.Read(src), target = TAE.Read(cur);
    if (source.ID != policy.GetProperty("ExpectedSourceTaeId").GetInt32()
        || target.ID != policy.GetProperty("ExpectedTargetTaeId").GetInt32()
        || source.Format != target.Format || source.BigEndian != target.BigEndian)
        throw new InvalidDataException("Copy TAE identity or format mismatch.");
    string headerFingerprint = Sha256Bytes(CanonicalHeader(target));
    var sourceMap = AnimationMap(source);
    var before = AnimationMap(target);
    var expected = before.ToDictionary(pair => pair.Key, pair => CloneAnimation(target, pair.Value));
    var selected = new HashSet<(long Id, int Occurrence)>();
    var copies = new List<object>();
    foreach (JsonElement spec in policy.GetProperty("Copies").EnumerateArray())
    {
        long sourceId = spec.GetProperty("SourceAnimation").GetInt64();
        long targetId = spec.GetProperty("TargetAnimation").GetInt64();
        var sourceKey = (sourceId, spec.TryGetProperty("SourceOccurrence", out var so) ? so.GetInt32() : 0);
        var targetKey = (targetId, spec.TryGetProperty("TargetOccurrence", out var to) ? to.GetInt32() : 0);
        bool requireAbsent = spec.TryGetProperty("RequireTargetAbsent", out var absent) && absent.GetBoolean();
        if (sourceId < 0 || targetId < 0 || !selected.Add(targetKey)
            || !sourceMap.TryGetValue(sourceKey, out TAE.Animation? donor))
            throw new InvalidDataException("Copy needs unique explicit source/target records.");
        before.TryGetValue(targetKey, out TAE.Animation? old);
        if (requireAbsent ? old is not null || targetKey.Item2 != 0 || before.Keys.Any(k => k.Id == targetId)
                          || spec.GetProperty("ExpectedTargetFingerprint").ValueKind != JsonValueKind.Null
                          : old is null)
            throw new InvalidDataException("Copy destination does not match its explicit existing/absent contract.");
        string donorFingerprint = AnimationFingerprint(source, donor);
        string? oldFingerprint = old is null ? null : AnimationFingerprint(target, old);
        if (!donorFingerprint.Equals(spec.GetProperty("ExpectedSourceFingerprint").GetString(), StringComparison.OrdinalIgnoreCase)
            || !string.Equals(oldFingerprint, spec.GetProperty("ExpectedTargetFingerprint").GetString(), StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Copy record fingerprint mismatch.");
        TAE.Animation replacement = CloneAnimation(source, donor);
        replacement.ID = targetId;
        if (spec.TryGetProperty("PhysicalImportAnimation", out var physicalImport))
        {
            if (!requireAbsent || replacement.MiniHeader is not TAE.Animation.AnimMiniHeader.Standard standard
                || !physicalImport.TryGetInt32(out int physicalId) || physicalId < 0)
                throw new InvalidDataException("Physical import requires a new private Standard action and an explicit nonnegative animation identity.");
            standard.ImportsHKX = true;
            standard.ImportHKXSourceAnimID = physicalId;
        }
        expected[targetKey] = replacement;
        copies.Add(new { SourceAnimation = sourceId, SourceOccurrence = sourceKey.Item2,
            TargetAnimation = targetId, TargetOccurrence = targetKey.Item2,
            SourceFingerprint = donorFingerprint, BeforeFingerprint = oldFingerprint,
            ExpectedFingerprint = AnimationFingerprint(target, replacement), replacement.AnimFileName });
    }
    if (copies.Count == 0) throw new InvalidDataException("Copy policy must select at least one record.");
    target.Animations = expected.OrderBy(p => p.Key.Id).ThenBy(p => p.Key.Occurrence).Select(p => p.Value).ToList();
    Directory.CreateDirectory(Path.GetDirectoryName(output)!);
    Directory.CreateDirectory(Path.GetDirectoryName(report)!);
    string temp = output + ".tmp-" + Guid.NewGuid().ToString("N");
    try
    {
        target.Write(temp);
        TAE verified = TAE.Read(temp);
        var actual = AnimationMap(verified);
        if (Sha256Bytes(CanonicalHeader(verified)) != headerFingerprint
            || actual.Count != expected.Count
            || verified.Animations.Zip(verified.Animations.Skip(1), (a,b) => a.ID > b.ID).Any(v => v))
            throw new InvalidDataException("Copy readback header/count/order mismatch.");
        foreach (var pair in expected)
            if (!actual.TryGetValue(pair.Key, out TAE.Animation? record)
                || AnimationFingerprint(verified, record) != AnimationFingerprint(target, pair.Value))
                throw new InvalidDataException($"Copy readback record mismatch: {pair.Key}.");
        bool inputsUnchanged = Sha256File(src) == srcHash && Sha256File(cur) == curHash && Sha256File(plan) == planHash;
        if (!inputsUnchanged) throw new InvalidDataException("Copy input changed before commit.");
        File.Move(temp, output);
        File.WriteAllText(report, JsonSerializer.Serialize(new {
            Schema = "EldenNR.TaeMergeTool.CopyAnimationsReport.v1", StaticStatus = "STATIC_PASS",
            Source = new { Path = src, Sha256 = srcHash, source.ID },
            Current = new { Path = cur, Sha256 = curHash, target.ID },
            Plan = new { Path = plan, Sha256 = planHash }, Copies = copies,
            Output = new { Path = output, Sha256 = Sha256File(output), Animations = actual.Count },
            Verification = new { InputsHashLockedAndUnchanged = inputsUnchanged, HeaderPreserved = true,
                ExactCopiedRecordsVerified = true, NonselectedRecordsPreserved = true,
                NonselectedRecordCount = actual.Count - selected.Count, NoAnimationIdInversions = true }
        }, new JsonSerializerOptions { WriteIndented = true }));
    }
    finally { if (File.Exists(temp)) File.Delete(temp); }
    Console.WriteLine($"TaeCopyAnimations|Copies={copies.Count}|Preserved={expected.Count-selected.Count}|Readback=PASS|Report={report}");
    return 0;
}

string mode = args[0].ToLowerInvariant();
if (mode == "copyanimations" && args.Length == 6)
    return CopyAnimations(args[1], args[2], args[3], args[4], args[5]);
if (mode == "importaliases" && args.Length == 6)
    return ImportAliases(args[1], args[2], args[3], args[4], args[5]);
if (mode == "audit" && args.Length == 5)
    return Run(args[1], args[2], args[3], null, args[4], null);
if (mode == "merge" && (args.Length == 6 || args.Length == 7))
    return Run(args[1], args[2], args[3], args[4], args[5], args.Length == 7 ? args[6] : null);
if (mode == "normalizeheader" && args.Length == 5)
    return NormalizeHeader(args[1], args[2], args[3], args[4]);
if (mode == "normalizeheaderkeepid" && args.Length == 5)
    return NormalizeHeader(args[1], args[2], args[3], args[4], preserveSourceId: true);
if (mode == "hybridevents" && args.Length == 5)
    return HybridEvents(args[1], args[2], args[3], args[4]);
if (mode == "selectiveanimations" && args.Length >= 6)
    return SelectiveAnimations(args[1], args[2], args[3], args[4], args.Skip(5).Select(long.Parse));
if (mode == "subsetanimations" && args.Length >= 5)
    return SubsetAnimations(args[1], args[2], args[3], args.Skip(4).Select(long.Parse));
if (mode == "inventory" && args.Length == 3)
    return Inventory(args[1], args[2]);
if (mode == "relocateid" && args.Length == 7)
    return RelocateId(args[1], args[2], args[3], args[4], args[5], args[6]);
if (mode == "relocategroup" && args.Length == 9)
    return RelocateId(args[1], args[2], args[3], args[4], args[5], args[6], int.Parse(args[7]), int.Parse(args[8]));
if (mode == "relocateeventgroup" && args.Length == 9)
    return RelocateId(args[1], args[2], args[3], args[4], args[5], args[6], int.Parse(args[7]), int.Parse(args[8]), true);
return Usage();
