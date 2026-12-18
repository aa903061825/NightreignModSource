using Andre.Formats;
using SoulsFormats;
using System.Globalization;
using System.Text.Json;

namespace Nightreign.Regulation.Cli;

internal static class RegulationOperator
{
    public static ApplyExecution Apply(RegulationDocument target, OperationPlan plan, SchemaCatalog schemas)
    {
        RegulationDocument before = RegulationDocument.Load(target.PathValue);
        List<OperationResult> results = [];
        List<Postcondition> postconditions = [];
        HashSet<string> targetMemberNames = new(StringComparer.OrdinalIgnoreCase);
        Dictionary<string, RegulationDocument> sourceDocuments = new(StringComparer.OrdinalIgnoreCase);
        Dictionary<string, (string Param, int RowId, int BeforeCount, int Delta)> countChanges = new(StringComparer.OrdinalIgnoreCase);
        ulong targetVersion = ParseVersion(target.Binder.Version, "target");
        // Apply-local cache: immutable source BinderFile objects never alias target members.
        // Serialize each selected table once after its ordered edits, not after every cell.
        Dictionary<BinderFile, Param> paramCache = new(ReferenceEqualityComparer.Instance);
        // Andre.Row finalizers release slots through a non-thread-safe free-entry set.
        // Removed rows must stay alive until all accesses to their parent PARAM finish.
        List<Param.Row> retainedRemovedRows = [];

        try
        {
            if (!string.Equals(before.FileSha256, target.FileSha256, StringComparison.Ordinal))
                throw new ValidationException("Input regulation changed while the apply operation was starting; no output was written.");

            foreach (RegulationOperation operation in plan.Operations)
            {
                BinderFile targetMember = target.GetParamMember(operation.TargetParam);
                string targetMemberName = targetMember.Name ?? string.Empty;
                targetMemberNames.Add(targetMemberName);
                Param targetParam = ReadParam(targetMember, targetVersion, operation.TargetParam, schemas, paramCache);

                switch (operation)
                {
                    case ImportRowOperation import:
                        ApplyImport(targetParam, import, before, sourceDocuments, schemas, results, targetMemberName, paramCache);
                        TrackCountChange(countChanges, before, import.TargetParam, import.TargetRowId, 1, targetVersion, schemas, paramCache);
                        break;
                    case CloneMatchingRowOperation clone:
                        ApplyClone(targetParam, clone, before, sourceDocuments, schemas, results, targetMemberName, paramCache);
                        TrackCountChange(countChanges, before, clone.TargetParam, clone.TargetRowId, 1, targetVersion, schemas, paramCache);
                        break;
                    case RemoveRowOperation remove:
                        ApplyRemove(targetParam, remove, results, targetMemberName, retainedRemovedRows);
                        TrackCountChange(countChanges, before, remove.TargetParam, remove.RowId, -1, targetVersion, schemas, paramCache);
                        break;
                    default:
                        throw new ValidationException($"Operation {operation.Index}: unsupported in-memory operation type {operation.GetType().Name}.");
                }

            }

            foreach (BinderFile member in target.Binder.Files.Where(member => targetMemberNames.Contains(member.Name ?? string.Empty)))
                member.Bytes = paramCache[member].Write();

            foreach ((string _, (string paramName, int rowId, int beforeCount, int delta)) in countChanges)
            {
                BinderFile member = target.GetParamMember(paramName);
                Param param = ReadParam(member, targetVersion, paramName, schemas, paramCache);
                int actual = param.Rows.Count(row => row.ID == rowId);
                int expected = beforeCount + delta;
                postconditions.Add(new Postcondition
                {
                    Passed = actual == expected,
                    Message = $"postcondition: {paramName} row {rowId} count {actual}, expected {expected} ({beforeCount} {delta:+#;-#;0})"
                });
            }

            Dictionary<string, string> expectedTargetMemberSha256 = target.Binder.Files
                .Where(member => targetMemberNames.Contains(member.Name ?? string.Empty))
                .ToDictionary(member => member.Name ?? string.Empty, member => Hashing.BytesSha256(member.Bytes.Span), StringComparer.OrdinalIgnoreCase);

            return new ApplyExecution
            {
                Before = before,
                TargetMemberNames = targetMemberNames,
                ExpectedTargetMemberSha256 = expectedTargetMemberSha256,
                OperationResults = results,
                Postconditions = postconditions
            };
        }
        catch
        {
            before.Dispose();
            throw;
        }
        finally
        {
            GC.KeepAlive(retainedRemovedRows);
            GC.KeepAlive(paramCache);
            foreach (RegulationDocument source in sourceDocuments.Values)
                source.Dispose();
        }
    }

    private static void ApplyImport(
        Param targetParam,
        ImportRowOperation operation,
        RegulationDocument before,
        Dictionary<string, RegulationDocument> sourceDocuments,
        SchemaCatalog schemas,
        List<OperationResult> results,
        string targetMemberName,
        Dictionary<BinderFile, Param> paramCache)
    {
        if (targetParam.Rows.Any(row => row.ID == operation.TargetRowId))
            throw new ValidationException($"Operation {operation.Index}: target row {operation.TargetRowId} already exists in {operation.TargetParam}; conflictPolicy=error.");

        (RegulationDocument sourceDocument, Param sourceParam) = LoadSourceParam(operation.SourceRegulation, operation.SourceParam, before, sourceDocuments, schemas, paramCache);
        RequireSameSchema(operation.Index, sourceParam, targetParam);
        Param.Row[] sourceRows = sourceParam.Rows.Where(row => row.ID == operation.SourceRowId).ToArray();
        if (sourceRows.Length != 1)
            throw new ValidationException($"Operation {operation.Index}: expected exactly one source row {operation.SourceRowId} in {operation.SourceParam}, found {sourceRows.Length}.");

        Param.Row imported = new(sourceRows[0], targetParam)
        {
            ID = operation.TargetRowId,
            Name = operation.TargetRowName ?? sourceRows[0].Name
        };
        ApplyOverrides(targetParam, imported, operation.FieldOverrides, operation.Index);
        targetParam.AddRow(imported);
        if (operation.Insertion == "sorted-by-id")
            targetParam.Rows = targetParam.Rows.OrderBy(row => row.ID).ToList();

        results.Add(new OperationResult
        {
            Index = operation.Index,
            Type = "importRow",
            TargetMember = targetMemberName,
            TargetParam = operation.TargetParam,
            SourceRegulation = sourceDocument.PathValue,
            SourceParam = operation.SourceParam,
            SourceRowId = operation.SourceRowId,
            SourceOccurrence = 0,
            TargetRowId = operation.TargetRowId,
            TargetOccurrence = OccurrenceOf(targetParam.Rows, imported),
            TargetRowName = imported.Name,
            Insertion = operation.Insertion,
            AllowDuplicateTargetId = false,
            MatchedFields = [],
            ExpectedFields = [],
            OverriddenFields = operation.FieldOverrides.Keys.OrderBy(value => value, StringComparer.Ordinal).ToList()
        });
    }

    private static void ApplyClone(
        Param targetParam,
        CloneMatchingRowOperation operation,
        RegulationDocument before,
        Dictionary<string, RegulationDocument> sourceDocuments,
        SchemaCatalog schemas,
        List<OperationResult> results,
        string targetMemberName,
        Dictionary<BinderFile, Param> paramCache)
    {
        int existingTargetCount = targetParam.Rows.Count(row => row.ID == operation.TargetRowId);
        if (existingTargetCount != 0 && !operation.AllowDuplicateTargetId)
        {
            throw new ValidationException(
                $"Operation {operation.Index}: target row ID {operation.TargetRowId} already has {existingTargetCount} occurrence(s) in {operation.TargetParam}; set allowDuplicateTargetId=true explicitly.");
        }

        (RegulationDocument sourceDocument, Param sourceParam) = LoadSourceParam(operation.SourceRegulation, operation.SourceParam, before, sourceDocuments, schemas, paramCache);
        RequireSameSchema(operation.Index, sourceParam, targetParam);
        List<(Param.Column Column, object Expected)> matchers = ResolveTypedFields(sourceParam, operation.SourceFieldMatches, operation.Index, "sourceFieldMatches");
        Param.Row[] idRows = sourceParam.Rows.Where(row => row.ID == operation.SourceRowId).ToArray();
        Param.Row[] matches = idRows.Where(row => FieldsMatch(row, matchers)).ToArray();
        if (matches.Length != 1)
        {
            throw new ValidationException(
                $"Operation {operation.Index}: source selector {operation.SourceParam} row {operation.SourceRowId} with {operation.SourceFieldMatches.Count} field match(es) selected {matches.Length} row(s); expected exactly one.");
        }

        Param.Row sourceRow = matches[0];
        int sourceOccurrence = Array.IndexOf(idRows, sourceRow);
        Param.Row cloned = new(sourceRow, targetParam)
        {
            ID = operation.TargetRowId,
            Name = operation.TargetRowName ?? sourceRow.Name
        };
        ApplyOverrides(targetParam, cloned, operation.FieldOverrides, operation.Index);
        int insertionIndex = FindGroupInsertionIndex(targetParam.Rows, operation.TargetRowId);
        targetParam.InsertRow(insertionIndex, cloned);

        results.Add(new OperationResult
        {
            Index = operation.Index,
            Type = "cloneMatchingRow",
            TargetMember = targetMemberName,
            TargetParam = operation.TargetParam,
            SourceRegulation = sourceDocument.PathValue,
            SourceParam = operation.SourceParam,
            SourceRowId = operation.SourceRowId,
            SourceOccurrence = sourceOccurrence,
            TargetRowId = operation.TargetRowId,
            TargetOccurrence = OccurrenceOf(targetParam.Rows, cloned),
            TargetRowName = cloned.Name,
            Insertion = operation.Insertion,
            AllowDuplicateTargetId = operation.AllowDuplicateTargetId,
            MatchedFields = operation.SourceFieldMatches.Keys.OrderBy(value => value, StringComparer.Ordinal).ToList(),
            ExpectedFields = [],
            OverriddenFields = operation.FieldOverrides.Keys.OrderBy(value => value, StringComparer.Ordinal).ToList()
        });
    }

    private static void ApplyRemove(
        Param targetParam,
        RemoveRowOperation operation,
        List<OperationResult> results,
        string targetMemberName,
        List<Param.Row> retainedRemovedRows)
    {
        List<(Param.Column Column, object Expected)> expected = ResolveTypedFields(targetParam, operation.ExpectedFields, operation.Index, "expectedFields");
        Param.Row[] idRows = targetParam.Rows.Where(row => row.ID == operation.RowId).ToArray();
        Param.Row selected;
        int occurrence;

        if (operation.Occurrence is int requestedOccurrence)
        {
            if (requestedOccurrence >= idRows.Length)
            {
                throw new ValidationException(
                    $"Operation {operation.Index}: {operation.TargetParam} row {operation.RowId} occurrence {requestedOccurrence} does not exist; found {idRows.Length} occurrence(s).");
            }
            selected = idRows[requestedOccurrence];
            occurrence = requestedOccurrence;
            if (!FieldsMatch(selected, expected))
                throw new ValidationException($"Operation {operation.Index}: removeRow occurrence exists but expectedFields are stale or do not match.");
        }
        else
        {
            Param.Row[] matches = idRows.Where(row => FieldsMatch(row, expected)).ToArray();
            if (matches.Length != 1)
            {
                throw new ValidationException(
                    $"Operation {operation.Index}: remove selector {operation.TargetParam} row {operation.RowId} with {operation.ExpectedFields.Count} expected field(s) selected {matches.Length} row(s); expected exactly one.");
            }
            selected = matches[0];
            occurrence = Array.IndexOf(idRows, selected);
        }

        string? removedName = selected.Name;
        retainedRemovedRows.Add(selected);
        if (!targetParam.RemoveRow(selected))
            throw new ValidationException($"Operation {operation.Index}: selected row could not be removed from {operation.TargetParam}.");

        results.Add(new OperationResult
        {
            Index = operation.Index,
            Type = "removeRow",
            TargetMember = targetMemberName,
            TargetParam = operation.TargetParam,
            SourceRegulation = null,
            SourceParam = null,
            SourceRowId = null,
            SourceOccurrence = null,
            TargetRowId = operation.RowId,
            TargetOccurrence = occurrence,
            TargetRowName = removedName,
            Insertion = null,
            AllowDuplicateTargetId = null,
            MatchedFields = [],
            ExpectedFields = operation.ExpectedFields.Keys.OrderBy(value => value, StringComparer.Ordinal).ToList(),
            OverriddenFields = []
        });
    }

    private static (RegulationDocument Document, Param Param) LoadSourceParam(
        string sourcePath,
        string sourceParamName,
        RegulationDocument before,
        Dictionary<string, RegulationDocument> sourceDocuments,
        SchemaCatalog schemas,
        Dictionary<BinderFile, Param> paramCache)
    {
        RegulationDocument sourceDocument;
        if (string.Equals(sourcePath, before.PathValue, StringComparison.OrdinalIgnoreCase))
        {
            sourceDocument = before;
        }
        else if (!sourceDocuments.TryGetValue(sourcePath, out sourceDocument!))
        {
            sourceDocument = RegulationDocument.Load(sourcePath);
            sourceDocuments.Add(sourcePath, sourceDocument);
        }

        BinderFile sourceMember = sourceDocument.GetParamMember(sourceParamName);
        ulong sourceVersion = ParseVersion(sourceDocument.Binder.Version, $"source {sourcePath}");
        return (sourceDocument, ReadParam(sourceMember, sourceVersion, sourceParamName, schemas, paramCache));
    }

    private static Param ReadParam(BinderFile member, ulong version, string paramName, SchemaCatalog schemas, Dictionary<BinderFile, Param> paramCache)
    {
        if (paramCache.TryGetValue(member, out Param? cached))
            return cached;
        Param param = ParamReadCompatibility.Read(member.Bytes, schemas, version, paramName);
        if (param.AppliedParamdef is null)
            param.ApplyParamdef(schemas.Get(param.ParamType), version, paramName);
        paramCache.Add(member, param);
        return param;
    }

    private static void RequireSameSchema(int operationIndex, Param source, Param target)
    {
        if (!string.Equals(source.ParamType, target.ParamType, StringComparison.Ordinal) || source.RowSize != target.RowSize)
        {
            throw new ValidationException(
                $"Operation {operationIndex}: schema mismatch: source {source.ParamType}/{source.RowSize} bytes, target {target.ParamType}/{target.RowSize} bytes.");
        }
    }

    private static List<(Param.Column Column, object Expected)> ResolveTypedFields(
        Param param,
        Dictionary<string, JsonElement> fields,
        int operationIndex,
        string fieldSetName)
    {
        List<(Param.Column, object)> resolved = [];
        foreach ((string field, JsonElement value) in fields)
        {
            Param.Column? column = param.Columns.FirstOrDefault(candidate => candidate.Def.InternalName == field);
            if (column is null)
                throw new ValidationException($"Operation {operationIndex}: field '{field}' in {fieldSetName} does not exist in {param.ParamType}.");
            resolved.Add((column, ConvertJsonValue(value, column.ValueType, field)));
        }
        return resolved;
    }

    private static bool FieldsMatch(Param.Row row, List<(Param.Column Column, object Expected)> fields)
        => fields.All(field => ValuesEqual(field.Column.GetValue(row), field.Expected));

    private static bool ValuesEqual(object actual, object expected)
    {
        if (actual is byte[] actualBytes && expected is byte[] expectedBytes)
            return actualBytes.AsSpan().SequenceEqual(expectedBytes);
        return Equals(actual, expected);
    }

    private static void ApplyOverrides(Param param, Param.Row row, Dictionary<string, JsonElement> overrides, int operationIndex)
    {
        foreach ((string field, JsonElement value) in overrides)
        {
            Param.Column? column = param.Columns.FirstOrDefault(candidate => candidate.Def.InternalName == field);
            if (column is null)
                throw new ValidationException($"Operation {operationIndex}: field '{field}' does not exist in {param.ParamType}.");
            column.SetValue(row, ConvertJsonValue(value, column.ValueType, field));
        }
    }

    private static int FindGroupInsertionIndex(IReadOnlyList<Param.Row> rows, int rowId)
    {
        int lastSame = -1;
        for (int index = rows.Count - 1; index >= 0; index--)
        {
            if (rows[index].ID == rowId)
            {
                lastSame = index;
                break;
            }
        }
        if (lastSame >= 0)
            return lastSame + 1;
        for (int index = 0; index < rows.Count; index++)
        {
            if (rows[index].ID > rowId)
                return index;
        }
        return rows.Count;
    }

    private static int OccurrenceOf(IReadOnlyList<Param.Row> rows, Param.Row selected)
    {
        int occurrence = 0;
        foreach (Param.Row row in rows)
        {
            if (row.ID != selected.ID)
                continue;
            if (ReferenceEquals(row, selected))
                return occurrence;
            occurrence++;
        }
        throw new ValidationException($"Internal error: row {selected.ID} is not present in its target PARAM.");
    }

    private static void TrackCountChange(
        Dictionary<string, (string Param, int RowId, int BeforeCount, int Delta)> changes,
        RegulationDocument before,
        string paramName,
        int rowId,
        int delta,
        ulong targetVersion,
        SchemaCatalog schemas,
        Dictionary<BinderFile, Param> paramCache)
    {
        string key = $"{paramName}\0{rowId}";
        if (changes.TryGetValue(key, out var existing))
        {
            changes[key] = (existing.Param, existing.RowId, existing.BeforeCount, existing.Delta + delta);
            return;
        }

        BinderFile member = before.GetParamMember(paramName);
        Param param = ReadParam(member, targetVersion, paramName, schemas, paramCache);
        changes.Add(key, (paramName, rowId, param.Rows.Count(row => row.ID == rowId), delta));
    }

    private static ulong ParseVersion(string value, string label)
    {
        if (!ulong.TryParse(value, NumberStyles.None, CultureInfo.InvariantCulture, out ulong version))
            throw new ValidationException($"Cannot parse {label} binder version '{value}' as a regulation version.");
        return version;
    }

    private static object ConvertJsonValue(JsonElement value, Type type, string field)
    {
        try
        {
            if (type == typeof(string))
                return value.ValueKind == JsonValueKind.String ? value.GetString()! : throw new InvalidCastException();
            if (type == typeof(byte[]))
            {
                if (value.ValueKind == JsonValueKind.String)
                {
                    string text = value.GetString()!;
                    if (!text.StartsWith("hex:", StringComparison.OrdinalIgnoreCase))
                        throw new InvalidCastException("byte arrays use 'hex:<bytes>'");
                    return Convert.FromHexString(text[4..]);
                }
                if (value.ValueKind == JsonValueKind.Array)
                    return value.EnumerateArray().Select(item => item.GetByte()).ToArray();
                throw new InvalidCastException("byte arrays use JSON arrays or 'hex:<bytes>'");
            }
            if (type == typeof(float)) return value.GetSingle();
            if (type == typeof(double)) return value.GetDouble();
            if (type == typeof(sbyte)) return checked((sbyte)value.GetInt32());
            if (type == typeof(byte)) return value.GetByte();
            if (type == typeof(short)) return checked((short)value.GetInt32());
            if (type == typeof(ushort)) return value.GetUInt16();
            if (type == typeof(int)) return value.GetInt32();
            if (type == typeof(uint)) return value.GetUInt32();
            throw new NotSupportedException(type.FullName);
        }
        catch (Exception ex) when (ex is FormatException or InvalidOperationException or OverflowException or InvalidCastException or NotSupportedException)
        {
            throw new ValidationException($"Cannot convert JSON value for field '{field}' to {type.Name}: {ex.Message}");
        }
    }
}

internal sealed class ApplyExecution
{
    public required RegulationDocument Before { get; init; }
    public required HashSet<string> TargetMemberNames { get; init; }
    public required Dictionary<string, string> ExpectedTargetMemberSha256 { get; init; }
    public required List<OperationResult> OperationResults { get; init; }
    public required List<Postcondition> Postconditions { get; init; }
}
