using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Collections;
using System.Globalization;
using System.Text.Json;

namespace EldenNR.HavokExactCmsgRouteTool;

internal sealed record FieldPatchPolicy(string Schema, string ExpectedRegistrySha256,
    string ExpectedTargetSha256, List<FieldOperation> Operations, bool InspectOnly = false);
internal sealed record FieldOperation(string Node, string Field, string Type,
    JsonElement Before, JsonElement After, JsonElement Requires, int MatchCount = 1);

internal static partial class Program
{
    private static object TypedFieldValue(string name, string type, JsonElement value)
    {
        if (name == "m_isBasePoseAnim" && type == "bool"
            && value.ValueKind is JsonValueKind.True or JsonValueKind.False) return value.GetBoolean();
        if (name == "m_animId" && type == "int32" && value.ValueKind == JsonValueKind.Number
            && value.TryGetInt32(out int integer)) return integer;
        if (name == "m_offsetType" && type == "enum32" && value.ValueKind == JsonValueKind.Number
            && value.TryGetInt32(out int offset)
            && Enum.IsDefined(typeof(CustomManualSelectorGenerator.OffsetType), offset))
            return (CustomManualSelectorGenerator.OffsetType)offset;
        throw new InvalidDataException("Unsupported field/type or non-typed value: " + name + "/" + type);
    }

    private static object ReadOwnedField(CustomManualSelectorGenerator node, string field) => field switch
    {
        "m_isBasePoseAnim" => node.m_isBasePoseAnim,
        "m_animId" => node.m_animId,
        "m_offsetType" => node.m_offsetType,
        _ => throw new InvalidDataException("Unsupported owned CMSG field: " + field)
    };

    private static void WriteOwnedField(CustomManualSelectorGenerator node, string field, object value)
    {
        if (field == "m_isBasePoseAnim") node.m_isBasePoseAnim = (bool)value;
        else if (field == "m_animId") node.m_animId = (int)value;
        else if (field == "m_offsetType") node.m_offsetType = (CustomManualSelectorGenerator.OffsetType)value;
        else throw new InvalidDataException("Unsupported owned CMSG field: " + field);
    }

    private static void RequireValue(object? actual, JsonElement expected, string label)
    {
        bool equal = actual switch
        {
            null => expected.ValueKind == JsonValueKind.Null,
            bool value => expected.ValueKind is JsonValueKind.True or JsonValueKind.False && value == expected.GetBoolean(),
            int value => expected.ValueKind == JsonValueKind.Number && expected.TryGetInt32(out int wanted) && value == wanted,
            string value => expected.ValueKind == JsonValueKind.String && value == expected.GetString(),
            Enum value => expected.ValueKind == JsonValueKind.Number && expected.TryGetInt32(out int wanted)
                && Convert.ToInt32(value, CultureInfo.InvariantCulture) == wanted,
            _ => throw new InvalidDataException("Unsupported requires value type for " + label)
        };
        if (!equal) throw new InvalidDataException("Requires guard failed: " + label);
    }

    private static void RequireFields(GraphView graph, CustomManualSelectorGenerator node, FieldOperation operation)
    {
        if (operation.Requires.ValueKind != JsonValueKind.Object)
            throw new InvalidDataException("Each field operation requires an explicit requires object.");
        foreach (JsonProperty guard in operation.Requires.EnumerateObject())
        {
            string label = operation.Node + "/" + guard.Name;
            if (guard.Name == operation.Field)
                throw new InvalidDataException("requires must not re-lock its owned field: " + label);
            if (guard.Name == "childCount") RequireValue(node.m_generators.Count, guard.Value, label);
            else if (guard.Name == "children")
            {
                if (guard.Value.ValueKind != JsonValueKind.Array)
                    throw new InvalidDataException("requires.children must be an array.");
                foreach (JsonElement childGuard in guard.Value.EnumerateArray())
                {
                    if (!childGuard.TryGetProperty("index", out JsonElement indexValue)
                        || !indexValue.TryGetInt32(out int index)
                        || index < 0 || index >= node.m_generators.Count)
                        throw new InvalidDataException("Requires child index is missing or out of range: " + label);
                    hkbGenerator? child = node.m_generators[index];
                    foreach (JsonProperty property in childGuard.EnumerateObject())
                    {
                        string childLabel = label + "[" + index + "]/" + property.Name;
                        if (property.Name == "index") continue;
                        if (property.Name == "type") RequireValue(child?.GetType().FullName ?? "<null>", property.Value, childLabel);
                        else if (property.Name == "m_name") RequireValue(child?.m_name, property.Value, childLabel);
                        else if (property.Name == "semanticFingerprint")
                            RequireValue(ChildSemanticFingerprint(graph, child), property.Value, childLabel);
                        else if (child is hkbClipGenerator clip)
                        {
                            if (property.Name == "m_animationName") RequireValue(clip.m_animationName, property.Value, childLabel);
                            else if (property.Name == "animationTableValue") RequireValue(ResolveAnimationTableValue(graph, clip), property.Value, childLabel);
                            else if (property.Name == "animationTableValueEndsWith")
                            {
                                if (property.Value.ValueKind != JsonValueKind.String
                                    || string.IsNullOrEmpty(property.Value.GetString())
                                    || !ResolveAnimationTableValue(graph, clip).EndsWith(property.Value.GetString()!, StringComparison.OrdinalIgnoreCase))
                                    throw new InvalidDataException("Requires guard failed: " + childLabel);
                            }
                            else throw new InvalidDataException("Unsupported child guard: " + childLabel);
                        }
                        else throw new InvalidDataException("Unsupported child guard or non-clip child: " + childLabel);
                    }
                }
            }
            else
            {
                var field = InstanceFields(node.GetType()).SingleOrDefault(value => value.Name == guard.Name);
                if (field is null) throw new InvalidDataException("Unknown requires field: " + label);
                RequireValue(field.GetValue(node), guard.Value, label);
            }
        }
    }

    // Canonical traversal IDs are assigned from the root and sorted public fields,
    // independently of serialized object order. Every scalar and alias edge is
    // included; only the explicitly owned fields are removed from this comparison.
    private static string PreservedGraphFingerprint(GraphView graph, HashSet<(string Node, string Field)> owned) =>
        ReferenceClosureFingerprint(graph.Root, (value, field) => value is CustomManualSelectorGenerator node
            && owned.Contains((node.m_name ?? "", field)));

    private static string ReferenceClosureFingerprint(IHavokObject root, Func<IHavokObject, string, bool> omit)
    {
        var ids = new Dictionary<IHavokObject, int>(ReferenceEqualityComparer.Instance);
        var queue = new List<IHavokObject>();
        object Reference(IHavokObject value)
        {
            if (!ids.TryGetValue(value, out int id)) { id = ids.Count; ids.Add(value, id); queue.Add(value); }
            return new { Reference = id };
        }
        object? Value(object? value)
        {
            if (value is null) return null;
            if (value is IHavokObject havok) return Reference(havok);
            if (value is string || value is bool || value is char) return value;
            if (value is float single) return new { FloatBits = BitConverter.SingleToInt32Bits(single) };
            if (value is double number) return new { DoubleBits = BitConverter.DoubleToInt64Bits(number) };
            if (value is Enum enumeration) return new { Enum = value.GetType().FullName, Value = Convert.ToInt64(enumeration, CultureInfo.InvariantCulture) };
            if (value is IEnumerable sequence) return sequence.Cast<object?>().Select(Value).ToArray();
            if (value.GetType().IsPrimitive || value is decimal) return value;
            if (value.GetType().IsValueType)
                return InstanceFields(value.GetType()).ToDictionary(field => field.Name, field => Value(field.GetValue(value)), StringComparer.Ordinal);
            throw new InvalidDataException("Cannot snapshot graph value type " + value.GetType().FullName);
        }
        Reference(root);
        var records = new List<object>();
        for (int index = 0; index < queue.Count; index++)
        {
            IHavokObject value = queue[index];
            records.Add(new
            {
                Type = value.GetType().FullName,
                Fields = InstanceFields(value.GetType())
                    .Where(field => !omit(value, field.Name))
                    .ToDictionary(field => field.Name, field => Value(field.GetValue(value)), StringComparer.Ordinal)
            });
        }
        return Fingerprint(records);
    }

    private static int Fields(string registryPath, string targetPath, string policyPath, string outputPath, string reportPath)
    {
        string registryFull = FullFile(registryPath, "Registry"), targetFull = FullFile(targetPath, "Target"),
            policyFull = FullFile(policyPath, "Policy"), outputFull = Path.GetFullPath(outputPath), reportFull = Path.GetFullPath(reportPath);
        if (targetFull.Equals(outputFull, StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("Output path must differ from target.");
        if (File.Exists(outputFull) || File.Exists(reportFull)) throw new IOException("Output or report already exists.");
        FieldPatchPolicy policy = JsonSerializer.Deserialize<FieldPatchPolicy>(File.ReadAllText(policyFull),
            new JsonSerializerOptions { PropertyNameCaseInsensitive = true }) ?? throw new InvalidDataException("Policy is empty.");
        if (policy.Schema != "EldenNR.HavokCmsgFields.Policy.v1" || policy.Operations is null || policy.Operations.Count == 0)
            throw new InvalidDataException("Unsupported or empty field policy.");
        if (policy.Operations.Any(operation => operation.Type == "manual-selector-restore"))
            return RestoreManualSelectors(registryFull, targetFull, policy, outputFull, reportFull);
        if (policy.Operations.Any(operation => operation.Type == "clip-playback-variable"))
            return PlaybackBindings(registryFull, targetFull, policy, outputFull, reportFull);
        if (policy.Operations.Any(operation => operation.Type == "named-float"))
            return VariableBindings(registryFull, targetFull, policy, outputFull, reportFull);
        RequireHash(Sha256File(registryFull), policy.ExpectedRegistrySha256, "Registry");
        RequireHash(Sha256File(targetFull), policy.ExpectedTargetSha256, "Target");
        HavokTypeRegistry registry = HavokTypeRegistry.Load(registryFull);
        GraphView target = LoadGraph(registry, targetFull, "Target");
        var planned = new Dictionary<(string Node, string Field), (CustomManualSelectorGenerator[] Nodes, object After)>();
        var changes = new List<object>();
        int applied = 0, reused = 0;
        foreach (FieldOperation operation in policy.Operations)
        {
            object before = TypedFieldValue(operation.Field, operation.Type, operation.Before),
                after = TypedFieldValue(operation.Field, operation.Type, operation.After);
            CustomManualSelectorGenerator[] matches = target.Objects.OfType<CustomManualSelectorGenerator>()
                .Where(node => node.m_name == operation.Node).ToArray();
            if (operation.MatchCount < 1 || matches.Length != operation.MatchCount)
                throw new InvalidDataException("Field target count differs: " + operation.Node);
            foreach (var match in matches) RequireFields(target, match, operation);
            object current = ReadOwnedField(matches[0], operation.Field);
            if (matches.Any(node => !Equals(ReadOwnedField(node, operation.Field), current)))
                throw new InvalidDataException("Same-name field targets disagree: " + operation.Node);
            var unit = (operation.Node, operation.Field);
            if (planned.TryGetValue(unit, out var previous) && !Equals(previous.After, after))
                throw new InvalidDataException("Different desired values for CMSG field " + unit);
            if (!Equals(current, before) && !Equals(current, after))
                throw new InvalidDataException("Target field conflict: " + operation.Node + "/" + operation.Field);
            bool duplicate = planned.ContainsKey(unit);
            planned[unit] = (matches, after);
            bool same = Equals(current, after) || duplicate;
            if (same) reused++; else applied++;
            changes.Add(new { operation.Node, operation.Field, operation.Type, Before = before, Current = current, After = after, Status = same ? "ALREADY_PRESENT" : "APPLIED" });
        }
        string status = applied == 0 ? "ALREADY_PRESENT" : policy.InspectOnly ? "CHECKED" : "APPLIED";
        string? outputSha = null, preservedFingerprint = null;
        bool written = applied != 0 && !policy.InspectOnly;
        string temporaryOutput = outputFull + ".tmp-" + Guid.NewGuid().ToString("N"),
            temporaryReport = reportFull + ".tmp-" + Guid.NewGuid().ToString("N");
        try
        {
            if (written)
            {
                var owned = planned.Keys.ToHashSet();
                preservedFingerprint = PreservedGraphFingerprint(target, owned);
                var types = TypeCounts(target.Objects);
                foreach (var (unit, change) in planned)
                    foreach (var node in change.Nodes) WriteOwnedField(node, unit.Field, change.After);
                Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
                using (FileStream stream = File.Create(temporaryOutput)) new HavokBinarySerializer(registry).Write(target.Root, stream);
                GraphView readback = LoadGraph(registry, temporaryOutput, "Readback");
                if (PreservedGraphFingerprint(readback, owned) != preservedFingerprint)
                    throw new InvalidDataException("Readback changed a non-owned field or reference in the graph.");
                if (!SameDictionary(types, TypeCounts(readback.Objects)))
                    throw new InvalidDataException("Readback changed object type counts.");
                foreach (var (unit, change) in planned)
                {
                    var matches = readback.Objects.OfType<CustomManualSelectorGenerator>().Where(node => node.m_name == unit.Node).ToArray();
                    if (matches.Length != change.Nodes.Length || matches.Any(node => !Equals(ReadOwnedField(node, unit.Field), change.After)))
                        throw new InvalidDataException("Readback owned field differs: " + unit);
                }
                outputSha = Sha256File(temporaryOutput);
            }
            RequireHash(Sha256File(targetFull), policy.ExpectedTargetSha256, "Target after fields");
            RequireHash(Sha256File(registryFull), policy.ExpectedRegistrySha256, "Registry after fields");
            var report = new
            {
                Schema = "EldenNR.HavokCmsgFields.Report.v1", status, applied, reused, writes = written ? 1 : 0,
                outputGraph = written ? outputFull : null,
                Registry = new { Path = registryFull, Sha256 = policy.ExpectedRegistrySha256 },
                Input = new { Path = targetFull, Sha256 = policy.ExpectedTargetSha256, Objects = target.Objects.Count },
                Output = written ? new { Path = outputFull, Sha256 = outputSha } : null,
                Changes = changes,
                Verification = new { TypedBeforeAfterAndRequiresChecked = true, InputsUnchanged = true,
                    ReadbackParsed = written, AllNonOwnedFieldsAndReferencesPreserved = written,
                    ObjectTypeCountsPreserved = written, PreservedGraphFingerprint = preservedFingerprint },
                StaticStatus = "STATIC_PASS"
            };
            Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
            File.WriteAllText(temporaryReport, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
            if (written) File.Move(temporaryOutput, outputFull);
            try { File.Move(temporaryReport, reportFull); }
            catch { if (written && File.Exists(outputFull)) File.Delete(outputFull); throw; }
            Console.WriteLine("HavokCmsgFields|Status=" + status + "|Applied=" + applied + "|Reused=" + reused + "|Report=" + reportFull);
            return 0;
        }
        finally
        {
            if (File.Exists(temporaryOutput)) File.Delete(temporaryOutput);
            if (File.Exists(temporaryReport)) File.Delete(temporaryReport);
        }
    }
}
