using System.Reflection;
using System.Text.Json;
using SoulsFormats;

namespace Nightreign.Regulation.Cli;

internal sealed class CliApp
{
    public const string Usage = """
Nightreign regulation.bin CLI 0.3.0

Usage:
  nr-regulation inspect   --input <regulation.bin> [--schema-dir <Defs>] [--report <json>]
  nr-regulation validate  --input <regulation.bin> [--schema-dir <Defs>] [--expected-member-count <n>] [--require-zero-inversions] [--report <json>]
  nr-regulation roundtrip --input <regulation.bin> --output <regulation.bin> [--zstd-level <1..22>] [--report <json>] [--force]
  nr-regulation apply     --input <regulation.bin> --output <regulation.bin> --config <operations.json> --schema-dir <Defs> [--report <json>] [--force]
  nr-regulation audit     --before <regulation.bin> --after <regulation.bin> [--schema-dir <Defs>] [--param <name>] [--report <json>]
  nr-regulation rows      --input <regulation.bin> --param <name> --schema-dir <Defs> [--row-id <id>] [--include-fields] [--report <json>]
  nr-regulation --version

Exit codes: 0 success; 1 unexpected failure; 2 usage/config error; 3 validation/audit failure.
""";

    public int Run(string[] args)
    {
        if (args.Length == 0 || args[0] is "-h" or "--help" or "help")
        {
            Console.WriteLine(Usage);
            return 0;
        }

        if (args[0] is "--version" or "version")
        {
            Console.WriteLine(VersionInfo.ToolVersion);
            return 0;
        }

        ParsedArgs parsed = ParsedArgs.Parse(args);
        return parsed.Command switch
        {
            "inspect" => Inspect(parsed),
            "validate" => Validate(parsed),
            "roundtrip" => Roundtrip(parsed),
            "apply" => Apply(parsed),
            "audit" => Audit(parsed),
            "rows" => Rows(parsed),
            _ => throw new UsageException($"Unknown command '{parsed.Command}'.")
        };
    }

    private static int Inspect(ParsedArgs args)
    {
        args.RejectUnknown("input", "schema-dir", "report");
        string input = args.RequiredPath("input", mustExist: true);
        string? schemaDir = args.OptionalPath("schema-dir", mustExist: true);

        using RegulationDocument document = RegulationDocument.Load(input);
        RegulationInspection inspection = document.Inspect(schemaDir, validateSchemas: false);
        JsonOutput.Write(inspection, args.OptionalPath("report", mustExist: false));
        return 0;
    }

    private static int Validate(ParsedArgs args)
    {
        args.RejectUnknown("input", "schema-dir", "expected-member-count", "require-zero-inversions", "report");
        string input = args.RequiredPath("input", mustExist: true);
        string? schemaDir = args.OptionalPath("schema-dir", mustExist: true);
        int? expectedCount = args.OptionalInt("expected-member-count");
        bool requireZeroInversions = args.Flag("require-zero-inversions");

        using RegulationDocument document = RegulationDocument.Load(input);
        RegulationInspection inspection = document.Inspect(schemaDir, validateSchemas: schemaDir is not null);

        List<string> failures = [];
        if (expectedCount is not null && inspection.Container.MemberCount != expectedCount.Value)
            failures.Add($"member count {inspection.Container.MemberCount} != expected {expectedCount.Value}");
        if (requireZeroInversions && inspection.Container.MemberIdInversions.Count != 0)
            failures.Add($"member ID inversions: {inspection.Container.MemberIdInversions.Count}");
        if (requireZeroInversions)
        {
            int rowInversions = inspection.Params.Sum(param => param.RowIdInversions.Count);
            if (rowInversions != 0)
                failures.Add($"PARAM row ID inversions: {rowInversions}");
        }
        failures.AddRange(inspection.ParamErrors.Select(error => $"PARAM: {error}"));

        ValidationReport report = new()
        {
            Tool = VersionInfo.Current,
            Command = "validate",
            Input = inspection,
            Expectations = new ValidationExpectations
            {
                ExpectedMemberCount = expectedCount,
                RequireZeroInversions = requireZeroInversions,
                RequireAllParamsParse = true,
                RequireSchemasApply = schemaDir is not null
            },
            Passed = failures.Count == 0,
            Failures = failures
        };

        JsonOutput.Write(report, args.OptionalPath("report", mustExist: false));
        if (failures.Count != 0)
            throw new ValidationException(string.Join("; ", failures));
        return 0;
    }

    private static int Roundtrip(ParsedArgs args)
    {
        args.RejectUnknown("input", "output", "report", "force", "zstd-level");
        string input = args.RequiredPath("input", mustExist: true);
        string output = args.RequiredPath("output", mustExist: false);
        bool force = args.Flag("force");
        OutputGuard.Validate(input, output, force);

        using RegulationDocument source = RegulationDocument.Load(input);
        int? zstdLevel = args.OptionalInt("zstd-level");
        byte[] outputBytes = source.WriteLikeSmithbox(zstdLevel);
        string temp = OutputGuard.WriteTemp(output, outputBytes);
        try
        {
            using RegulationDocument readback = RegulationDocument.Load(temp);
            RegulationAuditResult audit = RegulationAuditor.Compare(source, readback, schemaDir: null);
            List<string> failures = RegulationAuditor.RequireNoOp(audit);

            WriteReport report = new()
            {
                Tool = VersionInfo.Current,
                Command = "roundtrip",
                SmithboxSaveContract = zstdLevel is null ? VersionInfo.SmithboxSaveContract
                    : $"Explicit DCX_ZSTD level {zstdLevel}; original uncompressed BND4 bytes and validated DCX header retained; pinned ZstdNet and Smithbox AES contract",
                InputPath = Path.GetFullPath(input),
                OutputPath = Path.GetFullPath(output),
                InputSha256 = Hashing.FileSha256(input),
                OutputSha256 = Hashing.BytesSha256(outputBytes),
                OutputReadbackSha256 = Hashing.FileSha256(temp),
                FixedIvHex = Convert.ToHexString(RegulationDocument.ZeroIv).ToLowerInvariant(),
                Audit = audit,
                Passed = failures.Count == 0,
                Failures = failures
            };

            JsonOutput.Write(report, args.OptionalPath("report", mustExist: false));
            if (failures.Count != 0)
                throw new ValidationException(string.Join("; ", failures));

            OutputGuard.CommitTemp(temp, output, force);
            return 0;
        }
        finally
        {
            OutputGuard.DeleteTempIfPresent(temp);
        }
    }

    private static int Apply(ParsedArgs args)
    {
        args.RejectUnknown("input", "output", "config", "schema-dir", "report", "force");
        string input = args.RequiredPath("input", mustExist: true);
        string output = args.RequiredPath("output", mustExist: false);
        string config = args.RequiredPath("config", mustExist: true);
        string schemaDir = args.RequiredPath("schema-dir", mustExist: true);
        bool force = args.Flag("force");
        OutputGuard.Validate(input, output, force);

        OperationPlan plan = OperationPlan.Load(config, input);
        using RegulationDocument source = RegulationDocument.Load(input);
        if (plan.ExpectedInputSha256 is not null &&
            !string.Equals(plan.ExpectedInputSha256, source.FileSha256, StringComparison.OrdinalIgnoreCase))
        {
            throw new ValidationException($"input SHA-256 {source.FileSha256} != config expected {plan.ExpectedInputSha256}");
        }

        SchemaCatalog schemas = SchemaCatalog.Load(schemaDir);
        ApplyExecution execution = RegulationOperator.Apply(source, plan, schemas);
        byte[] outputBytes = source.WriteLikeSmithbox();
        string temp = OutputGuard.WriteTemp(output, outputBytes);

        try
        {
            using RegulationDocument readback = RegulationDocument.Load(temp);
            RegulationAuditResult audit = RegulationAuditor.Compare(execution.Before, readback, schemaDir);
            List<string> failures = RegulationAuditor.RequireOnlyExpectedMembersChanged(audit, execution.TargetMemberNames);
            failures.AddRange(execution.Postconditions.Where(condition => !condition.Passed).Select(condition => condition.Message));
            foreach ((string memberName, string expectedSha256) in execution.ExpectedTargetMemberSha256)
            {
                BinderFile[] members = readback.Binder.Files.Where(member => string.Equals(member.Name, memberName, StringComparison.OrdinalIgnoreCase)).ToArray();
                if (members.Length != 1)
                {
                    failures.Add($"readback target member '{memberName}' count {members.Length}, expected 1");
                    continue;
                }
                string actualSha256 = Hashing.BytesSha256(members[0].Bytes.Span);
                if (!string.Equals(actualSha256, expectedSha256, StringComparison.Ordinal))
                    failures.Add($"readback target member '{memberName}' SHA-256 {actualSha256} != in-memory expected {expectedSha256}");
            }

            ApplyReport report = new()
            {
                Tool = VersionInfo.Current,
                Command = "apply",
                SmithboxSaveContract = VersionInfo.SmithboxSaveContract,
                InputPath = Path.GetFullPath(input),
                OutputPath = Path.GetFullPath(output),
                ConfigPath = Path.GetFullPath(config),
                SchemaDirectory = Path.GetFullPath(schemaDir),
                InputSha256 = source.FileSha256,
                OutputSha256 = Hashing.BytesSha256(outputBytes),
                FixedIvHex = Convert.ToHexString(RegulationDocument.ZeroIv).ToLowerInvariant(),
                Operations = execution.OperationResults,
                Audit = audit,
                Passed = failures.Count == 0,
                Failures = failures
            };

            JsonOutput.Write(report, args.OptionalPath("report", mustExist: false));
            if (failures.Count != 0)
                throw new ValidationException(string.Join("; ", failures));

            OutputGuard.CommitTemp(temp, output, force);
            return 0;
        }
        finally
        {
            execution.Before.Dispose();
            OutputGuard.DeleteTempIfPresent(temp);
        }
    }

    private static int Audit(ParsedArgs args)
    {
        args.RejectUnknown("before", "after", "schema-dir", "param", "report");
        string beforePath = args.RequiredPath("before", mustExist: true);
        string afterPath = args.RequiredPath("after", mustExist: true);
        string? schemaDir = args.OptionalPath("schema-dir", mustExist: true);
        string? paramName = args.OptionalValue("param");
        if (paramName is not null && schemaDir is null)
            throw new UsageException("--param requires --schema-dir so the selected PARAM can be decoded.");
        using RegulationDocument before = RegulationDocument.Load(beforePath);
        using RegulationDocument after = RegulationDocument.Load(afterPath);
        RegulationAuditResult audit = RegulationAuditor.Compare(before, after, schemaDir, paramName);
        JsonOutput.Write(audit, args.OptionalPath("report", mustExist: false));
        if (audit.AuditErrors.Count != 0)
            throw new ValidationException(string.Join("; ", audit.AuditErrors));
        return 0;
    }

    private static int Rows(ParsedArgs args)
    {
        args.RejectUnknown("input", "param", "schema-dir", "row-id", "include-fields", "report");
        string input = args.RequiredPath("input", mustExist: true);
        string paramName = args.RequiredValue("param");
        string schemaDir = args.RequiredPath("schema-dir", mustExist: true);
        int? rowId = args.OptionalSignedInt("row-id");
        using RegulationDocument document = RegulationDocument.Load(input);
        ParamRowsReport report = ParamRowsInspector.Inspect(document, paramName, schemaDir, rowId, args.Flag("include-fields"));
        JsonOutput.Write(report, args.OptionalPath("report", mustExist: false));
        return 0;
    }
}

internal sealed class ParsedArgs
{
    private readonly Dictionary<string, string?> _options;
    public string Command { get; }

    private ParsedArgs(string command, Dictionary<string, string?> options)
    {
        Command = command;
        _options = options;
    }

    public static ParsedArgs Parse(string[] args)
    {
        string command = args[0].ToLowerInvariant();
        Dictionary<string, string?> options = new(StringComparer.OrdinalIgnoreCase);
        for (int i = 1; i < args.Length; i++)
        {
            string token = args[i];
            if (!token.StartsWith("--", StringComparison.Ordinal))
                throw new UsageException($"Expected --option, got '{token}'.");
            string key = token[2..];
            if (key.Length == 0 || options.ContainsKey(key))
                throw new UsageException($"Invalid or duplicate option '{token}'.");

            string? value = null;
            if (i + 1 < args.Length && !args[i + 1].StartsWith("--", StringComparison.Ordinal))
                value = args[++i];
            options.Add(key, value);
        }
        return new ParsedArgs(command, options);
    }

    public void RejectUnknown(params string[] allowed)
    {
        HashSet<string> set = new(allowed, StringComparer.OrdinalIgnoreCase);
        string[] unknown = _options.Keys.Where(key => !set.Contains(key)).ToArray();
        if (unknown.Length != 0)
            throw new UsageException($"Unknown option(s): {string.Join(", ", unknown.Select(key => $"--{key}"))}");
    }

    public bool Flag(string key)
    {
        if (!_options.TryGetValue(key, out string? value))
            return false;
        if (value is not null)
            throw new UsageException($"--{key} is a flag and takes no value.");
        return true;
    }

    public int? OptionalInt(string key)
    {
        if (!_options.TryGetValue(key, out string? value))
            return null;
        if (value is null || !int.TryParse(value, out int parsed) || parsed < 0)
            throw new UsageException($"--{key} requires a non-negative integer.");
        return parsed;
    }

    public int? OptionalSignedInt(string key)
    {
        if (!_options.TryGetValue(key, out string? value))
            return null;
        if (value is null || !int.TryParse(value, out int parsed))
            throw new UsageException($"--{key} requires a 32-bit integer.");
        return parsed;
    }

    public string? OptionalValue(string key)
    {
        if (!_options.TryGetValue(key, out string? value))
            return null;
        if (string.IsNullOrWhiteSpace(value))
            throw new UsageException($"--{key} requires a value.");
        return value;
    }

    public string RequiredValue(string key)
    {
        if (!_options.TryGetValue(key, out string? value) || string.IsNullOrWhiteSpace(value))
            throw new UsageException($"--{key} <value> is required.");
        return value;
    }

    public string RequiredPath(string key, bool mustExist)
    {
        if (!_options.TryGetValue(key, out string? value) || string.IsNullOrWhiteSpace(value))
            throw new UsageException($"--{key} <path> is required.");
        return NormalizePath(value, key, mustExist);
    }

    public string? OptionalPath(string key, bool mustExist)
    {
        if (!_options.TryGetValue(key, out string? value))
            return null;
        if (string.IsNullOrWhiteSpace(value))
            throw new UsageException($"--{key} requires a path.");
        return NormalizePath(value, key, mustExist);
    }

    private static string NormalizePath(string value, string key, bool mustExist)
    {
        string full = Path.GetFullPath(value);
        if (mustExist && !File.Exists(full) && !Directory.Exists(full))
            throw new UsageException($"--{key} path does not exist: {full}");
        return full;
    }
}

internal static class JsonOutput
{
    public static readonly JsonSerializerOptions Options = new()
    {
        WriteIndented = true,
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        NumberHandling = System.Text.Json.Serialization.JsonNumberHandling.AllowNamedFloatingPointLiterals
    };

    public static void Write(object value, string? reportPath)
    {
        string json = JsonSerializer.Serialize(value, value.GetType(), Options) + Environment.NewLine;
        if (reportPath is null)
        {
            Console.Write(json);
            return;
        }

        Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
        File.WriteAllText(reportPath, json, new System.Text.UTF8Encoding(false));
        Console.WriteLine(reportPath);
    }
}

internal static class VersionInfo
{
    public const string ToolVersion = "0.3.0";
    public static ToolInfo Current => new()
    {
        Name = "Nightreign regulation.bin CLI",
        Version = ToolVersion,
        AssemblyVersion = Assembly.GetExecutingAssembly().GetName().Version?.ToString() ?? ToolVersion,
        SmithboxRepository = "https://github.com/vawser/Smithbox",
        SmithboxTag = "2.2.4",
        SmithboxCommit = "1b46d2c9f82d1c3635ff7c12c526e05a8ba4208f",
        SmithboxLicense = "MIT",
        ZstdNetVersion = typeof(ZstdNet.Compressor).Assembly.GetName().Version?.ToString() ?? "unknown",
        ZstdCompatibilityBasis = "ZstdNet 1.4.5 reproduces the immutable GAMEPLAY_PASS input DCX_ZSTD stream byte-for-byte; Smithbox 2.2.4's declared 1.5.7 produced the failed no-op stream."
    };

    public const string SmithboxSaveContract =
        "ParamBank.SaveParameters_NR -> Andre.Formats.Param.Write -> " +
        "ProjectUtils.WriteWithBackup(ProjectType.NR) -> " +
        "SFUtil.EncryptNightreignRegulation(BND4, zero IV, existing BND4.Compression)";
}

internal static class OutputGuard
{
    public static void Validate(string input, string output, bool force)
    {
        if (string.Equals(Path.GetFullPath(input), Path.GetFullPath(output), StringComparison.OrdinalIgnoreCase))
            throw new UsageException("Input and output must be different paths.");
        if (File.Exists(output) && !force)
            throw new UsageException($"Output already exists; pass --force to replace it: {output}");
    }

    public static string WriteTemp(string output, byte[] bytes)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);
        string temp = output + $".tmp-{Environment.ProcessId}-{Guid.NewGuid():N}";
        File.WriteAllBytes(temp, bytes);
        return temp;
    }

    public static void CommitTemp(string temp, string output, bool force)
    {
        File.Move(temp, output, overwrite: force);
    }

    public static void DeleteTempIfPresent(string temp)
    {
        if (File.Exists(temp))
            File.Delete(temp);
    }
}
