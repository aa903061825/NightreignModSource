using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using SoulsFormats;

if (args.Length == 5 && args[0] == "settexts")
    return ExactTextEdit.Run(args[1], args[2], args[3], args[4]);

if (args.Length == 7 && args[0] == "selectedmerge")
    return RunSelectedMerge(args[1], args[2], args[3], args[4], args[5], args[6]);

if (args.Length == 5 && args[0] == "remaprows")
    return RunRowRemap(args[1], args[2], args[3], args[4]);

if (args.Length < 5 || args.Length > 7 || (args[0] != "audit" && args[0] != "merge"))
{
    Console.Error.WriteLine("Usage: FmgThreeWay audit <base.msgbnd> <mod.msgbnd> <current.msgbnd> <report.json> [policy.json]");
    Console.Error.WriteLine("       FmgThreeWay merge <base.msgbnd> <mod.msgbnd> <current.msgbnd> <report.json> <output.msgbnd> [policy.json]");
    Console.Error.WriteLine("       FmgThreeWay selectedmerge <base.msgbnd> <mod.msgbnd> <current.msgbnd> <manifest.json> <report.json> <output.msgbnd>");
    Console.Error.WriteLine("       FmgThreeWay remaprows <source.msgbnd> <manifest.json> <report.json> <output.msgbnd>");
    Console.Error.WriteLine("       FmgThreeWay settexts <source.msgbnd> <edits.json> <report.json> <output.msgbnd>");
    return 2;
}

string mode = args[0];
string basePath = Path.GetFullPath(args[1]);
string modPath = Path.GetFullPath(args[2]);
string currentPath = Path.GetFullPath(args[3]);
string reportPath = Path.GetFullPath(args[4]);
string? outputPath = mode == "merge" && args.Length >= 6 ? Path.GetFullPath(args[5]) : null;
string? policyPath = mode == "merge"
    ? args.Length == 7 ? Path.GetFullPath(args[6]) : null
    : args.Length == 6 ? Path.GetFullPath(args[5]) : null;
if (mode == "merge" && outputPath is null)
    throw new ArgumentException("Merge mode requires an output path.");
if (mode == "audit" && args.Length == 7)
    throw new ArgumentException("Audit mode accepts at most one optional policy path.");

using JsonDocument? policyDocument = policyPath is null
    ? null
    : JsonDocument.Parse(File.ReadAllText(policyPath));
JsonElement? policyRoot = policyDocument?.RootElement;
JsonElement[] policyRules = policyRoot is JsonElement root
    ? ReadPolicyRules(root)
    : Array.Empty<JsonElement>();
var usedPolicyRules = new HashSet<int>();

BND4 vanilla = BND4.Read(basePath);
BND4 mod = BND4.Read(modPath);
BND4 current = BND4.Read(currentPath);
Dictionary<int, BinderFile> baseFiles = FilesById(vanilla, "base");
Dictionary<int, BinderFile> modFiles = FilesById(mod, "mod");
Dictionary<int, BinderFile> currentFiles = FilesById(current, "current");
var memberDeltas = new List<MemberDelta>();
var rowDeltas = new List<RowDelta>();
var conflicts = new List<Conflict>();

foreach (int memberId in baseFiles.Keys.Union(modFiles.Keys).OrderBy(id => id))
{
    baseFiles.TryGetValue(memberId, out BinderFile? baseFile);
    modFiles.TryGetValue(memberId, out BinderFile? modFile);
    currentFiles.TryGetValue(memberId, out BinderFile? currentFile);
    if (baseFile is null || modFile is null)
    {
        string kind = baseFile is null ? "AddedBinderMember" : "RemovedBinderMember";
        string resolution = BytesEqual(currentFile?.Bytes, modFile?.Bytes) ? "AlreadyApplied" : "Conflict";
        memberDeltas.Add(new MemberDelta(memberId, baseFile?.Name, modFile?.Name, currentFile?.Name, kind, resolution));
        if (resolution == "Conflict") conflicts.Add(new Conflict(memberId, null, null, kind));
        continue;
    }

    if (!string.Equals(Path.GetFileName(baseFile.Name), Path.GetFileName(modFile.Name), StringComparison.OrdinalIgnoreCase))
    {
        memberDeltas.Add(new MemberDelta(memberId, baseFile.Name, modFile.Name, currentFile?.Name, "BinderMemberNameChanged", "Conflict"));
        conflicts.Add(new Conflict(memberId, null, null, "BinderMemberNameChanged"));
        continue;
    }
    if (!baseFile.Name.EndsWith(".fmg", StringComparison.OrdinalIgnoreCase))
    {
        if (!baseFile.Bytes.SequenceEqual(modFile.Bytes))
        {
            memberDeltas.Add(new MemberDelta(memberId, baseFile.Name, modFile.Name, currentFile?.Name, "NonFmgMemberChanged", "Conflict"));
            conflicts.Add(new Conflict(memberId, null, null, "NonFmgMemberChanged"));
        }
        continue;
    }
    if (currentFile is null)
    {
        memberDeltas.Add(new MemberDelta(memberId, baseFile.Name, modFile.Name, null, "MissingCurrentBinderMember", "Conflict"));
        conflicts.Add(new Conflict(memberId, null, null, "MissingCurrentBinderMember"));
        continue;
    }

    FMG baseFmg = FMG.Read(baseFile.Bytes);
    FMG modFmg = FMG.Read(modFile.Bytes);
    FMG currentFmg = FMG.Read(currentFile.Bytes);
    Dictionary<RowKey, FMG.Entry> baseRows = RowsByKey(baseFmg);
    Dictionary<RowKey, FMG.Entry> modRows = RowsByKey(modFmg);
    Dictionary<RowKey, FMG.Entry> currentRows = RowsByKey(currentFmg);

    foreach (RowKey rowKey in baseRows.Keys.Union(modRows.Keys).OrderBy(key => key.ID).ThenBy(key => key.Occurrence))
    {
        baseRows.TryGetValue(rowKey, out FMG.Entry? before);
        modRows.TryGetValue(rowKey, out FMG.Entry? after);
        if (TextEqual(before?.Text, after?.Text)) continue;
        currentRows.TryGetValue(rowKey, out FMG.Entry? now);
        string kind = before is null ? "Added" : after is null ? "Removed" : "Changed";
        string resolution;
        if (before is null)
            resolution = now is null ? "ApplyMod" : TextEqual(now.Text, after!.Text) ? "AlreadyApplied" : "Conflict";
        else if (after is null)
            resolution = now is null ? "AlreadyApplied" : TextEqual(now.Text, before.Text) ? "ApplyMod" : "Conflict";
        else
            resolution = now is not null && TextEqual(now.Text, after.Text) ? "AlreadyApplied" :
                now is not null && TextEqual(now.Text, before.Text) ? "ApplyMod" : "Conflict";

        if (resolution == "Conflict")
        {
            string? choice = ResolvePolicyChoice(policyRules, usedPolicyRules, memberId, rowKey, kind);
            resolution = choice switch
            {
                "Mod" => "ApplyMod",
                "Current" => "KeepCurrent",
                null => "Conflict",
                _ => throw new InvalidDataException($"Unsupported FMG policy choice '{choice}'."),
            };
        }

        rowDeltas.Add(new RowDelta(memberId, Path.GetFileName(modFile.Name), rowKey.ID, rowKey.Occurrence, kind,
            before?.Text, after?.Text, now?.Text, resolution));
        if (resolution == "Conflict") conflicts.Add(new Conflict(memberId, rowKey.ID, rowKey.Occurrence, kind));
    }
}

if (usedPolicyRules.Count != policyRules.Length)
{
    int[] unused = Enumerable.Range(0, policyRules.Length).Where(index => !usedPolicyRules.Contains(index)).ToArray();
    throw new InvalidDataException($"FMG policy contains unused rules: {string.Join(',', unused)}.");
}

if (mode == "merge")
{
    if (conflicts.Count > 0)
        throw new InvalidDataException($"Refusing FMG merge with {conflicts.Count} unresolved conflicts. Run audit and inspect the report.");

    foreach (IGrouping<int, RowDelta> group in rowDeltas
                 .Where(delta => delta.Resolution == "ApplyMod")
                 .GroupBy(delta => delta.MemberId))
    {
        BinderFile currentFile = currentFiles[group.Key];
        FMG currentFmg = FMG.Read(currentFile.Bytes);
        foreach (RowDelta delta in group)
        {
            FMG.Entry? target = EntryAt(currentFmg, delta.RowId, delta.Occurrence);
            if (delta.Kind == "Removed")
                currentFmg.Entries.Remove(target!);
            else if (delta.Kind == "Changed")
                target!.Text = delta.After;
            else
                InsertEntry(currentFmg, delta.RowId, delta.Occurrence, delta.After);
        }
        currentFile.Bytes = currentFmg.Write();
    }

    Directory.CreateDirectory(Path.GetDirectoryName(outputPath!)!);
    current.Write(outputPath!);
    BND4 readback = BND4.Read(outputPath!);
    Dictionary<int, BinderFile> readbackFiles = FilesById(readback, "readback");
    foreach (RowDelta delta in rowDeltas)
    {
        FMG fmg = FMG.Read(readbackFiles[delta.MemberId].Bytes);
        FMG.Entry? actual = EntryAt(fmg, delta.RowId, delta.Occurrence);
        bool matches = delta.Resolution == "KeepCurrent"
            ? actual is not null && TextEqual(actual.Text, delta.Current)
            : delta.Kind == "Removed"
                ? actual is null
                : actual is not null && TextEqual(actual.Text, delta.After);
        if (!matches)
            throw new InvalidDataException($"Readback mismatch for member {delta.MemberId}, FMG row {delta.RowId}.");
    }
}

var report = new
{
    Schema = "EldenNR.FmgThreeWay.v1",
    Mode = mode,
    Base = FileRecord(basePath, vanilla),
    Mod = FileRecord(modPath, mod),
    Current = FileRecord(currentPath, current),
    Policy = policyPath is null ? null : new
    {
        Path = policyPath,
        Sha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(policyPath))),
        Rules = policyRules.Length,
        UsedRules = usedPolicyRules.Count,
    },
    Output = outputPath is null || !File.Exists(outputPath) ? null : FileRecord(outputPath, BND4.Read(outputPath)),
    SourceDelta = new
    {
        Added = rowDeltas.Count(delta => delta.Kind == "Added"),
        Removed = rowDeltas.Count(delta => delta.Kind == "Removed"),
        Changed = rowDeltas.Count(delta => delta.Kind == "Changed"),
        BinderMemberDeltaCount = memberDeltas.Count,
    },
    Applied = rowDeltas.Count(delta => delta.Resolution == "ApplyMod"),
    AlreadyApplied = rowDeltas.Count(delta => delta.Resolution == "AlreadyApplied"),
    ResolvedMod = rowDeltas.Count(delta => delta.Resolution == "ApplyMod" && delta.Current is not null && !TextEqual(delta.Current, delta.Before)),
    ResolvedCurrent = rowDeltas.Count(delta => delta.Resolution == "KeepCurrent"),
    ConflictCount = conflicts.Count,
    MemberDeltas = memberDeltas,
    RowDeltas = rowDeltas,
    Conflicts = conflicts,
    ReadbackVerified = mode == "merge" && conflicts.Count == 0,
};
Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }), new UTF8Encoding(false));
Console.WriteLine($"FmgThreeWay|Mode={mode}|Added={report.SourceDelta.Added}|Removed={report.SourceDelta.Removed}|Changed={report.SourceDelta.Changed}|Conflicts={conflicts.Count}");
Console.WriteLine($"Report|{reportPath}");
if (outputPath is not null) Console.WriteLine($"Wrote|{outputPath}");
return conflicts.Count == 0 ? 0 : 1;

static Dictionary<int, BinderFile> FilesById(BND4 binder, string label)
{
    var result = new Dictionary<int, BinderFile>();
    foreach (BinderFile file in binder.Files)
    {
        if (!result.TryAdd(file.ID, file))
            throw new InvalidDataException($"Duplicate binder member ID {file.ID} in {label}.");
    }
    return result;
}

static int RunRowRemap(
    string sourceValue,
    string manifestValue,
    string reportValue,
    string outputValue)
{
    string sourcePath = Path.GetFullPath(sourceValue);
    string manifestPath = Path.GetFullPath(manifestValue);
    string reportPath = Path.GetFullPath(reportValue);
    string outputPath = Path.GetFullPath(outputValue);
    if (sourcePath.Equals(outputPath, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException("FMG row remap output must not overwrite its source.");

    string sourceSha = FileSha(sourcePath);
    using JsonDocument manifestDocument = JsonDocument.Parse(File.ReadAllText(manifestPath));
    JsonElement root = manifestDocument.RootElement;
    if (root.GetProperty("Schema").GetString() != "EldenNR.FmgThreeWay.RowRemap.v1")
        throw new InvalidDataException("Unsupported FMG row-remap manifest schema.");
    RequireHash(root, "ExpectedSourceSha256", sourceSha, "source message binder");

    RemapGroup[] groups = root.GetProperty("Groups").EnumerateArray()
        .Select(group => new RemapGroup(
            group.GetProperty("MemberId").GetInt32(),
            group.GetProperty("MemberName").GetString() ?? throw new InvalidDataException("MemberName is required."),
            group.GetProperty("Mappings").EnumerateArray().Select(mapping => new RowRemap(
                mapping.GetProperty("OldRowId").GetInt32(),
                mapping.GetProperty("NewRowId").GetInt32(),
                mapping.TryGetProperty("AllowReplaceExistingTarget", out JsonElement allow) && allow.GetBoolean())).ToArray()))
        .ToArray();
    if (groups.Length == 0 || groups.Any(group => group.Mappings.Length == 0))
        throw new InvalidDataException("FMG row-remap manifest requires at least one group and one mapping per group.");
    if (groups.Select(group => group.MemberId).Distinct().Count() != groups.Length)
        throw new InvalidDataException("FMG row-remap member IDs must be unique.");
    foreach (RemapGroup group in groups)
    {
        if (group.Mappings.Any(mapping => mapping.OldRowId == mapping.NewRowId))
            throw new InvalidDataException($"FMG row-remap group {group.MemberName} contains an identity mapping.");
        if (group.Mappings.Select(mapping => mapping.OldRowId).Distinct().Count() != group.Mappings.Length
            || group.Mappings.Select(mapping => mapping.NewRowId).Distinct().Count() != group.Mappings.Length)
            throw new InvalidDataException($"FMG row-remap group {group.MemberName} contains duplicate source or target IDs.");
        var oldIds = group.Mappings.Select(mapping => mapping.OldRowId).ToHashSet();
        if (group.Mappings.Any(mapping => oldIds.Contains(mapping.NewRowId)))
            throw new InvalidDataException($"FMG row-remap group {group.MemberName} contains chained or cyclic mappings.");
    }

    BND4 source = BND4.Read(sourcePath);
    Dictionary<int, BinderFile> sourceFiles = FilesById(source, "row-remap source");
    var selectedMemberIds = groups.Select(group => group.MemberId).ToHashSet();
    var protectedMemberBytes = sourceFiles
        .Where(pair => !selectedMemberIds.Contains(pair.Key))
        .ToDictionary(pair => pair.Key, pair => pair.Value.Bytes.ToArray());
    var protectedRows = new Dictionary<int, SelectedRowSnapshot[]>();
    var results = new List<RowRemapResult>();

    foreach (RemapGroup group in groups)
    {
        if (!sourceFiles.TryGetValue(group.MemberId, out BinderFile? file))
            throw new InvalidDataException($"FMG row-remap member ID {group.MemberId} is missing.");
        if (!Path.GetFileName(file.Name).Equals(group.MemberName, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"FMG row-remap member name mismatch for {group.MemberId}: expected {group.MemberName}, got {file.Name}.");
        FMG fmg = FMG.Read(file.Bytes);
        var targetedIds = group.Mappings.SelectMany(mapping => new[] { mapping.OldRowId, mapping.NewRowId }).ToHashSet();
        protectedRows[group.MemberId] = SnapshotRows(fmg).Where(row => !targetedIds.Contains(row.RowId)).ToArray();

        foreach (RowRemap mapping in group.Mappings)
        {
            FMG.Entry[] oldMatches = fmg.Entries.Where(entry => entry.ID == mapping.OldRowId).ToArray();
            FMG.Entry[] newMatches = fmg.Entries.Where(entry => entry.ID == mapping.NewRowId).ToArray();
            if (oldMatches.Length != 1)
                throw new InvalidDataException($"FMG row-remap source {group.MemberName}:{mapping.OldRowId} must occur exactly once; found {oldMatches.Length}.");
            if (newMatches.Length > 1)
                throw new InvalidDataException($"FMG row-remap target {group.MemberName}:{mapping.NewRowId} occurs more than once.");
            string? text = oldMatches[0].Text;
            string? priorTarget = newMatches.SingleOrDefault()?.Text;
            if (newMatches.Length == 1 && !TextEqual(priorTarget, text) && !mapping.AllowReplaceExistingTarget)
                throw new InvalidDataException($"FMG row-remap target {group.MemberName}:{mapping.NewRowId} already has different text and replacement is not authorized.");

            fmg.Entries.Remove(oldMatches[0]);
            if (newMatches.Length == 1)
                newMatches[0].Text = text;
            else
                InsertEntry(fmg, mapping.NewRowId, 0, text);
            results.Add(new RowRemapResult(group.MemberId, group.MemberName, mapping.OldRowId,
                mapping.NewRowId, text, priorTarget, newMatches.Length == 1));
        }
        file.Bytes = fmg.Write();
    }

    Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
    source.Write(outputPath);
    BND4 readback = BND4.Read(outputPath);
    Dictionary<int, BinderFile> readbackFiles = FilesById(readback, "row-remap readback");
    foreach (var pair in protectedMemberBytes)
        if (!readbackFiles.TryGetValue(pair.Key, out BinderFile? file) || !file.Bytes.SequenceEqual(pair.Value))
            throw new InvalidDataException($"FMG row remap changed protected binder member {pair.Key}.");
    foreach (RemapGroup group in groups)
    {
        FMG readbackFmg = FMG.Read(readbackFiles[group.MemberId].Bytes);
        var targetedIds = group.Mappings.SelectMany(mapping => new[] { mapping.OldRowId, mapping.NewRowId }).ToHashSet();
        SelectedRowSnapshot[] unselected = SnapshotRows(readbackFmg).Where(row => !targetedIds.Contains(row.RowId)).ToArray();
        if (!unselected.SequenceEqual(protectedRows[group.MemberId]))
            throw new InvalidDataException($"FMG row remap changed unselected rows in {group.MemberName}.");
        foreach (RowRemapResult result in results.Where(result => result.MemberId == group.MemberId))
        {
            if (EntryAt(readbackFmg, result.OldRowId, 0) is not null)
                throw new InvalidDataException($"FMG row-remap source survived readback: {group.MemberName}:{result.OldRowId}.");
            FMG.Entry? actual = EntryAt(readbackFmg, result.NewRowId, 0);
            if (actual is null || !TextEqual(actual.Text, result.Text))
                throw new InvalidDataException($"FMG row-remap target failed readback: {group.MemberName}:{result.NewRowId}.");
        }
    }

    var report = new
    {
        Schema = "EldenNR.FmgThreeWay.RowRemapReport.v1",
        Source = new { Path = sourcePath, Sha256 = sourceSha },
        Manifest = new { Path = manifestPath, Sha256 = FileSha(manifestPath) },
        Output = new { Path = outputPath, Sha256 = FileSha(outputPath), BinderMembers = readback.Files.Count },
        Groups = groups.Length,
        Mappings = results.Count,
        Results = results,
        Verification = new
        {
            ExactTargetReadback = true,
            SourceRowsRemoved = true,
            ProtectedBinderMembers = protectedMemberBytes.Count,
            ProtectedBinderMembersUnchanged = true,
            ProtectedUnselectedRows = protectedRows.Values.Sum(rows => rows.Length),
            ProtectedUnselectedRowsUnchanged = true
        }
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }), new UTF8Encoding(false));
    Console.WriteLine($"FmgRowRemap|Groups={groups.Length}|Mappings={results.Count}|Readback=True");
    Console.WriteLine($"Report|{reportPath}");
    Console.WriteLine($"Wrote|{outputPath}");
    return 0;
}

static int RunSelectedMerge(
    string baseValue,
    string modValue,
    string currentValue,
    string manifestValue,
    string reportValue,
    string outputValue)
{
    string basePath = Path.GetFullPath(baseValue);
    string modPath = Path.GetFullPath(modValue);
    string currentPath = Path.GetFullPath(currentValue);
    string manifestPath = Path.GetFullPath(manifestValue);
    string reportPath = Path.GetFullPath(reportValue);
    string outputPath = Path.GetFullPath(outputValue);
    string baseSha = FileSha(basePath);
    string modSha = FileSha(modPath);
    string currentSha = FileSha(currentPath);

    using JsonDocument manifestDocument = JsonDocument.Parse(File.ReadAllText(manifestPath));
    JsonElement root = manifestDocument.RootElement;
    if (root.GetProperty("Schema").GetString() != "EldenNR.FmgThreeWay.SelectedRows.v1")
        throw new InvalidDataException("Unsupported selected FMG manifest schema.");
    RequireHash(root, "ExpectedBaseSha256", baseSha, "base message binder");
    RequireHash(root, "ExpectedModSha256", modSha, "mod message binder");
    RequireHash(root, "ExpectedCurrentSha256", currentSha, "current message binder");
    SelectedGroup[] groups = root.GetProperty("Groups").EnumerateArray()
        .Select(element => new SelectedGroup(
            element.GetProperty("MemberId").GetInt32(),
            element.GetProperty("MemberName").GetString() ?? throw new InvalidDataException("MemberName is required."),
            element.GetProperty("RowIds").EnumerateArray().Select(value => value.GetInt32()).ToArray()))
        .ToArray();
    if (groups.Length == 0 || groups.Any(group => group.RowIds.Length == 0))
        throw new InvalidDataException("Selected FMG manifest requires at least one group and one row per group.");
    if (groups.Select(group => group.MemberId).Distinct().Count() != groups.Length)
        throw new InvalidDataException("Selected FMG member IDs must be unique.");
    if (groups.Any(group => group.RowIds.Distinct().Count() != group.RowIds.Length))
        throw new InvalidDataException("Selected FMG row IDs must be unique within each group.");

    BND4 baseline = BND4.Read(basePath);
    BND4 mod = BND4.Read(modPath);
    BND4 current = BND4.Read(currentPath);
    Dictionary<int, BinderFile> baseFiles = FilesById(baseline, "selected base");
    Dictionary<int, BinderFile> modFiles = FilesById(mod, "selected mod");
    Dictionary<int, BinderFile> currentFiles = FilesById(current, "selected current");
    var selectedMemberIds = groups.Select(group => group.MemberId).ToHashSet();
    var protectedMemberBytes = currentFiles
        .Where(pair => !selectedMemberIds.Contains(pair.Key))
        .ToDictionary(pair => pair.Key, pair => pair.Value.Bytes.ToArray());
    var protectedRows = new Dictionary<int, SelectedRowSnapshot[]>();
    var rowResults = new List<SelectedRowResult>();
    var conflicts = new List<object>();

    foreach (SelectedGroup group in groups)
    {
        if (!baseFiles.TryGetValue(group.MemberId, out BinderFile? baseFile) ||
            !modFiles.TryGetValue(group.MemberId, out BinderFile? modFile) ||
            !currentFiles.TryGetValue(group.MemberId, out BinderFile? currentFile))
            throw new InvalidDataException($"Selected FMG member ID {group.MemberId} is missing from one or more inputs.");
        foreach (BinderFile file in new[] { baseFile, modFile, currentFile })
            if (!Path.GetFileName(file.Name).Equals(group.MemberName, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException($"Selected FMG member {group.MemberId} name mismatch: expected {group.MemberName}, got {file.Name}.");

        FMG baseFmg = FMG.Read(baseFile.Bytes);
        FMG modFmg = FMG.Read(modFile.Bytes);
        FMG currentFmg = FMG.Read(currentFile.Bytes);
        Dictionary<RowKey, FMG.Entry> baseRows = RowsByKey(baseFmg);
        Dictionary<RowKey, FMG.Entry> modRows = RowsByKey(modFmg);
        Dictionary<RowKey, FMG.Entry> currentRows = RowsByKey(currentFmg);
        var selectedIds = group.RowIds.ToHashSet();
        protectedRows[group.MemberId] = SnapshotRows(currentFmg)
            .Where(row => !selectedIds.Contains(row.RowId)).ToArray();

        foreach (int rowId in group.RowIds)
        {
            int baseCount = baseRows.Keys.Count(key => key.ID == rowId);
            int modCount = modRows.Keys.Count(key => key.ID == rowId);
            int currentCount = currentRows.Keys.Count(key => key.ID == rowId);
            if (modCount == 0)
                throw new InvalidDataException($"Selected FMG row {group.MemberName}:{rowId} is absent from the mod input.");
            if (baseCount > modCount || currentCount > modCount)
                throw new InvalidDataException($"Selected FMG row {group.MemberName}:{rowId} would require occurrence removal (base={baseCount}, mod={modCount}, current={currentCount}), which selectedmerge does not perform.");

            for (int occurrence = 0; occurrence < modCount; occurrence++)
            {
                var key = new RowKey(rowId, occurrence);
                baseRows.TryGetValue(key, out FMG.Entry? before);
                modRows.TryGetValue(key, out FMG.Entry? after);
                currentRows.TryGetValue(key, out FMG.Entry? now);
                string resolution;
                if (TextEqual(now?.Text, after!.Text))
                    resolution = "AlreadyApplied";
                else if (TextEqual(now?.Text, before?.Text))
                    resolution = "ApplyMod";
                else
                {
                    resolution = "Conflict";
                    conflicts.Add(new { group.MemberId, group.MemberName, RowId = rowId, Occurrence = occurrence, Base = before?.Text, Mod = after.Text, Current = now?.Text });
                }
                rowResults.Add(new(group.MemberId, group.MemberName, rowId, occurrence,
                    before is null ? "Added" : "Changed", before?.Text, after.Text, now?.Text, resolution));
                if (resolution != "ApplyMod") continue;
                FMG.Entry? target = EntryAt(currentFmg, rowId, occurrence);
                if (target is null)
                    InsertEntry(currentFmg, rowId, occurrence, after.Text);
                else
                    target.Text = after.Text;
            }
        }
        currentFile.Bytes = currentFmg.Write();
    }

    if (conflicts.Count > 0)
    {
        WriteSelectedReport(reportPath, basePath, baseSha, modPath, modSha, currentPath, currentSha,
            manifestPath, null, groups, rowResults, conflicts, null);
        throw new InvalidDataException($"Refusing selected FMG merge with {conflicts.Count} conflict(s). See {reportPath}.");
    }

    Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
    current.Write(outputPath);
    BND4 readback = BND4.Read(outputPath);
    Dictionary<int, BinderFile> readbackFiles = FilesById(readback, "selected readback");
    foreach (var pair in protectedMemberBytes)
        if (!readbackFiles.TryGetValue(pair.Key, out BinderFile? file) || !file.Bytes.SequenceEqual(pair.Value))
            throw new InvalidDataException($"Selected FMG merge changed protected binder member {pair.Key}.");
    foreach (SelectedGroup group in groups)
    {
        FMG readbackFmg = FMG.Read(readbackFiles[group.MemberId].Bytes);
        SelectedRowSnapshot[] unselectedReadback = SnapshotRows(readbackFmg)
            .Where(row => !group.RowIds.Contains(row.RowId)).ToArray();
        if (!unselectedReadback.SequenceEqual(protectedRows[group.MemberId]))
            throw new InvalidDataException($"Selected FMG merge changed unselected rows in {group.MemberName}.");
        FMG modFmg = FMG.Read(modFiles[group.MemberId].Bytes);
        foreach (int rowId in group.RowIds)
        {
            int expectedCount = modFmg.Entries.Count(entry => entry.ID == rowId);
            int actualCount = readbackFmg.Entries.Count(entry => entry.ID == rowId);
            if (expectedCount != actualCount)
                throw new InvalidDataException($"Selected FMG row occurrence count failed readback: {group.MemberName}:{rowId} ({actualCount}/{expectedCount}).");
            for (int occurrence = 0; occurrence < expectedCount; occurrence++)
            {
                FMG.Entry? expected = EntryAt(modFmg, rowId, occurrence);
                FMG.Entry? actual = EntryAt(readbackFmg, rowId, occurrence);
                if (expected is null || actual is null || !TextEqual(expected.Text, actual.Text))
                    throw new InvalidDataException($"Selected FMG row failed readback: {group.MemberName}:{rowId}:{occurrence}.");
            }
        }
    }

    var verification = new
    {
        ExactSelectedRowReadback = true,
        ProtectedBinderMembers = protectedMemberBytes.Count,
        ProtectedBinderMembersUnchanged = true,
        ProtectedUnselectedRows = protectedRows.Values.Sum(rows => rows.Length),
        ProtectedUnselectedRowsUnchanged = true,
        BinderMembers = readback.Files.Count
    };
    WriteSelectedReport(reportPath, basePath, baseSha, modPath, modSha, currentPath, currentSha,
        manifestPath, outputPath, groups, rowResults, conflicts, verification);
    Console.WriteLine($"FmgSelectedMerge|Groups={groups.Length}|Rows={rowResults.Count}|Applied={rowResults.Count(row => row.Resolution == "ApplyMod")}|Already={rowResults.Count(row => row.Resolution == "AlreadyApplied")}|Conflicts=0|Readback=True");
    Console.WriteLine($"Report|{reportPath}");
    Console.WriteLine($"Wrote|{outputPath}");
    return 0;
}

static void WriteSelectedReport(
    string reportPath,
    string basePath,
    string baseSha,
    string modPath,
    string modSha,
    string currentPath,
    string currentSha,
    string manifestPath,
    string? outputPath,
    SelectedGroup[] groups,
    List<SelectedRowResult> rows,
    List<object> conflicts,
    object? verification)
{
    var report = new
    {
        Schema = "EldenNR.FmgThreeWay.SelectedMerge.v1",
        Base = new { Path = basePath, Sha256 = baseSha },
        Mod = new { Path = modPath, Sha256 = modSha },
        Current = new { Path = currentPath, Sha256 = currentSha },
        Manifest = new { Path = manifestPath, Sha256 = FileSha(manifestPath) },
        Output = outputPath is null ? null : new { Path = outputPath, Sha256 = FileSha(outputPath) },
        Groups = groups,
        SelectedRows = rows.Count,
        Applied = rows.Count(row => row.Resolution == "ApplyMod"),
        AlreadyApplied = rows.Count(row => row.Resolution == "AlreadyApplied"),
        ConflictCount = conflicts.Count,
        Rows = rows,
        Conflicts = conflicts,
        Verification = verification
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }), new UTF8Encoding(false));
}

static void RequireHash(JsonElement root, string propertyName, string actual, string label)
{
    string expected = root.GetProperty(propertyName).GetString()
        ?? throw new InvalidDataException($"{propertyName} is required.");
    if (!actual.Equals(expected, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException($"Hash mismatch for {label}. Expected {expected}, got {actual}.");
}

static string FileSha(string path) => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path)));

static SelectedRowSnapshot[] SnapshotRows(FMG fmg)
{
    var occurrences = new Dictionary<int, int>();
    return fmg.Entries.Select(entry =>
    {
        int occurrence = occurrences.GetValueOrDefault(entry.ID);
        occurrences[entry.ID] = occurrence + 1;
        return new SelectedRowSnapshot(entry.ID, occurrence, entry.Text);
    }).ToArray();
}

static Dictionary<RowKey, FMG.Entry> RowsByKey(FMG fmg)
{
    var result = new Dictionary<RowKey, FMG.Entry>();
    var occurrences = new Dictionary<int, int>();
    foreach (FMG.Entry entry in fmg.Entries)
    {
        int occurrence = occurrences.GetValueOrDefault(entry.ID);
        occurrences[entry.ID] = occurrence + 1;
        result.Add(new RowKey(entry.ID, occurrence), entry);
    }
    return result;
}

static FMG.Entry? EntryAt(FMG fmg, int id, int occurrence)
{
    int seen = 0;
    foreach (FMG.Entry entry in fmg.Entries)
    {
        if (entry.ID != id) continue;
        if (seen == occurrence) return entry;
        seen++;
    }
    return null;
}

static void InsertEntry(FMG fmg, int id, int occurrence, string? text)
{
    int seen = 0;
    for (int index = 0; index < fmg.Entries.Count; index++)
    {
        FMG.Entry entry = fmg.Entries[index];
        if (entry.ID == id)
        {
            if (seen == occurrence)
            {
                fmg.Entries.Insert(index, new FMG.Entry(id, text));
                return;
            }
            seen++;
            continue;
        }
        if (entry.ID > id)
        {
            fmg.Entries.Insert(index, new FMG.Entry(id, text));
            return;
        }
    }
    fmg.Entries.Add(new FMG.Entry(id, text));
}

static bool TextEqual(string? left, string? right) => string.Equals(left, right, StringComparison.Ordinal);
static bool BytesEqual(byte[]? left, byte[]? right) => left is null ? right is null : right is not null && left.SequenceEqual(right);

static JsonElement[] ReadPolicyRules(JsonElement root)
{
    if (!root.TryGetProperty("Schema", out JsonElement schema)
        || schema.GetString() != "EldenNR.FmgThreeWay.Policy.v1")
        throw new InvalidDataException("Unsupported FMG three-way policy schema.");
    if (!root.TryGetProperty("Rules", out JsonElement rules) || rules.ValueKind != JsonValueKind.Array)
        throw new InvalidDataException("FMG three-way policy must contain a Rules array.");
    return rules.EnumerateArray().Select(rule => rule.Clone()).ToArray();
}

static string? ResolvePolicyChoice(
    JsonElement[] rules,
    HashSet<int> usedRules,
    int memberId,
    RowKey rowKey,
    string kind)
{
    int[] matches = rules
        .Select((rule, index) => new { Rule = rule, Index = index })
        .Where(item => item.Rule.GetProperty("MemberId").GetInt32() == memberId
            && item.Rule.GetProperty("RowId").GetInt32() == rowKey.ID
            && item.Rule.GetProperty("Occurrence").GetInt32() == rowKey.Occurrence
            && string.Equals(item.Rule.GetProperty("Kind").GetString(), kind, StringComparison.OrdinalIgnoreCase))
        .Select(item => item.Index)
        .ToArray();
    if (matches.Length == 0) return null;
    if (matches.Length != 1)
        throw new InvalidDataException($"FMG policy has duplicate rules for member {memberId}, row {rowKey.ID}:{rowKey.Occurrence}, kind {kind}.");
    usedRules.Add(matches[0]);
    string? choice = rules[matches[0]].GetProperty("Choice").GetString();
    if (choice is not ("Mod" or "Current"))
        throw new InvalidDataException($"Unsupported FMG policy choice '{choice}'.");
    return choice;
}

static object FileRecord(string path, BND4 binder) => new
{
    Path = path,
    Length = new FileInfo(path).Length,
    Sha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))),
    BinderMembers = binder.Files.Count,
    FmgMembers = binder.Files.Count(file => file.Name.EndsWith(".fmg", StringComparison.OrdinalIgnoreCase)),
};

record MemberDelta(int MemberId, string? BaseName, string? ModName, string? CurrentName, string Kind, string Resolution);
record RowKey(int ID, int Occurrence);
record RowDelta(int MemberId, string MemberName, int RowId, int Occurrence, string Kind, string? Before, string? After, string? Current, string Resolution);
record Conflict(int MemberId, int? RowId, int? Occurrence, string Kind);
record SelectedGroup(int MemberId, string MemberName, int[] RowIds);
record SelectedRowResult(int MemberId, string MemberName, int RowId, int Occurrence, string Kind, string? Base, string? Mod, string? Current, string Resolution);
record SelectedRowSnapshot(int RowId, int Occurrence, string? Text);
record RemapGroup(int MemberId, string MemberName, RowRemap[] Mappings);
record RowRemap(int OldRowId, int NewRowId, bool AllowReplaceExistingTarget);
record RowRemapResult(int MemberId, string MemberName, int OldRowId, int NewRowId, string? Text, string? PreviousTargetText, bool ReplacedExistingTarget);
