using System.Text.Json;

namespace Nightreign.Regulation.Cli;

internal sealed class OperationPlan
{
    public required string ConfigPath { get; init; }
    public required string InputPath { get; init; }
    public required int SchemaVersion { get; init; }
    public required string ConflictPolicy { get; init; }
    public string? ExpectedInputSha256 { get; init; }
    public required List<RegulationOperation> Operations { get; init; }

    public static OperationPlan Load(string configPath, string inputPath)
    {
        using JsonDocument document = JsonDocument.Parse(File.ReadAllBytes(configPath), new JsonDocumentOptions
        {
            AllowTrailingCommas = false,
            CommentHandling = JsonCommentHandling.Disallow
        });

        JsonElement root = document.RootElement;
        RequireObject(root, "root");
        RejectUnknown(root, "root", "schemaVersion", "conflictPolicy", "expectedInputSha256", "operations");
        int schemaVersion = RequiredInt(root, "schemaVersion");
        if (schemaVersion is not (1 or 2))
            throw new UsageException($"Unsupported operation config schemaVersion {schemaVersion}; expected 1 or 2.");

        string conflictPolicy = RequiredString(root, "conflictPolicy");
        if (!string.Equals(conflictPolicy, "error", StringComparison.Ordinal))
            throw new UsageException("conflictPolicy must be 'error'; last-writer-wins is not supported.");

        string? expectedInputSha256 = OptionalString(root, "expectedInputSha256");
        if (expectedInputSha256 is not null && !IsSha256(expectedInputSha256))
            throw new UsageException("expectedInputSha256 must be 64 hexadecimal characters.");

        if (!root.TryGetProperty("operations", out JsonElement operationsElement) || operationsElement.ValueKind != JsonValueKind.Array)
            throw new UsageException("operations must be an array.");

        List<RegulationOperation> operations = [];
        int index = 0;
        foreach (JsonElement element in operationsElement.EnumerateArray())
        {
            RequireObject(element, $"operations[{index}]");
            string type = RequiredString(element, "type");
            if (schemaVersion == 1 && !string.Equals(type, "importRow", StringComparison.Ordinal))
                throw new UsageException($"operations[{index}].type '{type}' requires schemaVersion 2.");

            RegulationOperation operation = type switch
            {
                "importRow" => ParseImportRow(element, index, configPath, inputPath),
                "cloneMatchingRow" => ParseCloneMatchingRow(element, index, configPath, inputPath),
                "removeRow" => ParseRemoveRow(element, index),
                _ => throw new UsageException($"operations[{index}].type '{type}' is not supported.")
            };
            operations.Add(operation);
            index++;
        }

        if (operations.Count == 0)
            throw new UsageException("operations must contain at least one operation.");

        string[] duplicateIdentities = operations
            .GroupBy(operation => operation.Identity, StringComparer.Ordinal)
            .Where(group => group.Count() > 1)
            .Select(group => group.Key)
            .ToArray();
        if (duplicateIdentities.Length != 0)
            throw new UsageException($"Duplicate operation identity/identities: {string.Join("; ", duplicateIdentities)}");

        return new OperationPlan
        {
            ConfigPath = Path.GetFullPath(configPath),
            InputPath = Path.GetFullPath(inputPath),
            SchemaVersion = schemaVersion,
            ConflictPolicy = conflictPolicy,
            ExpectedInputSha256 = expectedInputSha256?.ToLowerInvariant(),
            Operations = operations
        };
    }

    private static ImportRowOperation ParseImportRow(JsonElement element, int index, string configPath, string inputPath)
    {
        string label = $"operations[{index}]";
        RejectUnknown(element, label,
            "type", "targetParam", "sourceRegulation", "sourceParam", "sourceRowId",
            "targetRowId", "targetRowName", "insertion", "fieldOverrides");
        string targetParam = RequiredString(element, "targetParam");
        string sourceParam = OptionalString(element, "sourceParam") ?? targetParam;
        string sourceRegulation = ResolveExistingSource(configPath, OptionalString(element, "sourceRegulation") ?? inputPath, label);
        string insertion = OptionalString(element, "insertion") ?? "append";
        if (insertion is not ("append" or "sorted-by-id"))
            throw new UsageException($"{label}.insertion must be 'append' or 'sorted-by-id'.");

        Dictionary<string, JsonElement> overrides = ReadFieldMap(element, "fieldOverrides", label);
        return new ImportRowOperation
        {
            Index = index,
            TargetParam = targetParam,
            SourceRegulation = sourceRegulation,
            SourceParam = sourceParam,
            SourceRowId = RequiredInt(element, "sourceRowId"),
            TargetRowId = RequiredInt(element, "targetRowId"),
            TargetRowName = OptionalString(element, "targetRowName"),
            Insertion = insertion,
            FieldOverrides = overrides,
            Identity = $"importRow:{targetParam.ToUpperInvariant()}:{RequiredInt(element, "targetRowId")}"
        };
    }

    private static CloneMatchingRowOperation ParseCloneMatchingRow(JsonElement element, int index, string configPath, string inputPath)
    {
        string label = $"operations[{index}]";
        RejectUnknown(element, label,
            "type", "targetParam", "sourceRegulation", "sourceParam", "sourceRowId", "sourceFieldMatches",
            "targetRowId", "targetRowName", "allowDuplicateTargetId", "insertion", "fieldOverrides");
        string targetParam = RequiredString(element, "targetParam");
        string sourceParam = OptionalString(element, "sourceParam") ?? targetParam;
        string sourceRegulation = ResolveExistingSource(configPath, OptionalString(element, "sourceRegulation") ?? inputPath, label);
        string insertion = OptionalString(element, "insertion") ?? "after-target-id-group";
        if (insertion != "after-target-id-group")
            throw new UsageException($"{label}.insertion must be 'after-target-id-group'.");

        int targetRowId = RequiredInt(element, "targetRowId");
        Dictionary<string, JsonElement> matches = ReadFieldMap(element, "sourceFieldMatches", label, required: true);
        Dictionary<string, JsonElement> overrides = ReadFieldMap(element, "fieldOverrides", label);
        bool allowDuplicate = OptionalBool(element, "allowDuplicateTargetId") ?? false;
        string? targetRowName = OptionalString(element, "targetRowName");
        string identity = string.Join(':',
            "cloneMatchingRow", targetParam.ToUpperInvariant(), targetRowId,
            sourceRegulation.ToUpperInvariant(), sourceParam.ToUpperInvariant(), RequiredInt(element, "sourceRowId"),
            CanonicalFields(matches), CanonicalFields(overrides), targetRowName ?? string.Empty);

        return new CloneMatchingRowOperation
        {
            Index = index,
            TargetParam = targetParam,
            SourceRegulation = sourceRegulation,
            SourceParam = sourceParam,
            SourceRowId = RequiredInt(element, "sourceRowId"),
            SourceFieldMatches = matches,
            TargetRowId = targetRowId,
            TargetRowName = targetRowName,
            AllowDuplicateTargetId = allowDuplicate,
            Insertion = insertion,
            FieldOverrides = overrides,
            Identity = identity
        };
    }

    private static RemoveRowOperation ParseRemoveRow(JsonElement element, int index)
    {
        string label = $"operations[{index}]";
        RejectUnknown(element, label, "type", "targetParam", "rowId", "occurrence", "expectedFields");
        string targetParam = RequiredString(element, "targetParam");
        int rowId = RequiredInt(element, "rowId");
        int? occurrence = OptionalNonNegativeInt(element, "occurrence");
        Dictionary<string, JsonElement> expectedFields = ReadFieldMap(element, "expectedFields", label);
        return new RemoveRowOperation
        {
            Index = index,
            TargetParam = targetParam,
            RowId = rowId,
            Occurrence = occurrence,
            ExpectedFields = expectedFields,
            Identity = $"removeRow:{targetParam.ToUpperInvariant()}:{rowId}:{occurrence?.ToString() ?? "match"}:{CanonicalFields(expectedFields)}"
        };
    }

    private static Dictionary<string, JsonElement> ReadFieldMap(JsonElement element, string propertyName, string label, bool required = false)
    {
        Dictionary<string, JsonElement> values = new(StringComparer.Ordinal);
        if (!element.TryGetProperty(propertyName, out JsonElement map))
        {
            if (required)
                throw new UsageException($"Required object property '{propertyName}' is missing from {label}.");
            return values;
        }
        RequireObject(map, $"{label}.{propertyName}");
        foreach (JsonProperty property in map.EnumerateObject())
        {
            if (!values.TryAdd(property.Name, property.Value.Clone()))
                throw new UsageException($"Duplicate field '{property.Name}' in {label}.{propertyName}.");
        }
        return values;
    }

    private static string CanonicalFields(Dictionary<string, JsonElement> fields)
        => string.Join(',', fields.OrderBy(pair => pair.Key, StringComparer.Ordinal).Select(pair => $"{pair.Key}={pair.Value.GetRawText()}"));

    private static string ResolveExistingSource(string configPath, string value, string label)
    {
        string path = ResolvePath(configPath, value);
        if (!File.Exists(path))
            throw new UsageException($"{label}.sourceRegulation does not exist: {path}");
        return path;
    }

    private static string ResolvePath(string configPath, string value)
        => Path.GetFullPath(Path.IsPathRooted(value) ? value : Path.Combine(Path.GetDirectoryName(configPath)!, value));

    private static bool IsSha256(string value)
        => value.Length == 64 && value.All(Uri.IsHexDigit);

    private static void RequireObject(JsonElement element, string label)
    {
        if (element.ValueKind != JsonValueKind.Object)
            throw new UsageException($"{label} must be an object.");
    }

    private static void RejectUnknown(JsonElement element, string label, params string[] allowed)
    {
        string[] duplicates = element.EnumerateObject()
            .GroupBy(property => property.Name, StringComparer.Ordinal)
            .Where(group => group.Count() > 1)
            .Select(group => group.Key)
            .ToArray();
        if (duplicates.Length != 0)
            throw new UsageException($"Duplicate config property/properties in {label}: {string.Join(", ", duplicates)}");

        HashSet<string> names = new(allowed, StringComparer.Ordinal);
        string[] unknown = element.EnumerateObject().Select(property => property.Name).Where(name => !names.Contains(name)).ToArray();
        if (unknown.Length != 0)
            throw new UsageException($"Unknown config property/properties in {label}: {string.Join(", ", unknown)}");
    }

    private static string RequiredString(JsonElement element, string name)
        => OptionalString(element, name) ?? throw new UsageException($"Required string property '{name}' is missing.");

    private static string? OptionalString(JsonElement element, string name)
    {
        if (!element.TryGetProperty(name, out JsonElement value))
            return null;
        if (value.ValueKind != JsonValueKind.String || string.IsNullOrWhiteSpace(value.GetString()))
            throw new UsageException($"Property '{name}' must be a non-empty string.");
        return value.GetString();
    }

    private static int RequiredInt(JsonElement element, string name)
    {
        if (!element.TryGetProperty(name, out JsonElement value) || value.ValueKind != JsonValueKind.Number || !value.TryGetInt32(out int result))
            throw new UsageException($"Property '{name}' must be a 32-bit integer.");
        return result;
    }

    private static int? OptionalNonNegativeInt(JsonElement element, string name)
    {
        if (!element.TryGetProperty(name, out JsonElement value))
            return null;
        if (value.ValueKind != JsonValueKind.Number || !value.TryGetInt32(out int result) || result < 0)
            throw new UsageException($"Property '{name}' must be a non-negative 32-bit integer.");
        return result;
    }

    private static bool? OptionalBool(JsonElement element, string name)
    {
        if (!element.TryGetProperty(name, out JsonElement value))
            return null;
        if (value.ValueKind is not (JsonValueKind.True or JsonValueKind.False))
            throw new UsageException($"Property '{name}' must be a boolean.");
        return value.GetBoolean();
    }
}

internal abstract class RegulationOperation
{
    public required int Index { get; init; }
    public required string TargetParam { get; init; }
    public required string Identity { get; init; }
}

internal sealed class ImportRowOperation : RegulationOperation
{
    public required string SourceRegulation { get; init; }
    public required string SourceParam { get; init; }
    public required int SourceRowId { get; init; }
    public required int TargetRowId { get; init; }
    public string? TargetRowName { get; init; }
    public required string Insertion { get; init; }
    public required Dictionary<string, JsonElement> FieldOverrides { get; init; }
}

internal sealed class CloneMatchingRowOperation : RegulationOperation
{
    public required string SourceRegulation { get; init; }
    public required string SourceParam { get; init; }
    public required int SourceRowId { get; init; }
    public required Dictionary<string, JsonElement> SourceFieldMatches { get; init; }
    public required int TargetRowId { get; init; }
    public string? TargetRowName { get; init; }
    public required bool AllowDuplicateTargetId { get; init; }
    public required string Insertion { get; init; }
    public required Dictionary<string, JsonElement> FieldOverrides { get; init; }
}

internal sealed class RemoveRowOperation : RegulationOperation
{
    public required int RowId { get; init; }
    public int? Occurrence { get; init; }
    public required Dictionary<string, JsonElement> ExpectedFields { get; init; }
}
