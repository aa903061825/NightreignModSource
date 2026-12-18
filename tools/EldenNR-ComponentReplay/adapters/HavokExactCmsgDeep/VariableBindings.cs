using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Text.Json;

namespace EldenNR.HavokExactCmsgRouteTool;

internal static partial class Program
{
    // A graph-local named float is cloned from a guarded native donor. Only one
    // exclusive blender-child weight binding is retargeted; numeric indices are
    // resolved afresh, never imported from another graph.
    private static int VariableBindings(string registryPath, string targetPath,
        FieldPatchPolicy policy, string outputPath, string reportPath)
    {
        if (policy.Operations.Count != 1) throw new InvalidDataException("Named binding policy requires one operation.");
        var op = policy.Operations[0];
        if (op.Type != "named-float" || op.Field != "weightVariable" || op.MatchCount != 1
            || op.Before.ValueKind != JsonValueKind.String || op.After.ValueKind != JsonValueKind.String)
            throw new InvalidDataException("Unsupported named variable operation.");
        string donorName = op.Before.GetString()!, desiredName = op.After.GetString()!;
        if (string.IsNullOrWhiteSpace(desiredName) || donorName == desiredName)
            throw new InvalidDataException("A distinct, nonempty private variable name is required.");
        RequireHash(Sha256File(registryPath), policy.ExpectedRegistrySha256, "Registry");
        RequireHash(Sha256File(targetPath), policy.ExpectedTargetSha256, "Target");
        var registry = HavokTypeRegistry.Load(registryPath);
        var graph = LoadGraph(registry, targetPath, "Target");
        int childIndex = op.Requires.GetProperty("childIndex").GetInt32();
        int expectedChildren = op.Requires.GetProperty("childCount").GetInt32();
        int Resolve(GraphView g, string name, bool optional = false)
        {
            var indices = g.Strings.m_variableNames.Select((value, index) => (value, index)).Where(x => x.value == name).ToArray();
            if (optional && indices.Length == 0) return -1;
            if (indices.Length != 1) throw new InvalidDataException("Variable must resolve uniquely: " + name);
            return indices[0].index;
        }
        void CheckArrays(GraphView g)
        {
            var data = g.Graph.m_data!; int count = g.Strings.m_variableNames.Count;
            if (data.m_variableInfos.Count != count || data.m_variableBounds.Count != count
                || data.m_variableInitialValues?.m_wordVariableValues.Count != count)
                throw new InvalidDataException("Parallel variable arrays differ.");
        }
        void CheckVariable(GraphView g, int index)
        {
            var data = g.Graph.m_data!; var info = data.m_variableInfos[index];
            var bound = data.m_variableBounds[index];
            if ((int)info.m_type != 4 || (int)info.m_role.m_role != 0 || (int)info.m_role.m_flags != 0)
                throw new InvalidDataException("Donor must be an unflagged REAL variable.");
            RequireValue(bound.m_min.m_value, op.Requires.GetProperty("minimumBits"), "minimumBits");
            RequireValue(bound.m_max.m_value, op.Requires.GetProperty("maximumBits"), "maximumBits");
            RequireValue(data.m_variableInitialValues!.m_wordVariableValues[index].m_value,
                op.Requires.GetProperty("initialBits"), "initialBits");
        }
        hkbVariableBindingSet.Binding Binding(GraphView g)
        {
            var nodes = g.Objects.OfType<hkbBlenderGenerator>().Where(n => n.m_name == op.Node).ToArray();
            if (nodes.Length != 1 || nodes[0].m_children.Count != expectedChildren || childIndex < 0 || childIndex >= expectedChildren)
                throw new InvalidDataException("Blender target/child count differs.");
            var child = nodes[0].m_children[childIndex] ?? throw new InvalidDataException("Null blender child.");
            var set = child.m_variableBindingSet ?? throw new InvalidDataException("Missing weight binding.");
            if (g.Objects.OfType<hkbBindable>().Count(n => ReferenceEquals(n.m_variableBindingSet, set)) != 1
                || set.m_bindings.Count != 1 || set.m_bindings[0].m_memberPath != "weight"
                || (int)set.m_bindings[0].m_bindingType != 0)
                throw new InvalidDataException("Weight binding is shared or has unsupported bindings.");
            return set.m_bindings[0];
        }
        CheckArrays(graph); int donor = Resolve(graph, donorName), desired = Resolve(graph, desiredName, true);
        CheckVariable(graph, donor); if (desired >= 0) CheckVariable(graph, desired);
        var binding = Binding(graph); int originalIndex = binding.m_variableIndex;
        if (originalIndex != donor && (desired < 0 || originalIndex != desired))
            throw new InvalidDataException("Weight binding before-state conflicts.");
        bool append = desired < 0, changed = append || originalIndex != desired;
        string? preserved = null;
        string temporary = outputPath + ".tmp-" + Guid.NewGuid().ToString("N");
        bool write = changed && !policy.InspectOnly;
        try
        {
            if (write)
            {
                preserved = ReferenceClosureFingerprint(graph.Root, (_, _) => false);
                var data = graph.Graph.m_data!;
                if (append)
                {
                    desired = graph.Strings.m_variableNames.Count;
                    graph.Strings.m_variableNames.Add(desiredName);
                    var info = data.m_variableInfos[donor]; var bounds = data.m_variableBounds[donor];
                    data.m_variableInfos.Add(new hkbVariableInfo { m_type = info.m_type,
                        m_role = new hkbRoleAttribute { m_role = info.m_role.m_role, m_flags = info.m_role.m_flags } });
                    data.m_variableBounds.Add(new hkbVariableBounds {
                        m_min = new hkbVariableValue { m_value = bounds.m_min.m_value },
                        m_max = new hkbVariableValue { m_value = bounds.m_max.m_value } });
                    data.m_variableInitialValues!.m_wordVariableValues.Add(new hkbVariableValue {
                        m_value = data.m_variableInitialValues.m_wordVariableValues[donor].m_value });
                }
                binding.m_variableIndex = desired;
                Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
                using (var stream = File.Create(temporary)) new HavokBinarySerializer(registry).Write(graph.Root, stream);
                var readback = LoadGraph(registry, temporary, "Readback");
                CheckArrays(readback); int backIndex = Resolve(readback, desiredName); CheckVariable(readback, backIndex);
                var backBinding = Binding(readback);
                if (backBinding.m_variableIndex != backIndex) throw new InvalidDataException("Readback binding differs.");
                // Undo only this operation in memory, then compare every rooted
                // scalar and reference edge with the untouched input graph.
                backBinding.m_variableIndex = originalIndex;
                if (append)
                {
                    var backData = readback.Graph.m_data!;
                    if (backIndex != readback.Strings.m_variableNames.Count - 1) throw new InvalidDataException("Private variable was not appended.");
                    readback.Strings.m_variableNames.RemoveAt(backIndex);
                    backData.m_variableInfos.RemoveAt(backIndex); backData.m_variableBounds.RemoveAt(backIndex);
                    backData.m_variableInitialValues!.m_wordVariableValues.RemoveAt(backIndex);
                }
                if (ReferenceClosureFingerprint(readback.Root, (_, _) => false) != preserved)
                    throw new InvalidDataException("Named binding changed a non-owned field or reference.");
            }
            RequireHash(Sha256File(targetPath), policy.ExpectedTargetSha256, "Target after patch");
            RequireHash(Sha256File(registryPath), policy.ExpectedRegistrySha256, "Registry after patch");
            var report = new { Schema = "EldenNR.HavokNamedFloatBinding.Report.v1",
                status = changed ? policy.InspectOnly ? "CHECKED" : "APPLIED" : "ALREADY_PRESENT",
                applied = changed ? 1 : 0, reused = changed ? 0 : 1, writes = write ? 1 : 0,
                outputGraph = write ? outputPath : null, donorName, desiredName, op.Node, childIndex,
                Verification = new { ReadbackParsed = write, AllNonOwnedFieldsAndReferencesPreserved = write,
                    PreservedGraphFingerprint = preserved, InputsUnchanged = true }, StaticStatus = "STATIC_PASS" };
            Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
            if (write) File.Move(temporary, outputPath);
            File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
            Console.WriteLine("HavokNamedFloatBinding|Status=" + report.status + "|Report=" + reportPath);
            return 0;
        }
        finally { if (File.Exists(temporary)) File.Delete(temporary); }
    }
}
