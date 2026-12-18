using HKLib.hk2018;

namespace EldenNR.HavokExactCmsgRouteTool;

internal static partial class Program
{
    private sealed record BindingConsumer(string Owner, string Core, int Index,
        string ClipFingerprint, object Binding);

    // Equal clip values do not identify their source alias. Require one stable
    // CMSG owner/core/ordered slot on both sides, and the complete clip preimage.
    private static object[] ResolveConsumerAnchors(IEnumerable<BindingConsumer> source,
        IEnumerable<BindingConsumer> target, object sourceBinding)
    {
        var left = source.Where(x => ReferenceEquals(x.Binding, sourceBinding))
            .GroupBy(x => (x.Owner, x.Core, x.Index)).ToDictionary(x => x.Key, x => x.ToArray());
        var right = target.GroupBy(x => (x.Owner, x.Core, x.Index))
            .ToDictionary(x => x.Key, x => x.ToArray());
        var resolved = new List<object>();
        foreach (var entry in left)
        {
            if (entry.Value.Length != 1 || !right.TryGetValue(entry.Key, out var matches)
                || matches.Length != 1) continue;
            if (entry.Value[0].ClipFingerprint != matches[0].ClipFingerprint) continue;
            resolved.Add(matches[0].Binding);
        }
        return resolved.Distinct(ReferenceEqualityComparer.Instance).ToArray();
    }

    private static IEnumerable<BindingConsumer> BindingConsumers(GraphView graph,
        HashSet<object> selectedBindings)
    {
        foreach (var node in graph.Objects.OfType<CustomManualSelectorGenerator>())
        {
            string? core = null;
            for (int index = 0; index < node.m_generators.Count; index++)
            {
                if (node.m_generators[index] is not hkbClipGenerator clip
                    || clip.m_variableBindingSet is null
                    || !selectedBindings.Contains(clip.m_variableBindingSet)) continue;
                core ??= CmsgCoreFingerprint(node);
                yield return new BindingConsumer(node.m_name ?? string.Empty, core, index,
                    ChildSemanticFingerprint(graph, clip), clip.m_variableBindingSet);
            }
        }
    }

    private static hkbVariableBindingSet[] ResolveOwnedBindingAnchors(GraphView sourceGraph,
        GraphView targetGraph, hkbVariableBindingSet source, hkbVariableBindingSet[] candidates)
    {
        var sourceBindings = new HashSet<object>(ReferenceEqualityComparer.Instance) { source };
        var targetBindings = new HashSet<object>(candidates, ReferenceEqualityComparer.Instance);
        return ResolveConsumerAnchors(BindingConsumers(sourceGraph, sourceBindings),
            BindingConsumers(targetGraph, targetBindings), source)
            .Cast<hkbVariableBindingSet>().ToArray();
    }

    private static int BindingConsumerSelfTest()
    {
        object source = new(), other = new(), a = new(), b = new(); int checks = 0;
        BindingConsumer C(string owner, string core, int index, string fp, object binding)
            => new(owner, core, index, fp, binding);
        void Check(bool condition) { if (!condition) throw new InvalidDataException("Binding consumer self-test " + checks); checks++; }
        var left = new[] { C("A", "core1", 0, "clip", source) };
        var result = ResolveConsumerAnchors(left, new[] { C("A", "core1", 0, "clip", a), C("B", "core2", 0, "clip", b) }, source);
        Check(result.Length == 1 && ReferenceEquals(result[0], a));
        result = ResolveConsumerAnchors(new[] { left[0], C("B", "core2", 0, "clip", source) },
            new[] { C("A", "core1", 0, "clip", a), C("B", "core2", 0, "clip", b) }, source);
        Check(result.Length == 2); // Two genuine aliases remain ambiguous.
        Check(ResolveConsumerAnchors(left, new[] { C("A", "changed", 0, "clip", a) }, source).Length == 0);
        Check(ResolveConsumerAnchors(left, new[] { C("A", "core1", 1, "clip", a) }, source).Length == 0);
        Check(ResolveConsumerAnchors(left, new[] { C("A", "core1", 0, "clip", a), C("A", "core1", 0, "clip", b) }, source).Length == 0);
        Check(ResolveConsumerAnchors(left, new[] { C("A", "core1", 0, "changed", a) }, source).Length == 0);
        Check(ResolveConsumerAnchors(left, new[] { C("A", "core1", 0, "clip", a) }, other).Length == 0);
        Check(ResolveConsumerAnchors(new[] { left[0], left[0] }, new[] { C("A", "core1", 0, "clip", a) }, source).Length == 0);
        Console.WriteLine("BINDING_CONSUMER_SELF_TEST_PASS checks=" + checks); return 0;
    }
}
