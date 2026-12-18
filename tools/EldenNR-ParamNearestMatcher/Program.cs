using Andre.Formats;
using SoulsFormats;
using System.Globalization;
using System.Security.Cryptography;
using System.Text.Json;

internal static class Program
{
    private sealed record LoadedParam(string RegulationPath, string RegulationSha256, string ParamName, string ParamType, Param Param, ulong Version);
    private sealed record FieldDelta(string Field, object? Source, object? Candidate);

    private static int Usage()
    {
        Console.Error.WriteLine("Usage: EldenNR-ParamNearestMatcher <source-regulation> <candidate-regulation> <schema-dir> <param-name> <source-row-id> <candidate-min-id> <candidate-max-id> <report.json> [ignore-field ...]");
        return 2;
    }

    private static string Sha256File(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    private static LoadedParam Load(string regulationPath, string schemaDir, string paramName)
    {
        byte[] raw = File.ReadAllBytes(regulationPath);
        BND4 binder = SFUtil.DecryptNightreignRegulation(raw);
        if (!ulong.TryParse(binder.Version, out ulong version))
            throw new InvalidDataException("Invalid regulation version: " + binder.Version);
        BinderFile[] matches = binder.Files.Where(file =>
            (file.Name ?? string.Empty).EndsWith(".param", StringComparison.OrdinalIgnoreCase)
            && string.Equals(Path.GetFileNameWithoutExtension((file.Name ?? string.Empty).Replace('\\', Path.DirectorySeparatorChar).Replace('/', Path.DirectorySeparatorChar)), paramName, StringComparison.OrdinalIgnoreCase)).ToArray();
        if (matches.Length != 1) throw new InvalidDataException($"Expected one {paramName}.param, found {matches.Length}.");
        Param param = Param.ReadIgnoreCompression(matches[0].Bytes);
        Dictionary<string, PARAMDEF> defs = Directory.GetFiles(schemaDir, "*.xml", SearchOption.TopDirectoryOnly)
            .Select(path => PARAMDEF.XmlDeserialize(path, versionAware: true))
            .GroupBy(def => def.ParamType ?? string.Empty, StringComparer.Ordinal)
            .ToDictionary(group => group.Key, group => group.Single(), StringComparer.Ordinal);
        if (param.ParamType is null || !defs.TryGetValue(param.ParamType, out PARAMDEF? def))
            throw new InvalidDataException("No schema for ParamType " + (param.ParamType ?? "<null>"));
        param.ApplyParamdef(def, version, paramName);
        return new LoadedParam(Path.GetFullPath(regulationPath), Sha256File(regulationPath), paramName, param.ParamType, param, version);
    }

    private static object? Normalize(object? value)
    {
        if (value is null) return null;
        if (value is byte[] bytes) return Convert.ToHexString(bytes);
        if (value is float f)
        {
            if (float.IsNaN(f)) return "NaN";
            if (float.IsPositiveInfinity(f)) return "+Infinity";
            if (float.IsNegativeInfinity(f)) return "-Infinity";
            return BitConverter.SingleToInt32Bits(f);
        }
        if (value is double d)
        {
            if (double.IsNaN(d)) return "NaN";
            if (double.IsPositiveInfinity(d)) return "+Infinity";
            if (double.IsNegativeInfinity(d)) return "-Infinity";
            return BitConverter.DoubleToInt64Bits(d);
        }
        if (value is IFormattable formattable) return formattable.ToString(null, CultureInfo.InvariantCulture);
        return value.ToString();
    }

    private static bool Equal(object? left, object? right)
    {
        object? a = Normalize(left);
        object? b = Normalize(right);
        return Equals(a, b);
    }

    private static object? SnapshotValue(object? value)
    {
        if (value is byte[] bytes) return new { Length = bytes.Length, Hex = Convert.ToHexString(bytes) };
        return value;
    }

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length < 8) return Usage();
            string sourceReg = Path.GetFullPath(args[0]);
            string candidateReg = Path.GetFullPath(args[1]);
            string schemaDir = Path.GetFullPath(args[2]);
            string paramName = args[3];
            if (!int.TryParse(args[4], out int sourceRowId)) throw new ArgumentException("Invalid source row ID.");
            if (!int.TryParse(args[5], out int candidateMin)) throw new ArgumentException("Invalid candidate min ID.");
            if (!int.TryParse(args[6], out int candidateMax)) throw new ArgumentException("Invalid candidate max ID.");
            string reportPath = Path.GetFullPath(args[7]);
            HashSet<string> ignored = args.Skip(8).ToHashSet(StringComparer.Ordinal);

            LoadedParam source = Load(sourceReg, schemaDir, paramName);
            LoadedParam candidates = Load(candidateReg, schemaDir, paramName);
            Param.Row[] sourceRows = source.Param.Rows.Where(row => row.ID == sourceRowId).ToArray();
            if (sourceRows.Length != 1) throw new InvalidDataException($"Expected one source row {sourceRowId}, found {sourceRows.Length}.");
            Param.Row sourceRow = sourceRows[0];
            string[] fieldNames = source.Param.Columns.Select(column => column.Def.InternalName).ToArray();
            if (!fieldNames.SequenceEqual(candidates.Param.Columns.Select(column => column.Def.InternalName), StringComparer.Ordinal))
                throw new InvalidDataException("Source and candidate PARAM columns differ.");

            Dictionary<string, object?> sourceValues = source.Param.Columns.ToDictionary(
                column => column.Def.InternalName,
                column => (object?)column.GetValue(sourceRow),
                StringComparer.Ordinal);

            var results = new List<object>();
            foreach (Param.Row row in candidates.Param.Rows.Where(row => row.ID >= candidateMin && row.ID <= candidateMax))
            {
                List<FieldDelta> deltas = [];
                List<FieldDelta> ignoredDeltas = [];
                int equalCount = 0;
                int compared = 0;
                foreach (Param.Column column in candidates.Param.Columns)
                {
                    string field = column.Def.InternalName;
                    object? sourceValue = sourceValues[field];
                    object? candidateValue = column.GetValue(row);
                    bool same = Equal(sourceValue, candidateValue);
                    if (ignored.Contains(field))
                    {
                        if (!same) ignoredDeltas.Add(new FieldDelta(field, SnapshotValue(sourceValue), SnapshotValue(candidateValue)));
                        continue;
                    }
                    compared++;
                    if (same) equalCount++;
                    else deltas.Add(new FieldDelta(field, SnapshotValue(sourceValue), SnapshotValue(candidateValue)));
                }
                results.Add(new
                {
                    row.ID,
                    row.Name,
                    ComparedFields = compared,
                    EqualFields = equalCount,
                    DifferenceCount = deltas.Count,
                    Similarity = compared == 0 ? 0 : (double)equalCount / compared,
                    Differences = deltas,
                    IgnoredDifferenceCount = ignoredDeltas.Count,
                    IgnoredDifferences = ignoredDeltas
                });
            }

            object[] sorted = results.OrderBy(result => (int)result.GetType().GetProperty("DifferenceCount")!.GetValue(result)!)
                .ThenByDescending(result => (double)result.GetType().GetProperty("Similarity")!.GetValue(result)!)
                .ThenBy(result => (int)result.GetType().GetProperty("ID")!.GetValue(result)!)
                .Take(100)
                .ToArray();

            var report = new
            {
                Schema = "EldenNR.ParamNearestMatcher.v1",
                Source = new
                {
                    Regulation = source.RegulationPath,
                    source.RegulationSha256,
                    source.ParamName,
                    source.ParamType,
                    RowId = sourceRow.ID,
                    sourceRow.Name,
                    FieldCount = fieldNames.Length
                },
                Candidate = new
                {
                    Regulation = candidates.RegulationPath,
                    candidates.RegulationSha256,
                    CandidateMinId = candidateMin,
                    CandidateMaxId = candidateMax,
                    CandidateRows = results.Count
                },
                IgnoredFields = ignored.Order().ToArray(),
                Top = sorted,
                StaticStatus = "STATIC_PASS"
            };
            Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
            File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
            Console.WriteLine($"NearestMatch|Param={paramName}|Source={sourceRowId}|Candidates={results.Count}|TopDiff={sorted.FirstOrDefault()?.GetType().GetProperty("DifferenceCount")?.GetValue(sorted.FirstOrDefault())}|Report={reportPath}");
            return 0;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex);
            return 1;
        }
    }
}
