using SoulsFormats;
using SoulsFormats.Cryptography;
using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Xml.Linq;

sealed class Policy
{
    public string Schema { get; set; } = "";
    public string ExpectedSourceSha256 { get; set; } = "";
    public List<RowMappingSpec> Mappings { get; set; } = new();
    public List<RowRemovalSpec> RemoveRows { get; set; } = new();
    public List<PruneRuleSpec> PruneReferences { get; set; } = new();
    public bool BlockPotentialUntypedReferences { get; set; }
}

sealed class RowMappingSpec
{
    public string Param { get; set; } = "";
    public int SourceId { get; set; }
    public int SourceOccurrence { get; set; }
    public int NewId { get; set; }
    public Dictionary<string, JsonElement> Assignments { get; set; } = new(StringComparer.Ordinal);
    public string Reason { get; set; } = "";
}

sealed class RowRemovalSpec
{
    public string Param { get; set; } = "";
    public int SourceId { get; set; }
    public int SourceOccurrence { get; set; }
    public string Reason { get; set; } = "";
}

sealed class PruneRuleSpec
{
    public string SourceParam { get; set; } = "";
    public string Field { get; set; } = "";
    public string TargetParam { get; set; } = "";
    public Dictionary<string, JsonElement> Conditions { get; set; } = new(StringComparer.Ordinal);
    public string Reason { get; set; } = "";
}

sealed class RowHandle
{
    public required string Param { get; init; }
    public required PARAM.Row Row { get; init; }
    public required int OriginalId { get; init; }
    public required int OriginalOccurrence { get; init; }
    public required int OriginalIndex { get; init; }
    public bool Removed { get; set; }
    public string RemovalReason { get; set; } = "";
}

sealed record RefTarget(string Param, IReadOnlyDictionary<string, string> Conditions);
sealed record MetaField(string Name, IReadOnlyList<RefTarget> Targets, string VirtualRef, string ExternalRefs);
sealed record MetaParam(string Name, IReadOnlyDictionary<string, MetaField> Fields);

static class Program
{
    const string PolicySchema = "EldenNR.ParamTypedRemapTool.Policy.v1";

    static int Usage()
    {
        Console.Error.WriteLine("Usage: ParamTypedRemapTool apply <source.bin> <output.bin> <paramdefDir> <metaDir> <policy.json> <report.json>");
        return 2;
    }

    static string NormalizeParam(string name)
    {
        string shortName = Path.GetFileName(name.Replace('\\', Path.DirectorySeparatorChar).Replace('/', Path.DirectorySeparatorChar));
        return shortName.EndsWith(".param", StringComparison.OrdinalIgnoreCase)
            ? shortName[..^6]
            : shortName;
    }

    static string ShortName(BinderFile file)
    {
        string name = file.Name ?? "";
        return Path.GetFileName(name.Replace('\\', Path.DirectorySeparatorChar).Replace('/', Path.DirectorySeparatorChar));
    }

    static RegulationDecryptor.RegulationKey DetectKey(string path)
    {
        RegulationDecryptor.RegulationKey[] keys =
        {
            RegulationDecryptor.RegulationKey.EldenRingNightreign,
            RegulationDecryptor.RegulationKey.EldenRing,
            RegulationDecryptor.RegulationKey.DarkSouls3,
            RegulationDecryptor.RegulationKey.ArmoredCore6,
        };
        foreach (var key in keys)
        {
            try
            {
                RegulationDecryptor.DecryptBndWithKey(path, key);
                return key;
            }
            catch { }
        }
        throw new InvalidDataException($"Could not decrypt regulation with known keys: {path}");
    }

    static BND4 ReadReg(string path) => RegulationDecryptor.DecryptBndWithKey(path, DetectKey(path));
    static void WriteReg(string path, BND4 bnd, RegulationDecryptor.RegulationKey key) => RegulationDecryptor.EncryptRegulationWithKey(path, bnd, key);

    static string Sha256File(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    static string AggregateDirectoryHash(string dir)
    {
        string root = Path.GetFullPath(dir);
        var lines = Directory.GetFiles(root, "*", SearchOption.AllDirectories)
            .Order(StringComparer.OrdinalIgnoreCase)
            .Select(path => $"{Path.GetRelativePath(root, path).Replace('\\', '/').ToLowerInvariant()}\t{new FileInfo(path).Length}\t{Sha256File(path)}");
        return Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(string.Join("\n", lines)))).ToLowerInvariant();
    }

    static List<PARAMDEF> LoadParamdefs(string dir)
    {
        return Directory.GetFiles(dir, "*.xml", SearchOption.AllDirectories)
            .Select(path => PARAMDEF.XmlDeserialize(path, true, false))
            .ToList();
    }

    static void ApplyDef(PARAM param, IEnumerable<PARAMDEF> defs)
    {
        IList<PARAMDEF> defList = defs as IList<PARAMDEF> ?? defs.ToList();
        if (param.DetectedSize > 0 && param.DetectedSize <= int.MaxValue)
        {
            var sizedDefs = new List<(PARAMDEF Def, int Size, ulong RegulationVersion, bool DataVersionMatch)>();
            foreach (PARAMDEF def in defList.Where(def => def.ParamType == param.ParamType))
            {
                bool dataVersionMatch = def.DataVersion == param.ParamdefDataVersion;
                if (!def.VersionAware)
                {
                    sizedDefs.Add((def, def.GetRowSize(), ulong.MaxValue, dataVersionMatch));
                    continue;
                }
                var versions = new HashSet<ulong> { 0, ulong.MaxValue };
                foreach (PARAMDEF.Field field in def.Fields)
                {
                    versions.Add(field.FirstRegulationVersion);
                    if (field.RemovedRegulationVersion != 0)
                        versions.Add(field.RemovedRegulationVersion);
                }
                foreach (ulong version in versions)
                {
                    PARAMDEF filtered = def.GetFilteredParamdefForRegulationVersion(version);
                    sizedDefs.Add((filtered, filtered.GetRowSize(), version, dataVersionMatch));
                }
            }
            var selected = sizedDefs
                .Where(candidate => candidate.Size > 0 && candidate.Size <= param.DetectedSize)
                .OrderByDescending(candidate => candidate.Size == param.DetectedSize)
                .ThenByDescending(candidate => candidate.DataVersionMatch)
                .ThenByDescending(candidate => candidate.Size)
                .ThenByDescending(candidate => candidate.RegulationVersion)
                .FirstOrDefault();
            if (selected.Def != null)
            {
                if (selected.Size < param.DetectedSize)
                {
                    int opaqueBytes = checked((int)(param.DetectedSize - selected.Size));
                    selected.Def.Fields.Add(new PARAMDEF.Field(selected.Def, PARAMDEF.DefType.dummy8, "_paramTypedRemapOpaqueTail")
                    {
                        ArrayLength = opaqueBytes,
                        DisplayName = "Opaque regulation-version tail",
                        Description = "Preserved verbatim for existing rows.",
                    });
                }
                param.ApplyParamdef(selected.Def);
                return;
            }
        }
        if (param.ApplyRegulationVersionedParamdefCarefully(defList, ulong.MaxValue)) return;
        if (param.ApplyParamdefCarefully(defList)) return;
        throw new InvalidDataException($"No matching PARAMDEF for {param.ParamType}, row size {param.DetectedSize}.");
    }

    static bool EqualValue(object? a, object? b)
    {
        if (a is byte[] aa && b is byte[] bb) return aa.SequenceEqual(bb);
        return Equals(a, b);
    }

    static bool RowsEqual(PARAM.Row a, PARAM.Row b)
    {
        if (a.ID != b.ID || !string.Equals(a.Name, b.Name, StringComparison.Ordinal) || a.Cells.Count != b.Cells.Count)
            return false;
        for (int i = 0; i < a.Cells.Count; i++)
        {
            PARAM.Cell ac = a.Cells[i];
            PARAM.Cell bc = b.Cells[i];
            if (!string.Equals(ac.InternalName, bc.InternalName, StringComparison.Ordinal) || !EqualValue(ac.Value, bc.Value))
                return false;
        }
        return true;
    }

    static bool TryIntegral(object value, out long result)
    {
        switch (value)
        {
            case sbyte v: result = v; return true;
            case byte v: result = v; return true;
            case short v: result = v; return true;
            case ushort v: result = v; return true;
            case int v: result = v; return true;
            case uint v: result = v; return true;
            case long v: result = v; return true;
            case ulong v when v <= long.MaxValue: result = (long)v; return true;
            default: result = 0; return false;
        }
    }

    static object ConvertIntegralLike(object current, long value)
    {
        checked
        {
            return current switch
            {
                sbyte => (sbyte)value,
                byte => (byte)value,
                short => (short)value,
                ushort => (ushort)value,
                int => (int)value,
                uint => (uint)value,
                long => value,
                ulong => (ulong)value,
                _ => throw new NotSupportedException($"Field type is not integral: {current.GetType().FullName}"),
            };
        }
    }

    static object ConvertJsonLike(object current, JsonElement element)
    {
        string text = element.ValueKind switch
        {
            JsonValueKind.String => element.GetString() ?? "",
            JsonValueKind.Number => element.GetRawText(),
            JsonValueKind.True => "1",
            JsonValueKind.False => "0",
            _ => throw new InvalidDataException($"Unsupported assignment JSON value kind: {element.ValueKind}"),
        };
        return current switch
        {
            sbyte => sbyte.Parse(text, CultureInfo.InvariantCulture),
            byte => byte.Parse(text, CultureInfo.InvariantCulture),
            short => short.Parse(text, CultureInfo.InvariantCulture),
            ushort => ushort.Parse(text, CultureInfo.InvariantCulture),
            int => int.Parse(text, CultureInfo.InvariantCulture),
            uint => uint.Parse(text, CultureInfo.InvariantCulture),
            long => long.Parse(text, CultureInfo.InvariantCulture),
            ulong => ulong.Parse(text, CultureInfo.InvariantCulture),
            float => float.Parse(text, CultureInfo.InvariantCulture),
            double => double.Parse(text, CultureInfo.InvariantCulture),
            _ => throw new NotSupportedException($"Unsupported assignment field type: {current.GetType().FullName}"),
        };
    }

    static string Invariant(object value) => Convert.ToString(value, CultureInfo.InvariantCulture) ?? "";

    static IReadOnlyList<string> SplitTopLevel(string text)
    {
        var result = new List<string>();
        int depth = 0;
        int start = 0;
        for (int i = 0; i < text.Length; i++)
        {
            char ch = text[i];
            if (ch == '(') depth++;
            else if (ch == ')') depth--;
            else if (ch == ',' && depth == 0)
            {
                string part = text[start..i].Trim();
                if (part.Length != 0) result.Add(part);
                start = i + 1;
            }
        }
        string last = text[start..].Trim();
        if (last.Length != 0) result.Add(last);
        if (depth != 0) throw new InvalidDataException($"Unbalanced Refs expression: {text}");
        return result;
    }

    static IReadOnlyList<RefTarget> ParseRefs(string refs)
    {
        var targets = new List<RefTarget>();
        foreach (string part in SplitTopLevel(refs))
        {
            int open = part.IndexOf('(');
            string name;
            string conditionText;
            if (open < 0)
            {
                name = part.Trim();
                conditionText = "";
            }
            else
            {
                if (!part.EndsWith(')')) throw new InvalidDataException($"Malformed Refs target: {part}");
                name = part[..open].Trim();
                conditionText = part[(open + 1)..^1];
            }
            if (name.Length == 0) throw new InvalidDataException($"Empty Refs target: {refs}");
            var conditions = new Dictionary<string, string>(StringComparer.Ordinal);
            foreach (string token in conditionText.Split(new[] { ',', ';', '&' }, StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries))
            {
                string[] pair = token.Split('=', 2, StringSplitOptions.TrimEntries);
                if (pair.Length != 2 || pair[0].Length == 0)
                    throw new InvalidDataException($"Malformed reference condition '{token}' in '{part}'.");
                conditions.Add(pair[0], pair[1]);
            }
            targets.Add(new RefTarget(NormalizeParam(name), conditions));
        }
        return targets;
    }

    static Dictionary<string, MetaParam> LoadMeta(string dir)
    {
        var result = new Dictionary<string, MetaParam>(StringComparer.OrdinalIgnoreCase);
        foreach (string path in Directory.GetFiles(dir, "*.xml", SearchOption.AllDirectories))
        {
            string name = NormalizeParam(Path.GetFileNameWithoutExtension(path));
            XDocument doc = XDocument.Load(path, LoadOptions.PreserveWhitespace);
            var fields = new Dictionary<string, MetaField>(StringComparer.Ordinal);
            foreach (XElement node in doc.Descendants().Where(node => node.Attribute("Refs") != null || node.Attribute("VRef") != null || node.Attribute("VirtualRef") != null || node.Attribute("ExtRefs") != null))
            {
                string fieldName = node.Name.LocalName;
                string refs = (string?)node.Attribute("Refs") ?? "";
                string vref = (string?)node.Attribute("VRef") ?? (string?)node.Attribute("VirtualRef") ?? "";
                string ext = (string?)node.Attribute("ExtRefs") ?? "";
                fields[fieldName] = new MetaField(fieldName, refs.Length == 0 ? Array.Empty<RefTarget>() : ParseRefs(refs), vref, ext);
            }
            result[name] = new MetaParam(name, fields);
        }
        return result;
    }

    static MetaParam? ResolveMeta(string param, IReadOnlyDictionary<string, MetaParam> meta)
    {
        if (meta.TryGetValue(param, out MetaParam? exact)) return exact;
        string[] suffixes = { "_PC", "_Pc", "_pc", "_NPC", "_Npc", "_npc" };
        foreach (string suffix in suffixes)
        {
            if (param.EndsWith(suffix, StringComparison.Ordinal) && meta.TryGetValue(param[..^suffix.Length], out MetaParam? generic))
                return generic;
        }
        int underscore = param.LastIndexOf('_');
        if (underscore > 0 && meta.TryGetValue(param[..underscore], out MetaParam? fallback)) return fallback;
        return null;
    }

    static bool ParamTargetMatches(string mappedParam, string refTarget)
    {
        if (mappedParam.Equals(refTarget, StringComparison.OrdinalIgnoreCase)) return true;
        string mappedBase = mappedParam;
        foreach (string suffix in new[] { "_PC", "_Pc", "_pc", "_NPC", "_Npc", "_npc" })
            if (mappedBase.EndsWith(suffix, StringComparison.Ordinal)) mappedBase = mappedBase[..^suffix.Length];
        return mappedBase.Equals(refTarget, StringComparison.OrdinalIgnoreCase);
    }

    static bool ConditionsMatch(PARAM.Row row, IReadOnlyDictionary<string, string> conditions)
    {
        foreach ((string field, string expected) in conditions)
        {
            PARAM.Cell? cell = row.Cells.FirstOrDefault(cell => cell.InternalName == field);
            if (cell == null || !Invariant(cell.Value).Equals(expected, StringComparison.OrdinalIgnoreCase)) return false;
        }
        return true;
    }

    static Dictionary<(int Id, int Occurrence), RowHandle> IndexHandles(IEnumerable<RowHandle> handles)
    {
        return handles.ToDictionary(handle => (handle.OriginalId, handle.OriginalOccurrence));
    }

    static List<RowHandle> MakeHandles(string param, PARAM value)
    {
        var occurrences = new Dictionary<int, int>();
        var result = new List<RowHandle>(value.Rows.Count);
        for (int index = 0; index < value.Rows.Count; index++)
        {
            PARAM.Row row = value.Rows[index];
            int occurrence = occurrences.TryGetValue(row.ID, out int found) ? found : 0;
            occurrences[row.ID] = occurrence + 1;
            result.Add(new RowHandle
            {
                Param = param,
                Row = row,
                OriginalId = row.ID,
                OriginalOccurrence = occurrence,
                OriginalIndex = index,
            });
        }
        return result;
    }

    static int RunApply(string sourcePath, string outputPath, string paramdefDir, string metaDir, string policyPath, string reportPath)
    {
        sourcePath = Path.GetFullPath(sourcePath);
        outputPath = Path.GetFullPath(outputPath);
        paramdefDir = Path.GetFullPath(paramdefDir);
        metaDir = Path.GetFullPath(metaDir);
        policyPath = Path.GetFullPath(policyPath);
        reportPath = Path.GetFullPath(reportPath);
        if (File.Exists(outputPath)) throw new IOException($"Refusing to overwrite output: {outputPath}");
        if (File.Exists(reportPath)) throw new IOException($"Refusing to overwrite report: {reportPath}");
        if (!File.Exists(sourcePath)) throw new FileNotFoundException("Source regulation missing.", sourcePath);
        if (!File.Exists(policyPath)) throw new FileNotFoundException("Policy missing.", policyPath);

        var jsonOptions = new JsonSerializerOptions
        {
            PropertyNameCaseInsensitive = true,
            NumberHandling = JsonNumberHandling.AllowReadingFromString,
        };
        Policy policy = JsonSerializer.Deserialize<Policy>(File.ReadAllText(policyPath), jsonOptions)
            ?? throw new InvalidDataException("Policy deserialized to null.");
        if (policy.Schema != PolicySchema) throw new InvalidDataException($"Unsupported policy schema: {policy.Schema}");
        string sourceSha = Sha256File(sourcePath);
        if (!sourceSha.Equals(policy.ExpectedSourceSha256, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"Source SHA256 mismatch. Expected {policy.ExpectedSourceSha256}, got {sourceSha}.");
        if (policy.Mappings.Count == 0 && policy.RemoveRows.Count == 0)
            throw new InvalidDataException("Policy contains no mappings or removals.");

        BND4 bnd = ReadReg(sourcePath);
        var key = DetectKey(sourcePath);
        List<PARAMDEF> defs = LoadParamdefs(paramdefDir);
        Dictionary<string, MetaParam> meta = LoadMeta(metaDir);
        var beforeMembers = bnd.Files.ToDictionary(file => file.ID, file => new { Name = file.Name ?? "", Bytes = file.Bytes.ToArray() });
        var binderFiles = new Dictionary<string, BinderFile>(StringComparer.OrdinalIgnoreCase);
        var parameters = new Dictionary<string, PARAM>(StringComparer.OrdinalIgnoreCase);
        var handles = new Dictionary<string, List<RowHandle>>(StringComparer.OrdinalIgnoreCase);
        foreach (BinderFile file in bnd.Files.Where(file => ShortName(file).EndsWith(".param", StringComparison.OrdinalIgnoreCase)))
        {
            string paramName = NormalizeParam(ShortName(file));
            PARAM param = PARAM.Read(file.Bytes);
            ApplyDef(param, defs);
            binderFiles.Add(paramName, file);
            parameters.Add(paramName, param);
            handles.Add(paramName, MakeHandles(paramName, param));
        }

        string P(string value)
        {
            string normalized = NormalizeParam(value);
            if (!parameters.ContainsKey(normalized)) throw new KeyNotFoundException($"PARAM not found in source regulation: {value}");
            return parameters.Keys.Single(keyName => keyName.Equals(normalized, StringComparison.OrdinalIgnoreCase));
        }

        var changedParams = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var removalReports = new List<object>();
        var removedIds = new Dictionary<string, HashSet<int>>(StringComparer.OrdinalIgnoreCase);
        foreach (RowRemovalSpec removal in policy.RemoveRows)
        {
            string param = P(removal.Param);
            var index = IndexHandles(handles[param]);
            if (!index.TryGetValue((removal.SourceId, removal.SourceOccurrence), out RowHandle? handle))
                throw new KeyNotFoundException($"Removal row missing: {param} {removal.SourceId} occurrence {removal.SourceOccurrence}.");
            if (handle.Removed) throw new InvalidDataException($"Row removed more than once: {param} {removal.SourceId} occurrence {removal.SourceOccurrence}.");
            handle.Removed = true;
            handle.RemovalReason = removal.Reason;
            changedParams.Add(param);
            removalReports.Add(new { Param = param, RowId = removal.SourceId, Occurrence = removal.SourceOccurrence, Kind = "Explicit", removal.Reason });
        }

        void RecomputeFullyRemovedIds()
        {
            foreach ((string param, List<RowHandle> list) in handles)
            {
                HashSet<int> set = removedIds.TryGetValue(param, out HashSet<int>? existing)
                    ? existing
                    : removedIds[param] = new HashSet<int>();
                foreach (IGrouping<int, RowHandle> group in list.GroupBy(handle => handle.OriginalId))
                    if (group.All(handle => handle.Removed)) set.Add(group.Key);
            }
        }
        RecomputeFullyRemovedIds();

        int prunePass = 0;
        while (true)
        {
            prunePass++;
            int removedThisPass = 0;
            foreach (PruneRuleSpec rawRule in policy.PruneReferences)
            {
                string sourceParam = P(rawRule.SourceParam);
                string targetParam = P(rawRule.TargetParam);
                if (!removedIds.TryGetValue(targetParam, out HashSet<int>? targetRemoved) || targetRemoved.Count == 0) continue;
                foreach (RowHandle handle in handles[sourceParam].Where(handle => !handle.Removed).ToArray())
                {
                    PARAM.Cell? referenceCell = handle.Row.Cells.FirstOrDefault(cell => cell.InternalName == rawRule.Field);
                    if (referenceCell == null) throw new KeyNotFoundException($"Prune field missing: {sourceParam}.{rawRule.Field}");
                    if (!TryIntegral(referenceCell.Value, out long value)) throw new InvalidDataException($"Prune field is not integral: {sourceParam}.{rawRule.Field}");
                    bool conditions = true;
                    foreach ((string field, JsonElement expectedJson) in rawRule.Conditions)
                    {
                        PARAM.Cell? conditionCell = handle.Row.Cells.FirstOrDefault(cell => cell.InternalName == field);
                        if (conditionCell == null) throw new KeyNotFoundException($"Prune condition field missing: {sourceParam}.{field}");
                        string expected = expectedJson.ValueKind == JsonValueKind.String ? expectedJson.GetString() ?? "" : expectedJson.GetRawText();
                        if (!Invariant(conditionCell.Value).Equals(expected, StringComparison.OrdinalIgnoreCase)) { conditions = false; break; }
                    }
                    if (conditions && value >= int.MinValue && value <= int.MaxValue && targetRemoved.Contains((int)value))
                    {
                        handle.Removed = true;
                        handle.RemovalReason = rawRule.Reason;
                        changedParams.Add(sourceParam);
                        removedThisPass++;
                        removalReports.Add(new { Param = sourceParam, RowId = handle.OriginalId, Occurrence = handle.OriginalOccurrence, Kind = "PrunedReference", TargetParam = targetParam, TargetId = value, Field = rawRule.Field, rawRule.Reason, Pass = prunePass });
                    }
                }
            }
            if (removedThisPass == 0) break;
            RecomputeFullyRemovedIds();
            if (prunePass > 64) throw new InvalidDataException("Reference-prune fixpoint exceeded 64 passes.");
        }

        var mappingByKey = new Dictionary<(string Param, int Id, int Occurrence), RowMappingSpec>();
        var idMaps = new Dictionary<string, Dictionary<long, long>>(StringComparer.OrdinalIgnoreCase);
        var mappingReports = new List<object>();
        foreach (RowMappingSpec spec in policy.Mappings)
        {
            string param = P(spec.Param);
            var keyTuple = (param, spec.SourceId, spec.SourceOccurrence);
            if (!mappingByKey.TryAdd(keyTuple, spec)) throw new InvalidDataException($"Duplicate mapping: {param} {spec.SourceId} occurrence {spec.SourceOccurrence}.");
            RowHandle handle = IndexHandles(handles[param]).GetValueOrDefault((spec.SourceId, spec.SourceOccurrence))
                ?? throw new KeyNotFoundException($"Mapping source row missing: {param} {spec.SourceId} occurrence {spec.SourceOccurrence}.");
            if (handle.Removed) throw new InvalidDataException($"Mapped row was removed: {param} {spec.SourceId} occurrence {spec.SourceOccurrence}.");
            if (!idMaps.TryGetValue(param, out Dictionary<long, long>? map)) idMaps[param] = map = new Dictionary<long, long>();
            if (map.TryGetValue(spec.SourceId, out long existingNew) && existingNew != spec.NewId)
                throw new InvalidDataException($"Ambiguous reference mapping for {param} ID {spec.SourceId}: {existingNew} vs {spec.NewId}.");
            map[spec.SourceId] = spec.NewId;
        }

        foreach ((string param, Dictionary<long, long> map) in idMaps)
        {
            foreach ((long oldId, long newId) in map)
            {
                RowHandle[] remainingOld = handles[param].Where(handle => !handle.Removed && handle.OriginalId == oldId).ToArray();
                if (remainingOld.Any(handle => !mappingByKey.ContainsKey((param, handle.OriginalId, handle.OriginalOccurrence))))
                    throw new InvalidDataException($"Not all occurrences are mapped for {param} ID {oldId}; typed references would be ambiguous.");
                RowHandle[] occupyingNew = handles[param].Where(handle => !handle.Removed && handle.OriginalId == newId && !mappingByKey.ContainsKey((param, handle.OriginalId, handle.OriginalOccurrence))).ToArray();
                if (occupyingNew.Length != 0)
                    throw new InvalidDataException($"Target ID occupied in {param}: {newId} ({occupyingNew.Length} occurrence(s)).");
            }
        }

        foreach (((string param, int id, int occurrence), RowMappingSpec spec) in mappingByKey)
        {
            RowHandle handle = IndexHandles(handles[param])[(id, occurrence)];
            int assignmentChanges = 0;
            foreach ((string field, JsonElement value) in spec.Assignments)
            {
                PARAM.Cell? cell = handle.Row.Cells.FirstOrDefault(cell => cell.InternalName == field)
                    ?? throw new KeyNotFoundException($"Assignment field missing: {param}.{field}");
                object converted = ConvertJsonLike(cell.Value, value);
                if (!EqualValue(cell.Value, converted))
                {
                    cell.Value = converted;
                    assignmentChanges++;
                }
            }
            handle.Row.ID = spec.NewId;
            changedParams.Add(param);
            mappingReports.Add(new { Param = param, SourceId = id, SourceOccurrence = occurrence, spec.NewId, AssignmentChanges = assignmentChanges, Assignments = spec.Assignments, spec.Reason });
        }

        var referenceReports = new List<object>();
        var staleTyped = new List<object>();
        var typedCandidateCells = new HashSet<(string Param, int Index, string Field)>();
        foreach ((string param, List<RowHandle> list) in handles)
        {
            MetaParam? paramMeta = ResolveMeta(param, meta);
            if (paramMeta == null) continue;
            foreach (RowHandle handle in list.Where(handle => !handle.Removed))
            {
                foreach (MetaField fieldMeta in paramMeta.Fields.Values.Where(field => field.Targets.Count != 0))
                {
                    PARAM.Cell? cell = handle.Row.Cells.FirstOrDefault(cell => cell.InternalName == fieldMeta.Name);
                    if (cell == null || !TryIntegral(cell.Value, out long oldValue)) continue;
                    var candidates = new List<(string TargetParam, long NewId, string Conditions)>();
                    foreach (RefTarget target in fieldMeta.Targets)
                    {
                        if (!ConditionsMatch(handle.Row, target.Conditions)) continue;
                        foreach ((string mappedParam, Dictionary<long, long> map) in idMaps)
                        {
                            if (!ParamTargetMatches(mappedParam, target.Param)) continue;
                            if (map.TryGetValue(oldValue, out long newId))
                                candidates.Add((mappedParam, newId, string.Join(';', target.Conditions.Select(pair => $"{pair.Key}={pair.Value}"))));
                        }
                    }
                    if (candidates.Count == 0) continue;
                    typedCandidateCells.Add((param, handle.OriginalIndex, fieldMeta.Name));
                    long[] distinct = candidates.Select(candidate => candidate.NewId).Distinct().ToArray();
                    if (distinct.Length != 1)
                        throw new InvalidDataException($"Ambiguous typed reference in {param} row {handle.OriginalId} occurrence {handle.OriginalOccurrence} field {fieldMeta.Name}: {string.Join(',', distinct)}");
                    long newValue = distinct[0];
                    object converted = ConvertIntegralLike(cell.Value, newValue);
                    if (!EqualValue(cell.Value, converted))
                    {
                        cell.Value = converted;
                        changedParams.Add(param);
                        referenceReports.Add(new
                        {
                            Param = param,
                            RowId = handle.OriginalId,
                            Occurrence = handle.OriginalOccurrence,
                            Field = fieldMeta.Name,
                            OldValue = oldValue,
                            NewValue = newValue,
                            Targets = candidates.Select(candidate => candidate.TargetParam).Distinct().ToArray(),
                        });
                    }
                }
            }
        }

        foreach ((string param, List<RowHandle> list) in handles)
        {
            MetaParam? paramMeta = ResolveMeta(param, meta);
            if (paramMeta == null) continue;
            foreach (RowHandle handle in list.Where(handle => !handle.Removed))
            {
                foreach (MetaField fieldMeta in paramMeta.Fields.Values.Where(field => field.Targets.Count != 0))
                {
                    PARAM.Cell? cell = handle.Row.Cells.FirstOrDefault(cell => cell.InternalName == fieldMeta.Name);
                    if (cell == null || !TryIntegral(cell.Value, out long value)) continue;
                    foreach (RefTarget target in fieldMeta.Targets)
                    {
                        if (!ConditionsMatch(handle.Row, target.Conditions)) continue;
                        foreach ((string mappedParam, Dictionary<long, long> map) in idMaps)
                            if (ParamTargetMatches(mappedParam, target.Param) && map.ContainsKey(value))
                                staleTyped.Add(new { Param = param, RowId = handle.OriginalId, Occurrence = handle.OriginalOccurrence, Field = fieldMeta.Name, Value = value, TargetParam = mappedParam });
                    }
                }
            }
        }
        if (staleTyped.Count != 0) throw new InvalidDataException($"Typed references to old IDs remain after rewrite: {staleTyped.Count}.");

        var oldValues = idMaps.Values.SelectMany(map => map.Keys).ToHashSet();
        var potentialUntyped = new List<object>();
        long potentialUntypedTotal = 0;
        foreach ((string param, List<RowHandle> list) in handles)
        {
            foreach (RowHandle handle in list.Where(handle => !handle.Removed))
            {
                foreach (PARAM.Cell cell in handle.Row.Cells)
                {
                    if (!TryIntegral(cell.Value, out long value) || !oldValues.Contains(value)) continue;
                    if (typedCandidateCells.Contains((param, handle.OriginalIndex, cell.InternalName))) continue;
                    potentialUntypedTotal++;
                    if (potentialUntyped.Count < 10000)
                        potentialUntyped.Add(new { Param = param, RowId = handle.OriginalId, Occurrence = handle.OriginalOccurrence, Field = cell.InternalName, Value = value });
                }
            }
        }
        if (policy.BlockPotentialUntypedReferences && potentialUntypedTotal != 0)
            throw new InvalidDataException($"Potential untyped PARAM references remain: {potentialUntypedTotal}.");

        foreach (string param in changedParams)
        {
            List<RowHandle> list = handles[param];
            PARAM value = parameters[param];
            RowHandle[] ordered = list.Where(handle => !handle.Removed)
                .OrderBy(handle => handle.Row.ID)
                .ThenBy(handle => handle.OriginalIndex)
                .ToArray();
            value.Rows.Clear();
            value.Rows.AddRange(ordered.Select(handle => handle.Row));
            binderFiles[param].Bytes = value.Write();
        }

        string[] changedMembers = bnd.Files
            .Where(file => !beforeMembers[file.ID].Bytes.SequenceEqual(file.Bytes))
            .Select(ShortName)
            .Order(StringComparer.OrdinalIgnoreCase)
            .ToArray();
        string[] expectedChangedMembers = changedParams.Select(param => param + ".param").Order(StringComparer.OrdinalIgnoreCase).ToArray();
        if (!changedMembers.ToHashSet(StringComparer.OrdinalIgnoreCase).SetEquals(expectedChangedMembers))
            throw new InvalidDataException($"Changed Binder members differ from declared changed PARAMs. Actual={string.Join(',', changedMembers)} Expected={string.Join(',', expectedChangedMembers)}");

        Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
        WriteReg(outputPath, bnd, key);
        BND4 readbackBnd = ReadReg(outputPath);
        var readbackMembers = readbackBnd.Files.ToDictionary(file => file.ID);
        if (!readbackMembers.Keys.ToHashSet().SetEquals(beforeMembers.Keys))
            throw new InvalidDataException("Regulation Binder member IDs changed.");
        int verifiedRows = 0;
        int verifiedPreservedMembers = 0;
        foreach ((int id, var before) in beforeMembers)
        {
            BinderFile after = readbackMembers[id];
            if (!string.Equals(after.Name ?? "", before.Name, StringComparison.Ordinal))
                throw new InvalidDataException($"Binder member name changed for ID {id}.");
            string memberName = ShortName(after);
            if (!changedMembers.Contains(memberName, StringComparer.OrdinalIgnoreCase))
            {
                if (!after.Bytes.SequenceEqual(before.Bytes))
                    throw new InvalidDataException($"Unselected Binder member changed: {memberName}.");
                verifiedPreservedMembers++;
                continue;
            }
            string param = NormalizeParam(memberName);
            PARAM actual = PARAM.Read(after.Bytes);
            ApplyDef(actual, defs);
            PARAM expected = parameters[param];
            if (actual.Rows.Count != expected.Rows.Count)
                throw new InvalidDataException($"Readback row count mismatch for {param}: expected {expected.Rows.Count}, got {actual.Rows.Count}.");
            for (int i = 0; i < expected.Rows.Count; i++)
            {
                if (!RowsEqual(expected.Rows[i], actual.Rows[i]))
                    throw new InvalidDataException($"Readback row mismatch for {param} at index {i}, expected ID {expected.Rows[i].ID}, actual ID {actual.Rows[i].ID}.");
                verifiedRows++;
            }
        }

        var report = new
        {
            Schema = "EldenNR.ParamTypedRemapTool.Report.v1",
            Source = new { Path = sourcePath, Sha256 = sourceSha },
            Output = new { Path = outputPath, Sha256 = Sha256File(outputPath) },
            Policy = new { Path = policyPath, Sha256 = Sha256File(policyPath), policy.Schema },
            Paramdefs = new { Path = paramdefDir, AggregateSha256 = AggregateDirectoryHash(paramdefDir), Count = Directory.GetFiles(paramdefDir, "*.xml", SearchOption.AllDirectories).Length },
            Meta = new { Path = metaDir, AggregateSha256 = AggregateDirectoryHash(metaDir), Count = Directory.GetFiles(metaDir, "*.xml", SearchOption.AllDirectories).Length },
            Summary = new
            {
                Mappings = mappingReports.Count,
                ExplicitRemovals = policy.RemoveRows.Count,
                TotalRemovedRows = removalReports.Count,
                PrunePasses = prunePass,
                TypedReferenceRewrites = referenceReports.Count,
                ChangedParams = changedParams.Count,
                PotentialUntypedReferences = potentialUntypedTotal,
                PotentialUntypedReferencesCaptured = potentialUntyped.Count,
            },
            Mappings = mappingReports,
            Removals = removalReports,
            TypedReferenceRewrites = referenceReports,
            PotentialUntypedReferences = potentialUntyped,
            ChangedMembers = changedMembers,
            Verification = new
            {
                ParsedEncryptedReadback = true,
                VerifiedRows = verifiedRows,
                VerifiedPreservedMembers = verifiedPreservedMembers,
                BinderMemberIdsPreserved = true,
                BinderMemberNamesPreserved = true,
                StaleTypedReferences = staleTyped.Count,
            },
        };
        Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions
        {
            WriteIndented = true,
            NumberHandling = JsonNumberHandling.AllowNamedFloatingPointLiterals,
        }));
        Console.WriteLine($"ParamTypedRemap|Mappings={mappingReports.Count}|Removed={removalReports.Count}|TypedRefs={referenceReports.Count}|ChangedParams={changedParams.Count}|PotentialUntyped={potentialUntypedTotal}");
        Console.WriteLine($"Report|{reportPath}");
        Console.WriteLine($"Wrote|{outputPath}");
        return 0;
    }

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length == 7 && args[0].Equals("apply", StringComparison.OrdinalIgnoreCase))
                return RunApply(args[1], args[2], args[3], args[4], args[5], args[6]);
            return Usage();
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex.ToString());
            return 1;
        }
    }
}
