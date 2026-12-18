using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Text.Json;

namespace EldenNR.HavokExactCmsgRouteTool;

// pin manual selectors to their authored index by dropping one variable binding of selectedGeneratorIndex
// (夜咒: the Undertaker's 16 dodge switches stop following NRCurvedSpiritMelee, so 迅捷 never routes a dodge to the
// speed copy). Each selector is matched by name and must carry exactly the declared generators and bindings, the authored
// m_selectedGeneratorIndex must equal PinIndex, and its binding set must not be shared with anything outside the selection.
// The set object stays (one binding fewer, possibly empty). Proof: readback, then the binding is put back at its old position
// in each readback set and the complete typed graph must equal the input.
internal sealed record SelectorPinTarget(string Name, List<string> ExpectedGenerators, List<List<string>> ExpectedBindings);
internal sealed record SelectorPinPolicy(string Schema, string ExpectedTargetSha256, string ExpectedRegistrySha256,
    string Variable, int PinIndex, List<SelectorPinTarget> Selectors);

internal static partial class Program
{
    private const string IndexMember = "selectedGeneratorIndex";

    private static hkbManualSelectorGenerator[] SelectSelectors(GraphView g, string name) =>
        g.Objects.OfType<hkbManualSelectorGenerator>().Where(x => x.m_name == name).ToArray();

    private static int PinSelectors(string registryPath, string inputPath, string policyPath, string outputPath, string reportPath)
    {
        string registryFile = FullFile(registryPath, "Registry"), input = FullFile(inputPath, "Input");
        string output = Path.GetFullPath(outputPath), report = Path.GetFullPath(reportPath);
        if (new[] { input, output, report }.Distinct(StringComparer.OrdinalIgnoreCase).Count() != 3 || File.Exists(output))
            throw new InvalidDataException("Distinct paths and new output required.");
        var p = JsonSerializer.Deserialize<SelectorPinPolicy>(File.ReadAllText(FullFile(policyPath, "Policy")),
            new JsonSerializerOptions { PropertyNameCaseInsensitive = true }) ?? throw new InvalidDataException("Empty policy.");
        if (p.Schema != "EldenNR.HavokExactCmsgRouteTool.SelectorPinPolicy.v1" || p.Selectors.Count == 0
            || p.Selectors.Select(x => x.Name).Distinct().Count() != p.Selectors.Count)
            throw new InvalidDataException("Invalid schema or repeated selectors.");
        RequireHash(Sha256File(input), p.ExpectedTargetSha256, "Input");
        RequireHash(Sha256File(registryFile), p.ExpectedRegistrySha256, "Registry");
        var registry = HavokTypeRegistry.Load(registryFile);
        var graph = LoadGraph(registry, input, "Target");

        var users = new Dictionary<hkbVariableBindingSet, List<hkbBindable>>(ReferenceEqualityComparer.Instance);
        foreach (var b in graph.Objects.OfType<hkbBindable>())
            if (b.m_variableBindingSet is { } s) { if (!users.TryGetValue(s, out var l)) users[s] = l = new(); l.Add(b); }

        var targets = new List<(hkbManualSelectorGenerator Node, int Position)>();
        foreach (var t in p.Selectors)
        {
            var found = SelectSelectors(graph, t.Name);
            if (found.Length != 1) throw new InvalidDataException("Selector count is not 1: " + t.Name + " (" + found.Length + ")");
            var n = found[0];
            var gens = n.m_generators.Select(x => (x as hkbNode)?.m_name ?? "").ToList();
            if (!gens.SequenceEqual(t.ExpectedGenerators)) throw new InvalidDataException("Generator preimage mismatch: " + t.Name + " " + JsonSerializer.Serialize(gens));
            var have = BindingList(n.m_variableBindingSet, graph);
            if (!SameBindings(have, t.ExpectedBindings)) throw new InvalidDataException("Binding preimage mismatch: " + t.Name + " " + JsonSerializer.Serialize(have));
            int[] at = Enumerable.Range(0, have.Count).Where(i => have[i][0] == IndexMember && have[i][1] == p.Variable).ToArray();
            if (at.Length != 1) throw new InvalidDataException("Expected one " + IndexMember + " -> " + p.Variable + " binding: " + t.Name);
            if (n.m_selectedGeneratorIndex != p.PinIndex || p.PinIndex < 0 || p.PinIndex >= n.m_generators.Count)
                throw new InvalidDataException("Authored index is not the pin index: " + t.Name + " " + n.m_selectedGeneratorIndex);
            targets.Add((n, at[0]));
        }
        var targetSet = new HashSet<hkbBindable>(targets.Select(x => (hkbBindable)x.Node), ReferenceEqualityComparer.Instance);
        foreach (var (n, _) in targets)
            if (users[n.m_variableBindingSet!].Any(u => !targetSet.Contains(u)))
                throw new InvalidDataException("Binding set shared outside the selection: " + n.m_name);
        if (targets.Select(x => x.Node.m_variableBindingSet!).Distinct(ReferenceEqualityComparer.Instance).Count() != targets.Count)
            throw new InvalidDataException("Selected selectors share a binding set.");
        foreach (var (n, i) in targets) n.m_variableBindingSet!.m_bindings.RemoveAt(i);

        Directory.CreateDirectory(Path.GetDirectoryName(output)!); Directory.CreateDirectory(Path.GetDirectoryName(report)!);
        string temp = output + ".pin-tmp", inverse = output + ".inverse-tmp", comparison = report + ".complete-graph.json";
        if (File.Exists(temp) || File.Exists(inverse)) throw new InvalidDataException("Temporary path occupied.");
        try
        {
            using (var stream = File.Create(temp)) new HavokBinarySerializer(registry).Write(graph.Root, stream);
            var back = LoadGraph(registry, temp, "Readback");
            var vi = Enumerable.Range(0, back.Strings.m_variableNames.Count).Single(i => back.Strings.m_variableNames[i] == p.Variable);
            foreach (var t in p.Selectors)
            {
                var n = SelectSelectors(back, t.Name).Single();
                int pos = targets.Single(x => x.Node.m_name == t.Name).Position;
                var want = t.ExpectedBindings.Where((_, i) => i != pos).ToList();
                if (!SameBindings(BindingList(n.m_variableBindingSet, back), want) || n.m_selectedGeneratorIndex != p.PinIndex)
                    throw new InvalidDataException("Pin readback failed: " + t.Name);
                n.m_variableBindingSet!.m_bindings.Insert(pos, new hkbVariableBindingSet.Binding { m_memberPath = IndexMember,
                    m_variableIndex = vi, m_bitIndex = -1, m_bindingType = hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE });
            }
            using (var stream = File.Create(inverse)) new HavokBinarySerializer(registry).Write(back.Root, stream);
            CompareComplete(registryFile, input, inverse, comparison);
            using var check = JsonDocument.Parse(File.ReadAllText(comparison));
            if (!check.RootElement.GetProperty("equal").GetBoolean()) throw new InvalidDataException("Inverse complete typed graph differs.");
            RequireHash(Sha256File(input), p.ExpectedTargetSha256, "Protected input");
            File.Move(temp, output);
            File.WriteAllText(report, JsonSerializer.Serialize(new { schema = "EldenNR.HavokExactCmsgRouteTool.SelectorPinReport.v1", status = "PASS",
                input, output, outputSha256 = Sha256File(output), variable = p.Variable, pinIndex = p.PinIndex, selectors = p.Selectors,
                completeTypedInverseVerified = true, comparisonReport = comparison }, new JsonSerializerOptions { WriteIndented = true }));
            Console.WriteLine("SelectorPin|PASS|Selectors=" + targets.Count);
            return 0;
        }
        finally { if (File.Exists(temp)) File.Delete(temp); if (File.Exists(inverse)) File.Delete(inverse); }
    }
}
