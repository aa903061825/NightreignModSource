using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Text.Json;

namespace EldenNR.HavokExactCmsgRouteTool;

// bind existing clips' playbackSpeed to one REAL graph variable (initial value must be 1.0, so every
// character that never writes it plays at the authored speed). Selected clips must not bind playbackSpeed yet; their
// other bindings are kept in order. A binding set shared with objects outside the selection is never edited: the selected
// clips get one copy of it (its bindings + playbackSpeed), and the inverse check points them back at the original.
// optional ParentNames pick only the same-keyed clips whose parent selectors (CMSG / manual selector generators
// listing the clip) carry exactly these names, and ExpectedSelectedCount says how many that is; several targets may then share
// a key with different parent sets, so same-named clips with different bindings (or some outside the selection) can be bound
// one group at a time.
internal sealed record ClipSpeedBindingTarget(string ClipName, string AnimationName, int ExpectedClipCount,
    List<List<string>> ExpectedBindings)
{
    public List<string>? ParentNames { get; init; }
    public int? ExpectedSelectedCount { get; init; }
}
internal sealed record ClipSpeedBindingPolicy(string Schema, string ExpectedTargetSha256, string ExpectedRegistrySha256,
    string Variable, List<ClipSpeedBindingTarget> Clips);

internal static partial class Program
{
    private const string SpeedMember = "playbackSpeed";

    private static List<List<string>> BindingList(hkbVariableBindingSet? set, GraphView g) =>
        set == null ? new() : set.m_bindings.Select(b => new List<string> { b.m_memberPath ?? "",
            b.m_bindingType == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE
                && b.m_variableIndex >= 0 && b.m_variableIndex < g.Strings.m_variableNames.Count
                ? g.Strings.m_variableNames[b.m_variableIndex] ?? "" : "#" + b.m_bindingType + ":" + b.m_variableIndex }).ToList();

    private static bool SameBindings(List<List<string>> a, List<List<string>> b) =>
        a.Count == b.Count && a.Zip(b).All(p => p.First.SequenceEqual(p.Second));

    private static (string Type, string Name) NodeKey(hkbNode n) => (n.GetType().Name, n.m_name ?? "");

    private static hkbClipGenerator[] SelectClips(GraphView g, ClipSpeedBindingTarget t) =>
        g.Objects.OfType<hkbClipGenerator>().Where(x => x.m_name == t.ClipName && x.m_animationName == t.AnimationName).ToArray();

    private static string ParentKey(IEnumerable<string> names) =>
        string.Join("", names.Distinct().OrderBy(x => x, StringComparer.Ordinal));

    private static Dictionary<hkbGenerator, string> ParentKeys(GraphView g)
    {
        var map = new Dictionary<hkbGenerator, List<string>>(ReferenceEqualityComparer.Instance);
        void add(string? parent, IEnumerable<hkbGenerator?> children)
        {
            foreach (var c in children)
                if (c != null) { if (!map.TryGetValue(c, out var l)) map[c] = l = new(); l.Add(parent ?? ""); }
        }
        foreach (var o in g.Objects)
            if (o is CustomManualSelectorGenerator cm) add(cm.m_name, cm.m_generators);
            else if (o is hkbManualSelectorGenerator ms) add(ms.m_name, ms.m_generators);
        var keys = new Dictionary<hkbGenerator, string>(ReferenceEqualityComparer.Instance);
        foreach (var (k, v) in map) keys[k] = ParentKey(v);
        return keys;
    }

    // the targeted clips of one selector with their ordinal among the same-keyed clips in file order (the anchor identity)
    private static (hkbClipGenerator Clip, int Ordinal)[] TargetClips(GraphView g, ClipSpeedBindingTarget t, Dictionary<hkbGenerator, string> parents)
    {
        var clips = SelectClips(g, t);
        if (t.ExpectedClipCount < 1 || clips.Length != t.ExpectedClipCount) throw new InvalidDataException("Clip count mismatch: " + t.ClipName);
        var all = clips.Select((c, i) => (c, i));
        if (t.ParentNames == null) return all.ToArray();
        string want = ParentKey(t.ParentNames);
        var picked = all.Where(x => parents.TryGetValue(x.c, out var k) && k == want).ToArray();
        if (picked.Length != t.ExpectedSelectedCount) throw new InvalidDataException("Selected count mismatch: " + t.ClipName + " " + picked.Length);
        return picked;
    }

    private static int BindClipSpeeds(string registryPath, string inputPath, string policyPath, string outputPath, string reportPath)
    {
        string registryFile = FullFile(registryPath, "Registry"), input = FullFile(inputPath, "Input");
        string output = Path.GetFullPath(outputPath), report = Path.GetFullPath(reportPath);
        if (new[] { input, output, report }.Distinct(StringComparer.OrdinalIgnoreCase).Count() != 3 || File.Exists(output))
            throw new InvalidDataException("Distinct paths and new output required.");
        var p = JsonSerializer.Deserialize<ClipSpeedBindingPolicy>(File.ReadAllText(FullFile(policyPath, "Policy")),
            new JsonSerializerOptions { PropertyNameCaseInsensitive = true }) ?? throw new InvalidDataException("Empty policy.");
        if (p.Schema != "EldenNR.HavokExactCmsgRouteTool.ClipSpeedBindingPolicy.v1" || p.Clips.Count == 0)
            throw new InvalidDataException("Invalid schema.");
        foreach (var key in p.Clips.GroupBy(x => (x.ClipName, x.AnimationName)))
        {
            var ts = key.ToArray();
            if (ts.Any(x => (x.ParentNames == null) != (x.ExpectedSelectedCount == null) || x.ParentNames is { Count: 0 }))
                throw new InvalidDataException("ParentNames needs ExpectedSelectedCount: " + key.Key.ClipName);
            if (ts.Length > 1 && (ts.Any(x => x.ParentNames == null)
                || ts.Select(x => ParentKey(x.ParentNames!)).Distinct().Count() != ts.Length))
                throw new InvalidDataException("Repeated selector: " + key.Key.ClipName);
        }
        RequireHash(Sha256File(input), p.ExpectedTargetSha256, "Input");
        RequireHash(Sha256File(registryFile), p.ExpectedRegistrySha256, "Registry");
        var registry = HavokTypeRegistry.Load(registryFile);
        var graph = LoadGraph(registry, input, "Target");

        var names = graph.Strings.m_variableNames;
        int[] hits = Enumerable.Range(0, names.Count).Where(i => names[i] == p.Variable).ToArray();
        if (hits.Length != 1) throw new InvalidDataException("Variable not unique: " + p.Variable);
        int vi = hits[0];
        var data = graph.Graph.m_data ?? throw new InvalidDataException("Graph has no data.");
        if (vi >= data.m_variableInfos.Count || data.m_variableInfos[vi].m_type != hkbVariableInfo.VariableType.VARIABLE_TYPE_REAL)
            throw new InvalidDataException("Variable is not REAL: " + p.Variable);
        var init = data.m_variableInitialValues ?? throw new InvalidDataException("No initial values.");
        if (vi >= init.m_wordVariableValues.Count || init.m_wordVariableValues[vi].m_value != BitConverter.SingleToInt32Bits(1f))
            throw new InvalidDataException("Variable initial value is not 1.0: " + p.Variable);

        // who references each binding set
        var users = new Dictionary<hkbVariableBindingSet, List<hkbBindable>>(ReferenceEqualityComparer.Instance);
        foreach (var b in graph.Objects.OfType<hkbBindable>())
            if (b.m_variableBindingSet is { } s) { if (!users.TryGetValue(s, out var l)) users[s] = l = new(); l.Add(b); }

        var targets = new HashSet<hkbClipGenerator>(ReferenceEqualityComparer.Instance);
        var ordinalOf = new Dictionary<hkbClipGenerator, int>(ReferenceEqualityComparer.Instance);
        var parentKeys = ParentKeys(graph);
        foreach (var t in p.Clips)
        {
            if (t.ExpectedBindings.Any(b => b.Count != 2 || b[0] == SpeedMember)) throw new InvalidDataException("Bad expected bindings: " + t.ClipName);
            foreach (var (c, ord) in TargetClips(graph, t, parentKeys))
            {
                ordinalOf[c] = ord;
                if (!SameBindings(BindingList(c.m_variableBindingSet, graph), t.ExpectedBindings))
                    throw new InvalidDataException("Binding preimage mismatch: " + t.ClipName + " " + JsonSerializer.Serialize(BindingList(c.m_variableBindingSet, graph)));
                targets.Add(c);
            }
        }
        var editedSets = new HashSet<hkbVariableBindingSet>(ReferenceEqualityComparer.Instance);
        var copies = new Dictionary<hkbVariableBindingSet, hkbVariableBindingSet>(ReferenceEqualityComparer.Instance);
        // target -> unselected node sharing its original set, as (type, name, ordinal among same-keyed nodes in file order); the added
        // binding sets reference no nodes, so the node order survives the rewrite (the complete inverse compare proves it)
        var anchors = new Dictionary<hkbClipGenerator, ((string Type, string Name) Key, int Ordinal)>(ReferenceEqualityComparer.Instance);
        var nodeOrdinal = graph.Objects.OfType<hkbNode>().GroupBy(NodeKey).SelectMany(x => x.Select((n, i) => (n, i)))
            .ToDictionary(x => x.n, x => x.i, ReferenceEqualityComparer.Instance);
        int created = 0;
        // clips that had no binding set at all (an existing empty set is edited like any other, not recreated)
        var createdFor = new HashSet<(string, string, int)>();
        foreach (var c in targets)
        {
            var binding = new hkbVariableBindingSet.Binding { m_memberPath = SpeedMember, m_variableIndex = vi, m_bitIndex = -1,
                m_bindingType = hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE };
            if (c.m_variableBindingSet is null)
            {
                c.m_variableBindingSet = new hkbVariableBindingSet { m_indexOfBindingToEnable = -1, m_bindings = { binding } };
                createdFor.Add((c.m_name ?? "", c.m_animationName ?? "", ordinalOf[c]));
                created++;
                continue;
            }
            var set = c.m_variableBindingSet;
            if (copies.TryGetValue(set, out var made)) { anchors[c] = anchors.First(a => ReferenceEquals(a.Key.m_variableBindingSet, made)).Value; c.m_variableBindingSet = made; continue; }
            if (editedSets.Contains(set)) continue;
            var outside = users[set].Where(u => u is not hkbClipGenerator g || !targets.Contains(g)).ToArray();
            if (outside.Length > 0)
            {
                var anchor = outside.OfType<hkbNode>().FirstOrDefault()
                    ?? throw new InvalidDataException("Shared binding set of " + c.m_name + " has no unselected node to restore it by.");
                var copy = new hkbVariableBindingSet { m_indexOfBindingToEnable = set.m_indexOfBindingToEnable };
                foreach (var b in set.m_bindings)
                    copy.m_bindings.Add(new hkbVariableBindingSet.Binding { m_memberPath = b.m_memberPath, m_variableIndex = b.m_variableIndex,
                        m_bitIndex = b.m_bitIndex, m_bindingType = b.m_bindingType });
                copy.m_bindings.Add(binding);
                copies[set] = copy;
                c.m_variableBindingSet = copy;
                anchors[c] = (NodeKey(anchor), (int)nodeOrdinal[anchor]!);
                continue;
            }
            set.m_bindings.Add(binding);
            editedSets.Add(set);
        }

        Directory.CreateDirectory(Path.GetDirectoryName(output)!); Directory.CreateDirectory(Path.GetDirectoryName(report)!);
        string temp = output + ".bind-tmp", inverse = output + ".inverse-tmp", comparison = report + ".complete-graph.json";
        if (File.Exists(temp) || File.Exists(inverse)) throw new InvalidDataException("Temporary path occupied.");
        try
        {
            using (var stream = File.Create(temp)) new HavokBinarySerializer(registry).Write(graph.Root, stream);
            var back = LoadGraph(registry, temp, "Readback");
            var backSets = new HashSet<hkbVariableBindingSet>(ReferenceEqualityComparer.Instance);
            var anchorByKey = new Dictionary<(string, string, int), ((string Type, string Name) Key, int Ordinal)>();
            foreach (var (c, an) in anchors)
                anchorByKey[(c.m_name ?? "", c.m_animationName ?? "", ordinalOf[c])] = an;
            int clipCount = 0;
            var backParents = ParentKeys(back);
            foreach (var t in p.Clips)
            {
                var want = t.ExpectedBindings.Append(new List<string> { SpeedMember, p.Variable }).ToList();
                foreach (var (c, ord) in TargetClips(back, t, backParents))
                {
                    if (!SameBindings(BindingList(c.m_variableBindingSet, back), want)) throw new InvalidDataException("Binding readback failed: " + t.ClipName);
                    clipCount++;
                    if (createdFor.Contains((c.m_name ?? "", c.m_animationName ?? "", ord))) c.m_variableBindingSet = null;   // inverse: the set was created for it
                    else if (anchorByKey.TryGetValue((c.m_name ?? "", c.m_animationName ?? "", ord), out var an))
                        c.m_variableBindingSet = back.Objects.OfType<hkbNode>().Where(x => NodeKey(x) == an.Key).ElementAt(an.Ordinal).m_variableBindingSet;
                    else backSets.Add(c.m_variableBindingSet!);
                }
            }
            if (clipCount != targets.Count) throw new InvalidDataException("Readback clip count differs.");
            foreach (var s in backSets) s.m_bindings.RemoveAt(s.m_bindings.Count - 1);
            using (var stream = File.Create(inverse)) new HavokBinarySerializer(registry).Write(back.Root, stream);
            CompareComplete(registryFile, input, inverse, comparison);
            using var check = JsonDocument.Parse(File.ReadAllText(comparison));
            if (!check.RootElement.GetProperty("equal").GetBoolean()) throw new InvalidDataException("Inverse complete typed graph differs.");
            RequireHash(Sha256File(input), p.ExpectedTargetSha256, "Protected input");
            File.Move(temp, output);
            File.WriteAllText(report, JsonSerializer.Serialize(new { schema = "EldenNR.HavokExactCmsgRouteTool.ClipSpeedBindingReport.v1", status = "PASS",
                input, output, outputSha256 = Sha256File(output), variable = p.Variable, variableIndex = vi, clipObjects = targets.Count,
                newBindingSets = created, editedBindingSets = editedSets.Count, copiedSharedSets = copies.Count, clips = p.Clips, completeTypedInverseVerified = true,
                comparisonReport = comparison }, new JsonSerializerOptions { WriteIndented = true }));
            Console.WriteLine("ClipSpeedBinding|PASS|Clips=" + targets.Count + "|NewSets=" + created + "|EditedSets=" + editedSets.Count + "|CopiedSharedSets=" + copies.Count);
            return 0;
        }
        finally { if (File.Exists(temp)) File.Delete(temp); if (File.Exists(inverse)) File.Delete(inverse); }
    }
}
