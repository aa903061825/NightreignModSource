using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Collections;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

static int Usage()
{
    Console.Error.WriteLine("Usage:");
    Console.Error.WriteLine("  HavokGraphMergeTool rebind-character-entry <registry.xml> <input.hkx> <policy.json> <output.hkx> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool relocate-character-resource-entries <registry.xml> <policy.json> <fresh-output-directory> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool reencode-registry <source-registry.xml> <input.hkx> <target-registry.xml> <policy.json> <output.hkx> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool create-transition-conflict-fixture <registry.xml> <new-output-directory> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool inspect-transition-target <registry.xml> <input.hkx> <machine> <state> <transition-index> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool transition-target <registry.xml> <input.hkx> <policy.json> <output.hkx> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool create-exact-ambiguity-fixture <registry.xml> <new-output-directory> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool audit <registry.xml> <base.hkx> <mod.hkx> <current.hkx> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool audit-cmsg-occurrences <registry.xml> <graph.hkx> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool append-blender-children <registry.xml> <target.hkx> <source.hkx> <policy.json> <output.hkx> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool threeway-cmsg-clip-union <registry.xml> <base.hkx> <target.hkx> <source.hkx> <policy.json> <output.hkx> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool threeway-primary-behavior-union <registry.xml> <base.hkx> <primary.hkx> <extension.hkx> <policy.json> <output.hkx> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool selective-state-cmsg-union <registry.xml> <base.hkx> <primary.hkx> <source.hkx> <policy.json> <output.hkx> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool audit-cross-registry-selection <source-registry.xml> <source.hkx> <target-registry.xml> <target.hkx> <selection.json> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool cross-registry-selected-state-union <source-registry.xml> <source.hkx> <target-registry.xml> <target.hkx> <policy.json> <output.hkx> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool extend-existing-state-selector <registry.xml> <input.hkx> <policy.json> <output.hkx> <report.json>");
    Console.Error.WriteLine("  HavokGraphMergeTool clone-wildcard-event <registry.xml> <input.hkx> <policy.json> <output.hkx> <report.json>");
    return 2;
}

static string Sha256File(string path)
{
    using FileStream stream = File.OpenRead(path);
    return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
}

static string Sha256Text(string value) =>
    Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(value))).ToLowerInvariant();

static string FullFile(string path, string label)
{
    string full = Path.GetFullPath(path);
    if (!File.Exists(full)) throw new FileNotFoundException(label + " does not exist: " + full);
    return full;
}

static string GeneratorIdentity(hkbGenerator? generator)
{
    if (generator is null) return "<null>";
    string name = generator.m_name ?? string.Empty;
    return generator switch
    {
        hkbClipGenerator clip => string.Join("|",
            generator.GetType().Name, name, clip.m_animationName,
            BitConverter.SingleToInt32Bits(clip.m_playbackSpeed), (int)clip.m_mode, clip.m_flags),
        CustomManualSelectorGenerator selector => string.Join("|",
            generator.GetType().Name, name, (int)selector.m_offsetType, selector.m_animId,
            (int)selector.m_animeEndEventType, selector.m_enableScript, selector.m_enableTae),
        hkbManualSelectorGenerator manual => string.Join("|",
            generator.GetType().Name, name, manual.m_selectedGeneratorIndex,
            manual.m_selectedIndexCanChangeAfterActivate, manual.m_endOfClipEventId),
        hkbStateMachine machine => string.Join("|",
            generator.GetType().Name, name, machine.m_startStateId,
            (int)machine.m_startStateMode, (int)machine.m_selfTransitionMode),
        _ => string.Join("|", generator.GetType().Name, name, generator.m_userData)
    };
}

static string ConditionIdentity(hkbCondition? condition) =>
    condition is null ? "<null>" : condition.GetType().Name;

static string EffectIdentity(hkbTransitionEffect? effect) =>
    effect is null ? "<null>" : string.Join("|", effect.GetType().Name, effect.m_name, effect.m_userData);

static object TransitionSnapshot(hkbStateMachine.TransitionInfo transition) => new
{
    transition.m_eventId,
    transition.m_toStateId,
    transition.m_fromNestedStateId,
    transition.m_toNestedStateId,
    transition.m_priority,
    Flags = (int)transition.m_flags,
    Trigger = new
    {
        transition.m_triggerInterval.m_enterEventId,
        transition.m_triggerInterval.m_exitEventId,
        EnterTimeBits = BitConverter.SingleToInt32Bits(transition.m_triggerInterval.m_enterTime),
        ExitTimeBits = BitConverter.SingleToInt32Bits(transition.m_triggerInterval.m_exitTime)
    },
    Initiate = new
    {
        transition.m_initiateInterval.m_enterEventId,
        transition.m_initiateInterval.m_exitEventId,
        EnterTimeBits = BitConverter.SingleToInt32Bits(transition.m_initiateInterval.m_enterTime),
        ExitTimeBits = BitConverter.SingleToInt32Bits(transition.m_initiateInterval.m_exitTime)
    },
    Condition = ConditionIdentity(transition.m_condition),
    Effect = EffectIdentity(transition.m_transition)
};

static object StateMachineSnapshot(hkbStateMachine machine) => new
{
    machine.m_name,
    machine.m_userData,
    machine.m_startStateId,
    machine.m_returnToPreviousStateEventId,
    machine.m_randomTransitionEventId,
    machine.m_transitionToNextHigherStateEventId,
    machine.m_transitionToNextLowerStateEventId,
    machine.m_syncVariableIndex,
    machine.m_wrapAroundStateId,
    machine.m_maxSimultaneousTransitions,
    StartStateMode = (int)machine.m_startStateMode,
    SelfTransitionMode = (int)machine.m_selfTransitionMode,
    States = machine.m_states.Select((state, index) => state is null
        ? (object)new { Index = index, Null = true }
        : new
        {
            Index = index,
            state.m_name,
            state.m_stateId,
            ProbabilityBits = BitConverter.SingleToInt32Bits(state.m_probability),
            state.m_enable,
            Generator = GeneratorIdentity(state.m_generator),
            Transitions = state.m_transitions?.m_transitions.Select(TransitionSnapshot).ToArray() ?? []
        }).ToArray(),
    WildcardTransitions = machine.m_wildcardTransitions?.m_transitions.Select(TransitionSnapshot).ToArray() ?? []
};

static object StateMachineCoreSnapshot(hkbStateMachine machine) => new
{
    machine.m_name,
    machine.m_userData,
    VariableBindingSet = machine.m_variableBindingSet?.GetType().Name,
    EventToSend = new
    {
        machine.m_eventToSendWhenStateOrTransitionChanges.m_id,
        Payload = machine.m_eventToSendWhenStateOrTransitionChanges.m_payload?.GetType().Name
    },
    StartStateIdSelector = machine.m_startStateIdSelector?.GetType().Name,
    machine.m_startStateId,
    machine.m_returnToPreviousStateEventId,
    machine.m_randomTransitionEventId,
    machine.m_transitionToNextHigherStateEventId,
    machine.m_transitionToNextLowerStateEventId,
    machine.m_syncVariableIndex,
    machine.m_wrapAroundStateId,
    machine.m_maxSimultaneousTransitions,
    StartStateMode = (int)machine.m_startStateMode,
    SelfTransitionMode = (int)machine.m_selfTransitionMode
};

static object StateInfoSnapshot(hkbStateMachine.StateInfo state) => new
{
    VariableBindingSet = state.m_variableBindingSet?.GetType().Name,
    Listeners = state.m_listeners.Select(value => value?.GetType().Name ?? "<null>").ToArray(),
    EnterNotifyEvents = state.m_enterNotifyEvents?.m_events.Select(value => new
    {
        value.m_id,
        Payload = value.m_payload?.GetType().Name
    }).ToArray() ?? [],
    ExitNotifyEvents = state.m_exitNotifyEvents?.m_events.Select(value => new
    {
        value.m_id,
        Payload = value.m_payload?.GetType().Name
    }).ToArray() ?? [],
    Transitions = state.m_transitions?.m_transitions.Select(TransitionSnapshot).ToArray() ?? [],
    Generator = GeneratorIdentity(state.m_generator),
    state.m_name,
    state.m_stateId,
    ProbabilityBits = BitConverter.SingleToInt32Bits(state.m_probability),
    state.m_enable
};

static object CmsgSnapshot(CustomManualSelectorGenerator node) => new
{
    node.m_name,
    node.m_userData,
    OffsetType = (int)node.m_offsetType,
    node.m_animId,
    AnimeEndEventType = (int)node.m_animeEndEventType,
    node.m_enableScript,
    node.m_enableTae,
    ChangeType = (int)node.m_changeTypeOfSelectedIndexAfterActivate,
    TransitionEffect = EffectIdentity(node.m_generatorChangedTransitionEffect),
    node.m_checkAnimEndSlotNo,
    ReplanningAI = (int)node.m_replanningAI,
    RideSync = (int)node.m_rideSync,
    node.m_isBasePoseAnim,
    Children = node.m_generators.Select(GeneratorIdentity).ToArray()
};

static object CmsgCoreSnapshot(CustomManualSelectorGenerator node) => new
{
    node.m_name,
    node.m_userData,
    VariableBindingSet = node.m_variableBindingSet?.GetType().Name,
    OffsetType = (int)node.m_offsetType,
    node.m_animId,
    AnimeEndEventType = (int)node.m_animeEndEventType,
    node.m_enableScript,
    node.m_enableTae,
    ChangeType = (int)node.m_changeTypeOfSelectedIndexAfterActivate,
    TransitionEffect = EffectIdentity(node.m_generatorChangedTransitionEffect),
    node.m_checkAnimEndSlotNo,
    ReplanningAI = (int)node.m_replanningAI,
    RideSync = (int)node.m_rideSync,
    node.m_isBasePoseAnim
};

static object ManualSelectorCoreSnapshot(hkbManualSelectorGenerator node) => new
{
    node.m_name,
    node.m_userData,
    VariableBindingSet = node.m_variableBindingSet?.GetType().Name,
    node.m_selectedGeneratorIndex,
    IndexSelector = node.m_indexSelector?.GetType().Name,
    node.m_selectedIndexCanChangeAfterActivate,
    TransitionEffect = EffectIdentity(node.m_generatorChangedTransitionEffect),
    SentOnClipEnd = new
    {
        node.m_sentOnClipEnd.m_id,
        Payload = node.m_sentOnClipEnd.m_payload?.GetType().Name
    },
    PreDelete = node.m_generatorPreDeleteIndex.ToArray(),
    node.m_endOfClipEventId
};

static object ManualSelectorSnapshot(hkbManualSelectorGenerator node) => new
{
    Core = ManualSelectorCoreSnapshot(node),
    Children = node.m_generators.Select(GeneratorIdentity).ToArray()
};

static object ClipSnapshot(hkbClipGenerator clip) => new
{
    clip.m_name,
    clip.m_userData,
    clip.m_animationName,
    clip.m_userPartitionMask,
    CropStartBits = BitConverter.SingleToInt32Bits(clip.m_cropStartAmountLocalTime),
    CropEndBits = BitConverter.SingleToInt32Bits(clip.m_cropEndAmountLocalTime),
    StartTimeBits = BitConverter.SingleToInt32Bits(clip.m_startTime),
    PlaybackSpeedBits = BitConverter.SingleToInt32Bits(clip.m_playbackSpeed),
    EnforcedDurationBits = BitConverter.SingleToInt32Bits(clip.m_enforcedDuration),
    UserControlledTimeFractionBits = BitConverter.SingleToInt32Bits(clip.m_userControlledTimeFraction),
    Mode = (int)clip.m_mode,
    clip.m_flags,
    clip.m_animationInternalId,
    VariableBindingSet = clip.m_variableBindingSet?.GetType().Name,
    Triggers = clip.m_triggers?.GetType().Name
};

static object BlenderChildSnapshot(hkbBlenderGeneratorChild? child) => child is null
    ? new { Null = true }
    : new
    {
        Null = false,
        WeightBits = BitConverter.SingleToInt32Bits(child.m_weight),
        WorldFromModelWeightBits = BitConverter.SingleToInt32Bits(child.m_worldFromModelWeight),
        VariableBindingSet = child.m_variableBindingSet?.GetType().Name,
        BoneWeights = child.m_boneWeights?.GetType().Name,
        Generator = GeneratorIdentity(child.m_generator)
    };

static string Fingerprint(object value) => Sha256Text(JsonSerializer.Serialize(value));

static bool IsSubsequence(IReadOnlyList<string> left, IReadOnlyList<string> right)
{
    int index = 0;
    foreach (string value in right)
        if (index < left.Count && string.Equals(left[index], value, StringComparison.Ordinal))
            index++;
    return index == left.Count;
}

static int[] InsertedIndexes(IReadOnlyList<string> baseline, IReadOnlyList<string> side)
{
    var result = new List<int>();
    int baselineIndex = 0;
    for (int sideIndex = 0; sideIndex < side.Count; sideIndex++)
    {
        if (baselineIndex < baseline.Count
            && string.Equals(baseline[baselineIndex], side[sideIndex], StringComparison.Ordinal))
        {
            baselineIndex++;
        }
        else
        {
            result.Add(sideIndex);
        }
    }
    if (baselineIndex != baseline.Count)
        throw new InvalidDataException("Baseline sequence is not a subsequence of the side sequence.");
    return result.ToArray();
}

static object[] InsertedValues(IReadOnlyList<string> baseline, IReadOnlyList<string> side)
{
    var result = new List<object>();
    int baselineIndex = 0;
    for (int sideIndex = 0; sideIndex < side.Count; sideIndex++)
    {
        if (baselineIndex < baseline.Count
            && string.Equals(baseline[baselineIndex], side[sideIndex], StringComparison.Ordinal))
        {
            baselineIndex++;
        }
        else
        {
            result.Add(new { Index = sideIndex, Value = side[sideIndex] });
        }
    }
    return result.ToArray();
}

static Dictionary<string, T> UniqueNamed<T>(
    IEnumerable<T> values,
    Func<T, string?> name,
    out object[] duplicates) where T : class
{
    var groups = values
        .Where(value => !string.IsNullOrEmpty(name(value)))
        .GroupBy(value => name(value)!, StringComparer.Ordinal)
        .ToList();
    duplicates = groups
        .Where(group => group.Count() > 1)
        .Select(group => (object)new { Name = group.Key, Count = group.Count() })
        .OrderBy(value => JsonSerializer.Serialize(value), StringComparer.Ordinal)
        .ToArray();
    return groups
        .Where(group => group.Count() == 1)
        .ToDictionary(group => group.Key, group => group.Single(), StringComparer.Ordinal);
}

static GraphView LoadGraph(HavokTypeRegistry registry, string path, string label)
{
    string full = FullFile(path, label);
    HavokBinarySerializer serializer = new(registry);
    IReadOnlyList<IHavokObject> objects = serializer.ReadAllObjects(full).ToList();
    hkbBehaviorGraph graph = objects.OfType<hkbBehaviorGraph>().Single();
    IHavokObject? container = objects.OfType<hkRootLevelContainer>().SingleOrDefault();
    IHavokObject root = container ?? graph;
    hkbBehaviorGraphStringData strings = graph.m_data?.m_stringData
        ?? throw new InvalidDataException(label + " behavior graph has no string data.");
    return new GraphView(full, Sha256File(full), objects, root, graph, strings);
}

static object StringTable(
    string label,
    IReadOnlyList<string?> baseValues,
    IReadOnlyList<string?> modValues,
    IReadOnlyList<string?> currentValues)
{
    string[] b = baseValues.Select(value => value ?? "<null>").ToArray();
    string[] m = modValues.Select(value => value ?? "<null>").ToArray();
    string[] c = currentValues.Select(value => value ?? "<null>").ToArray();
    var baseSet = b.ToHashSet(StringComparer.Ordinal);
    var modSet = m.ToHashSet(StringComparer.Ordinal);
    var currentSet = c.ToHashSet(StringComparer.Ordinal);
    return new
    {
        Label = label,
        BaseCount = b.Length,
        ModCount = m.Length,
        CurrentCount = c.Length,
        ModPreservesBasePrefix = m.Take(b.Length).SequenceEqual(b),
        CurrentPreservesBasePrefix = c.Take(b.Length).SequenceEqual(b),
        ModAdded = m.Select((value, index) => new { value, index }).Where(item => !baseSet.Contains(item.value)).ToArray(),
        CurrentAdded = c.Select((value, index) => new { value, index }).Where(item => !baseSet.Contains(item.value)).ToArray(),
        ModMissingBase = b.Where(value => !modSet.Contains(value)).ToArray(),
        CurrentMissingBase = b.Where(value => !currentSet.Contains(value)).ToArray()
    };
}

static object[] CmsgThreeWay(GraphView baseGraph, GraphView modGraph, GraphView currentGraph, out object duplicates)
{
    Dictionary<string, CustomManualSelectorGenerator> b = UniqueNamed(
        baseGraph.Objects.OfType<CustomManualSelectorGenerator>(), node => node.m_name, out object[] bd);
    Dictionary<string, CustomManualSelectorGenerator> m = UniqueNamed(
        modGraph.Objects.OfType<CustomManualSelectorGenerator>(), node => node.m_name, out object[] md);
    Dictionary<string, CustomManualSelectorGenerator> c = UniqueNamed(
        currentGraph.Objects.OfType<CustomManualSelectorGenerator>(), node => node.m_name, out object[] cd);
    duplicates = new { Base = bd, Mod = md, Current = cd };
    var result = new List<object>();
    IEnumerable<string> names = b.Keys.Union(m.Keys, StringComparer.Ordinal)
        .Union(c.Keys, StringComparer.Ordinal).Order(StringComparer.Ordinal);
    foreach (string name in names)
    {
        b.TryGetValue(name, out CustomManualSelectorGenerator? bn);
        m.TryGetValue(name, out CustomManualSelectorGenerator? mn);
        c.TryGetValue(name, out CustomManualSelectorGenerator? cn);
        object? bs = bn is null ? null : CmsgSnapshot(bn);
        object? ms = mn is null ? null : CmsgSnapshot(mn);
        object? cs = cn is null ? null : CmsgSnapshot(cn);
        string? bf = bs is null ? null : Fingerprint(bs);
        string? mf = ms is null ? null : Fingerprint(ms);
        string? cf = cs is null ? null : Fingerprint(cs);
        if (mf == bf && cf == bf) continue;
        string[] bChildren = bn?.m_generators.Select(GeneratorIdentity).ToArray() ?? [];
        string[] mChildren = mn?.m_generators.Select(GeneratorIdentity).ToArray() ?? [];
        string[] cChildren = cn?.m_generators.Select(GeneratorIdentity).ToArray() ?? [];
        result.Add(new
        {
            Name = name,
            BaseFingerprint = bf,
            ModFingerprint = mf,
            CurrentFingerprint = cf,
            ModEqualsBase = mf == bf,
            CurrentEqualsBase = cf == bf,
            ModEqualsCurrent = mf == cf,
            ModPreservesBaseChildSequence = IsSubsequence(bChildren, mChildren),
            CurrentPreservesBaseChildSequence = IsSubsequence(bChildren, cChildren),
            ModInsertedChildren = IsSubsequence(bChildren, mChildren) ? InsertedValues(bChildren, mChildren) : [],
            CurrentInsertedChildren = IsSubsequence(bChildren, cChildren) ? InsertedValues(bChildren, cChildren) : [],
            Base = bs,
            Mod = ms,
            Current = cs
        });
    }
    return result.ToArray();
}

static object[] StateMachineThreeWay(GraphView baseGraph, GraphView modGraph, GraphView currentGraph, out object duplicates)
{
    Dictionary<string, hkbStateMachine> b = UniqueNamed(
        baseGraph.Objects.OfType<hkbStateMachine>(), node => node.m_name, out object[] bd);
    Dictionary<string, hkbStateMachine> m = UniqueNamed(
        modGraph.Objects.OfType<hkbStateMachine>(), node => node.m_name, out object[] md);
    Dictionary<string, hkbStateMachine> c = UniqueNamed(
        currentGraph.Objects.OfType<hkbStateMachine>(), node => node.m_name, out object[] cd);
    duplicates = new { Base = bd, Mod = md, Current = cd };
    var result = new List<object>();
    IEnumerable<string> names = b.Keys.Union(m.Keys, StringComparer.Ordinal)
        .Union(c.Keys, StringComparer.Ordinal).Order(StringComparer.Ordinal);
    foreach (string name in names)
    {
        b.TryGetValue(name, out hkbStateMachine? bn);
        m.TryGetValue(name, out hkbStateMachine? mn);
        c.TryGetValue(name, out hkbStateMachine? cn);
        object? bs = bn is null ? null : StateMachineSnapshot(bn);
        object? ms = mn is null ? null : StateMachineSnapshot(mn);
        object? cs = cn is null ? null : StateMachineSnapshot(cn);
        string? bf = bs is null ? null : Fingerprint(bs);
        string? mf = ms is null ? null : Fingerprint(ms);
        string? cf = cs is null ? null : Fingerprint(cs);
        if (mf == bf && cf == bf) continue;
        result.Add(new
        {
            Name = name,
            BaseFingerprint = bf,
            ModFingerprint = mf,
            CurrentFingerprint = cf,
            ModEqualsBase = mf == bf,
            CurrentEqualsBase = cf == bf,
            ModEqualsCurrent = mf == cf,
            Base = bs,
            Mod = ms,
            Current = cs
        });
    }
    return result.ToArray();
}

static object GraphSummary(GraphView graph)
{
    var namedNodes = graph.Objects.OfType<hkbNode>()
        .Where(node => !string.IsNullOrEmpty(node.m_name))
        .GroupBy(node => new { Type = node.GetType().Name, Name = node.m_name! })
        .Select(group => new { group.Key.Type, group.Key.Name, Count = group.Count() })
        .OrderBy(item => item.Type, StringComparer.Ordinal)
        .ThenBy(item => item.Name, StringComparer.Ordinal)
        .ToArray();
    return new
    {
        graph.Path,
        graph.Sha256,
        Objects = graph.Objects.Count,
        TypeCounts = graph.Objects.GroupBy(value => value.GetType().FullName ?? value.GetType().Name)
            .Select(group => new { Type = group.Key, Count = group.Count() })
            .OrderBy(item => item.Type, StringComparer.Ordinal)
            .ToArray(),
        NamedNodes = namedNodes
    };
}

static Dictionary<CustomManualSelectorGenerator, List<CmsgReferenceEdge>> CmsgReferenceEdges(GraphView graph)
{
    var result = new Dictionary<CustomManualSelectorGenerator, List<CmsgReferenceEdge>>(ReferenceEqualityComparer.Instance);
    foreach (CustomManualSelectorGenerator node in graph.Objects.OfType<CustomManualSelectorGenerator>())
        result[node] = [];

    foreach (IHavokObject owner in graph.Objects)
    {
        string ownerName = owner switch
        {
            hkbNode ownerNode => ownerNode.m_name ?? string.Empty,
            hkbStateMachine.StateInfo state => (state.m_name ?? string.Empty) + "|state=" + state.m_stateId,
            _ => string.Empty
        };
        Type ownerType = owner.GetType();
        foreach (System.Reflection.FieldInfo field in ownerType.GetFields(
            System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.Public))
        {
            object? value;
            try { value = field.GetValue(owner); }
            catch { continue; }
            CollectCmsgReferences(value, field.Name, 2, owner, ownerType.Name, ownerName, result,
                new HashSet<object>(ReferenceEqualityComparer.Instance));
        }
    }
    return result;
}

static void CollectCmsgReferences(
    object? value,
    string path,
    int depth,
    IHavokObject owner,
    string ownerType,
    string ownerName,
    Dictionary<CustomManualSelectorGenerator, List<CmsgReferenceEdge>> result,
    HashSet<object> visited)
{
    if (value is null || value is string) return;
    if (value is CustomManualSelectorGenerator found)
    {
        if (!ReferenceEquals(found, owner) && result.TryGetValue(found, out List<CmsgReferenceEdge>? edges))
            edges.Add(new(ownerType, ownerName, path));
        return;
    }
    if (depth <= 0 || value is IHavokObject) return;
    Type type = value.GetType();
    if (type.IsPrimitive || type.IsEnum || type == typeof(decimal)) return;
    if (!type.IsValueType && !visited.Add(value)) return;
    if (value is System.Collections.IEnumerable values)
    {
        int index = 0;
        foreach (object? item in values)
        {
            CollectCmsgReferences(item, path + "[" + index + "]", depth - 1, owner,
                ownerType, ownerName, result, visited);
            index++;
        }
        return;
    }
    foreach (System.Reflection.FieldInfo field in type.GetFields(
        System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.Public))
    {
        object? nested;
        try { nested = field.GetValue(value); }
        catch { continue; }
        CollectCmsgReferences(nested, path + "." + field.Name, depth - 1, owner,
            ownerType, ownerName, result, visited);
    }
}

static int AuditCmsgOccurrences(string registryPath, string graphPath, string reportPath)
{
    string registryFull = FullFile(registryPath, "Registry");
    HavokTypeRegistry registry = HavokTypeRegistry.Load(registryFull);
    GraphView graph = LoadGraph(registry, graphPath, "Graph");
    Dictionary<CustomManualSelectorGenerator, List<CmsgReferenceEdge>> parents = CmsgReferenceEdges(graph);
    CmsgOccurrence[] occurrences = BuildCmsgOccurrences(graph, parents);
    var byNode = new Dictionary<CustomManualSelectorGenerator, CmsgOccurrence>(ReferenceEqualityComparer.Instance);
    foreach (CmsgOccurrence occurrence in occurrences) byNode[occurrence.Node] = occurrence;
    object[] groups = graph.Objects.OfType<CustomManualSelectorGenerator>()
        .Where(node => !string.IsNullOrEmpty(node.m_name))
        .GroupBy(node => node.m_name!, StringComparer.Ordinal)
        .Where(group => group.Count() > 1)
        .OrderBy(group => group.Key, StringComparer.Ordinal)
        .Select(group => (object)new
        {
            Name = group.Key,
            Count = group.Count(),
            DistinctCoreFingerprints = group.Select(node => Fingerprint(CmsgCoreSnapshot(node))).Distinct(StringComparer.Ordinal).Count(),
            DistinctFullFingerprints = group.Select(node => Fingerprint(CmsgSnapshot(node))).Distinct(StringComparer.Ordinal).Count(),
            Occurrences = group.Select((node, occurrence) => new
            {
                Occurrence = occurrence,
                StableId = byNode[node].StableId,
                CoreFingerprint = Fingerprint(CmsgCoreSnapshot(node)),
                FullFingerprint = Fingerprint(CmsgSnapshot(node)),
                Children = node.m_generators.Select((child, index) => new
                {
                    Index = index,
                    Type = child?.GetType().Name ?? "<null>",
                    Name = child?.m_name,
                    SemanticIdentity = GeneratorSemanticIdentity(
                        child, graph, group.Key + "[" + occurrence + "]/child[" + index + "]"),
                    AnimationTableValue = child is hkbClipGenerator clip
                        ? AnimationTableValueOrMarker(graph, clip)
                        : null
                }).ToArray(),
                Parents = byNode[node].Parents
            }).ToArray()
        }).ToArray();
    string reportFull = Path.GetFullPath(reportPath);
    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
    var report = new
    {
        Schema = "EldenNR.HavokGraphMergeTool.CmsgOccurrencesAudit.v1",
        Registry = new { Path = registryFull, Sha256 = Sha256File(registryFull) },
        Graph = GraphSummary(graph),
        Occurrences = occurrences.Select(value => new
        {
            value.StableId,
            value.Name,
            value.CoreFingerprint,
            value.ChildCount,
            value.Parents
        }).ToArray(),
        DuplicateGroups = groups
    };
    File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine("HavokGraphCmsgOccurrences|DuplicateGroups=" + groups.Length + "|Report=" + reportFull);
    return 0;
}

static CmsgOccurrence[] BuildCmsgOccurrences(
    GraphView graph,
    Dictionary<CustomManualSelectorGenerator, List<CmsgReferenceEdge>>? parentMap = null)
{
    parentMap ??= CmsgReferenceEdges(graph);
    return graph.Objects.OfType<CustomManualSelectorGenerator>()
        .Select(node =>
        {
            CmsgReferenceEdge[] parents = parentMap[node]
                .Distinct()
                .OrderBy(value => value.OwnerType, StringComparer.Ordinal)
                .ThenBy(value => value.OwnerName, StringComparer.Ordinal)
                .ThenBy(value => value.Path, StringComparer.Ordinal)
                .ToArray();
            string name = node.m_name ?? string.Empty;
            string core = Fingerprint(CmsgCoreSnapshot(node));
            string stableId = Fingerprint(new
            {
                Name = name,
                CoreFingerprint = core,
                Parents = parents
            });
            return new CmsgOccurrence(stableId, name, core,
                node.m_generators.Count, parents, node);
        })
        .OrderBy(value => value.Name, StringComparer.Ordinal)
        .ThenBy(value => value.StableId, StringComparer.Ordinal)
        .ToArray();
}

static int Audit(string registryPath, string basePath, string modPath, string currentPath, string reportPath)
{
    string registryFull = FullFile(registryPath, "Registry");
    HavokTypeRegistry registry = HavokTypeRegistry.Load(registryFull);
    GraphView baseGraph = LoadGraph(registry, basePath, "Base");
    GraphView modGraph = LoadGraph(registry, modPath, "Mod");
    GraphView currentGraph = LoadGraph(registry, currentPath, "Current");
    object[] cmsg = CmsgThreeWay(baseGraph, modGraph, currentGraph, out object cmsgDuplicates);
    object[] stateMachines = StateMachineThreeWay(baseGraph, modGraph, currentGraph, out object stateDuplicates);
    object[] stringTables =
    [
        StringTable("EventNames", baseGraph.Strings.m_eventNames, modGraph.Strings.m_eventNames, currentGraph.Strings.m_eventNames),
        StringTable("AttributeNames", baseGraph.Strings.m_attributeNames, modGraph.Strings.m_attributeNames, currentGraph.Strings.m_attributeNames),
        StringTable("VariableNames", baseGraph.Strings.m_variableNames, modGraph.Strings.m_variableNames, currentGraph.Strings.m_variableNames),
        StringTable("CharacterPropertyNames", baseGraph.Strings.m_characterPropertyNames, modGraph.Strings.m_characterPropertyNames, currentGraph.Strings.m_characterPropertyNames),
        StringTable("AnimationNames", baseGraph.Strings.m_animationNames, modGraph.Strings.m_animationNames, currentGraph.Strings.m_animationNames)
    ];
    var report = new
    {
        Schema = "EldenNR.HavokGraphMergeTool.Audit.v1",
        Registry = new { Path = registryFull, Sha256 = Sha256File(registryFull) },
        Base = GraphSummary(baseGraph),
        Mod = GraphSummary(modGraph),
        Current = GraphSummary(currentGraph),
        StringTables = stringTables,
        CmsgDuplicateNames = cmsgDuplicates,
        CmsgDeltas = cmsg,
        StateMachineDuplicateNames = stateDuplicates,
        StateMachineDeltas = stateMachines
    };
    string fullReport = Path.GetFullPath(reportPath);
    Directory.CreateDirectory(Path.GetDirectoryName(fullReport)!);
    File.WriteAllText(fullReport, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine("HavokGraphAudit|CmsgDeltas=" + cmsg.Length
        + "|StateMachineDeltas=" + stateMachines.Length + "|Report=" + fullReport);
    return 0;
}

static hkbBlenderGenerator UniqueBlender(GraphView graph, string name, string label)
{
    hkbBlenderGenerator[] matches = graph.Objects.OfType<hkbBlenderGenerator>()
        .Where(node => string.Equals(node.m_name, name, StringComparison.Ordinal))
        .ToArray();
    if (matches.Length != 1)
        throw new InvalidDataException(label + " must contain exactly one hkbBlenderGenerator named '"
            + name + "', found " + matches.Length + ".");
    return matches[0];
}

static void RequireHash(string actual, string expected, string label)
{
    if (!string.Equals(actual, expected, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException(label + " SHA-256 mismatch. Expected " + expected + ", got " + actual + ".");
}

static bool SameStrings(IReadOnlyList<string?> left, IReadOnlyList<string?> right) =>
    left.SequenceEqual(right, StringComparer.Ordinal);

static Dictionary<string, int> TypeCounts(GraphView graph) => graph.Objects
    .GroupBy(value => value.GetType().FullName ?? value.GetType().Name, StringComparer.Ordinal)
    .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);

static HashSet<IHavokObject> ReachableHavokObjects(IEnumerable<IHavokObject?> roots)
{
    var visited = new HashSet<IHavokObject>(ReferenceEqualityComparer.Instance);
    var pending = new Stack<IHavokObject>(roots.Where(value => value is not null).Select(value => value!));
    while (pending.Count != 0)
    {
        IHavokObject current = pending.Pop();
        if (!visited.Add(current)) continue;
        foreach (FieldInfo field in current.GetType().GetFields(BindingFlags.Instance | BindingFlags.Public))
        {
            object? value = field.GetValue(current);
            if (value is IHavokObject child)
            {
                pending.Push(child);
                continue;
            }
            if (value is not IEnumerable sequence || value is string) continue;
            foreach (object? item in sequence)
                if (item is IHavokObject listChild) pending.Push(listChild);
        }
    }
    return visited;
}

static object EventInfoSnapshot(hkbEventInfo value) => new { Flags = (int)value.m_flags };

static object VariableInfoSnapshot(hkbVariableInfo value) => new
{
    Role = (int)value.m_role.m_role,
    RoleFlags = (int)value.m_role.m_flags,
    Type = (int)value.m_type
};

static object VariableBoundsSnapshot(hkbVariableBounds value) => new
{
    Min = value.m_min.m_value,
    Max = value.m_max.m_value
};

static object VariableValueSnapshot(hkbVariableValue value) => new { value.m_value };

static Dictionary<string, int> FingerprintMultiset<T>(IEnumerable<T> values, Func<T, object> snapshot) => values
    .Select(value => Fingerprint(snapshot(value)))
    .GroupBy(value => value, StringComparer.Ordinal)
    .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);

static Dictionary<string, int> AddedMultiset(Dictionary<string, int> before, Dictionary<string, int> after)
{
    var result = new Dictionary<string, int>(StringComparer.Ordinal);
    foreach ((string key, int count) in after)
    {
        int delta = count - before.GetValueOrDefault(key);
        if (delta > 0) result[key] = delta;
    }
    return result;
}

static bool SameDictionary<TKey, TValue>(
    IReadOnlyDictionary<TKey, TValue> left,
    IReadOnlyDictionary<TKey, TValue> right) where TKey : notnull =>
    left.Count == right.Count && left.All(pair => right.TryGetValue(pair.Key, out TValue? value)
        && EqualityComparer<TValue>.Default.Equals(pair.Value, value));

static hkbClipGenerator RequireAppendBranch(
    hkbBlenderGenerator sourceBlender,
    AppendBlenderChildSpec spec,
    string label)
{
    hkbBlenderGeneratorChild[] children = sourceBlender.m_children
        .Where(child => child is not null && BitConverter.SingleToInt32Bits(child.m_weight) == spec.WeightBits)
        .Select(child => child!)
        .ToArray();
    if (children.Length != 1)
        throw new InvalidDataException(label + " expected exactly one source child with weight bits "
            + spec.WeightBits + ", found " + children.Length + ".");
    hkbBlenderGeneratorChild child = children[0];
    if (child.m_variableBindingSet is not null || child.m_boneWeights is not null)
        throw new InvalidDataException(label + " source child unexpectedly has bindings or bone weights.");
    if (child.m_generator is not CustomManualSelectorGenerator selector)
        throw new InvalidDataException(label + " source child is not a CustomManualSelectorGenerator.");
    if (!string.Equals(selector.m_name, spec.GeneratorName, StringComparison.Ordinal)
        || selector.m_animId != spec.AnimId)
        throw new InvalidDataException(label + " selector identity mismatch.");
    if (selector.m_variableBindingSet is not null || selector.m_generatorChangedTransitionEffect is not null)
        throw new InvalidDataException(label + " selector unexpectedly has bindings or a transition effect.");
    if (selector.m_generators.Count != 1 || selector.m_generators[0] is not hkbClipGenerator clip)
        throw new InvalidDataException(label + " selector must contain exactly one clip generator.");
    if (!string.Equals(clip.m_name, spec.ClipAnimationName, StringComparison.Ordinal)
        || !string.Equals(clip.m_animationName, spec.ClipAnimationName, StringComparison.Ordinal))
        throw new InvalidDataException(label + " clip animation identity mismatch.");
    if (clip.m_variableBindingSet is not null || clip.m_triggers is not null)
        throw new InvalidDataException(label + " clip unexpectedly has bindings or triggers.");
    return clip;
}

static hkbBlenderGeneratorChild CloneAppendBranch(
    hkbBlenderGenerator sourceBlender,
    AppendBlenderChildSpec spec,
    short targetAnimationInternalId,
    string label)
{
    hkbBlenderGeneratorChild sourceChild = sourceBlender.m_children
        .Single(child => child is not null && BitConverter.SingleToInt32Bits(child.m_weight) == spec.WeightBits)!;
    CustomManualSelectorGenerator sourceSelector = (CustomManualSelectorGenerator)sourceChild.m_generator!;
    hkbClipGenerator sourceClip = RequireAppendBranch(sourceBlender, spec, label);

    var clip = new hkbClipGenerator
    {
        m_userData = sourceClip.m_userData,
        m_name = sourceClip.m_name,
        m_animationName = sourceClip.m_animationName,
        m_userPartitionMask = sourceClip.m_userPartitionMask,
        m_cropStartAmountLocalTime = sourceClip.m_cropStartAmountLocalTime,
        m_cropEndAmountLocalTime = sourceClip.m_cropEndAmountLocalTime,
        m_startTime = sourceClip.m_startTime,
        m_playbackSpeed = sourceClip.m_playbackSpeed,
        m_enforcedDuration = sourceClip.m_enforcedDuration,
        m_userControlledTimeFraction = sourceClip.m_userControlledTimeFraction,
        m_mode = sourceClip.m_mode,
        m_flags = sourceClip.m_flags,
        m_animationInternalId = targetAnimationInternalId
    };
    var selector = new CustomManualSelectorGenerator
    {
        m_userData = sourceSelector.m_userData,
        m_name = sourceSelector.m_name,
        m_generators = [clip],
        m_offsetType = sourceSelector.m_offsetType,
        m_animId = sourceSelector.m_animId,
        m_animeEndEventType = sourceSelector.m_animeEndEventType,
        m_enableScript = sourceSelector.m_enableScript,
        m_enableTae = sourceSelector.m_enableTae,
        m_changeTypeOfSelectedIndexAfterActivate = sourceSelector.m_changeTypeOfSelectedIndexAfterActivate,
        m_checkAnimEndSlotNo = sourceSelector.m_checkAnimEndSlotNo,
        m_replanningAI = sourceSelector.m_replanningAI,
        m_rideSync = sourceSelector.m_rideSync,
        m_isBasePoseAnim = sourceSelector.m_isBasePoseAnim
    };
    return new hkbBlenderGeneratorChild
    {
        m_generator = selector,
        m_weight = sourceChild.m_weight,
        m_worldFromModelWeight = sourceChild.m_worldFromModelWeight
    };
}

static int AppendBlenderChildren(
    string registryPath,
    string targetPath,
    string sourcePath,
    string policyPath,
    string outputPath,
    string reportPath)
{
    string registryFull = FullFile(registryPath, "Registry");
    string policyFull = FullFile(policyPath, "Policy");
    AppendBlenderChildrenPolicy policy = JsonSerializer.Deserialize<AppendBlenderChildrenPolicy>(
        File.ReadAllText(policyFull), new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
        ?? throw new InvalidDataException("Policy JSON is empty.");
    if (!string.Equals(policy.Schema, "EldenNR.HavokGraphMergeTool.AppendBlenderChildrenPolicy.v1", StringComparison.Ordinal))
        throw new InvalidDataException("Unsupported policy schema: " + policy.Schema);
    if (policy.Append.Count == 0)
        throw new InvalidDataException("Policy must contain at least one append specification.");
    RequireHash(Sha256File(registryFull), policy.ExpectedRegistrySha256, "Registry");

    HavokTypeRegistry registry = HavokTypeRegistry.Load(registryFull);
    GraphView target = LoadGraph(registry, targetPath, "Target");
    GraphView source = LoadGraph(registry, sourcePath, "Source");
    RequireHash(target.Sha256, policy.ExpectedTargetSha256, "Target");
    RequireHash(source.Sha256, policy.ExpectedSourceSha256, "Source");

    hkbBlenderGenerator targetBlender = UniqueBlender(target, policy.BlenderName, "Target");
    hkbBlenderGenerator sourceBlender = UniqueBlender(source, policy.BlenderName, "Source");
    if (targetBlender.m_children.Count != policy.ExpectedTargetChildCount
        || sourceBlender.m_children.Count != policy.ExpectedSourceChildCount)
        throw new InvalidDataException("Blender child count does not match policy.");

    string?[] targetAnimationsBefore = target.Strings.m_animationNames.ToArray();
    string?[] sourceAnimations = source.Strings.m_animationNames.ToArray();
    string[] expectedAppendNames = policy.Append.Select(spec => spec.AnimationTableValue).ToArray();
    bool targetIsSourcePrefix = sourceAnimations.Take(targetAnimationsBefore.Length)
        .SequenceEqual(targetAnimationsBefore, StringComparer.Ordinal);
    bool sourceSuffixMatches = sourceAnimations.Skip(targetAnimationsBefore.Length)
        .SequenceEqual(expectedAppendNames, StringComparer.Ordinal);
    if (!targetIsSourcePrefix || !sourceSuffixMatches)
    {
        int commonLength = Math.Min(targetAnimationsBefore.Length, sourceAnimations.Length);
        int firstMismatch = Enumerable.Range(0, commonLength)
            .FirstOrDefault(index => !string.Equals(
                targetAnimationsBefore[index], sourceAnimations[index], StringComparison.Ordinal), -1);
        string targetValue = firstMismatch < 0 ? "<none>" : targetAnimationsBefore[firstMismatch] ?? "<null>";
        string sourceValue = firstMismatch < 0 ? "<none>" : sourceAnimations[firstMismatch] ?? "<null>";
        throw new InvalidDataException("Source animation table is not target-prefix plus the policy append list. "
            + "TargetCount=" + targetAnimationsBefore.Length + ", SourceCount=" + sourceAnimations.Length
            + ", FirstMismatch=" + firstMismatch + ", TargetValue='" + targetValue
            + "', SourceValue='" + sourceValue + "'.");
    }
    if (sourceAnimations.Length != targetAnimationsBefore.Length + policy.Append.Count)
        throw new InvalidDataException("Animation table delta does not match append count.");

    string[] targetChildFingerprintsBefore = targetBlender.m_children
        .Select(child => Fingerprint(BlenderChildSnapshot(child))).ToArray();
    Dictionary<string, int> targetTypesBefore = TypeCounts(target);
    Dictionary<string, int> targetCmsgBefore = FingerprintMultiset(
        target.Objects.OfType<CustomManualSelectorGenerator>(), CmsgSnapshot);
    Dictionary<string, int> targetClipsBefore = FingerprintMultiset(
        target.Objects.OfType<hkbClipGenerator>(), ClipSnapshot);
    Dictionary<string, int> targetStatesBefore = FingerprintMultiset(
        target.Objects.OfType<hkbStateMachine>(), StateMachineSnapshot);

    var appended = new List<object>();
    for (int index = 0; index < policy.Append.Count; index++)
    {
        AppendBlenderChildSpec spec = policy.Append[index];
        string label = "Append[" + index + "]";
        hkbClipGenerator sourceClip = RequireAppendBranch(sourceBlender, spec, label);
        int sourceAnimationIndex = source.Strings.m_animationNames.FindIndex(value =>
            string.Equals(value, spec.AnimationTableValue, StringComparison.Ordinal));
        if (sourceAnimationIndex < 0 || sourceAnimationIndex != sourceClip.m_animationInternalId)
            throw new InvalidDataException(label + " source clip internal animation ID is inconsistent with source string data.");
        if (target.Strings.m_animationNames.Any(value => string.Equals(value, spec.AnimationTableValue, StringComparison.Ordinal)))
            throw new InvalidDataException(label + " animation already exists in target string data.");
        bool branchAlreadyPresent = targetBlender.m_children.Any(child => child?.m_generator is CustomManualSelectorGenerator selector
            && selector.m_animId == spec.AnimId
            && string.Equals(selector.m_name, spec.GeneratorName, StringComparison.Ordinal));
        if (branchAlreadyPresent)
            throw new InvalidDataException(label + " branch already exists in target blender.");
        int targetAnimationIndex = target.Strings.m_animationNames.Count;
        if (targetAnimationIndex > short.MaxValue)
            throw new InvalidDataException(label + " target animation index exceeds Int16 range.");
        hkbBlenderGeneratorChild cloned = CloneAppendBranch(
            sourceBlender, spec, checked((short)targetAnimationIndex), label);
        target.Strings.m_animationNames.Add(spec.AnimationTableValue);
        targetBlender.m_children.Add(cloned);
        appended.Add(new
        {
            spec.GeneratorName,
            spec.AnimId,
            spec.AnimationTableValue,
            spec.ClipAnimationName,
            spec.WeightBits,
            SourceAnimationInternalId = sourceClip.m_animationInternalId,
            TargetAnimationInternalId = targetAnimationIndex
        });
    }

    string outputFull = Path.GetFullPath(outputPath);
    string reportFull = Path.GetFullPath(reportPath);
    Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
    string temp = outputFull + ".tmp-" + Guid.NewGuid().ToString("N");
    try
    {
        HavokBinarySerializer serializer = new(registry);
        using (FileStream stream = File.Create(temp)) serializer.Write(target.Root, stream);
        GraphView readback = LoadGraph(registry, temp, "Readback");
        hkbBlenderGenerator readbackBlender = UniqueBlender(readback, policy.BlenderName, "Readback");

        if (!SameStrings(readback.Strings.m_eventNames, target.Strings.m_eventNames)
            || !SameStrings(readback.Strings.m_attributeNames, target.Strings.m_attributeNames)
            || !SameStrings(readback.Strings.m_variableNames, target.Strings.m_variableNames)
            || !SameStrings(readback.Strings.m_characterPropertyNames, target.Strings.m_characterPropertyNames)
            || !SameStrings(readback.Strings.m_animationNames, source.Strings.m_animationNames))
            throw new InvalidDataException("Readback string-table verification failed.");

        string[] readbackChildFingerprints = readbackBlender.m_children
            .Take(targetChildFingerprintsBefore.Length)
            .Select(child => Fingerprint(BlenderChildSnapshot(child))).ToArray();
        if (!readbackChildFingerprints.SequenceEqual(targetChildFingerprintsBefore, StringComparer.Ordinal)
            || readbackBlender.m_children.Count != policy.ExpectedTargetChildCount + policy.Append.Count)
            throw new InvalidDataException("Readback blender prefix/count verification failed.");

        Dictionary<string, int> readbackTypes = TypeCounts(readback);
        var expectedTypes = new Dictionary<string, int>(targetTypesBefore, StringComparer.Ordinal);
        static void Increment(Dictionary<string, int> values, Type type, int count)
        {
            string key = type.FullName ?? type.Name;
            values[key] = values.GetValueOrDefault(key) + count;
        }
        Increment(expectedTypes, typeof(hkbBlenderGeneratorChild), policy.Append.Count);
        Increment(expectedTypes, typeof(CustomManualSelectorGenerator), policy.Append.Count);
        Increment(expectedTypes, typeof(hkbClipGenerator), policy.Append.Count);
        if (!SameDictionary(expectedTypes, readbackTypes))
        {
            string[] typeKeys = expectedTypes.Keys.Union(readbackTypes.Keys, StringComparer.Ordinal)
                .Order(StringComparer.Ordinal).ToArray();
            object[] typeDeltas = typeKeys
                .Where(key => expectedTypes.GetValueOrDefault(key) != readbackTypes.GetValueOrDefault(key))
                .Select(key => (object)new
                {
                    Type = key,
                    Target = targetTypesBefore.GetValueOrDefault(key),
                    Expected = expectedTypes.GetValueOrDefault(key),
                    Readback = readbackTypes.GetValueOrDefault(key)
                }).ToArray();
            throw new InvalidDataException("Readback object-type delta is not exactly three objects per appended branch: "
                + JsonSerializer.Serialize(typeDeltas));
        }

        Dictionary<string, int> readbackStates = FingerprintMultiset(
            readback.Objects.OfType<hkbStateMachine>(), StateMachineSnapshot);
        if (!SameDictionary(targetStatesBefore, readbackStates))
            throw new InvalidDataException("Readback changed an existing state machine.");

        Dictionary<string, int> readbackCmsg = FingerprintMultiset(
            readback.Objects.OfType<CustomManualSelectorGenerator>(), CmsgSnapshot);
        Dictionary<string, int> readbackClips = FingerprintMultiset(
            readback.Objects.OfType<hkbClipGenerator>(), ClipSnapshot);
        if (AddedMultiset(targetCmsgBefore, readbackCmsg).Values.Sum() != policy.Append.Count
            || AddedMultiset(targetClipsBefore, readbackClips).Values.Sum() != policy.Append.Count)
            throw new InvalidDataException("Readback CMSG/clip additions do not match the policy count.");

        for (int index = 0; index < policy.Append.Count; index++)
        {
            AppendBlenderChildSpec spec = policy.Append[index];
            hkbBlenderGeneratorChild? child = readbackBlender.m_children[policy.ExpectedTargetChildCount + index];
            if (child is null || BitConverter.SingleToInt32Bits(child.m_weight) != spec.WeightBits
                || child.m_generator is not CustomManualSelectorGenerator selector
                || selector.m_animId != spec.AnimId
                || !string.Equals(selector.m_name, spec.GeneratorName, StringComparison.Ordinal)
                || selector.m_generators.Count != 1
                || selector.m_generators[0] is not hkbClipGenerator clip
                || !string.Equals(clip.m_animationName, spec.ClipAnimationName, StringComparison.Ordinal)
                || clip.m_animationInternalId != targetAnimationsBefore.Length + index)
                throw new InvalidDataException("Readback appended branch " + index + " failed semantic verification.");
        }

        File.Move(temp, outputFull, true);
        var report = new
        {
            Schema = "EldenNR.HavokGraphMergeTool.AppendBlenderChildrenReport.v1",
            Registry = new { Path = registryFull, Sha256 = Sha256File(registryFull) },
            Policy = new { Path = policyFull, Sha256 = Sha256File(policyFull) },
            Target = new { target.Path, target.Sha256, Objects = targetTypesBefore.Values.Sum() },
            Source = new { source.Path, source.Sha256, Objects = source.Objects.Count },
            Output = new { Path = outputFull, Sha256 = Sha256File(outputFull), Objects = readback.Objects.Count },
            policy.BlenderName,
            TargetChildrenBefore = policy.ExpectedTargetChildCount,
            SourceChildren = policy.ExpectedSourceChildCount,
            OutputChildren = readbackBlender.m_children.Count,
            TargetAnimationNamesBefore = targetAnimationsBefore.Length,
            OutputAnimationNames = readback.Strings.m_animationNames.Count,
            Appended = appended,
            Verification = new
            {
                ParsedReadback = true,
                TargetStringTablesPreserved = true,
                SourceAnimationTableReachedExactly = true,
                ExistingBlenderChildPrefixPreserved = true,
                ExistingStateMachinesPreserved = true,
                ExactObjectTypeDelta = true,
                AppendedBranchesVerified = true
            }
        };
        File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine("HavokGraphAppend|Children=" + policy.Append.Count
            + "|Output=" + outputFull + "|Report=" + reportFull);
        return 0;
    }
    finally
    {
        if (File.Exists(temp)) File.Delete(temp);
    }
}

static string AnimationTableValueOrMarker(GraphView graph, hkbClipGenerator clip)
{
    int index = clip.m_animationInternalId;
    if (index < 0 || index >= graph.Strings.m_animationNames.Count)
        return "<invalid:" + index + ">|declared=" + (clip.m_animationName ?? string.Empty);
    return graph.Strings.m_animationNames[index] ?? "<null:" + index + ">";
}

static string GeneratorSemanticIdentity(hkbGenerator? generator, GraphView graph, string label)
{
    if (generator is not hkbClipGenerator clip) return GeneratorIdentity(generator);
    string internalAnimation = AnimationTableValueOrMarker(graph, clip);
    return Fingerprint(new
    {
        Type = clip.GetType().Name,
        clip.m_name,
        clip.m_userData,
        clip.m_animationName,
        InternalAnimation = internalAnimation,
        clip.m_userPartitionMask,
        CropStartBits = BitConverter.SingleToInt32Bits(clip.m_cropStartAmountLocalTime),
        CropEndBits = BitConverter.SingleToInt32Bits(clip.m_cropEndAmountLocalTime),
        StartTimeBits = BitConverter.SingleToInt32Bits(clip.m_startTime),
        PlaybackSpeedBits = BitConverter.SingleToInt32Bits(clip.m_playbackSpeed),
        EnforcedDurationBits = BitConverter.SingleToInt32Bits(clip.m_enforcedDuration),
        UserControlledTimeFractionBits = BitConverter.SingleToInt32Bits(clip.m_userControlledTimeFraction),
        Mode = (int)clip.m_mode,
        clip.m_flags,
        VariableBindingSet = clip.m_variableBindingSet?.GetType().Name,
        Triggers = clip.m_triggers?.GetType().Name
    });
}

static hkbClipGenerator CloneClip(hkbClipGenerator source, short targetAnimationInternalId, string label)
{
    if (source.m_variableBindingSet is not null || source.m_triggers is not null)
        throw new InvalidDataException(label + " source clip unexpectedly has bindings or triggers.");
    return new hkbClipGenerator
    {
        m_propertyBag = source.m_propertyBag,
        m_userData = source.m_userData,
        m_name = source.m_name,
        m_animationName = source.m_animationName,
        m_userPartitionMask = source.m_userPartitionMask,
        m_cropStartAmountLocalTime = source.m_cropStartAmountLocalTime,
        m_cropEndAmountLocalTime = source.m_cropEndAmountLocalTime,
        m_startTime = source.m_startTime,
        m_playbackSpeed = source.m_playbackSpeed,
        m_enforcedDuration = source.m_enforcedDuration,
        m_userControlledTimeFraction = source.m_userControlledTimeFraction,
        m_mode = source.m_mode,
        m_flags = source.m_flags,
        m_animationInternalId = targetAnimationInternalId
    };
}

static void CopyCmsgCore(CustomManualSelectorGenerator target, CustomManualSelectorGenerator primary)
{
    target.m_variableBindingSet = primary.m_variableBindingSet;
    target.m_userData = primary.m_userData;
    target.m_name = primary.m_name;
    target.m_offsetType = primary.m_offsetType;
    target.m_animId = primary.m_animId;
    target.m_animeEndEventType = primary.m_animeEndEventType;
    target.m_enableScript = primary.m_enableScript;
    target.m_enableTae = primary.m_enableTae;
    target.m_changeTypeOfSelectedIndexAfterActivate = primary.m_changeTypeOfSelectedIndexAfterActivate;
    target.m_generatorChangedTransitionEffect = primary.m_generatorChangedTransitionEffect;
    target.m_checkAnimEndSlotNo = primary.m_checkAnimEndSlotNo;
    target.m_replanningAI = primary.m_replanningAI;
    target.m_rideSync = primary.m_rideSync;
    target.m_isBasePoseAnim = primary.m_isBasePoseAnim;
}

static void CopyManualSelectorCore(hkbManualSelectorGenerator target, hkbManualSelectorGenerator primary)
{
    target.m_variableBindingSet = primary.m_variableBindingSet;
    target.m_userData = primary.m_userData;
    target.m_name = primary.m_name;
    target.m_selectedGeneratorIndex = primary.m_selectedGeneratorIndex;
    target.m_indexSelector = primary.m_indexSelector;
    target.m_selectedIndexCanChangeAfterActivate = primary.m_selectedIndexCanChangeAfterActivate;
    target.m_generatorChangedTransitionEffect = primary.m_generatorChangedTransitionEffect;
    target.m_sentOnClipEnd = primary.m_sentOnClipEnd;
    target.m_generatorPreDeleteIndex = primary.m_generatorPreDeleteIndex;
    target.m_endOfClipEventId = primary.m_endOfClipEventId;
}

static void CopyStateMachineCore(hkbStateMachine target, hkbStateMachine primary)
{
    target.m_variableBindingSet = primary.m_variableBindingSet;
    target.m_userData = primary.m_userData;
    target.m_name = primary.m_name;
    target.m_eventToSendWhenStateOrTransitionChanges = primary.m_eventToSendWhenStateOrTransitionChanges;
    target.m_startStateIdSelector = primary.m_startStateIdSelector;
    target.m_startStateId = primary.m_startStateId;
    target.m_returnToPreviousStateEventId = primary.m_returnToPreviousStateEventId;
    target.m_randomTransitionEventId = primary.m_randomTransitionEventId;
    target.m_transitionToNextHigherStateEventId = primary.m_transitionToNextHigherStateEventId;
    target.m_transitionToNextLowerStateEventId = primary.m_transitionToNextLowerStateEventId;
    target.m_syncVariableIndex = primary.m_syncVariableIndex;
    target.m_wrapAroundStateId = primary.m_wrapAroundStateId;
    target.m_maxSimultaneousTransitions = primary.m_maxSimultaneousTransitions;
    target.m_startStateMode = primary.m_startStateMode;
    target.m_selfTransitionMode = primary.m_selfTransitionMode;
    target.m_wildcardTransitions = primary.m_wildcardTransitions;
}

static void CopyStateInfoExceptGenerator(hkbStateMachine.StateInfo target, hkbStateMachine.StateInfo primary)
{
    target.m_variableBindingSet = primary.m_variableBindingSet;
    target.m_listeners = primary.m_listeners;
    target.m_enterNotifyEvents = primary.m_enterNotifyEvents;
    target.m_exitNotifyEvents = primary.m_exitNotifyEvents;
    target.m_transitions = primary.m_transitions;
    target.m_name = primary.m_name;
    target.m_stateId = primary.m_stateId;
    target.m_probability = primary.m_probability;
    target.m_enable = primary.m_enable;
}

static Dictionary<int, int> RebaseExtensionClipAnimationIds(
    GraphView extension,
    IReadOnlyList<string?> extensionAnimationsBefore,
    IReadOnlyList<string?> primaryAnimations,
    List<string> appendedAnimationNames,
    out object[] repairDetails)
{
    var targetIndexes = extension.Strings.m_animationNames
        .Select((value, index) => new { value, index })
        .Where(item => item.value is not null)
        .GroupBy(item => item.value!, StringComparer.Ordinal)
        .ToDictionary(group => group.Key, group => group.Select(item => item.index).ToArray(), StringComparer.Ordinal);
    var repairCounts = new Dictionary<int, int>();
    var details = new List<object>();
    int occurrence = 0;
    foreach (hkbClipGenerator clip in extension.Objects.OfType<hkbClipGenerator>())
    {
        int oldId = clip.m_animationInternalId;
        string? key = null;
        string resolution;
        if (oldId >= 0 && oldId < extensionAnimationsBefore.Count)
        {
            key = extensionAnimationsBefore[oldId];
            resolution = "ExtensionTable";
        }
        else if (oldId >= 0 && oldId < primaryAnimations.Count)
        {
            string? candidate = primaryAnimations[oldId];
            if (candidate is not null
                && (string.Equals(candidate, clip.m_animationName, StringComparison.Ordinal)
                    || string.Equals(candidate, clip.m_name, StringComparison.Ordinal)))
            {
                key = candidate;
                resolution = "RecoveredPrimaryIndex";
            }
            else
            {
                resolution = "UnresolvedPrimaryIndex";
            }
        }
        else
        {
            resolution = "UnresolvedInvalidIndex";
        }
        if (key is null && !string.IsNullOrEmpty(clip.m_animationName)
            && targetIndexes.ContainsKey(clip.m_animationName))
        {
            key = clip.m_animationName;
            resolution = "RecoveredAnimationName";
        }
        if (key is null && !string.IsNullOrEmpty(clip.m_name) && targetIndexes.ContainsKey(clip.m_name))
        {
            key = clip.m_name;
            resolution = "RecoveredNodeName";
        }
        if (key is null)
        {
            string? declared = !string.IsNullOrEmpty(clip.m_animationName)
                ? clip.m_animationName
                : !string.IsNullOrEmpty(clip.m_name) ? clip.m_name : null;
            if (declared is not null)
            {
                int newIndex = extension.Strings.m_animationNames.Count;
                if (newIndex > short.MaxValue)
                    throw new InvalidDataException("Recovered animation-name index exceeds Int16 range.");
                extension.Strings.m_animationNames.Add(declared);
                appendedAnimationNames.Add(declared);
                targetIndexes[declared] = [newIndex];
                key = declared;
                resolution = "AppendedDeclaredAnimationName";
            }
        }
        if (key is null || !targetIndexes.TryGetValue(key, out int[]? indexes) || indexes.Length == 0)
            throw new InvalidDataException("Extension clip " + occurrence + " ('" + clip.m_name
                + "') cannot resolve animation ID " + oldId + " against the primary-based table.");
        int newId = indexes[0];
        if (newId > short.MaxValue)
            throw new InvalidDataException("Rebased animation index exceeds Int16 range for extension clip " + occurrence + ".");
        if (oldId != newId)
        {
            repairCounts[oldId] = repairCounts.GetValueOrDefault(oldId) + 1;
            details.Add(new
            {
                ClipOccurrence = occurrence,
                clip.m_name,
                clip.m_animationName,
                OldAnimationInternalId = oldId,
                NewAnimationInternalId = newId,
                AnimationTableValue = key,
                Resolution = resolution
            });
            clip.m_animationInternalId = checked((short)newId);
        }
        occurrence++;
    }
    repairDetails = details.ToArray();
    return repairCounts;
}

static string ChildLogicalKey(hkbGenerator? child, GraphView graph, string label) => child switch
{
    hkbClipGenerator clip => "clip|" + AnimationTableValueOrMarker(graph, clip),
    _ => "other|" + GeneratorSemanticIdentity(child, graph, label)
};

static int ThreeWayPrimaryBehaviorUnion(
    string registryPath,
    string basePath,
    string primaryPath,
    string extensionPath,
    string policyPath,
    string outputPath,
    string reportPath)
{
    string registryFull = FullFile(registryPath, "Registry");
    string policyFull = FullFile(policyPath, "Policy");
    ThreeWayPrimaryBehaviorUnionPolicy policy = JsonSerializer.Deserialize<ThreeWayPrimaryBehaviorUnionPolicy>(
        File.ReadAllText(policyFull), new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
        ?? throw new InvalidDataException("Policy JSON is empty.");
    if (!string.Equals(policy.Schema, "EldenNR.HavokGraphMergeTool.ThreeWayPrimaryBehaviorUnionPolicy.v1", StringComparison.Ordinal))
        throw new InvalidDataException("Unsupported policy schema: " + policy.Schema);
    RequireHash(Sha256File(registryFull), policy.ExpectedRegistrySha256, "Registry");

    HavokTypeRegistry registry = HavokTypeRegistry.Load(registryFull);
    GraphView baseline = LoadGraph(registry, basePath, "Base");
    GraphView primary = LoadGraph(registry, primaryPath, "Primary");
    GraphView extension = LoadGraph(registry, extensionPath, "Extension");
    RequireHash(baseline.Sha256, policy.ExpectedBaseSha256, "Base");
    RequireHash(primary.Sha256, policy.ExpectedPrimarySha256, "Primary");
    RequireHash(extension.Sha256, policy.ExpectedExtensionSha256, "Extension");

    string?[] baseAnimations = baseline.Strings.m_animationNames.ToArray();
    string?[] primaryAnimations = primary.Strings.m_animationNames.ToArray();
    string?[] extensionAnimationsBefore = extension.Strings.m_animationNames.ToArray();
    if (!primaryAnimations.Take(baseAnimations.Length).SequenceEqual(baseAnimations, StringComparer.Ordinal)
        || !extensionAnimationsBefore.Take(baseAnimations.Length).SequenceEqual(baseAnimations, StringComparer.Ordinal))
        throw new InvalidDataException("Primary and extension animation tables must preserve the base table as an exact prefix.");

    extension.Strings.m_eventNames.Clear();
    extension.Strings.m_eventNames.AddRange(primary.Strings.m_eventNames);
    extension.Strings.m_attributeNames.Clear();
    extension.Strings.m_attributeNames.AddRange(primary.Strings.m_attributeNames);
    extension.Strings.m_variableNames.Clear();
    extension.Strings.m_variableNames.AddRange(primary.Strings.m_variableNames);
    extension.Strings.m_characterPropertyNames.Clear();
    extension.Strings.m_characterPropertyNames.AddRange(primary.Strings.m_characterPropertyNames);
    extension.Strings.m_animationNames.Clear();
    extension.Strings.m_animationNames.AddRange(primaryAnimations);
    var appendedAnimationNames = new List<string>();
    foreach (string? value in extensionAnimationsBefore.Skip(baseAnimations.Length))
    {
        if (value is null) throw new InvalidDataException("Extension animation-name suffix contains null.");
        if (extension.Strings.m_animationNames.Any(item => string.Equals(item, value, StringComparison.Ordinal))) continue;
        extension.Strings.m_animationNames.Add(value);
        appendedAnimationNames.Add(value);
    }
    int invalidExtensionClipIds = extension.Objects.OfType<hkbClipGenerator>().Count(clip =>
        clip.m_animationInternalId < 0 || clip.m_animationInternalId >= extensionAnimationsBefore.Length);
    Dictionary<int, int> repairedIdCounts = RebaseExtensionClipAnimationIds(
        extension, extensionAnimationsBefore, primaryAnimations, appendedAnimationNames, out object[] clipRepairs);
    if (policy.ExpectedAppendedAnimationNames >= 0
        && appendedAnimationNames.Count != policy.ExpectedAppendedAnimationNames)
        throw new InvalidDataException("Appended animation-name count mismatch. Expected "
            + policy.ExpectedAppendedAnimationNames + ", got " + appendedAnimationNames.Count + ".");
    if (policy.ExpectedInvalidExtensionClipIds >= 0
        && invalidExtensionClipIds != policy.ExpectedInvalidExtensionClipIds)
        throw new InvalidDataException("Invalid extension clip-ID count mismatch. Expected "
            + policy.ExpectedInvalidExtensionClipIds + ", got " + invalidExtensionClipIds + ".");
    if (policy.ExpectedRebasedClipIds >= 0 && clipRepairs.Length != policy.ExpectedRebasedClipIds)
        throw new InvalidDataException("Rebased extension clip-ID count mismatch. Expected "
            + policy.ExpectedRebasedClipIds + ", got " + clipRepairs.Length + ".");

    Dictionary<string, hkbManualSelectorGenerator[]> baseManualGroups = baseline.Objects
        .OfType<hkbManualSelectorGenerator>().Where(node => !string.IsNullOrEmpty(node.m_name))
        .GroupBy(node => node.m_name!, StringComparer.Ordinal)
        .ToDictionary(group => group.Key, group => group.ToArray(), StringComparer.Ordinal);
    Dictionary<string, hkbManualSelectorGenerator[]> primaryManualGroups = primary.Objects
        .OfType<hkbManualSelectorGenerator>().Where(node => !string.IsNullOrEmpty(node.m_name))
        .GroupBy(node => node.m_name!, StringComparer.Ordinal)
        .ToDictionary(group => group.Key, group => group.ToArray(), StringComparer.Ordinal);
    string[] changedDuplicateManualGroups = baseManualGroups.Keys.Union(primaryManualGroups.Keys, StringComparer.Ordinal)
        .Where(name => baseManualGroups.GetValueOrDefault(name, []).Length > 1
            || primaryManualGroups.GetValueOrDefault(name, []).Length > 1)
        .Where(name =>
        {
            Dictionary<string, int> b = baseManualGroups.GetValueOrDefault(name, [])
                .Select(node => Fingerprint(ManualSelectorSnapshot(node))).GroupBy(value => value, StringComparer.Ordinal)
                .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);
            Dictionary<string, int> p = primaryManualGroups.GetValueOrDefault(name, [])
                .Select(node => Fingerprint(ManualSelectorSnapshot(node))).GroupBy(value => value, StringComparer.Ordinal)
                .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);
            return !SameDictionary(b, p);
        }).Order(StringComparer.Ordinal).ToArray();
    Dictionary<string, hkbManualSelectorGenerator> baseManualSelectors = baseManualGroups
        .Where(pair => pair.Value.Length == 1).ToDictionary(pair => pair.Key, pair => pair.Value[0], StringComparer.Ordinal);
    Dictionary<string, hkbManualSelectorGenerator> primaryManualSelectors = primaryManualGroups
        .Where(pair => pair.Value.Length == 1).ToDictionary(pair => pair.Key, pair => pair.Value[0], StringComparer.Ordinal);
    Dictionary<string, hkbManualSelectorGenerator[]> extensionManualGroups = extension.Objects
        .OfType<hkbManualSelectorGenerator>().Where(node => !string.IsNullOrEmpty(node.m_name))
        .GroupBy(node => node.m_name!, StringComparer.Ordinal)
        .ToDictionary(group => group.Key, group => group.ToArray(), StringComparer.Ordinal);
    int primaryChangedManualSelectors = 0;
    int primaryAddedManualSelectors = 0;
    int primaryMappedManualSelectors = 0;
    int extensionExclusiveManualChildren = 0;
    var manualReports = new List<object>();
    var usedExtensionManualSelectors = new HashSet<hkbManualSelectorGenerator>(ReferenceEqualityComparer.Instance);
    foreach (string name in baseManualSelectors.Keys.Union(primaryManualSelectors.Keys, StringComparer.Ordinal)
        .Order(StringComparer.Ordinal))
    {
        baseManualSelectors.TryGetValue(name, out hkbManualSelectorGenerator? baseNode);
        primaryManualSelectors.TryGetValue(name, out hkbManualSelectorGenerator? primaryNode);
        string? baseFingerprint = baseNode is null ? null : Fingerprint(ManualSelectorSnapshot(baseNode));
        string? primaryFingerprint = primaryNode is null ? null : Fingerprint(ManualSelectorSnapshot(primaryNode));
        bool primaryChanged = !string.Equals(baseFingerprint, primaryFingerprint, StringComparison.Ordinal);
        if (primaryChanged) primaryChangedManualSelectors++;
        if (baseNode is null)
        {
            if (primaryChanged)
            {
                primaryAddedManualSelectors++;
                manualReports.Add(new { Name = name, Resolution = "PrimaryAddedViaParentGraph" });
            }
            continue;
        }
        if (primaryNode is null)
            throw new InvalidDataException("Primary removed base manual selector '" + name + "'.");
        if (!extensionManualGroups.TryGetValue(name, out hkbManualSelectorGenerator[]? candidates))
            throw new InvalidDataException("Extension is missing changed base manual selector '" + name + "'.");
        string[] baseChildren = baseNode.m_generators.Select(GeneratorIdentity).ToArray();
        hkbManualSelectorGenerator[] strict = candidates.Where(candidate =>
            Fingerprint(ManualSelectorCoreSnapshot(candidate)) == Fingerprint(ManualSelectorCoreSnapshot(baseNode))
            && IsSubsequence(baseChildren, candidate.m_generators.Select(GeneratorIdentity).ToArray())).ToArray();
        if (strict.Length != 1)
            throw new InvalidDataException("Changed primary manual selector '" + name + "' maps to "
                + strict.Length + " base-compatible extension occurrences out of " + candidates.Length + ".");
        hkbManualSelectorGenerator targetNode = strict[0];
        usedExtensionManualSelectors.Add(targetNode);
        var availablePrimary = primaryNode.m_generators.Select(GeneratorIdentity)
            .GroupBy(value => value, StringComparer.Ordinal)
            .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);
        var extensionExclusive = new List<hkbGenerator?>();
        foreach (hkbGenerator? child in targetNode.m_generators)
        {
            string key = GeneratorIdentity(child);
            int available = availablePrimary.GetValueOrDefault(key);
            if (available > 0)
            {
                availablePrimary[key] = available - 1;
                continue;
            }
            extensionExclusive.Add(child);
        }
        CopyManualSelectorCore(targetNode, primaryNode);
        targetNode.m_generators.Clear();
        targetNode.m_generators.AddRange(primaryNode.m_generators);
        targetNode.m_generators.AddRange(extensionExclusive);
        primaryNode.m_generators.AddRange(extensionExclusive);
        if (primaryChanged) primaryMappedManualSelectors++;
        extensionExclusiveManualChildren += extensionExclusive.Count;
        manualReports.Add(new
        {
            Name = name,
            Resolution = "PrimaryBasePlusExtensionExclusiveChildren",
            PrimaryChanged = primaryChanged,
            ExtensionOccurrences = candidates.Length,
            ExtensionExclusiveChildren = extensionExclusive.Count,
            OutputChildren = targetNode.m_generators.Count
        });
    }
    foreach (string name in changedDuplicateManualGroups)
    {
        var remainingBase = baseManualGroups.GetValueOrDefault(name, []).ToList();
        var remainingPrimary = primaryManualGroups.GetValueOrDefault(name, []).ToList();
        for (int primaryIndex = remainingPrimary.Count - 1; primaryIndex >= 0; primaryIndex--)
        {
            string fingerprint = Fingerprint(ManualSelectorSnapshot(remainingPrimary[primaryIndex]));
            int baseIndex = remainingBase.FindIndex(node =>
                Fingerprint(ManualSelectorSnapshot(node)) == fingerprint);
            if (baseIndex < 0) continue;
            remainingPrimary.RemoveAt(primaryIndex);
            remainingBase.RemoveAt(baseIndex);
        }
        foreach (hkbManualSelectorGenerator primaryNode in remainingPrimary.ToArray())
        {
            if (remainingBase.Count == 0)
            {
                primaryChangedManualSelectors++;
                primaryAddedManualSelectors++;
                manualReports.Add(new
                {
                    Name = name,
                    Resolution = "PrimaryAddedDuplicateOccurrenceViaParentGraph"
                });
                continue;
            }
            hkbManualSelectorGenerator[] baseMatches = remainingBase.Where(baseNode =>
                Fingerprint(ManualSelectorCoreSnapshot(baseNode)) == Fingerprint(ManualSelectorCoreSnapshot(primaryNode))
                && IsSubsequence(baseNode.m_generators.Select(GeneratorIdentity).ToArray(),
                    primaryNode.m_generators.Select(GeneratorIdentity).ToArray())).ToArray();
            if (baseMatches.Length == 0 && remainingBase.Count == 1)
                baseMatches = [remainingBase[0]];
            if (baseMatches.Length != 1)
                throw new InvalidDataException("Changed duplicated primary manual selector '" + name
                    + "' maps to " + baseMatches.Length + " remaining base occurrences. RemainingBase="
                    + remainingBase.Count + ", RemainingPrimary=" + remainingPrimary.Count + ".");
            hkbManualSelectorGenerator baseNode = baseMatches[0];
            remainingBase.Remove(baseNode);
            primaryChangedManualSelectors++;

            hkbManualSelectorGenerator[] extensionCandidates = extensionManualGroups.GetValueOrDefault(name, [])
                .Where(node => !usedExtensionManualSelectors.Contains(node)
                    && Fingerprint(ManualSelectorCoreSnapshot(node)) == Fingerprint(ManualSelectorCoreSnapshot(baseNode))
                    && IsSubsequence(baseNode.m_generators.Select(GeneratorIdentity).ToArray(),
                        node.m_generators.Select(GeneratorIdentity).ToArray())).ToArray();
            if (extensionCandidates.Length != 1)
                throw new InvalidDataException("Changed duplicated primary manual selector '" + name
                    + "' maps to " + extensionCandidates.Length + " available extension occurrences.");
            hkbManualSelectorGenerator targetNode = extensionCandidates[0];
            usedExtensionManualSelectors.Add(targetNode);
            var availablePrimary = primaryNode.m_generators.Select(GeneratorIdentity)
                .GroupBy(value => value, StringComparer.Ordinal)
                .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);
            var extensionExclusive = new List<hkbGenerator?>();
            foreach (hkbGenerator? child in targetNode.m_generators)
            {
                string key = GeneratorIdentity(child);
                int available = availablePrimary.GetValueOrDefault(key);
                if (available > 0)
                {
                    availablePrimary[key] = available - 1;
                    continue;
                }
                extensionExclusive.Add(child);
            }
            CopyManualSelectorCore(targetNode, primaryNode);
            targetNode.m_generators.Clear();
            targetNode.m_generators.AddRange(primaryNode.m_generators);
            targetNode.m_generators.AddRange(extensionExclusive);
            primaryNode.m_generators.AddRange(extensionExclusive);
            primaryMappedManualSelectors++;
            extensionExclusiveManualChildren += extensionExclusive.Count;
            manualReports.Add(new
            {
                Name = name,
                Resolution = "OccurrenceMatchedPrimaryPlusExtensionExclusiveChildren",
                ExtensionExclusiveChildren = extensionExclusive.Count,
                OutputChildren = targetNode.m_generators.Count
            });
        }
        if (remainingBase.Count != 0)
            throw new InvalidDataException("Primary removed " + remainingBase.Count
                + " occurrences from duplicated manual-selector group '" + name + "'.");
    }
    if (policy.ExpectedPrimaryChangedManualSelectors >= 0
        && primaryChangedManualSelectors != policy.ExpectedPrimaryChangedManualSelectors)
        throw new InvalidDataException("Primary changed-manual-selector count mismatch. Expected "
            + policy.ExpectedPrimaryChangedManualSelectors + ", got " + primaryChangedManualSelectors + ".");
    if (policy.ExpectedPrimaryAddedManualSelectors >= 0
        && primaryAddedManualSelectors != policy.ExpectedPrimaryAddedManualSelectors)
        throw new InvalidDataException("Primary added-manual-selector count mismatch. Expected "
            + policy.ExpectedPrimaryAddedManualSelectors + ", got " + primaryAddedManualSelectors + ".");
    if (policy.ExpectedPrimaryMappedManualSelectors >= 0
        && primaryMappedManualSelectors != policy.ExpectedPrimaryMappedManualSelectors)
        throw new InvalidDataException("Primary mapped-manual-selector count mismatch. Expected "
            + policy.ExpectedPrimaryMappedManualSelectors + ", got " + primaryMappedManualSelectors + ".");
    if (policy.ExpectedExtensionExclusiveManualChildren >= 0
        && extensionExclusiveManualChildren != policy.ExpectedExtensionExclusiveManualChildren)
        throw new InvalidDataException("Extension-exclusive manual-selector child count mismatch. Expected "
            + policy.ExpectedExtensionExclusiveManualChildren + ", got " + extensionExclusiveManualChildren + ".");

    Dictionary<string, CustomManualSelectorGenerator> baseCmsg = UniqueNamed(
        baseline.Objects.OfType<CustomManualSelectorGenerator>(), node => node.m_name, out object[] baseCmsgDuplicates);
    Dictionary<string, CustomManualSelectorGenerator> primaryCmsg = UniqueNamed(
        primary.Objects.OfType<CustomManualSelectorGenerator>(), node => node.m_name, out object[] primaryCmsgDuplicates);
    if (baseCmsgDuplicates.Length != 0 || primaryCmsgDuplicates.Length != 0)
        throw new InvalidDataException("Base and primary CMSG names must be unique.");
    Dictionary<string, CustomManualSelectorGenerator[]> extensionCmsgGroups = extension.Objects
        .OfType<CustomManualSelectorGenerator>()
        .Where(node => !string.IsNullOrEmpty(node.m_name))
        .GroupBy(node => node.m_name!, StringComparer.Ordinal)
        .ToDictionary(group => group.Key, group => group.ToArray(), StringComparer.Ordinal);
    int duplicateExtensionGroups = extensionCmsgGroups.Values.Count(group => group.Length > 1);
    if (policy.ExpectedExtensionDuplicateCmsgGroups >= 0
        && duplicateExtensionGroups != policy.ExpectedExtensionDuplicateCmsgGroups)
        throw new InvalidDataException("Extension duplicate-CMSG group count mismatch. Expected "
            + policy.ExpectedExtensionDuplicateCmsgGroups + ", got " + duplicateExtensionGroups + ".");

    var primaryReplaceNodes = policy.PrimaryReplaceNodes.ToHashSet(StringComparer.Ordinal);
    var usedPrimaryReplaceNodes = new HashSet<string>(StringComparer.Ordinal);
    int primaryChangedCmsg = 0;
    int primaryAddedCmsg = 0;
    int primaryMappedCmsg = 0;
    int extensionExclusiveClips = 0;
    var cmsgReports = new List<object>();
    var expectedMappedCmsg = new Dictionary<string, object>(StringComparer.Ordinal);
    foreach (string name in baseCmsg.Keys.Union(primaryCmsg.Keys, StringComparer.Ordinal).Order(StringComparer.Ordinal))
    {
        baseCmsg.TryGetValue(name, out CustomManualSelectorGenerator? baseNode);
        primaryCmsg.TryGetValue(name, out CustomManualSelectorGenerator? primaryNode);
        string? baseFingerprint = baseNode is null ? null : Fingerprint(CmsgSnapshot(baseNode));
        string? primaryFingerprint = primaryNode is null ? null : Fingerprint(CmsgSnapshot(primaryNode));
        bool primaryChanged = !string.Equals(baseFingerprint, primaryFingerprint, StringComparison.Ordinal);
        if (primaryChanged) primaryChangedCmsg++;
        if (baseNode is null)
        {
            if (primaryChanged)
            {
                primaryAddedCmsg++;
                cmsgReports.Add(new { Name = name, Resolution = "PrimaryAddedViaStateGraph" });
            }
            continue;
        }
        if (primaryNode is null)
            throw new InvalidDataException("Primary removed base CMSG '" + name + "'; removal is unsupported.");
        if (!extensionCmsgGroups.TryGetValue(name, out CustomManualSelectorGenerator[]? candidates))
            throw new InvalidDataException("Extension is missing changed base CMSG '" + name + "'.");

        string[] baseChildren = baseNode.m_generators.Select((child, index) => GeneratorSemanticIdentity(
            child, baseline, "Base/" + name + "[" + index + "]")).ToArray();
        var strictCandidates = candidates.Where(candidate =>
            Fingerprint(CmsgCoreSnapshot(candidate)) == Fingerprint(CmsgCoreSnapshot(baseNode))
            && IsSubsequence(baseChildren, candidate.m_generators.Select((child, index) => GeneratorSemanticIdentity(
                child, extension, "Extension/" + name + "[" + index + "]")).ToArray())).ToArray();
        CustomManualSelectorGenerator targetNode;
        string mapping;
        if (primaryReplaceNodes.Contains(name))
        {
            int maxChildren = candidates.Max(candidate => candidate.m_generators.Count);
            CustomManualSelectorGenerator[] largest = candidates.Where(candidate =>
                candidate.m_generators.Count == maxChildren).ToArray();
            if (largest.Length != 1)
                throw new InvalidDataException("PrimaryReplaceNodes CMSG '" + name
                    + "' does not have a unique largest extension occurrence.");
            targetNode = largest[0];
            mapping = "ExplicitPrimaryReplaceLargestOccurrence";
            usedPrimaryReplaceNodes.Add(name);
        }
        else if (strictCandidates.Length == 1)
        {
            targetNode = strictCandidates[0];
            mapping = "UniqueBaseCompatibleOccurrence";
        }
        else
        {
            throw new InvalidDataException("Changed primary CMSG '" + name + "' maps to "
                + strictCandidates.Length + " base-compatible extension occurrences out of " + candidates.Length + ".");
        }

        var availablePrimaryKeys = primaryNode.m_generators.Select((child, index) => ChildLogicalKey(
            child, primary, "Primary/" + name + "[" + index + "]"))
            .GroupBy(value => value, StringComparer.Ordinal)
            .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);
        var preserveExtension = new List<hkbGenerator?>();
        foreach ((hkbGenerator? child, int index) in targetNode.m_generators.Select((child, index) => (child, index)))
        {
            string key = ChildLogicalKey(child, extension, "Extension/" + name + "[" + index + "]");
            int available = availablePrimaryKeys.GetValueOrDefault(key);
            if (available > 0)
            {
                availablePrimaryKeys[key] = available - 1;
                continue;
            }
            if (child is not hkbClipGenerator)
                throw new InvalidDataException("Changed primary CMSG '" + name
                    + "' has a non-clip extension-only child that cannot be appended safely.");
            preserveExtension.Add(child);
        }

        CopyCmsgCore(targetNode, primaryNode);
        targetNode.m_generators.Clear();
        targetNode.m_generators.AddRange(primaryNode.m_generators);
        targetNode.m_generators.AddRange(preserveExtension);
        primaryNode.m_generators.AddRange(preserveExtension);
        if (primaryChanged) primaryMappedCmsg++;
        extensionExclusiveClips += preserveExtension.Count;
        string[] expectedChildren = targetNode.m_generators.Select((child, index) => GeneratorSemanticIdentity(
            child, extension, "Expected/" + name + "[" + index + "]")).ToArray();
        expectedMappedCmsg[name] = new
        {
            Core = Fingerprint(CmsgCoreSnapshot(targetNode)),
            Children = expectedChildren,
            ExtensionExclusiveClips = preserveExtension.Count
        };
        cmsgReports.Add(new
        {
            Name = name,
            Resolution = "PrimaryBasePlusExtensionExclusiveClips",
            PrimaryChanged = primaryChanged,
            Mapping = mapping,
            ExtensionOccurrences = candidates.Length,
            PrimaryChildren = primaryNode.m_generators.Count,
            ExtensionExclusiveClips = preserveExtension.Count,
            OutputChildren = targetNode.m_generators.Count
        });
    }
    string[] unusedReplaceNodes = primaryReplaceNodes.Except(usedPrimaryReplaceNodes, StringComparer.Ordinal)
        .Order(StringComparer.Ordinal).ToArray();
    if (unusedReplaceNodes.Length != 0)
        throw new InvalidDataException("PrimaryReplaceNodes contains unused names: "
            + JsonSerializer.Serialize(unusedReplaceNodes));
    if (policy.ExpectedPrimaryChangedCmsgNodes >= 0 && primaryChangedCmsg != policy.ExpectedPrimaryChangedCmsgNodes)
        throw new InvalidDataException("Primary changed-CMSG count mismatch. Expected "
            + policy.ExpectedPrimaryChangedCmsgNodes + ", got " + primaryChangedCmsg + ".");
    if (policy.ExpectedPrimaryAddedCmsgNodes >= 0 && primaryAddedCmsg != policy.ExpectedPrimaryAddedCmsgNodes)
        throw new InvalidDataException("Primary added-CMSG count mismatch. Expected "
            + policy.ExpectedPrimaryAddedCmsgNodes + ", got " + primaryAddedCmsg + ".");
    if (policy.ExpectedPrimaryMappedCmsgNodes >= 0 && primaryMappedCmsg != policy.ExpectedPrimaryMappedCmsgNodes)
        throw new InvalidDataException("Primary mapped-CMSG count mismatch. Expected "
            + policy.ExpectedPrimaryMappedCmsgNodes + ", got " + primaryMappedCmsg + ".");
    if (policy.ExpectedExtensionExclusiveClips >= 0 && extensionExclusiveClips != policy.ExpectedExtensionExclusiveClips)
        throw new InvalidDataException("Extension-exclusive clip count mismatch. Expected "
            + policy.ExpectedExtensionExclusiveClips + ", got " + extensionExclusiveClips + ".");

    Dictionary<string, hkbStateMachine> baseMachines = UniqueNamed(
        baseline.Objects.OfType<hkbStateMachine>(), node => node.m_name, out object[] baseMachineDuplicates);
    Dictionary<string, hkbStateMachine> primaryMachines = UniqueNamed(
        primary.Objects.OfType<hkbStateMachine>(), node => node.m_name, out object[] primaryMachineDuplicates);
    Dictionary<string, hkbStateMachine> extensionMachines = UniqueNamed(
        extension.Objects.OfType<hkbStateMachine>(), node => node.m_name, out object[] extensionMachineDuplicates);
    if (baseMachineDuplicates.Length != 0 || primaryMachineDuplicates.Length != 0 || extensionMachineDuplicates.Length != 0)
        throw new InvalidDataException("State-machine names must be unique in all three graphs.");
    int changedStateMachines = 0;
    var stateReports = new List<object>();
    foreach (string name in baseMachines.Keys.Union(primaryMachines.Keys, StringComparer.Ordinal).Order(StringComparer.Ordinal))
    {
        baseMachines.TryGetValue(name, out hkbStateMachine? baseMachine);
        primaryMachines.TryGetValue(name, out hkbStateMachine? primaryMachine);
        string? baseFingerprint = baseMachine is null ? null : Fingerprint(StateMachineSnapshot(baseMachine));
        string? primaryFingerprint = primaryMachine is null ? null : Fingerprint(StateMachineSnapshot(primaryMachine));
        if (string.Equals(baseFingerprint, primaryFingerprint, StringComparison.Ordinal)) continue;
        if (baseMachine is null || primaryMachine is null || !extensionMachines.TryGetValue(name, out hkbStateMachine? targetMachine))
            throw new InvalidDataException("Changed primary state machine '" + name
                + "' is not present in base, primary, and extension.");
        if (Fingerprint(StateMachineSnapshot(targetMachine)) != baseFingerprint)
            throw new InvalidDataException("Extension also changes primary-owned state machine '" + name + "'.");

        Dictionary<int, hkbStateMachine.StateInfo> baseStates = baseMachine.m_states.Where(state => state is not null)
            .Select(state => state!).GroupBy(state => state.m_stateId)
            .ToDictionary(group => group.Key, group => group.Single());
        Dictionary<int, hkbStateMachine.StateInfo> targetStates = targetMachine.m_states.Where(state => state is not null)
            .Select(state => state!).GroupBy(state => state.m_stateId)
            .ToDictionary(group => group.Key, group => group.Single());
        var mergedStates = new List<hkbStateMachine.StateInfo?>();
        int addedStates = 0;
        int generatorReplacements = 0;
        foreach (hkbStateMachine.StateInfo? primaryStateNullable in primaryMachine.m_states)
        {
            if (primaryStateNullable is null)
            {
                mergedStates.Add(null);
                continue;
            }
            hkbStateMachine.StateInfo primaryState = primaryStateNullable;
            if (!baseStates.TryGetValue(primaryState.m_stateId, out hkbStateMachine.StateInfo? baseState))
            {
                mergedStates.Add(primaryState);
                addedStates++;
                continue;
            }
            if (!targetStates.TryGetValue(primaryState.m_stateId, out hkbStateMachine.StateInfo? targetState))
                throw new InvalidDataException("Extension state machine '" + name
                    + "' is missing base state ID " + primaryState.m_stateId + ".");
            CopyStateInfoExceptGenerator(targetState, primaryState);
            targetState.m_generator = primaryState.m_generator;
            generatorReplacements++;
            mergedStates.Add(targetState);
        }
        int[] primaryStateIds = primaryMachine.m_states.Where(state => state is not null)
            .Select(state => state!.m_stateId).ToArray();
        hkbStateMachine.StateInfo[] extensionOnlyStates = targetMachine.m_states.Where(state => state is not null
            && !primaryStateIds.Contains(state.m_stateId)).Select(state => state!).ToArray();
        if (extensionOnlyStates.Length != 0)
            throw new InvalidDataException("Extension adds states to primary-owned state machine '" + name + "'.");
        CopyStateMachineCore(targetMachine, primaryMachine);
        targetMachine.m_states = mergedStates;
        changedStateMachines++;
        stateReports.Add(new
        {
            Name = name,
            BaseStates = baseMachine.m_states.Count,
            PrimaryStates = primaryMachine.m_states.Count,
            AddedStates = addedStates,
            GeneratorReplacements = generatorReplacements,
            OutputStates = targetMachine.m_states.Count
        });
    }
    if (policy.ExpectedPrimaryChangedStateMachines >= 0
        && changedStateMachines != policy.ExpectedPrimaryChangedStateMachines)
        throw new InvalidDataException("Primary changed-state-machine count mismatch. Expected "
            + policy.ExpectedPrimaryChangedStateMachines + ", got " + changedStateMachines + ".");

    string?[] expectedEventNames = extension.Strings.m_eventNames.ToArray();
    string?[] expectedAttributeNames = extension.Strings.m_attributeNames.ToArray();
    string?[] expectedVariableNames = extension.Strings.m_variableNames.ToArray();
    string?[] expectedCharacterPropertyNames = extension.Strings.m_characterPropertyNames.ToArray();
    string?[] expectedAnimationNames = extension.Strings.m_animationNames.ToArray();

    string outputFull = Path.GetFullPath(outputPath);
    string reportFull = Path.GetFullPath(reportPath);
    Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
    string temp = outputFull + ".tmp-" + Guid.NewGuid().ToString("N");
    try
    {
        HavokBinarySerializer serializer = new(registry);
        using (FileStream stream = File.Create(temp)) serializer.Write(extension.Root, stream);
        GraphView readback = LoadGraph(registry, temp, "Readback");
        if (!SameStrings(readback.Strings.m_eventNames, expectedEventNames)
            || !SameStrings(readback.Strings.m_attributeNames, expectedAttributeNames)
            || !SameStrings(readback.Strings.m_variableNames, expectedVariableNames)
            || !SameStrings(readback.Strings.m_characterPropertyNames, expectedCharacterPropertyNames)
            || !SameStrings(readback.Strings.m_animationNames, expectedAnimationNames))
            throw new InvalidDataException("Readback string-table verification failed.");
        hkbClipGenerator[] readbackClips = readback.Objects.OfType<hkbClipGenerator>().ToArray();
        hkbClipGenerator[] invalidReadbackClips = readbackClips.Where(clip =>
            clip.m_animationInternalId < 0 || clip.m_animationInternalId >= readback.Strings.m_animationNames.Count).ToArray();
        if (invalidReadbackClips.Length != 0)
            throw new InvalidDataException("Readback contains " + invalidReadbackClips.Length
                + " clips with invalid animation internal IDs.");

        Dictionary<string, hkbStateMachine> readbackMachines = UniqueNamed(
            readback.Objects.OfType<hkbStateMachine>(), node => node.m_name, out object[] readbackMachineDuplicates);
        if (readbackMachineDuplicates.Length != 0) throw new InvalidDataException("Readback state-machine names are duplicated.");
        foreach (object stateReport in stateReports)
        {
            string name = (string)stateReport.GetType().GetProperty("Name")!.GetValue(stateReport)!;
            if (!readbackMachines.TryGetValue(name, out hkbStateMachine? readbackMachine)
                || Fingerprint(StateMachineSnapshot(readbackMachine)) != Fingerprint(StateMachineSnapshot(primaryMachines[name])))
                throw new InvalidDataException("Readback state machine '" + name + "' does not match primary semantics.");
        }

        Dictionary<string, CustomManualSelectorGenerator[]> readbackCmsgGroups = readback.Objects
            .OfType<CustomManualSelectorGenerator>().Where(node => !string.IsNullOrEmpty(node.m_name))
            .GroupBy(node => node.m_name!, StringComparer.Ordinal)
            .ToDictionary(group => group.Key, group => group.ToArray(), StringComparer.Ordinal);
        foreach ((string name, object expectedObject) in expectedMappedCmsg)
        {
            string expectedCore = (string)expectedObject.GetType().GetProperty("Core")!.GetValue(expectedObject)!;
            string[] expectedChildren = (string[])expectedObject.GetType().GetProperty("Children")!.GetValue(expectedObject)!;
            CustomManualSelectorGenerator[] candidates = readbackCmsgGroups.GetValueOrDefault(name, []);
            object[] candidateDetails = candidates.Select(node =>
            {
                string[] children = node.m_generators.Select((child, index) => GeneratorSemanticIdentity(
                    child, readback, "Readback/" + name + "[" + index + "]")).ToArray();
                int firstMismatch = Enumerable.Range(0, Math.Min(children.Length, expectedChildren.Length))
                    .FirstOrDefault(index => !string.Equals(children[index], expectedChildren[index], StringComparison.Ordinal), -1);
                return (object)new
                {
                    CoreMatches = Fingerprint(CmsgCoreSnapshot(node)) == expectedCore,
                    ActualChildren = children.Length,
                    ExpectedChildren = expectedChildren.Length,
                    FirstMismatch = firstMismatch
                };
            }).ToArray();
            int matches = candidates.Count(node =>
                Fingerprint(CmsgCoreSnapshot(node)) == expectedCore
                && node.m_generators.Select((child, index) => GeneratorSemanticIdentity(
                    child, readback, "Readback/" + name + "[" + index + "]"))
                    .SequenceEqual(expectedChildren, StringComparer.Ordinal));
            if (matches < 1)
                throw new InvalidDataException("Readback mapped CMSG '" + name
                    + "' has no exact semantic occurrence. Candidates="
                    + JsonSerializer.Serialize(candidateDetails));
        }
        foreach (string name in primaryCmsg.Keys.Except(baseCmsg.Keys, StringComparer.Ordinal))
            if (!readbackCmsgGroups.ContainsKey(name))
            {
                Dictionary<CustomManualSelectorGenerator, List<CmsgReferenceEdge>> primaryParents = CmsgReferenceEdges(primary);
                throw new InvalidDataException("Readback is missing primary-added CMSG '" + name + "'. Parents="
                    + JsonSerializer.Serialize(primaryParents[primaryCmsg[name]]));
            }

        File.Move(temp, outputFull, true);
        var report = new
        {
            Schema = "EldenNR.HavokGraphMergeTool.ThreeWayPrimaryBehaviorUnionReport.v1",
            Registry = new { Path = registryFull, Sha256 = Sha256File(registryFull) },
            Policy = new { Path = policyFull, Sha256 = Sha256File(policyFull) },
            Base = new { baseline.Path, baseline.Sha256, Objects = baseline.Objects.Count },
            Primary = new { primary.Path, primary.Sha256, Objects = primary.Objects.Count },
            Extension = new { extension.Path, extension.Sha256 },
            Output = new { Path = outputFull, Sha256 = Sha256File(outputFull), Objects = readback.Objects.Count },
            AppendedAnimationNames = appendedAnimationNames,
            InvalidExtensionClipIds = invalidExtensionClipIds,
            RebasedExtensionClipIds = clipRepairs.Length,
            RebasedIdCounts = repairedIdCounts.OrderBy(pair => pair.Key).Select(pair => new { OldId = pair.Key, Count = pair.Value }),
            ClipRepairs = clipRepairs,
            PrimaryChangedManualSelectors = primaryChangedManualSelectors,
            PrimaryAddedManualSelectors = primaryAddedManualSelectors,
            PrimaryMappedManualSelectors = primaryMappedManualSelectors,
            ExtensionExclusiveManualChildren = extensionExclusiveManualChildren,
            ManualSelectors = manualReports,
            ExtensionDuplicateCmsgGroups = duplicateExtensionGroups,
            PrimaryChangedCmsgNodes = primaryChangedCmsg,
            PrimaryAddedCmsgNodes = primaryAddedCmsg,
            PrimaryMappedCmsgNodes = primaryMappedCmsg,
            ExtensionExclusiveClips = extensionExclusiveClips,
            Cmsg = cmsgReports,
            PrimaryChangedStateMachines = changedStateMachines,
            StateMachines = stateReports,
            Verification = new
            {
                ParsedReadback = true,
                PrimaryStringTablesPreserved = true,
                ExtensionAnimationNamesAppended = true,
                AllClipAnimationIdsInRange = true,
                PrimaryCmsgSemanticsPreserved = true,
                ExtensionExclusiveCmsgClipsPreservedSeparately = true,
                PrimaryStateMachineSemanticsPreserved = true,
                PrimaryAddedCmsgNodesReachable = true
            }
        };
        File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine("HavokGraphPrimaryBehaviorUnion|Cmsg=" + primaryMappedCmsg
            + "|ExtensionClips=" + extensionExclusiveClips + "|States=" + changedStateMachines
            + "|ClipIdsRebased=" + clipRepairs.Length + "|Output=" + outputFull + "|Report=" + reportFull);
        return 0;
    }
    finally
    {
        if (File.Exists(temp)) File.Delete(temp);
    }
}

static int SelectiveStateCmsgUnion(
    string registryPath,
    string basePath,
    string primaryPath,
    string sourcePath,
    string policyPath,
    string outputPath,
    string reportPath)
{
    string registryFull = FullFile(registryPath, "Registry");
    string policyFull = FullFile(policyPath, "Policy");
    SelectiveStateCmsgUnionPolicy policy = JsonSerializer.Deserialize<SelectiveStateCmsgUnionPolicy>(
        File.ReadAllText(policyFull), new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
        ?? throw new InvalidDataException("Policy JSON is empty.");
    if (!string.Equals(policy.Schema, "EldenNR.HavokGraphMergeTool.SelectiveStateCmsgUnionPolicy.v1", StringComparison.Ordinal))
        throw new InvalidDataException("Unsupported policy schema: " + policy.Schema);
    RequireHash(Sha256File(registryFull), policy.ExpectedRegistrySha256, "Registry");

    static void RequireUniqueNames(IEnumerable<string> values, string label)
    {
        string[] all = values.ToArray();
        string[] invalid = all.Where(string.IsNullOrWhiteSpace).ToArray();
        string[] duplicates = all.GroupBy(value => value, StringComparer.Ordinal)
            .Where(group => group.Count() != 1).Select(group => group.Key).Order(StringComparer.Ordinal).ToArray();
        if (invalid.Length != 0 || duplicates.Length != 0)
            throw new InvalidDataException(label + " contains blank or duplicate names: "
                + JsonSerializer.Serialize(new { Invalid = invalid, Duplicates = duplicates }));
    }

    RequireUniqueNames(policy.EventNameAppends, nameof(policy.EventNameAppends));
    RequireUniqueNames(policy.VariableNameAppends, nameof(policy.VariableNameAppends));
    RequireUniqueNames(policy.StateMachineStateIds.Keys, nameof(policy.StateMachineStateIds));
    RequireUniqueNames(policy.StateClosureCmsgNames, nameof(policy.StateClosureCmsgNames));
    RequireUniqueNames(policy.CmsgClipUnionNames, nameof(policy.CmsgClipUnionNames));
    foreach ((string machine, List<int> stateIds) in policy.StateMachineStateIds)
        if (stateIds.Count == 0 || stateIds.Distinct().Count() != stateIds.Count)
            throw new InvalidDataException("StateMachineStateIds['" + machine + "'] must contain unique state IDs.");

    HavokTypeRegistry registry = HavokTypeRegistry.Load(registryFull);
    GraphView baseline = LoadGraph(registry, basePath, "Base");
    GraphView primary = LoadGraph(registry, primaryPath, "Primary");
    GraphView source = LoadGraph(registry, sourcePath, "Source");
    RequireHash(baseline.Sha256, policy.ExpectedBaseSha256, "Base");
    RequireHash(primary.Sha256, policy.ExpectedPrimarySha256, "Primary");
    RequireHash(source.Sha256, policy.ExpectedSourceSha256, "Source");

    Dictionary<string, int> primaryTypeCountsBefore = TypeCounts(primary);
    int primaryOriginalAnimationNameCount = primary.Strings.m_animationNames.Count;
    hkbClipGenerator[] primaryInvalidClipsBefore = primary.Objects.OfType<hkbClipGenerator>().Where(clip =>
        clip.m_animationInternalId < 0 || clip.m_animationInternalId >= primary.Strings.m_animationNames.Count).ToArray();
    hkbClipGenerator[] primaryNegativeInvalidClips = primaryInvalidClipsBefore
        .Where(clip => clip.m_animationInternalId < 0).ToArray();
    hkbClipGenerator[] primaryPositiveInvalidClips = primaryInvalidClipsBefore
        .Where(clip => clip.m_animationInternalId >= primaryOriginalAnimationNameCount).ToArray();
    Dictionary<string, int> primaryNegativeInvalidClipFingerprints = FingerprintMultiset(
        primaryNegativeInvalidClips, ClipSnapshot);
    var primaryAnimationRepairNames = primaryPositiveInvalidClips
        .GroupBy(clip => (int)clip.m_animationInternalId)
        .ToDictionary(group => group.Key, group =>
        {
            string[] names = group.Select(clip => !string.IsNullOrEmpty(clip.m_animationName)
                    ? clip.m_animationName!
                    : clip.m_name ?? string.Empty)
                .Distinct(StringComparer.Ordinal).ToArray();
            if (names.Length != 1 || string.IsNullOrEmpty(names[0]))
                throw new InvalidDataException("Primary invalid animation index " + group.Key
                    + " has ambiguous or blank declared names: " + JsonSerializer.Serialize(names));
            return names[0];
        });
    int primaryRepairMaximumId = primaryAnimationRepairNames.Count == 0
        ? primaryOriginalAnimationNameCount - 1 : primaryAnimationRepairNames.Keys.Max();
    var primaryAnimationTableRepairs = new List<object>();
    int primaryAnimationPlaceholderCount = 0;
    for (int index = primaryOriginalAnimationNameCount; index <= primaryRepairMaximumId; index++)
    {
        bool referenced = primaryAnimationRepairNames.TryGetValue(index, out string? declaredName);
        string value = referenced ? declaredName!
            : "__EldenNR_UnusedPrimaryAnimationIndex_" + index.ToString("D5") + "__";
        primary.Strings.m_animationNames.Add(value);
        if (!referenced) primaryAnimationPlaceholderCount++;
        primaryAnimationTableRepairs.Add(new { Index = index, Value = value, Referenced = referenced });
    }
    if (policy.ExpectedPrimaryInvalidAnimationClips >= 0
        && primaryInvalidClipsBefore.Length != policy.ExpectedPrimaryInvalidAnimationClips)
        throw new InvalidDataException("Primary invalid-animation clip count mismatch. Expected "
            + policy.ExpectedPrimaryInvalidAnimationClips + ", got " + primaryInvalidClipsBefore.Length + ".");
    if (policy.ExpectedPrimaryAnimationTableRepairEntries >= 0
        && primaryAnimationTableRepairs.Count != policy.ExpectedPrimaryAnimationTableRepairEntries)
        throw new InvalidDataException("Primary animation-table repair-entry count mismatch. Expected "
            + policy.ExpectedPrimaryAnimationTableRepairEntries + ", got " + primaryAnimationTableRepairs.Count + ".");
    if (policy.ExpectedPrimaryAnimationTablePlaceholderEntries >= 0
        && primaryAnimationPlaceholderCount != policy.ExpectedPrimaryAnimationTablePlaceholderEntries)
        throw new InvalidDataException("Primary animation-table placeholder count mismatch. Expected "
            + policy.ExpectedPrimaryAnimationTablePlaceholderEntries + ", got " + primaryAnimationPlaceholderCount + ".");

    hkbBehaviorGraphData baseData = baseline.Graph.m_data
        ?? throw new InvalidDataException("Base behavior graph has no data object.");
    hkbBehaviorGraphData primaryData = primary.Graph.m_data
        ?? throw new InvalidDataException("Primary behavior graph has no data object.");
    hkbBehaviorGraphData sourceData = source.Graph.m_data
        ?? throw new InvalidDataException("Source behavior graph has no data object.");
    hkbVariableValueSet baseInitials = baseData.m_variableInitialValues
        ?? throw new InvalidDataException("Base behavior graph has no variable initial values.");
    hkbVariableValueSet primaryInitials = primaryData.m_variableInitialValues
        ?? throw new InvalidDataException("Primary behavior graph has no variable initial values.");
    hkbVariableValueSet sourceInitials = sourceData.m_variableInitialValues
        ?? throw new InvalidDataException("Source behavior graph has no variable initial values.");

    string?[] baseEvents = baseline.Strings.m_eventNames.ToArray();
    string?[] baseVariables = baseline.Strings.m_variableNames.ToArray();
    string?[] baseAnimations = baseline.Strings.m_animationNames.ToArray();
    if (!SameStrings(primary.Strings.m_eventNames, baseEvents)
        || !SameStrings(primary.Strings.m_variableNames, baseVariables))
        throw new InvalidDataException("Primary event and variable tables must exactly match the base before scoped appends.");
    if (!source.Strings.m_eventNames.Take(baseEvents.Length).SequenceEqual(baseEvents, StringComparer.Ordinal)
        || !source.Strings.m_variableNames.Take(baseVariables.Length).SequenceEqual(baseVariables, StringComparer.Ordinal))
        throw new InvalidDataException("Source event and variable tables must preserve the base tables as exact prefixes.");
    if (!primary.Strings.m_animationNames.Take(baseAnimations.Length).SequenceEqual(baseAnimations, StringComparer.Ordinal)
        || !source.Strings.m_animationNames.Take(baseAnimations.Length).SequenceEqual(baseAnimations, StringComparer.Ordinal))
        throw new InvalidDataException("Primary and source animation tables must preserve the base table as an exact prefix.");

    string[] baseEventInfos = baseData.m_eventInfos.Select(value => Fingerprint(EventInfoSnapshot(value))).ToArray();
    string[] primaryEventInfosBefore = primaryData.m_eventInfos.Select(value => Fingerprint(EventInfoSnapshot(value))).ToArray();
    string[] sourceEventInfos = sourceData.m_eventInfos.Select(value => Fingerprint(EventInfoSnapshot(value))).ToArray();
    if (baseData.m_eventInfos.Count != baseEvents.Length
        || !primaryEventInfosBefore.SequenceEqual(baseEventInfos, StringComparer.Ordinal)
        || !sourceEventInfos.Take(baseEventInfos.Length).SequenceEqual(baseEventInfos, StringComparer.Ordinal))
        throw new InvalidDataException("Event metadata does not preserve the base event table one-to-one.");

    string[] baseVariableInfos = baseData.m_variableInfos.Select(value => Fingerprint(VariableInfoSnapshot(value))).ToArray();
    string[] baseVariableBounds = baseData.m_variableBounds.Select(value => Fingerprint(VariableBoundsSnapshot(value))).ToArray();
    string[] baseVariableValues = baseInitials.m_wordVariableValues.Select(value => Fingerprint(VariableValueSnapshot(value))).ToArray();
    string[] primaryVariableInfosBefore = primaryData.m_variableInfos.Select(value => Fingerprint(VariableInfoSnapshot(value))).ToArray();
    string[] primaryVariableBoundsBefore = primaryData.m_variableBounds.Select(value => Fingerprint(VariableBoundsSnapshot(value))).ToArray();
    string[] primaryVariableValuesBefore = primaryInitials.m_wordVariableValues.Select(value => Fingerprint(VariableValueSnapshot(value))).ToArray();
    string[] sourceVariableInfos = sourceData.m_variableInfos.Select(value => Fingerprint(VariableInfoSnapshot(value))).ToArray();
    string[] sourceVariableBounds = sourceData.m_variableBounds.Select(value => Fingerprint(VariableBoundsSnapshot(value))).ToArray();
    string[] sourceVariableValues = sourceInitials.m_wordVariableValues.Select(value => Fingerprint(VariableValueSnapshot(value))).ToArray();
    if (baseVariableInfos.Length != baseVariables.Length || baseVariableBounds.Length != baseVariables.Length
        || baseVariableValues.Length != baseVariables.Length
        || !primaryVariableInfosBefore.SequenceEqual(baseVariableInfos, StringComparer.Ordinal)
        || !primaryVariableBoundsBefore.SequenceEqual(baseVariableBounds, StringComparer.Ordinal)
        || !primaryVariableValuesBefore.SequenceEqual(baseVariableValues, StringComparer.Ordinal)
        || !sourceVariableInfos.Take(baseVariables.Length).SequenceEqual(baseVariableInfos, StringComparer.Ordinal)
        || !sourceVariableBounds.Take(baseVariables.Length).SequenceEqual(baseVariableBounds, StringComparer.Ordinal)
        || !sourceVariableValues.Take(baseVariables.Length).SequenceEqual(baseVariableValues, StringComparer.Ordinal))
        throw new InvalidDataException("Variable metadata does not preserve the base variable table one-to-one.");
    if (JsonSerializer.Serialize(primaryInitials.m_quadVariableValues) != JsonSerializer.Serialize(baseInitials.m_quadVariableValues)
        || JsonSerializer.Serialize(primaryInitials.m_variantVariableValues) != JsonSerializer.Serialize(baseInitials.m_variantVariableValues))
        throw new InvalidDataException("Primary non-word variable initial values differ from base.");

    var allowedEventIds = new HashSet<int>();
    for (int offset = 0; offset < policy.EventNameAppends.Count; offset++)
    {
        int index = baseEvents.Length + offset;
        string expected = policy.EventNameAppends[offset];
        if (index >= source.Strings.m_eventNames.Count
            || !string.Equals(source.Strings.m_eventNames[index], expected, StringComparison.Ordinal))
            throw new InvalidDataException("Source event index " + index + " is not the declared append '" + expected + "'.");
        primary.Strings.m_eventNames.Add(expected);
        primaryData.m_eventInfos.Add(sourceData.m_eventInfos[index]);
        allowedEventIds.Add(index);
    }

    var allowedVariableIds = new HashSet<int>();
    for (int offset = 0; offset < policy.VariableNameAppends.Count; offset++)
    {
        int index = baseVariables.Length + offset;
        string expected = policy.VariableNameAppends[offset];
        if (index >= source.Strings.m_variableNames.Count
            || !string.Equals(source.Strings.m_variableNames[index], expected, StringComparison.Ordinal))
            throw new InvalidDataException("Source variable index " + index + " is not the declared append '" + expected + "'.");
        if (index >= sourceData.m_variableInfos.Count || index >= sourceData.m_variableBounds.Count
            || index >= sourceInitials.m_wordVariableValues.Count)
            throw new InvalidDataException("Source variable metadata is incomplete at index " + index + ".");
        primary.Strings.m_variableNames.Add(expected);
        primaryData.m_variableInfos.Add(sourceData.m_variableInfos[index]);
        primaryData.m_variableBounds.Add(sourceData.m_variableBounds[index]);
        primaryInitials.m_wordVariableValues.Add(sourceInitials.m_wordVariableValues[index]);
        allowedVariableIds.Add(index);
    }

    Dictionary<string, hkbStateMachine> baseMachines = UniqueNamed(
        baseline.Objects.OfType<hkbStateMachine>(), node => node.m_name, out object[] baseMachineDuplicates);
    Dictionary<string, hkbStateMachine> primaryMachines = UniqueNamed(
        primary.Objects.OfType<hkbStateMachine>(), node => node.m_name, out object[] primaryMachineDuplicates);
    Dictionary<string, hkbStateMachine> sourceMachines = UniqueNamed(
        source.Objects.OfType<hkbStateMachine>(), node => node.m_name, out object[] sourceMachineDuplicates);
    if (baseMachineDuplicates.Length != 0 || primaryMachineDuplicates.Length != 0 || sourceMachineDuplicates.Length != 0)
        throw new InvalidDataException("State-machine names must be unique in base, primary, and source.");

    var selectedMachineNames = policy.StateMachineStateIds.Keys.ToHashSet(StringComparer.Ordinal);
    Dictionary<string, int> unselectedStateMachinesBefore = FingerprintMultiset(
        primary.Objects.OfType<hkbStateMachine>().Where(node => !selectedMachineNames.Contains(node.m_name ?? string.Empty)),
        StateMachineSnapshot);
    var closureRoots = new List<IHavokObject?>();
    var stateReports = new List<object>();
    int addedStateCount = 0;
    int addedWildcardCount = 0;
    foreach ((string name, List<int> expectedStateIds) in policy.StateMachineStateIds.OrderBy(pair => pair.Key, StringComparer.Ordinal))
    {
        if (!baseMachines.TryGetValue(name, out hkbStateMachine? baseMachine)
            || !primaryMachines.TryGetValue(name, out hkbStateMachine? primaryMachine)
            || !sourceMachines.TryGetValue(name, out hkbStateMachine? sourceMachine))
            throw new InvalidDataException("Selected state machine '" + name + "' is missing from base, primary, or source.");
        if (Fingerprint(StateMachineSnapshot(primaryMachine)) != Fingerprint(StateMachineSnapshot(baseMachine)))
            throw new InvalidDataException("Primary selected state machine '" + name + "' does not exactly match base.");
        if (Fingerprint(StateMachineCoreSnapshot(sourceMachine)) != Fingerprint(StateMachineCoreSnapshot(baseMachine)))
            throw new InvalidDataException("Source selected state machine '" + name + "' changes base core fields.");

        Dictionary<int, hkbStateMachine.StateInfo> baseStates = baseMachine.m_states.Where(value => value is not null)
            .Select(value => value!).GroupBy(value => value.m_stateId).ToDictionary(group => group.Key, group => group.Single());
        Dictionary<int, hkbStateMachine.StateInfo> primaryStates = primaryMachine.m_states.Where(value => value is not null)
            .Select(value => value!).GroupBy(value => value.m_stateId).ToDictionary(group => group.Key, group => group.Single());
        Dictionary<int, hkbStateMachine.StateInfo> sourceStates = sourceMachine.m_states.Where(value => value is not null)
            .Select(value => value!).GroupBy(value => value.m_stateId).ToDictionary(group => group.Key, group => group.Single());
        foreach ((int stateId, hkbStateMachine.StateInfo baseState) in baseStates)
            if (!primaryStates.TryGetValue(stateId, out hkbStateMachine.StateInfo? primaryState)
                || !sourceStates.TryGetValue(stateId, out hkbStateMachine.StateInfo? sourceState)
                || Fingerprint(StateInfoSnapshot(primaryState)) != Fingerprint(StateInfoSnapshot(baseState))
                || Fingerprint(StateInfoSnapshot(sourceState)) != Fingerprint(StateInfoSnapshot(baseState)))
                throw new InvalidDataException("Selected state machine '" + name
                    + "' does not preserve base state ID " + stateId + " exactly on both sides.");
        int[] actualAddedStateIds = sourceMachine.m_states.Where(value => value is not null
            && !baseStates.ContainsKey(value.m_stateId)).Select(value => value!.m_stateId).ToArray();
        if (!actualAddedStateIds.SequenceEqual(expectedStateIds))
            throw new InvalidDataException("Selected state machine '" + name + "' source-only state IDs differ from policy: "
                + JsonSerializer.Serialize(new { Expected = expectedStateIds, Actual = actualAddedStateIds }));
        foreach (int stateId in actualAddedStateIds)
        {
            hkbStateMachine.StateInfo state = sourceStates[stateId];
            primaryMachine.m_states.Add(state);
            closureRoots.Add(state);
            addedStateCount++;
        }

        hkbStateMachine.TransitionInfo[] baseWildcard = baseMachine.m_wildcardTransitions?.m_transitions.ToArray() ?? [];
        hkbStateMachine.TransitionInfo[] primaryWildcard = primaryMachine.m_wildcardTransitions?.m_transitions.ToArray() ?? [];
        hkbStateMachine.TransitionInfo[] sourceWildcard = sourceMachine.m_wildcardTransitions?.m_transitions.ToArray() ?? [];
        string[] baseWildcardKeys = baseWildcard.Select(value => Fingerprint(TransitionSnapshot(value))).ToArray();
        string[] primaryWildcardKeys = primaryWildcard.Select(value => Fingerprint(TransitionSnapshot(value))).ToArray();
        string[] sourceWildcardKeys = sourceWildcard.Select(value => Fingerprint(TransitionSnapshot(value))).ToArray();
        if (!primaryWildcardKeys.SequenceEqual(baseWildcardKeys, StringComparer.Ordinal)
            || !IsSubsequence(baseWildcardKeys, sourceWildcardKeys))
            throw new InvalidDataException("Selected state machine '" + name
                + "' wildcard transitions do not preserve the base sequence.");
        int[] insertedWildcard = InsertedIndexes(baseWildcardKeys, sourceWildcardKeys);
        primaryMachine.m_wildcardTransitions ??= new hkbStateMachine.TransitionInfoArray();
        foreach (int index in insertedWildcard)
        {
            hkbStateMachine.TransitionInfo transition = sourceWildcard[index];
            if (!allowedEventIds.Contains(transition.m_eventId)
                || !expectedStateIds.Contains(transition.m_toStateId))
                throw new InvalidDataException("Selected state machine '" + name
                    + "' adds a wildcard transition outside the declared event/state closure: "
                    + JsonSerializer.Serialize(TransitionSnapshot(transition)));
            primaryMachine.m_wildcardTransitions.m_transitions.Add(transition);
            closureRoots.Add(transition);
            addedWildcardCount++;
        }
        stateReports.Add(new
        {
            Name = name,
            BaseStates = baseMachine.m_states.Count,
            AddedStateIds = actualAddedStateIds,
            AddedWildcardTransitions = insertedWildcard.Length,
            OutputStates = primaryMachine.m_states.Count
        });
    }
    if (policy.ExpectedAddedStates >= 0 && addedStateCount != policy.ExpectedAddedStates)
        throw new InvalidDataException("Added state count mismatch. Expected " + policy.ExpectedAddedStates
            + ", got " + addedStateCount + ".");
    if (policy.ExpectedAddedWildcardTransitions >= 0 && addedWildcardCount != policy.ExpectedAddedWildcardTransitions)
        throw new InvalidDataException("Added wildcard-transition count mismatch. Expected "
            + policy.ExpectedAddedWildcardTransitions + ", got " + addedWildcardCount + ".");

    HashSet<IHavokObject> stateClosure = ReachableHavokObjects(closureRoots);
    CustomManualSelectorGenerator[] stateClosureCmsg = stateClosure.OfType<CustomManualSelectorGenerator>().ToArray();
    string[] actualClosureCmsgNames = stateClosureCmsg.Select(value => value.m_name ?? "<null>")
        .Order(StringComparer.Ordinal).ToArray();
    string[] expectedClosureCmsgNames = policy.StateClosureCmsgNames.Order(StringComparer.Ordinal).ToArray();
    if (!actualClosureCmsgNames.SequenceEqual(expectedClosureCmsgNames, StringComparer.Ordinal))
        throw new InvalidDataException("State-generator CMSG closure differs from policy: "
            + JsonSerializer.Serialize(new { Expected = expectedClosureCmsgNames, Actual = actualClosureCmsgNames }));
    foreach (hkbVariableBindingSet.Binding binding in stateClosure.OfType<hkbVariableBindingSet.Binding>())
        if (binding.m_bindingType == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE
            && binding.m_variableIndex >= baseVariables.Length && !allowedVariableIds.Contains(binding.m_variableIndex))
            throw new InvalidDataException("State closure references undeclared variable index " + binding.m_variableIndex
                + " at member path '" + binding.m_memberPath + "'.");
    foreach (IHavokObject value in stateClosure)
        foreach (FieldInfo field in value.GetType().GetFields(BindingFlags.Instance | BindingFlags.Public))
        {
            if (field.FieldType != typeof(int) || field.GetValue(value) is not int id) continue;
            if (field.Name.Contains("EventId", StringComparison.OrdinalIgnoreCase)
                && id >= baseEvents.Length && !allowedEventIds.Contains(id))
                throw new InvalidDataException("State closure field " + value.GetType().Name + "." + field.Name
                    + " references undeclared event index " + id + ".");
            if (field.Name.Contains("VariableIndex", StringComparison.OrdinalIgnoreCase)
                && value is not hkbVariableBindingSet.Binding
                && id >= baseVariables.Length && !allowedVariableIds.Contains(id))
                throw new InvalidDataException("State closure field " + value.GetType().Name + "." + field.Name
                    + " references undeclared variable index " + id + ".");
        }

    Dictionary<string, CustomManualSelectorGenerator> baseCmsg = UniqueNamed(
        baseline.Objects.OfType<CustomManualSelectorGenerator>(), node => node.m_name, out object[] baseCmsgDuplicates);
    Dictionary<string, CustomManualSelectorGenerator> primaryCmsg = UniqueNamed(
        primary.Objects.OfType<CustomManualSelectorGenerator>(), node => node.m_name, out object[] primaryCmsgDuplicates);
    Dictionary<string, CustomManualSelectorGenerator> sourceCmsg = UniqueNamed(
        source.Objects.OfType<CustomManualSelectorGenerator>(), node => node.m_name, out object[] sourceCmsgDuplicates);
    var selectedExistingCmsgNames = policy.CmsgClipUnionNames.ToHashSet(StringComparer.Ordinal);
    static string[] DuplicateNames(object[] duplicates) => duplicates.Select(value =>
        (string)value.GetType().GetProperty("Name")!.GetValue(value)!).ToArray();
    string[] relevantDuplicateCmsgNames = DuplicateNames(baseCmsgDuplicates)
        .Concat(DuplicateNames(primaryCmsgDuplicates))
        .Concat(DuplicateNames(sourceCmsgDuplicates))
        .Where(selectedExistingCmsgNames.Contains).Distinct(StringComparer.Ordinal).Order(StringComparer.Ordinal).ToArray();
    if (relevantDuplicateCmsgNames.Length != 0)
        throw new InvalidDataException("Selected CMSG names are duplicated: "
            + JsonSerializer.Serialize(relevantDuplicateCmsgNames));
    foreach (string name in policy.StateClosureCmsgNames)
        if (primary.Objects.OfType<CustomManualSelectorGenerator>()
            .Any(node => string.Equals(node.m_name, name, StringComparison.Ordinal)))
            throw new InvalidDataException("State-closure CMSG '" + name
                + "' already exists in primary and would create an ambiguous duplicate.");
    var allowedCmsgNames = policy.CmsgClipUnionNames.Concat(policy.StateClosureCmsgNames)
        .ToHashSet(StringComparer.Ordinal);
    Dictionary<string, int> unselectedCmsgBefore = FingerprintMultiset(
        primary.Objects.OfType<CustomManualSelectorGenerator>()
            .Where(node => !allowedCmsgNames.Contains(node.m_name ?? string.Empty)), CmsgSnapshot);
    var clipPlans = new List<(CustomManualSelectorGenerator Target, hkbClipGenerator SourceClip,
        string Node, int SourceChildIndex, string Identity)>();
    var cmsgReports = new List<object>();
    var primaryCmsgCoreBefore = new Dictionary<string, string>(StringComparer.Ordinal);
    foreach (string name in policy.CmsgClipUnionNames.Order(StringComparer.Ordinal))
    {
        if (!baseCmsg.TryGetValue(name, out CustomManualSelectorGenerator? baseNode)
            || !primaryCmsg.TryGetValue(name, out CustomManualSelectorGenerator? primaryNode)
            || !sourceCmsg.TryGetValue(name, out CustomManualSelectorGenerator? sourceNode))
            throw new InvalidDataException("Selected CMSG '" + name + "' is missing from base, primary, or source.");
        string baseCore = Fingerprint(CmsgCoreSnapshot(baseNode));
        if (Fingerprint(CmsgCoreSnapshot(primaryNode)) != baseCore
            || Fingerprint(CmsgCoreSnapshot(sourceNode)) != baseCore)
            throw new InvalidDataException("Selected CMSG '" + name + "' changes non-child core fields.");
        primaryCmsgCoreBefore[name] = baseCore;
        string[] baseChildren = baseNode.m_generators.Select((child, index) => GeneratorSemanticIdentity(
            child, baseline, "Base/" + name + "[" + index + "]")).ToArray();
        string[] primaryChildren = primaryNode.m_generators.Select((child, index) => GeneratorSemanticIdentity(
            child, primary, "Primary/" + name + "[" + index + "]")).ToArray();
        string[] sourceChildren = sourceNode.m_generators.Select((child, index) => GeneratorSemanticIdentity(
            child, source, "Source/" + name + "[" + index + "]")).ToArray();
        if (!IsSubsequence(baseChildren, primaryChildren) || !IsSubsequence(baseChildren, sourceChildren))
            throw new InvalidDataException("Selected CMSG '" + name + "' does not preserve the base child sequence.");
        int[] primaryInserted = InsertedIndexes(baseChildren, primaryChildren);
        int[] sourceInserted = InsertedIndexes(baseChildren, sourceChildren);
        var availablePrimary = primaryInserted.Select(index => primaryChildren[index])
            .GroupBy(value => value, StringComparer.Ordinal)
            .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);
        int planned = 0;
        foreach (int sourceChildIndex in sourceInserted)
        {
            string identity = sourceChildren[sourceChildIndex];
            int available = availablePrimary.GetValueOrDefault(identity);
            if (available > 0)
            {
                availablePrimary[identity] = available - 1;
                continue;
            }
            if (sourceNode.m_generators[sourceChildIndex] is not hkbClipGenerator sourceClip)
                throw new InvalidDataException("Selected CMSG '" + name + "' source insertion at index "
                    + sourceChildIndex + " is not a direct clip.");
            clipPlans.Add((primaryNode, sourceClip, name, sourceChildIndex, identity));
            planned++;
        }
        cmsgReports.Add(new
        {
            Name = name,
            BaseChildren = baseChildren.Length,
            PrimaryInsertedClips = primaryInserted.Length,
            SourceInsertedClips = sourceInserted.Length,
            PlannedAppendedClips = planned
        });
    }

    hkbClipGenerator[] closureClips = stateClosure.OfType<hkbClipGenerator>().ToArray();
    hkbClipGenerator[] requiredSourceClips = closureClips.Concat(clipPlans.Select(value => value.SourceClip))
        .Distinct<hkbClipGenerator>(ReferenceEqualityComparer.Instance).ToArray();
    string?[] sourceAnimations = source.Strings.m_animationNames.ToArray();
    int primaryAnimationCountBefore = primary.Strings.m_animationNames.Count;
    var sourceToPrimaryAnimation = new Dictionary<int, int>();
    var appendedAnimationNames = new List<string>();
    foreach (hkbClipGenerator clip in requiredSourceClips)
    {
        int sourceId = clip.m_animationInternalId;
        if (sourceId < 0 || sourceId >= sourceAnimations.Length || sourceAnimations[sourceId] is not string value)
            throw new InvalidDataException("Required source clip '" + clip.m_name
                + "' has invalid animation index " + sourceId + ".");
        if (sourceToPrimaryAnimation.ContainsKey(sourceId)) continue;
        int primaryId = primary.Strings.m_animationNames.FindIndex(item => string.Equals(item, value, StringComparison.Ordinal));
        if (primaryId < 0)
        {
            primaryId = primary.Strings.m_animationNames.Count;
            if (primaryId > short.MaxValue) throw new InvalidDataException("Primary animation index exceeds Int16 range.");
            primary.Strings.m_animationNames.Add(value);
            appendedAnimationNames.Add(value);
        }
        sourceToPrimaryAnimation[sourceId] = primaryId;
    }
    if (policy.ExpectedAppendedAnimationNames >= 0
        && appendedAnimationNames.Count != policy.ExpectedAppendedAnimationNames)
        throw new InvalidDataException("Appended animation-name count mismatch. Expected "
            + policy.ExpectedAppendedAnimationNames + ", got " + appendedAnimationNames.Count + ".");
    foreach (hkbClipGenerator clip in closureClips)
        clip.m_animationInternalId = checked((short)sourceToPrimaryAnimation[clip.m_animationInternalId]);

    var appendedClipReports = new List<object>();
    foreach ((CustomManualSelectorGenerator targetNode, hkbClipGenerator sourceClip,
        string node, int sourceChildIndex, string identity) in clipPlans)
    {
        int sourceId = sourceClip.m_animationInternalId;
        int primaryId = sourceToPrimaryAnimation[sourceId];
        hkbClipGenerator clone = CloneClip(sourceClip, checked((short)primaryId),
            "Source/" + node + "[" + sourceChildIndex + "]");
        targetNode.m_generators.Add(clone);
        appendedClipReports.Add(new
        {
            Node = node,
            SourceChildIndex = sourceChildIndex,
            sourceClip.m_name,
            sourceClip.m_animationName,
            AnimationTableValue = sourceAnimations[sourceId],
            SourceAnimationInternalId = sourceId,
            PrimaryAnimationInternalId = primaryId,
            SemanticIdentity = identity
        });
    }
    if (policy.ExpectedAppendedClips >= 0 && appendedClipReports.Count != policy.ExpectedAppendedClips)
        throw new InvalidDataException("Appended CMSG clip count mismatch. Expected "
            + policy.ExpectedAppendedClips + ", got " + appendedClipReports.Count + ".");

    var expectedMachineFingerprints = policy.StateMachineStateIds.Keys.ToDictionary(
        name => name, name => Fingerprint(StateMachineSnapshot(primaryMachines[name])), StringComparer.Ordinal);
    var expectedCmsgChildren = policy.CmsgClipUnionNames.ToDictionary(
        name => name,
        name => primaryCmsg[name].m_generators.Select((child, index) => GeneratorSemanticIdentity(
            child, primary, "Expected/" + name + "[" + index + "]")).ToArray(), StringComparer.Ordinal);
    var expectedClosureCmsgFingerprints = stateClosureCmsg.ToDictionary(
        node => node.m_name!, node => Fingerprint(CmsgSnapshot(node)), StringComparer.Ordinal);
    string?[] expectedEventNames = primary.Strings.m_eventNames.ToArray();
    string?[] expectedAttributeNames = primary.Strings.m_attributeNames.ToArray();
    string?[] expectedVariableNames = primary.Strings.m_variableNames.ToArray();
    string?[] expectedCharacterPropertyNames = primary.Strings.m_characterPropertyNames.ToArray();
    string?[] expectedAnimationNames = primary.Strings.m_animationNames.ToArray();
    string[] expectedEventInfos = primaryData.m_eventInfos.Select(value => Fingerprint(EventInfoSnapshot(value))).ToArray();
    string[] expectedVariableInfos = primaryData.m_variableInfos.Select(value => Fingerprint(VariableInfoSnapshot(value))).ToArray();
    string[] expectedVariableBounds = primaryData.m_variableBounds.Select(value => Fingerprint(VariableBoundsSnapshot(value))).ToArray();
    string[] expectedVariableValues = primaryInitials.m_wordVariableValues.Select(value => Fingerprint(VariableValueSnapshot(value))).ToArray();
    string expectedQuadValues = JsonSerializer.Serialize(primaryInitials.m_quadVariableValues);
    string expectedVariantValues = JsonSerializer.Serialize(primaryInitials.m_variantVariableValues);
    string outputFull = Path.GetFullPath(outputPath);
    string reportFull = Path.GetFullPath(reportPath);
    Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
    string temp = outputFull + ".tmp-" + Guid.NewGuid().ToString("N");
    try
    {
        HavokBinarySerializer serializer = new(registry);
        using (FileStream stream = File.Create(temp)) serializer.Write(primary.Root, stream);
        GraphView readback = LoadGraph(registry, temp, "Readback");
        hkbBehaviorGraphData readbackData = readback.Graph.m_data
            ?? throw new InvalidDataException("Readback behavior graph has no data object.");
        hkbVariableValueSet readbackInitials = readbackData.m_variableInitialValues
            ?? throw new InvalidDataException("Readback behavior graph has no variable initial values.");
        if (!SameStrings(readback.Strings.m_eventNames, expectedEventNames)
            || !SameStrings(readback.Strings.m_attributeNames, expectedAttributeNames)
            || !SameStrings(readback.Strings.m_variableNames, expectedVariableNames)
            || !SameStrings(readback.Strings.m_characterPropertyNames, expectedCharacterPropertyNames)
            || !SameStrings(readback.Strings.m_animationNames, expectedAnimationNames))
            throw new InvalidDataException("Readback string-table verification failed.");
        if (!readbackData.m_eventInfos.Select(value => Fingerprint(EventInfoSnapshot(value)))
                .SequenceEqual(expectedEventInfos, StringComparer.Ordinal)
            || !readbackData.m_variableInfos.Select(value => Fingerprint(VariableInfoSnapshot(value)))
                .SequenceEqual(expectedVariableInfos, StringComparer.Ordinal)
            || !readbackData.m_variableBounds.Select(value => Fingerprint(VariableBoundsSnapshot(value)))
                .SequenceEqual(expectedVariableBounds, StringComparer.Ordinal)
            || !readbackInitials.m_wordVariableValues.Select(value => Fingerprint(VariableValueSnapshot(value)))
                .SequenceEqual(expectedVariableValues, StringComparer.Ordinal)
            || JsonSerializer.Serialize(readbackInitials.m_quadVariableValues) != expectedQuadValues
            || JsonSerializer.Serialize(readbackInitials.m_variantVariableValues) != expectedVariantValues)
            throw new InvalidDataException("Readback event/variable metadata verification failed.");

        Dictionary<string, hkbStateMachine> readbackMachines = UniqueNamed(
            readback.Objects.OfType<hkbStateMachine>(), node => node.m_name, out object[] readbackMachineDuplicates);
        if (readbackMachineDuplicates.Length != 0) throw new InvalidDataException("Readback state-machine names are duplicated.");
        foreach ((string name, string expected) in expectedMachineFingerprints)
            if (!readbackMachines.TryGetValue(name, out hkbStateMachine? machine)
                || Fingerprint(StateMachineSnapshot(machine)) != expected)
                throw new InvalidDataException("Readback selected state machine '" + name + "' differs from expected semantics.");
        Dictionary<string, int> unselectedStateMachinesAfter = FingerprintMultiset(
            readback.Objects.OfType<hkbStateMachine>().Where(node => !selectedMachineNames.Contains(node.m_name ?? string.Empty)),
            StateMachineSnapshot);
        if (!SameDictionary(unselectedStateMachinesBefore, unselectedStateMachinesAfter))
            throw new InvalidDataException("Readback changed or added an unselected state machine.");

        Dictionary<string, CustomManualSelectorGenerator> readbackCmsg = UniqueNamed(
            readback.Objects.OfType<CustomManualSelectorGenerator>(), node => node.m_name, out object[] readbackCmsgDuplicates);
        string[] relevantReadbackDuplicateCmsgNames = DuplicateNames(readbackCmsgDuplicates)
            .Where(allowedCmsgNames.Contains).Order(StringComparer.Ordinal).ToArray();
        if (relevantReadbackDuplicateCmsgNames.Length != 0)
            throw new InvalidDataException("Readback selected CMSG names are duplicated: "
                + JsonSerializer.Serialize(relevantReadbackDuplicateCmsgNames));
        foreach (string name in policy.CmsgClipUnionNames)
        {
            if (!readbackCmsg.TryGetValue(name, out CustomManualSelectorGenerator? node)
                || Fingerprint(CmsgCoreSnapshot(node)) != primaryCmsgCoreBefore[name])
                throw new InvalidDataException("Readback selected CMSG '" + name + "' changed core fields.");
            string[] children = node.m_generators.Select((child, index) => GeneratorSemanticIdentity(
                child, readback, "Readback/" + name + "[" + index + "]")).ToArray();
            if (!children.SequenceEqual(expectedCmsgChildren[name], StringComparer.Ordinal))
                throw new InvalidDataException("Readback selected CMSG '" + name + "' child sequence differs.");
        }
        foreach ((string name, string expected) in expectedClosureCmsgFingerprints)
            if (!readbackCmsg.TryGetValue(name, out CustomManualSelectorGenerator? node)
                || Fingerprint(CmsgSnapshot(node)) != expected)
                throw new InvalidDataException("Readback state-closure CMSG '" + name + "' differs from expected semantics.");
        Dictionary<string, int> unselectedCmsgAfter = FingerprintMultiset(
            readback.Objects.OfType<CustomManualSelectorGenerator>()
                .Where(node => !allowedCmsgNames.Contains(node.m_name ?? string.Empty)), CmsgSnapshot);
        if (!SameDictionary(unselectedCmsgBefore, unselectedCmsgAfter))
            throw new InvalidDataException("Readback changed or added an unselected CMSG.");
        hkbClipGenerator[] invalidClips = readback.Objects.OfType<hkbClipGenerator>().Where(clip =>
            clip.m_animationInternalId < 0 || clip.m_animationInternalId >= readback.Strings.m_animationNames.Count).ToArray();
        Dictionary<string, int> readbackInvalidClipFingerprints = FingerprintMultiset(invalidClips, ClipSnapshot);
        if (!SameDictionary(primaryNegativeInvalidClipFingerprints, readbackInvalidClipFingerprints))
            throw new InvalidDataException("Readback changed the primary's negative-sentinel clip set or added new invalid clips: "
                + JsonSerializer.Serialize(new
                {
                    PrimaryInvalid = primaryInvalidClipsBefore.Length,
                    PrimaryNegativeInvalid = primaryNegativeInvalidClips.Length,
                    ReadbackInvalid = invalidClips.Length,
                    PrimaryAnimationNames = primaryAnimationCountBefore,
                    AppendedAnimationNames = appendedAnimationNames.Count,
                    ReadbackAnimationNames = readback.Strings.m_animationNames.Count,
                    PrimaryInvalidIdMinimum = primaryInvalidClipsBefore.Min(clip => (int)clip.m_animationInternalId),
                    PrimaryInvalidIdMaximum = primaryInvalidClipsBefore.Max(clip => (int)clip.m_animationInternalId),
                    PrimaryInvalidUniqueIds = primaryInvalidClipsBefore.Select(clip => (int)clip.m_animationInternalId)
                        .Distinct().Order().ToArray()
                }));
        foreach ((int index, string declaredName) in primaryAnimationRepairNames)
            if (!string.Equals(readback.Strings.m_animationNames[index], declaredName, StringComparison.Ordinal))
                throw new InvalidDataException("Readback primary animation-table repair at index " + index
                    + " does not equal the primary clip-declared name '" + declaredName + "'.");
        Dictionary<string, int> readbackTypeCounts = TypeCounts(readback);
        Dictionary<string, int> actualTypeDeltas = primaryTypeCountsBefore.Keys
            .Union(readbackTypeCounts.Keys, StringComparer.Ordinal)
            .Select(type => new
            {
                Type = type,
                Delta = readbackTypeCounts.GetValueOrDefault(type) - primaryTypeCountsBefore.GetValueOrDefault(type)
            })
            .Where(value => value.Delta != 0)
            .ToDictionary(value => value.Type, value => value.Delta, StringComparer.Ordinal);
        if (!SameDictionary(policy.ExpectedObjectTypeDeltas, actualTypeDeltas))
            throw new InvalidDataException("Readback object-type delta differs from policy: "
                + JsonSerializer.Serialize(new
                {
                    Expected = policy.ExpectedObjectTypeDeltas.OrderBy(pair => pair.Key),
                    Actual = actualTypeDeltas.OrderBy(pair => pair.Key)
                }));

        File.Move(temp, outputFull, true);
        var report = new
        {
            Schema = "EldenNR.HavokGraphMergeTool.SelectiveStateCmsgUnionReport.v1",
            Registry = new { Path = registryFull, Sha256 = Sha256File(registryFull) },
            Policy = new { Path = policyFull, Sha256 = Sha256File(policyFull) },
            Base = new { baseline.Path, baseline.Sha256, Objects = baseline.Objects.Count },
            Primary = new { primary.Path, primary.Sha256, Objects = primary.Objects.Count },
            Source = new { source.Path, source.Sha256, Objects = source.Objects.Count },
            Output = new { Path = outputFull, Sha256 = Sha256File(outputFull), Objects = readback.Objects.Count },
            EventNamesAppended = policy.EventNameAppends,
            VariableNamesAppended = policy.VariableNameAppends,
            AddedStates = addedStateCount,
            AddedWildcardTransitions = addedWildcardCount,
            StateMachines = stateReports,
            StateClosureObjects = stateClosure.Count,
            StateClosureCmsgNames = actualClosureCmsgNames,
            PrimaryOriginalAnimationNames = primaryOriginalAnimationNameCount,
            PrimaryInvalidAnimationClipsBefore = primaryInvalidClipsBefore.Length,
            PrimaryNegativeSentinelAnimationClips = primaryNegativeInvalidClips.Length,
            PrimaryAnimationTableRepairEntries = primaryAnimationTableRepairs.Count,
            PrimaryAnimationTablePlaceholderEntries = primaryAnimationPlaceholderCount,
            PrimaryAnimationTableRepairs = primaryAnimationTableRepairs,
            PrimaryAnimationNamesBefore = primaryAnimationCountBefore,
            AppendedAnimationNames = appendedAnimationNames,
            ReadbackInvalidAnimationClips = invalidClips.Length,
            AddedInvalidAnimationClips = invalidClips.Length - primaryNegativeInvalidClips.Length,
            Cmsg = cmsgReports,
            AppendedClipCount = appendedClipReports.Count,
            AppendedClips = appendedClipReports,
            ObjectTypeDelta = actualTypeDeltas.OrderBy(pair => pair.Key, StringComparer.Ordinal).Select(pair => new
                {
                    Type = pair.Key,
                    Before = primaryTypeCountsBefore.GetValueOrDefault(pair.Key),
                    After = readbackTypeCounts.GetValueOrDefault(pair.Key),
                    Delta = pair.Value
                }).ToArray(),
            Verification = new
            {
                ParsedReadback = true,
                BasePrefixesVerified = true,
                ExactEventAndVariableMetadataAppended = true,
                OnlyDeclaredStateMachinesChanged = true,
                ExactStateGeneratorCmsgClosureVerified = true,
                NoUndeclaredEventOrVariableIndexInStateClosure = true,
                OnlyDeclaredExistingCmsgChanged = true,
                PrimaryAnimationTableRepairedFromClipDeclaredNames = true,
                NoNewInvalidClipAnimationIds = true,
                ExactSerializedObjectTypeDeltaVerified = true
            }
        };
        File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine("HavokGraphSelectiveStateCmsgUnion|States=" + addedStateCount
            + "|Wildcard=" + addedWildcardCount + "|CmsgClips=" + appendedClipReports.Count
            + "|AnimationNames=" + appendedAnimationNames.Count + "|Output=" + outputFull + "|Report=" + reportFull);
        return 0;
    }
    finally
    {
        if (File.Exists(temp)) File.Delete(temp);
    }
}

static int ThreeWayCmsgClipUnion(
    string registryPath,
    string basePath,
    string targetPath,
    string sourcePath,
    string policyPath,
    string outputPath,
    string reportPath)
{
    string registryFull = FullFile(registryPath, "Registry");
    string policyFull = FullFile(policyPath, "Policy");
    ThreeWayCmsgClipUnionPolicy policy = JsonSerializer.Deserialize<ThreeWayCmsgClipUnionPolicy>(
        File.ReadAllText(policyFull), new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
        ?? throw new InvalidDataException("Policy JSON is empty.");
    if (!string.Equals(policy.Schema, "EldenNR.HavokGraphMergeTool.ThreeWayCmsgClipUnionPolicy.v1", StringComparison.Ordinal))
        throw new InvalidDataException("Unsupported policy schema: " + policy.Schema);
    RequireHash(Sha256File(registryFull), policy.ExpectedRegistrySha256, "Registry");

    HavokTypeRegistry registry = HavokTypeRegistry.Load(registryFull);
    GraphView baseline = LoadGraph(registry, basePath, "Base");
    GraphView target = LoadGraph(registry, targetPath, "Target");
    GraphView source = LoadGraph(registry, sourcePath, "Source");
    RequireHash(baseline.Sha256, policy.ExpectedBaseSha256, "Base");
    RequireHash(target.Sha256, policy.ExpectedTargetSha256, "Target");
    RequireHash(source.Sha256, policy.ExpectedSourceSha256, "Source");

    string?[] baseAnimations = baseline.Strings.m_animationNames.ToArray();
    string?[] targetAnimationsBefore = target.Strings.m_animationNames.ToArray();
    string?[] sourceAnimations = source.Strings.m_animationNames.ToArray();
    if (!targetAnimationsBefore.Take(baseAnimations.Length).SequenceEqual(baseAnimations, StringComparer.Ordinal)
        || !sourceAnimations.Take(baseAnimations.Length).SequenceEqual(baseAnimations, StringComparer.Ordinal))
        throw new InvalidDataException("Target and source animation-name tables must both preserve the base table as an exact prefix.");

    var sourceToTargetAnimation = new Dictionary<int, int>();
    for (int index = 0; index < baseAnimations.Length; index++) sourceToTargetAnimation[index] = index;
    var appendedAnimationNames = new List<string>();
    for (int sourceIndex = baseAnimations.Length; sourceIndex < sourceAnimations.Length; sourceIndex++)
    {
        string value = sourceAnimations[sourceIndex]
            ?? throw new InvalidDataException("Source animation-name suffix contains null at index " + sourceIndex + ".");
        int targetIndex = target.Strings.m_animationNames.FindIndex(item => string.Equals(item, value, StringComparison.Ordinal));
        if (targetIndex < 0)
        {
            targetIndex = target.Strings.m_animationNames.Count;
            if (targetIndex > short.MaxValue)
                throw new InvalidDataException("Target animation-name index exceeds Int16 range.");
            target.Strings.m_animationNames.Add(value);
            appendedAnimationNames.Add(value);
        }
        sourceToTargetAnimation[sourceIndex] = targetIndex;
    }
    if (appendedAnimationNames.Count != policy.ExpectedAppendedAnimationNames)
        throw new InvalidDataException("Animation-name append count mismatch. Expected "
            + policy.ExpectedAppendedAnimationNames + ", got " + appendedAnimationNames.Count + ".");

    Dictionary<string, CustomManualSelectorGenerator> baseNodes = UniqueNamed(
        baseline.Objects.OfType<CustomManualSelectorGenerator>(), node => node.m_name, out object[] baseDuplicates);
    Dictionary<string, CustomManualSelectorGenerator> targetNodes = UniqueNamed(
        target.Objects.OfType<CustomManualSelectorGenerator>(), node => node.m_name, out object[] targetDuplicates);
    Dictionary<string, CustomManualSelectorGenerator> sourceNodes = UniqueNamed(
        source.Objects.OfType<CustomManualSelectorGenerator>(), node => node.m_name, out object[] sourceDuplicates);
    if (baseDuplicates.Length != 0 || targetDuplicates.Length != 0 || sourceDuplicates.Length != 0)
        throw new InvalidDataException("CMSG names must be unique in all three graphs: "
            + JsonSerializer.Serialize(new { Base = baseDuplicates, Target = targetDuplicates, Source = sourceDuplicates }));

    var targetWins = policy.TargetWinsNodes.ToHashSet(StringComparer.Ordinal);
    var usedTargetWins = new HashSet<string>(StringComparer.Ordinal);
    Dictionary<string, int> targetTypesBefore = TypeCounts(target);
    Dictionary<string, int> targetStatesBefore = FingerprintMultiset(
        target.Objects.OfType<hkbStateMachine>(), StateMachineSnapshot);
    var targetCoreBefore = targetNodes.ToDictionary(
        pair => pair.Key, pair => Fingerprint(CmsgCoreSnapshot(pair.Value)), StringComparer.Ordinal);
    var targetChildrenBefore = targetNodes.ToDictionary(
        pair => pair.Key,
        pair => pair.Value.m_generators.Select((child, index) => GeneratorSemanticIdentity(
            child, target, "Target/" + pair.Key + "[" + index + "]")).ToArray(),
        StringComparer.Ordinal);

    int sourceChangedNodes = 0;
    var appended = new List<object>();
    var nodeReports = new List<object>();
    IEnumerable<string> sourceNames = baseNodes.Keys.Union(sourceNodes.Keys, StringComparer.Ordinal)
        .Order(StringComparer.Ordinal);
    foreach (string name in sourceNames)
    {
        baseNodes.TryGetValue(name, out CustomManualSelectorGenerator? baseNode);
        sourceNodes.TryGetValue(name, out CustomManualSelectorGenerator? sourceNode);
        string? baseFingerprint = baseNode is null ? null : Fingerprint(CmsgSnapshot(baseNode));
        string? sourceFingerprint = sourceNode is null ? null : Fingerprint(CmsgSnapshot(sourceNode));
        if (string.Equals(baseFingerprint, sourceFingerprint, StringComparison.Ordinal)) continue;
        sourceChangedNodes++;

        if (targetWins.Contains(name))
        {
            usedTargetWins.Add(name);
            nodeReports.Add(new { Name = name, Resolution = "TargetWins", AppendedClips = 0 });
            continue;
        }
        if (baseNode is null || sourceNode is null || !targetNodes.TryGetValue(name, out CustomManualSelectorGenerator? targetNode))
            throw new InvalidDataException("Changed source CMSG '" + name
                + "' is not present in base, target, and source; add it to TargetWinsNodes only after explicit review.");
        if (Fingerprint(CmsgCoreSnapshot(sourceNode)) != Fingerprint(CmsgCoreSnapshot(baseNode)))
            throw new InvalidDataException("Changed source CMSG '" + name
                + "' changes non-child fields; direct-clip union is not safe.");

        string[] baseChildren = baseNode.m_generators.Select((child, index) => GeneratorSemanticIdentity(
            child, baseline, "Base/" + name + "[" + index + "]")).ToArray();
        string[] sourceChildren = sourceNode.m_generators.Select((child, index) => GeneratorSemanticIdentity(
            child, source, "Source/" + name + "[" + index + "]")).ToArray();
        string[] currentTargetChildren = targetNode.m_generators.Select((child, index) => GeneratorSemanticIdentity(
            child, target, "Target/" + name + "[" + index + "]")).ToArray();
        if (!IsSubsequence(baseChildren, sourceChildren) || !IsSubsequence(baseChildren, currentTargetChildren))
            throw new InvalidDataException("Changed source CMSG '" + name
                + "' does not preserve the base child sequence on both sides.");

        int[] sourceInserted = InsertedIndexes(baseChildren, sourceChildren);
        int[] targetInserted = InsertedIndexes(baseChildren, currentTargetChildren);
        var availableTargetInserted = targetInserted.Select(index => currentTargetChildren[index])
            .GroupBy(value => value, StringComparer.Ordinal)
            .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);
        int appendedForNode = 0;
        foreach (int sourceChildIndex in sourceInserted)
        {
            string identity = sourceChildren[sourceChildIndex];
            int available = availableTargetInserted.GetValueOrDefault(identity);
            if (available > 0)
            {
                availableTargetInserted[identity] = available - 1;
                continue;
            }
            if (sourceNode.m_generators[sourceChildIndex] is not hkbClipGenerator sourceClip)
                throw new InvalidDataException("Changed source CMSG '" + name + "' inserted child "
                    + sourceChildIndex + " is not a direct hkbClipGenerator.");
            int sourceAnimationId = sourceClip.m_animationInternalId;
            if (!sourceToTargetAnimation.TryGetValue(sourceAnimationId, out int targetAnimationId))
                throw new InvalidDataException("Changed source CMSG '" + name + "' clip "
                    + sourceChildIndex + " has an unmapped animation internal ID " + sourceAnimationId + ".");
            hkbClipGenerator clone = CloneClip(sourceClip, checked((short)targetAnimationId),
                "Source/" + name + "[" + sourceChildIndex + "]");
            targetNode.m_generators.Add(clone);
            appendedForNode++;
            appended.Add(new
            {
                Node = name,
                SourceChildIndex = sourceChildIndex,
                sourceClip.m_name,
                sourceClip.m_animationName,
                AnimationTableValue = sourceAnimations[sourceAnimationId],
                SourceAnimationInternalId = sourceAnimationId,
                TargetAnimationInternalId = targetAnimationId,
                SemanticIdentity = identity
            });
        }
        nodeReports.Add(new
        {
            Name = name,
            Resolution = "ClipUnion",
            SourceInsertedClips = sourceInserted.Length,
            TargetInsertedClips = targetInserted.Length,
            AppendedClips = appendedForNode
        });
    }

    string[] unusedTargetWins = targetWins.Except(usedTargetWins, StringComparer.Ordinal).Order(StringComparer.Ordinal).ToArray();
    if (unusedTargetWins.Length != 0)
        throw new InvalidDataException("TargetWinsNodes contains names that were not changed by source: "
            + JsonSerializer.Serialize(unusedTargetWins));
    if (sourceChangedNodes != policy.ExpectedSourceChangedNodes)
        throw new InvalidDataException("Changed source CMSG count mismatch. Expected "
            + policy.ExpectedSourceChangedNodes + ", got " + sourceChangedNodes + ".");
    if (appended.Count != policy.ExpectedAppendedClips)
        throw new InvalidDataException("Appended clip count mismatch. Expected "
            + policy.ExpectedAppendedClips + ", got " + appended.Count + ".");

    var expectedChildrenAfter = targetNodes.ToDictionary(
        pair => pair.Key,
        pair => pair.Value.m_generators.Select((child, index) => GeneratorSemanticIdentity(
            child, target, "Expected/" + pair.Key + "[" + index + "]")).ToArray(),
        StringComparer.Ordinal);
    string?[] expectedAnimationsAfter = target.Strings.m_animationNames.ToArray();

    string outputFull = Path.GetFullPath(outputPath);
    string reportFull = Path.GetFullPath(reportPath);
    Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
    string temp = outputFull + ".tmp-" + Guid.NewGuid().ToString("N");
    try
    {
        HavokBinarySerializer serializer = new(registry);
        using (FileStream stream = File.Create(temp)) serializer.Write(target.Root, stream);
        GraphView readback = LoadGraph(registry, temp, "Readback");
        Dictionary<string, CustomManualSelectorGenerator> readbackNodes = UniqueNamed(
            readback.Objects.OfType<CustomManualSelectorGenerator>(), node => node.m_name, out object[] readbackDuplicates);
        if (readbackDuplicates.Length != 0 || !readbackNodes.Keys.ToHashSet(StringComparer.Ordinal)
            .SetEquals(targetNodes.Keys))
            throw new InvalidDataException("Readback changed the target CMSG identity set.");

        if (!SameStrings(readback.Strings.m_eventNames, target.Strings.m_eventNames)
            || !SameStrings(readback.Strings.m_attributeNames, target.Strings.m_attributeNames)
            || !SameStrings(readback.Strings.m_variableNames, target.Strings.m_variableNames)
            || !SameStrings(readback.Strings.m_characterPropertyNames, target.Strings.m_characterPropertyNames)
            || !SameStrings(readback.Strings.m_animationNames, expectedAnimationsAfter))
            throw new InvalidDataException("Readback string-table verification failed.");

        foreach ((string name, CustomManualSelectorGenerator readbackNode) in readbackNodes)
        {
            if (Fingerprint(CmsgCoreSnapshot(readbackNode)) != targetCoreBefore[name])
                throw new InvalidDataException("Readback changed non-child fields for CMSG '" + name + "'.");
            string[] actualChildren = readbackNode.m_generators.Select((child, index) => GeneratorSemanticIdentity(
                child, readback, "Readback/" + name + "[" + index + "]")).ToArray();
            if (!actualChildren.SequenceEqual(expectedChildrenAfter[name], StringComparer.Ordinal))
                throw new InvalidDataException("Readback CMSG child sequence mismatch for '" + name + "'.");
            if (!actualChildren.Take(targetChildrenBefore[name].Length)
                .SequenceEqual(targetChildrenBefore[name], StringComparer.Ordinal))
                throw new InvalidDataException("Readback did not preserve the target child prefix for CMSG '" + name + "'.");
        }

        Dictionary<string, int> readbackStates = FingerprintMultiset(
            readback.Objects.OfType<hkbStateMachine>(), StateMachineSnapshot);
        if (!SameDictionary(targetStatesBefore, readbackStates))
            throw new InvalidDataException("Readback changed an existing state machine.");
        Dictionary<string, int> expectedTypes = new(targetTypesBefore, StringComparer.Ordinal);
        string clipType = typeof(hkbClipGenerator).FullName ?? typeof(hkbClipGenerator).Name;
        expectedTypes[clipType] = expectedTypes.GetValueOrDefault(clipType) + appended.Count;
        Dictionary<string, int> readbackTypes = TypeCounts(readback);
        if (!SameDictionary(expectedTypes, readbackTypes))
            throw new InvalidDataException("Readback object-type delta is not exactly one hkbClipGenerator per appended clip.");

        File.Move(temp, outputFull, true);
        var report = new
        {
            Schema = "EldenNR.HavokGraphMergeTool.ThreeWayCmsgClipUnionReport.v1",
            Registry = new { Path = registryFull, Sha256 = Sha256File(registryFull) },
            Policy = new { Path = policyFull, Sha256 = Sha256File(policyFull) },
            Base = new { baseline.Path, baseline.Sha256, Objects = baseline.Objects.Count },
            Target = new { target.Path, target.Sha256, Objects = targetTypesBefore.Values.Sum() },
            Source = new { source.Path, source.Sha256, Objects = source.Objects.Count },
            Output = new { Path = outputFull, Sha256 = Sha256File(outputFull), Objects = readback.Objects.Count },
            SourceChangedNodes = sourceChangedNodes,
            TargetWinsNodes = usedTargetWins.Order(StringComparer.Ordinal).ToArray(),
            TargetAnimationNamesBefore = targetAnimationsBefore.Length,
            SourceAnimationNames = sourceAnimations.Length,
            AppendedAnimationNames = appendedAnimationNames,
            AppendedClipCount = appended.Count,
            Nodes = nodeReports,
            Appended = appended,
            Verification = new
            {
                ParsedReadback = true,
                ExistingTargetStringTablesPreserved = true,
                ExistingTargetAnimationPrefixPreserved = true,
                ExistingCmsgCoreFieldsPreserved = true,
                ExistingCmsgChildPrefixesPreserved = true,
                ExistingStateMachinesPreserved = true,
                ExactObjectTypeDelta = true,
                AppendedClipsVerified = true
            }
        };
        File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine("HavokGraphCmsgClipUnion|ChangedNodes=" + sourceChangedNodes
            + "|Clips=" + appended.Count + "|AnimationNames=" + appendedAnimationNames.Count
            + "|Output=" + outputFull + "|Report=" + reportFull);
        return 0;
    }
    finally
    {
        if (File.Exists(temp)) File.Delete(temp);
    }
}

static int CrossRegistrySelectedStateUnion(
    string sourceRegistryPath,
    string sourcePath,
    string targetRegistryPath,
    string targetPath,
    string policyPath,
    string outputPath,
    string reportPath)
{
    string sourceRegistryFull = FullFile(sourceRegistryPath, "Source registry");
    string targetRegistryFull = FullFile(targetRegistryPath, "Target registry");
    string policyFull = FullFile(policyPath, "Policy");
    CrossRegistrySelectedStateUnionPolicy policy = JsonSerializer.Deserialize<CrossRegistrySelectedStateUnionPolicy>(
        File.ReadAllText(policyFull), new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
        ?? throw new InvalidDataException("Policy JSON is empty.");
    if (!string.Equals(policy.Schema, "EldenNR.HavokGraphMergeTool.CrossRegistrySelectedStateUnionPolicy.v1", StringComparison.Ordinal))
        throw new InvalidDataException("Unsupported policy schema: " + policy.Schema);
    RequireHash(Sha256File(sourceRegistryFull), policy.ExpectedSourceRegistrySha256, "Source registry");
    RequireHash(Sha256File(targetRegistryFull), policy.ExpectedTargetRegistrySha256, "Target registry");

    HavokTypeRegistry sourceRegistry = HavokTypeRegistry.Load(sourceRegistryFull);
    HavokTypeRegistry targetRegistry = HavokTypeRegistry.Load(targetRegistryFull);
    GraphView source = LoadGraph(sourceRegistry, sourcePath, "Source");
    GraphView target = LoadGraph(targetRegistry, targetPath, "Target");
    RequireHash(source.Sha256, policy.ExpectedSourceSha256, "Source");
    RequireHash(target.Sha256, policy.ExpectedTargetSha256, "Target");

    int targetOriginalAnimationNameCount = target.Strings.m_animationNames.Count;
    hkbClipGenerator[] targetInvalidAnimationClipsBefore = target.Objects.OfType<hkbClipGenerator>()
        .Where(clip => clip.m_animationInternalId < 0
            || clip.m_animationInternalId >= targetOriginalAnimationNameCount).ToArray();
    hkbClipGenerator[] targetNegativeInvalidClipsBefore = targetInvalidAnimationClipsBefore
        .Where(clip => clip.m_animationInternalId < 0).ToArray();
    hkbClipGenerator[] targetPositiveInvalidClipsBefore = targetInvalidAnimationClipsBefore
        .Where(clip => clip.m_animationInternalId >= targetOriginalAnimationNameCount).ToArray();
    Dictionary<string, int> targetNegativeInvalidBefore = FingerprintMultiset(
        targetNegativeInvalidClipsBefore, ClipSnapshot);
    var targetAnimationRepairNames = targetPositiveInvalidClipsBefore
        .GroupBy(clip => (int)clip.m_animationInternalId)
        .ToDictionary(group => group.Key, group =>
        {
            string[] names = group.Select(clip => !string.IsNullOrEmpty(clip.m_animationName)
                    ? clip.m_animationName!
                    : clip.m_name ?? string.Empty)
                .Distinct(StringComparer.Ordinal).ToArray();
            if (names.Length != 1 || string.IsNullOrEmpty(names[0]))
                throw new InvalidDataException("Target invalid animation index " + group.Key
                    + " has ambiguous or blank declared names: " + JsonSerializer.Serialize(names));
            return names[0];
        });
    int targetRepairMaximumId = targetAnimationRepairNames.Count == 0
        ? targetOriginalAnimationNameCount - 1 : targetAnimationRepairNames.Keys.Max();
    var targetAnimationTableRepairs = new List<object>();
    int targetAnimationPlaceholderCount = 0;
    for (int index = targetOriginalAnimationNameCount; index <= targetRepairMaximumId; index++)
    {
        bool referenced = targetAnimationRepairNames.TryGetValue(index, out string? declaredName);
        string value = referenced ? declaredName!
            : "__EldenNR_UnusedTargetAnimationIndex_" + index.ToString("D5") + "__";
        target.Strings.m_animationNames.Add(value);
        if (!referenced) targetAnimationPlaceholderCount++;
        targetAnimationTableRepairs.Add(new { Index = index, Value = value, Referenced = referenced });
    }
    if (policy.ExpectedTargetInvalidAnimationClips >= 0
        && targetInvalidAnimationClipsBefore.Length != policy.ExpectedTargetInvalidAnimationClips)
        throw new InvalidDataException("Target invalid-animation clip count mismatch. Expected "
            + policy.ExpectedTargetInvalidAnimationClips + ", got " + targetInvalidAnimationClipsBefore.Length + ".");
    if (policy.ExpectedTargetAnimationTableRepairEntries >= 0
        && targetAnimationTableRepairs.Count != policy.ExpectedTargetAnimationTableRepairEntries)
        throw new InvalidDataException("Target animation-table repair-entry count mismatch. Expected "
            + policy.ExpectedTargetAnimationTableRepairEntries + ", got " + targetAnimationTableRepairs.Count + ".");
    if (policy.ExpectedTargetAnimationTablePlaceholderEntries >= 0
        && targetAnimationPlaceholderCount != policy.ExpectedTargetAnimationTablePlaceholderEntries)
        throw new InvalidDataException("Target animation-table placeholder count mismatch. Expected "
            + policy.ExpectedTargetAnimationTablePlaceholderEntries + ", got " + targetAnimationPlaceholderCount + ".");

    if (policy.StateMachines.Count == 0)
        throw new InvalidDataException("Policy must select at least one state machine.");
    string[] duplicateMachineSpecs = policy.StateMachines.GroupBy(value => value.TargetMachine, StringComparer.Ordinal)
        .Where(group => group.Count() != 1).Select(group => group.Key).Order(StringComparer.Ordinal).ToArray();
    if (duplicateMachineSpecs.Length != 0)
        throw new InvalidDataException("Policy target state-machine names are duplicated: "
            + JsonSerializer.Serialize(duplicateMachineSpecs));

    Dictionary<string, hkbStateMachine> sourceMachines = UniqueNamed(
        source.Objects.OfType<hkbStateMachine>(), node => node.m_name, out object[] sourceMachineDuplicates);
    Dictionary<string, hkbStateMachine> targetMachines = UniqueNamed(
        target.Objects.OfType<hkbStateMachine>(), node => node.m_name, out object[] targetMachineDuplicates);
    if (sourceMachineDuplicates.Length != 0 || targetMachineDuplicates.Length != 0)
        throw new InvalidDataException("State-machine names must be unique in both source and target graphs.");

    string EventName(GraphView graph, int id, string label)
    {
        if (id < 0) return "<sentinel:" + id + ">";
        if (id >= graph.Strings.m_eventNames.Count || graph.Strings.m_eventNames[id] is not string value)
            throw new InvalidDataException(label + " references invalid or null event index " + id + ".");
        return value;
    }

    static Dictionary<int, string> ResolveNames(
        IEnumerable<int> ids,
        IReadOnlyList<string?> sourceNames,
        string label)
    {
        var result = new Dictionary<int, string>();
        foreach (int id in ids.Where(value => value >= 0).Distinct().Order())
        {
            if (id >= sourceNames.Count || sourceNames[id] is not string value || string.IsNullOrEmpty(value))
                throw new InvalidDataException(label + " reference " + id + " is out of range, null, or blank.");
            result[id] = value;
        }
        return result;
    }

    static Dictionary<string, int> UniqueTargetIndexes(
        IReadOnlyList<string?> values,
        IEnumerable<string> requiredNames,
        string label,
        bool allowDuplicateEquivalentNames = false)
    {
        var result = new Dictionary<string, int>(StringComparer.Ordinal);
        foreach (string name in requiredNames.Distinct(StringComparer.Ordinal))
        {
            int[] indexes = values.Select((value, index) => new { value, index })
                .Where(item => string.Equals(item.value, name, StringComparison.Ordinal))
                .Select(item => item.index).ToArray();
            if (indexes.Length > 1 && !allowDuplicateEquivalentNames)
                throw new InvalidDataException(label + " name '" + name + "' is duplicated at indices "
                    + JsonSerializer.Serialize(indexes) + ".");
            if (indexes.Length != 0) result[name] = indexes[0];
        }
        return result;
    }

    static void RequireExpectedList(string label, List<string>? expected, IReadOnlyList<string> actual)
    {
        if (expected is not null && !actual.SequenceEqual(expected, StringComparer.Ordinal))
            throw new InvalidDataException(label + " differs from policy: "
                + JsonSerializer.Serialize(new { Expected = expected, Actual = actual }));
    }

    var selectedStates = new List<(CrossRegistryStateMachineSpec MachineSpec,
        CrossRegistryStateSpec StateSpec, hkbStateMachine SourceMachine,
        hkbStateMachine TargetMachine, hkbStateMachine.StateInfo State)>();
    var selectedWildcards = new List<(CrossRegistryStateMachineSpec MachineSpec,
        hkbStateMachine SourceMachine, hkbStateMachine TargetMachine,
        hkbStateMachine.TransitionInfo Transition)>();
    var machineReports = new List<object>();
    foreach (CrossRegistryStateMachineSpec machineSpec in policy.StateMachines)
    {
        if (!sourceMachines.TryGetValue(machineSpec.SourceMachine, out hkbStateMachine? sourceMachine)
            || !targetMachines.TryGetValue(machineSpec.TargetMachine, out hkbStateMachine? targetMachine))
            throw new InvalidDataException("Selected state machine is missing: "
                + JsonSerializer.Serialize(new { machineSpec.SourceMachine, machineSpec.TargetMachine }));
        if (machineSpec.States.Count == 0)
            throw new InvalidDataException("Selected state machine '" + machineSpec.SourceMachine + "' has no state specs.");
        if (machineSpec.States.Select(value => value.SourceStateId).Distinct().Count() != machineSpec.States.Count
            || machineSpec.States.Select(value => value.TargetStateId).Distinct().Count() != machineSpec.States.Count
            || machineSpec.States.Select(value => value.SourceStateName).Distinct(StringComparer.Ordinal).Count() != machineSpec.States.Count
            || machineSpec.States.Select(value => value.ExpectedCmsgName).Distinct(StringComparer.Ordinal).Count() != machineSpec.States.Count)
            throw new InvalidDataException("State selection for '" + machineSpec.SourceMachine
                + "' contains duplicate IDs, names, or CMSG names.");

        Dictionary<int, hkbStateMachine.StateInfo> sourceStates = sourceMachine.m_states.Where(value => value is not null)
            .Select(value => value!).GroupBy(value => value.m_stateId)
            .ToDictionary(group => group.Key, group => group.Single());
        hkbStateMachine.StateInfo[] targetExistingStates = targetMachine.m_states.Where(value => value is not null)
            .Select(value => value!).ToArray();
        foreach (CrossRegistryStateSpec stateSpec in machineSpec.States)
        {
            if (!sourceStates.TryGetValue(stateSpec.SourceStateId, out hkbStateMachine.StateInfo? state)
                || !string.Equals(state.m_name, stateSpec.SourceStateName, StringComparison.Ordinal))
                throw new InvalidDataException("Source state selection does not resolve exactly: "
                    + JsonSerializer.Serialize(stateSpec));
            if (state.m_generator is not CustomManualSelectorGenerator cmsg
                || !string.Equals(cmsg.m_name, stateSpec.ExpectedCmsgName, StringComparison.Ordinal))
                throw new InvalidDataException("Selected state '" + stateSpec.SourceStateName
                    + "' does not directly own expected CMSG '" + stateSpec.ExpectedCmsgName + "'.");
            if (targetExistingStates.Any(value => value.m_stateId == stateSpec.TargetStateId
                || string.Equals(value.m_name, stateSpec.SourceStateName, StringComparison.Ordinal)))
                throw new InvalidDataException("Target state ID or semantic name is already occupied: "
                    + JsonSerializer.Serialize(new { machineSpec.TargetMachine, stateSpec.TargetStateId, stateSpec.SourceStateName }));
            if (target.Objects.OfType<CustomManualSelectorGenerator>()
                .Any(value => string.Equals(value.m_name, stateSpec.ExpectedCmsgName, StringComparison.Ordinal)))
                throw new InvalidDataException("Target already contains selected CMSG name '" + stateSpec.ExpectedCmsgName + "'.");
            selectedStates.Add((machineSpec, stateSpec, sourceMachine, targetMachine, state));
        }

        int[] selectedSourceIds = machineSpec.States.Select(value => value.SourceStateId).ToArray();
        hkbStateMachine.TransitionInfo[] wildcards = (sourceMachine.m_wildcardTransitions?.m_transitions ?? [])
            .Where(value => selectedSourceIds.Contains(value.m_toStateId)).ToArray();
        string[] wildcardNames = wildcards.Select(value => EventName(source, value.m_eventId,
            "Wildcard transition in " + machineSpec.SourceMachine)).ToArray();
        if (!wildcardNames.SequenceEqual(machineSpec.ExpectedWildcardEventNames, StringComparer.Ordinal))
            throw new InvalidDataException("Selected wildcard event names differ from policy for '"
                + machineSpec.SourceMachine + "': "
                + JsonSerializer.Serialize(new { Expected = machineSpec.ExpectedWildcardEventNames, Actual = wildcardNames }));
        foreach (hkbStateMachine.TransitionInfo transition in wildcards)
        {
            const hkbStateMachine.TransitionInfo.TransitionFlags nestedFlags =
                hkbStateMachine.TransitionInfo.TransitionFlags.FLAG_FROM_NESTED_STATE_ID_IS_VALID
                | hkbStateMachine.TransitionInfo.TransitionFlags.FLAG_TO_NESTED_STATE_ID_IS_VALID;
            if ((transition.m_flags & nestedFlags) != 0)
                throw new InvalidDataException("Nested-state wildcard migration is outside this command's supported scope.");
            selectedWildcards.Add((machineSpec, sourceMachine, targetMachine, transition));
        }
        machineReports.Add(new
        {
            machineSpec.SourceMachine,
            machineSpec.TargetMachine,
            States = machineSpec.States,
            WildcardEvents = wildcardNames
        });
    }

    if (policy.ExpectedAddedStates >= 0 && selectedStates.Count != policy.ExpectedAddedStates)
        throw new InvalidDataException("Selected-state count mismatch. Expected " + policy.ExpectedAddedStates
            + ", got " + selectedStates.Count + ".");
    if (policy.ExpectedAddedWildcardTransitions >= 0
        && selectedWildcards.Count != policy.ExpectedAddedWildcardTransitions)
        throw new InvalidDataException("Selected wildcard-transition count mismatch. Expected "
            + policy.ExpectedAddedWildcardTransitions + ", got " + selectedWildcards.Count + ".");

    var closureRoots = new List<IHavokObject?>();
    closureRoots.AddRange(selectedStates.Select(value => (IHavokObject?)value.State));
    closureRoots.AddRange(selectedWildcards.Select(value => (IHavokObject?)value.Transition));
    HashSet<IHavokObject> closure = ReachableHavokObjects(closureRoots);
    string[] expectedCmsgNames = policy.StateMachines.SelectMany(value => value.States)
        .Select(value => value.ExpectedCmsgName).Order(StringComparer.Ordinal).ToArray();
    string[] actualCmsgNames = closure.OfType<CustomManualSelectorGenerator>()
        .Select(value => value.m_name ?? "<null>").Order(StringComparer.Ordinal).ToArray();
    if (!actualCmsgNames.SequenceEqual(expectedCmsgNames, StringComparer.Ordinal))
        throw new InvalidDataException("Selected state closure contains an unexpected CMSG set: "
            + JsonSerializer.Serialize(new { Expected = expectedCmsgNames, Actual = actualCmsgNames }));
    if (closure.OfType<hkbStateMachine>().Any())
        throw new InvalidDataException("Selected state closure contains a nested state machine, which is outside this command's supported scope.");

    var sourceEventIds = new HashSet<int>();
    var sourceVariableIds = new HashSet<int>();
    var sourceCharacterPropertyIds = new HashSet<int>();
    var sourceAttributeIds = new HashSet<int>();
    var sourceAnimationIds = new HashSet<int>();
    int[] additionalSourceVariableIndices = (policy.AdditionalSourceVariableIndices ?? []).ToArray();
    if (additionalSourceVariableIndices.Any(index => index < 0)
        || additionalSourceVariableIndices.Distinct().Count() != additionalSourceVariableIndices.Length)
        throw new InvalidDataException("Additional source variable indices must be unique non-negative values.");
    sourceVariableIds.UnionWith(additionalSourceVariableIndices);
    foreach (IHavokObject value in closure)
    {
        if (value is hkbEventBase eventValue && eventValue.m_id >= 0)
            sourceEventIds.Add(eventValue.m_id);
        if (value is hkbVariableBindingSet.Binding binding)
        {
            if (binding.m_variableIndex >= 0)
            {
                if (binding.m_bindingType == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE)
                    sourceVariableIds.Add(binding.m_variableIndex);
                else if (binding.m_bindingType == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_CHARACTER_PROPERTY)
                    sourceCharacterPropertyIds.Add(binding.m_variableIndex);
                else
                    throw new InvalidDataException("Unsupported variable-binding type " + (int)binding.m_bindingType + ".");
            }
            continue;
        }
        if (value is hkbClipGenerator clip)
        {
            if (clip.m_animationInternalId < 0)
                throw new InvalidDataException("Selected clip '" + clip.m_name + "' has negative animation index "
                    + clip.m_animationInternalId + ".");
            sourceAnimationIds.Add(clip.m_animationInternalId);
        }
        foreach (FieldInfo field in value.GetType().GetFields(BindingFlags.Instance | BindingFlags.Public))
        {
            if (field.FieldType != typeof(int) || field.GetValue(value) is not int id || id < 0) continue;
            if (field.Name.EndsWith("EventId", StringComparison.OrdinalIgnoreCase)
                || field.Name.EndsWith("EventIndex", StringComparison.OrdinalIgnoreCase))
                sourceEventIds.Add(id);
            else if (field.Name.EndsWith("VariableIndex", StringComparison.OrdinalIgnoreCase))
                sourceVariableIds.Add(id);
            else if (field.Name.EndsWith("AttributeIndex", StringComparison.OrdinalIgnoreCase))
                sourceAttributeIds.Add(id);
        }
    }

    Dictionary<int, string> eventNames = ResolveNames(sourceEventIds, source.Strings.m_eventNames, "Event");
    Dictionary<int, string> variableNames = ResolveNames(sourceVariableIds, source.Strings.m_variableNames, "Variable");
    Dictionary<int, string> characterPropertyNames = ResolveNames(
        sourceCharacterPropertyIds, source.Strings.m_characterPropertyNames, "Character property");
    Dictionary<int, string> attributeNames = ResolveNames(sourceAttributeIds, source.Strings.m_attributeNames, "Attribute");
    // Clip names are authoritative: a clip's m_animationInternalId indexes the animation table,
    // which can exceed the source graph's own animationNames list. Resolve names from the clips
    // themselves, then fall back to the string table for any remaining indices.
    var animationNames = new Dictionary<int, string>();
    foreach (hkbClipGenerator clip in closure.OfType<hkbClipGenerator>())
    {
        if (clip.m_animationInternalId >= 0
            && !string.IsNullOrEmpty(clip.m_animationName))
            animationNames[clip.m_animationInternalId] = clip.m_animationName;
    }
    foreach (int animationId in sourceAnimationIds)
    {
        if (animationNames.ContainsKey(animationId)) continue;
        if (animationId >= source.Strings.m_animationNames.Count
            || source.Strings.m_animationNames[animationId] is not string animationName
            || string.IsNullOrEmpty(animationName))
            throw new InvalidDataException("Animation reference " + animationId + " is out of range, null, or blank.");
        animationNames[animationId] = animationName;
    }

    hkbBehaviorGraphData sourceData = source.Graph.m_data
        ?? throw new InvalidDataException("Source behavior graph has no data object.");
    hkbBehaviorGraphData targetData = target.Graph.m_data
        ?? throw new InvalidDataException("Target behavior graph has no data object.");
    hkbVariableValueSet sourceInitials = sourceData.m_variableInitialValues
        ?? throw new InvalidDataException("Source behavior graph has no variable initial values.");
    hkbVariableValueSet targetInitials = targetData.m_variableInitialValues
        ?? throw new InvalidDataException("Target behavior graph has no variable initial values.");
    if (sourceData.m_eventInfos.Count != source.Strings.m_eventNames.Count
        || targetData.m_eventInfos.Count != target.Strings.m_eventNames.Count)
        throw new InvalidDataException("Event-name and event-info table lengths are inconsistent.");
    if (sourceData.m_variableInfos.Count != source.Strings.m_variableNames.Count
        || sourceData.m_variableBounds.Count != source.Strings.m_variableNames.Count
        || sourceInitials.m_wordVariableValues.Count != source.Strings.m_variableNames.Count
        || targetData.m_variableInfos.Count != target.Strings.m_variableNames.Count
        || targetData.m_variableBounds.Count != target.Strings.m_variableNames.Count
        || targetInitials.m_wordVariableValues.Count != target.Strings.m_variableNames.Count)
        throw new InvalidDataException("Variable-name metadata table lengths are inconsistent.");
    if (sourceData.m_characterPropertyInfos.Count != source.Strings.m_characterPropertyNames.Count
        || targetData.m_characterPropertyInfos.Count != target.Strings.m_characterPropertyNames.Count)
        throw new InvalidDataException("Character-property metadata table lengths are inconsistent.");
    if (sourceData.m_attributeDefaults.Count != source.Strings.m_attributeNames.Count
        || targetData.m_attributeDefaults.Count != target.Strings.m_attributeNames.Count)
        throw new InvalidDataException("Attribute metadata table lengths are inconsistent.");

    Dictionary<string, int> targetEventIndexes = UniqueTargetIndexes(
        target.Strings.m_eventNames, eventNames.Values, "Target event");
    Dictionary<string, int> targetVariableIndexes = UniqueTargetIndexes(
        target.Strings.m_variableNames, variableNames.Values, "Target variable");
    Dictionary<string, int> targetCharacterPropertyIndexes = UniqueTargetIndexes(
        target.Strings.m_characterPropertyNames, characterPropertyNames.Values, "Target character property");
    Dictionary<string, int> targetAttributeIndexes = UniqueTargetIndexes(
        target.Strings.m_attributeNames, attributeNames.Values, "Target attribute");
    Dictionary<string, int> targetAnimationIndexes = UniqueTargetIndexes(
        target.Strings.m_animationNames, animationNames.Values, "Target animation", allowDuplicateEquivalentNames: true);

    string[] appendedEvents = eventNames.Values.Distinct(StringComparer.Ordinal)
        .Where(name => !targetEventIndexes.ContainsKey(name)).Order(StringComparer.Ordinal).ToArray();
    string[] appendedVariables = variableNames.Values.Distinct(StringComparer.Ordinal)
        .Where(name => !targetVariableIndexes.ContainsKey(name)).Order(StringComparer.Ordinal).ToArray();
    string[] appendedCharacterProperties = characterPropertyNames.Values.Distinct(StringComparer.Ordinal)
        .Where(name => !targetCharacterPropertyIndexes.ContainsKey(name)).Order(StringComparer.Ordinal).ToArray();
    string[] appendedAttributes = attributeNames.Values.Distinct(StringComparer.Ordinal)
        .Where(name => !targetAttributeIndexes.ContainsKey(name)).Order(StringComparer.Ordinal).ToArray();
    string[] appendedAnimations = animationNames.Values.Distinct(StringComparer.Ordinal)
        .Where(name => !targetAnimationIndexes.ContainsKey(name)).Order(StringComparer.Ordinal).ToArray();
    RequireExpectedList("Appended event names", policy.ExpectedAppendedEventNames, appendedEvents);
    RequireExpectedList("Appended variable names", policy.ExpectedAppendedVariableNames, appendedVariables);
    RequireExpectedList("Appended character-property names", policy.ExpectedAppendedCharacterPropertyNames, appendedCharacterProperties);
    RequireExpectedList("Appended attribute names", policy.ExpectedAppendedAttributeNames, appendedAttributes);
    string appendedAnimationHash = Fingerprint(appendedAnimations);
    if (policy.ExpectedAppendedAnimationNames >= 0
        && appendedAnimations.Length != policy.ExpectedAppendedAnimationNames)
        throw new InvalidDataException("Appended animation-name count mismatch. Expected "
            + policy.ExpectedAppendedAnimationNames + ", got " + appendedAnimations.Length + ".");
    if (!string.IsNullOrEmpty(policy.ExpectedAppendedAnimationNamesSha256)
        && !string.Equals(appendedAnimationHash, policy.ExpectedAppendedAnimationNamesSha256, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException("Appended animation-name fingerprint mismatch. Expected "
            + policy.ExpectedAppendedAnimationNamesSha256 + ", got " + appendedAnimationHash + ".");

    Dictionary<string, int> sourceEventNameIndexes = eventNames.GroupBy(pair => pair.Value, StringComparer.Ordinal)
        .ToDictionary(group => group.Key, group => group.Select(pair => pair.Key).First(), StringComparer.Ordinal);
    foreach (string name in appendedEvents)
    {
        int sourceIndex = sourceEventNameIndexes[name];
        int targetIndex = target.Strings.m_eventNames.Count;
        target.Strings.m_eventNames.Add(name);
        targetData.m_eventInfos.Add(sourceData.m_eventInfos[sourceIndex]);
        targetEventIndexes[name] = targetIndex;
    }
    Dictionary<string, int> sourceVariableNameIndexes = variableNames.GroupBy(pair => pair.Value, StringComparer.Ordinal)
        .ToDictionary(group => group.Key, group => group.Select(pair => pair.Key).First(), StringComparer.Ordinal);
    foreach (string name in appendedVariables)
    {
        int sourceIndex = sourceVariableNameIndexes[name];
        int targetIndex = target.Strings.m_variableNames.Count;
        target.Strings.m_variableNames.Add(name);
        targetData.m_variableInfos.Add(sourceData.m_variableInfos[sourceIndex]);
        targetData.m_variableBounds.Add(sourceData.m_variableBounds[sourceIndex]);
        targetInitials.m_wordVariableValues.Add(sourceInitials.m_wordVariableValues[sourceIndex]);
        targetVariableIndexes[name] = targetIndex;
    }
    Dictionary<string, int> sourceCharacterPropertyNameIndexes = characterPropertyNames
        .GroupBy(pair => pair.Value, StringComparer.Ordinal)
        .ToDictionary(group => group.Key, group => group.Select(pair => pair.Key).First(), StringComparer.Ordinal);
    foreach (string name in appendedCharacterProperties)
    {
        int sourceIndex = sourceCharacterPropertyNameIndexes[name];
        int targetIndex = target.Strings.m_characterPropertyNames.Count;
        target.Strings.m_characterPropertyNames.Add(name);
        targetData.m_characterPropertyInfos.Add(sourceData.m_characterPropertyInfos[sourceIndex]);
        targetCharacterPropertyIndexes[name] = targetIndex;
    }
    Dictionary<string, int> sourceAttributeNameIndexes = attributeNames.GroupBy(pair => pair.Value, StringComparer.Ordinal)
        .ToDictionary(group => group.Key, group => group.Select(pair => pair.Key).First(), StringComparer.Ordinal);
    foreach (string name in appendedAttributes)
    {
        int sourceIndex = sourceAttributeNameIndexes[name];
        int targetIndex = target.Strings.m_attributeNames.Count;
        target.Strings.m_attributeNames.Add(name);
        targetData.m_attributeDefaults.Add(sourceData.m_attributeDefaults[sourceIndex]);
        targetAttributeIndexes[name] = targetIndex;
    }
    foreach (string name in appendedAnimations)
    {
        int targetIndex = target.Strings.m_animationNames.Count;
        if (targetIndex > short.MaxValue)
            throw new InvalidDataException("Target animation-name table exceeds Int16 range.");
        target.Strings.m_animationNames.Add(name);
        targetAnimationIndexes[name] = targetIndex;
    }

    Dictionary<int, int> eventMap = eventNames.ToDictionary(pair => pair.Key, pair => targetEventIndexes[pair.Value]);
    Dictionary<int, int> variableMap = variableNames.ToDictionary(pair => pair.Key, pair => targetVariableIndexes[pair.Value]);
    Dictionary<int, int> characterPropertyMap = characterPropertyNames
        .ToDictionary(pair => pair.Key, pair => targetCharacterPropertyIndexes[pair.Value]);
    Dictionary<int, int> attributeMap = attributeNames.ToDictionary(pair => pair.Key, pair => targetAttributeIndexes[pair.Value]);
    Dictionary<int, int> animationMap = animationNames.ToDictionary(pair => pair.Key, pair => targetAnimationIndexes[pair.Value]);
    CrossRegistryIndexMapping[] variableIndexMappings = variableNames.OrderBy(pair => pair.Key)
        .Select(pair => new CrossRegistryIndexMapping(pair.Key, pair.Value, variableMap[pair.Key])).ToArray();
    if (policy.ExpectedVariableIndexMappings is not null)
    {
        CrossRegistryIndexMapping[] expected = policy.ExpectedVariableIndexMappings.OrderBy(value => value.Source).ToArray();
        if (!variableIndexMappings.SequenceEqual(expected))
            throw new InvalidDataException("Variable index mapping differs from policy: "
                + JsonSerializer.Serialize(new { Expected = expected, Actual = variableIndexMappings }));
    }

    foreach (IHavokObject value in closure)
    {
        if (value is hkbEventBase eventValue && eventValue.m_id >= 0)
            eventValue.m_id = eventMap[eventValue.m_id];
        if (value is hkbVariableBindingSet.Binding binding)
        {
            if (binding.m_variableIndex >= 0)
                binding.m_variableIndex = binding.m_bindingType
                    == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE
                    ? variableMap[binding.m_variableIndex]
                    : characterPropertyMap[binding.m_variableIndex];
            continue;
        }
        if (value is hkbClipGenerator clip)
            clip.m_animationInternalId = checked((short)animationMap[clip.m_animationInternalId]);
        foreach (FieldInfo field in value.GetType().GetFields(BindingFlags.Instance | BindingFlags.Public))
        {
            if (field.FieldType != typeof(int) || field.GetValue(value) is not int id || id < 0) continue;
            if (field.Name.EndsWith("EventId", StringComparison.OrdinalIgnoreCase)
                || field.Name.EndsWith("EventIndex", StringComparison.OrdinalIgnoreCase))
                field.SetValue(value, eventMap[id]);
            else if (field.Name.EndsWith("VariableIndex", StringComparison.OrdinalIgnoreCase))
                field.SetValue(value, variableMap[id]);
            else if (field.Name.EndsWith("AttributeIndex", StringComparison.OrdinalIgnoreCase))
                field.SetValue(value, attributeMap[id]);
        }
    }

    foreach (CrossRegistryStateMachineSpec machineSpec in policy.StateMachines)
    {
        hkbStateMachine sourceMachine = sourceMachines[machineSpec.SourceMachine];
        hkbStateMachine targetMachine = targetMachines[machineSpec.TargetMachine];
        Dictionary<int, hkbStateMachine.StateInfo> sourceStateById = sourceMachine.m_states.Where(value => value is not null)
            .Select(value => value!).GroupBy(value => value.m_stateId).ToDictionary(group => group.Key, group => group.Single());
        Dictionary<string, int> targetStateByName = targetMachine.m_states.Where(value => value is not null)
            .Select(value => value!).Where(value => !string.IsNullOrEmpty(value.m_name))
            .GroupBy(value => value.m_name!, StringComparer.Ordinal)
            .ToDictionary(group => group.Key, group => group.Single().m_stateId, StringComparer.Ordinal);
        Dictionary<int, int> map = machineSpec.States.ToDictionary(value => value.SourceStateId, value => value.TargetStateId);
        int ResolveTargetState(int sourceStateId)
        {
            if (sourceStateId < 0) return sourceStateId;
            if (map.TryGetValue(sourceStateId, out int selectedTargetId)) return selectedTargetId;
            if (!sourceStateById.TryGetValue(sourceStateId, out hkbStateMachine.StateInfo? sourceState)
                || string.IsNullOrEmpty(sourceState.m_name)
                || !targetStateByName.TryGetValue(sourceState.m_name, out int existingTargetId))
                throw new InvalidDataException("Cannot map source state ID " + sourceStateId + " by semantic name from '"
                    + machineSpec.SourceMachine + "' to '" + machineSpec.TargetMachine + "'.");
            return existingTargetId;
        }
        foreach (var selected in selectedStates.Where(value => ReferenceEquals(value.MachineSpec, machineSpec)))
        {
            foreach (hkbStateMachine.TransitionInfo transition in selected.State.m_transitions?.m_transitions ?? [])
            {
                const hkbStateMachine.TransitionInfo.TransitionFlags nestedFlags =
                    hkbStateMachine.TransitionInfo.TransitionFlags.FLAG_FROM_NESTED_STATE_ID_IS_VALID
                    | hkbStateMachine.TransitionInfo.TransitionFlags.FLAG_TO_NESTED_STATE_ID_IS_VALID;
                if ((transition.m_flags & nestedFlags) != 0)
                    throw new InvalidDataException("Nested-state local transition migration is outside this command's supported scope.");
                transition.m_toStateId = ResolveTargetState(transition.m_toStateId);
            }
            selected.State.m_stateId = selected.StateSpec.TargetStateId;
            targetMachine.m_states.Add(selected.State);
        }
        targetMachine.m_wildcardTransitions ??= new hkbStateMachine.TransitionInfoArray();
        foreach (var selected in selectedWildcards.Where(value => ReferenceEquals(value.MachineSpec, machineSpec)))
        {
            selected.Transition.m_toStateId = ResolveTargetState(selected.Transition.m_toStateId);
            targetMachine.m_wildcardTransitions.m_transitions.Add(selected.Transition);
        }
    }

    Dictionary<string, int> targetTypeCountsBefore = TypeCounts(target);
    var selectedMachineNames = policy.StateMachines.Select(value => value.TargetMachine).ToHashSet(StringComparer.Ordinal);
    Dictionary<string, int> unselectedMachinesBefore = FingerprintMultiset(
        target.Objects.OfType<hkbStateMachine>().Where(machine => !selectedMachineNames.Contains(machine.m_name ?? string.Empty)),
        StateMachineSnapshot);
    var selectedExistingStatesBefore = policy.StateMachines.ToDictionary(
        spec => spec.TargetMachine,
        spec => targetMachines[spec.TargetMachine].m_states.Where(state => state is not null
            && !spec.States.Any(selected => selected.TargetStateId == state!.m_stateId))
            .Select(state => Fingerprint(StateInfoSnapshot(state!))).ToArray(), StringComparer.Ordinal);
    var selectedExistingWildcardPrefixes = policy.StateMachines.ToDictionary(
        spec => spec.TargetMachine,
        spec =>
        {
            int added = spec.ExpectedWildcardEventNames.Count;
            hkbStateMachine.TransitionInfo[] all = targetMachines[spec.TargetMachine].m_wildcardTransitions?.m_transitions.ToArray() ?? [];
            return all.Take(all.Length - added).Select(value => Fingerprint(TransitionSnapshot(value))).ToArray();
        }, StringComparer.Ordinal);
    Dictionary<string, int> existingCmsgBefore = FingerprintMultiset(
        target.Objects.OfType<CustomManualSelectorGenerator>(), CmsgSnapshot);

    var expectedStates = selectedStates.ToDictionary(
        value => value.MachineSpec.TargetMachine + "|" + value.StateSpec.TargetStateId,
        value => Fingerprint(StateInfoSnapshot(value.State)), StringComparer.Ordinal);
    var expectedCmsg = selectedStates.ToDictionary(
        value => value.StateSpec.ExpectedCmsgName,
        value =>
        {
            CustomManualSelectorGenerator node = (CustomManualSelectorGenerator)value.State.m_generator!;
            return new
            {
                Snapshot = Fingerprint(CmsgSnapshot(node)),
                Children = node.m_generators.Select((child, index) => GeneratorSemanticIdentity(
                    child, target, value.StateSpec.ExpectedCmsgName + "[" + index + "]")).ToArray()
            };
        }, StringComparer.Ordinal);
    string?[] expectedEventNames = target.Strings.m_eventNames.ToArray();
    string?[] expectedAttributeNames = target.Strings.m_attributeNames.ToArray();
    string?[] expectedVariableNames = target.Strings.m_variableNames.ToArray();
    string?[] expectedCharacterPropertyNames = target.Strings.m_characterPropertyNames.ToArray();
    string?[] expectedAnimationNames = target.Strings.m_animationNames.ToArray();
    string[] expectedEventInfos = targetData.m_eventInfos.Select(value => Fingerprint(EventInfoSnapshot(value))).ToArray();
    string[] expectedVariableInfos = targetData.m_variableInfos.Select(value => Fingerprint(VariableInfoSnapshot(value))).ToArray();
    string[] expectedVariableBounds = targetData.m_variableBounds.Select(value => Fingerprint(VariableBoundsSnapshot(value))).ToArray();
    string[] expectedVariableValues = targetInitials.m_wordVariableValues.Select(value => Fingerprint(VariableValueSnapshot(value))).ToArray();
    string[] expectedCharacterPropertyInfos = targetData.m_characterPropertyInfos.Select(value => Fingerprint(VariableInfoSnapshot(value))).ToArray();
    int[] expectedAttributeDefaultBits = targetData.m_attributeDefaults.Select(BitConverter.SingleToInt32Bits).ToArray();

    string outputFull = Path.GetFullPath(outputPath);
    string reportFull = Path.GetFullPath(reportPath);
    Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
    string temp = outputFull + ".tmp-" + Guid.NewGuid().ToString("N");
    try
    {
        HavokBinarySerializer serializer = new(targetRegistry);
        using (FileStream stream = File.Create(temp)) serializer.Write(target.Root, stream);
        GraphView readback = LoadGraph(targetRegistry, temp, "Readback");
        hkbBehaviorGraphData readbackData = readback.Graph.m_data
            ?? throw new InvalidDataException("Readback behavior graph has no data object.");
        hkbVariableValueSet readbackInitials = readbackData.m_variableInitialValues
            ?? throw new InvalidDataException("Readback behavior graph has no variable initial values.");
        if (!SameStrings(readback.Strings.m_eventNames, expectedEventNames)
            || !SameStrings(readback.Strings.m_attributeNames, expectedAttributeNames)
            || !SameStrings(readback.Strings.m_variableNames, expectedVariableNames)
            || !SameStrings(readback.Strings.m_characterPropertyNames, expectedCharacterPropertyNames)
            || !SameStrings(readback.Strings.m_animationNames, expectedAnimationNames))
            throw new InvalidDataException("Readback string-table verification failed.");
        if (!readbackData.m_eventInfos.Select(value => Fingerprint(EventInfoSnapshot(value)))
                .SequenceEqual(expectedEventInfos, StringComparer.Ordinal)
            || !readbackData.m_variableInfos.Select(value => Fingerprint(VariableInfoSnapshot(value)))
                .SequenceEqual(expectedVariableInfos, StringComparer.Ordinal)
            || !readbackData.m_variableBounds.Select(value => Fingerprint(VariableBoundsSnapshot(value)))
                .SequenceEqual(expectedVariableBounds, StringComparer.Ordinal)
            || !readbackInitials.m_wordVariableValues.Select(value => Fingerprint(VariableValueSnapshot(value)))
                .SequenceEqual(expectedVariableValues, StringComparer.Ordinal)
            || !readbackData.m_characterPropertyInfos.Select(value => Fingerprint(VariableInfoSnapshot(value)))
                .SequenceEqual(expectedCharacterPropertyInfos, StringComparer.Ordinal)
            || !readbackData.m_attributeDefaults.Select(BitConverter.SingleToInt32Bits)
                .SequenceEqual(expectedAttributeDefaultBits))
            throw new InvalidDataException("Readback event/variable/character-property/attribute metadata verification failed.");

        Dictionary<string, hkbStateMachine> readbackMachines = UniqueNamed(
            readback.Objects.OfType<hkbStateMachine>(), node => node.m_name, out object[] readbackMachineDuplicates);
        if (readbackMachineDuplicates.Length != 0)
            throw new InvalidDataException("Readback state-machine names are duplicated.");
        Dictionary<string, int> unselectedMachinesAfter = FingerprintMultiset(
            readback.Objects.OfType<hkbStateMachine>().Where(machine => !selectedMachineNames.Contains(machine.m_name ?? string.Empty)),
            StateMachineSnapshot);
        if (!SameDictionary(unselectedMachinesBefore, unselectedMachinesAfter))
            throw new InvalidDataException("Readback changed an unselected state machine.");
        foreach (CrossRegistryStateMachineSpec spec in policy.StateMachines)
        {
            if (!readbackMachines.TryGetValue(spec.TargetMachine, out hkbStateMachine? machine))
                throw new InvalidDataException("Readback is missing selected target state machine '" + spec.TargetMachine + "'.");
            hkbStateMachine.StateInfo[] states = machine.m_states.Where(state => state is not null).Select(state => state!).ToArray();
            string[] existingFingerprints = states.Where(state => !spec.States.Any(selected => selected.TargetStateId == state.m_stateId))
                .Select(state => Fingerprint(StateInfoSnapshot(state))).ToArray();
            if (!existingFingerprints.SequenceEqual(selectedExistingStatesBefore[spec.TargetMachine], StringComparer.Ordinal))
                throw new InvalidDataException("Readback changed existing states in '" + spec.TargetMachine + "'.");
            foreach (CrossRegistryStateSpec stateSpec in spec.States)
            {
                hkbStateMachine.StateInfo[] matches = states.Where(state => state.m_stateId == stateSpec.TargetStateId
                    && string.Equals(state.m_name, stateSpec.SourceStateName, StringComparison.Ordinal)).ToArray();
                string key = spec.TargetMachine + "|" + stateSpec.TargetStateId;
                if (matches.Length != 1 || Fingerprint(StateInfoSnapshot(matches[0])) != expectedStates[key])
                    throw new InvalidDataException("Readback selected state differs from expected semantics: " + key + ".");
            }
            hkbStateMachine.TransitionInfo[] wildcards = machine.m_wildcardTransitions?.m_transitions.ToArray() ?? [];
            string[] prefix = selectedExistingWildcardPrefixes[spec.TargetMachine];
            if (wildcards.Length != prefix.Length + spec.ExpectedWildcardEventNames.Count
                || !wildcards.Take(prefix.Length).Select(value => Fingerprint(TransitionSnapshot(value)))
                    .SequenceEqual(prefix, StringComparer.Ordinal))
                throw new InvalidDataException("Readback changed existing wildcard transitions in '" + spec.TargetMachine + "'.");
            string[] appendedNames = wildcards.Skip(prefix.Length)
                .Select(value => EventName(readback, value.m_eventId, "Readback wildcard transition")).ToArray();
            if (!appendedNames.SequenceEqual(spec.ExpectedWildcardEventNames, StringComparer.Ordinal))
                throw new InvalidDataException("Readback wildcard event names differ in '" + spec.TargetMachine + "'.");
        }

        Dictionary<string, CustomManualSelectorGenerator> readbackCmsg = UniqueNamed(
            readback.Objects.OfType<CustomManualSelectorGenerator>(), node => node.m_name, out object[] readbackCmsgDuplicates);
        string[] selectedCmsgDuplicateNames = readbackCmsgDuplicates.Select(value =>
                (string)value.GetType().GetProperty("Name")!.GetValue(value)!)
            .Where(expectedCmsgNames.Contains).ToArray();
        if (selectedCmsgDuplicateNames.Length != 0)
            throw new InvalidDataException("Readback selected CMSG names are duplicated: "
                + JsonSerializer.Serialize(selectedCmsgDuplicateNames));
        foreach ((string name, var expected) in expectedCmsg)
        {
            if (!readbackCmsg.TryGetValue(name, out CustomManualSelectorGenerator? node)
                || Fingerprint(CmsgSnapshot(node)) != expected.Snapshot)
                throw new InvalidDataException("Readback selected CMSG '" + name + "' differs from expected core/full semantics.");
            string[] children = node.m_generators.Select((child, index) => GeneratorSemanticIdentity(
                child, readback, name + "[" + index + "]")).ToArray();
            if (!children.SequenceEqual(expected.Children, StringComparer.Ordinal))
                throw new InvalidDataException("Readback selected CMSG '" + name + "' animation mapping differs.");
        }
        Dictionary<string, int> existingCmsgAfter = FingerprintMultiset(
            readback.Objects.OfType<CustomManualSelectorGenerator>()
                .Where(node => !expectedCmsgNames.Contains(node.m_name ?? string.Empty, StringComparer.Ordinal)), CmsgSnapshot);
        if (!SameDictionary(existingCmsgBefore, existingCmsgAfter))
            throw new InvalidDataException("Readback changed an existing target CMSG.");

        hkbClipGenerator[] invalidReadbackClips = readback.Objects.OfType<hkbClipGenerator>()
            .Where(clip => clip.m_animationInternalId < 0
                || clip.m_animationInternalId >= readback.Strings.m_animationNames.Count).ToArray();
        Dictionary<string, int> invalidReadback = FingerprintMultiset(invalidReadbackClips, ClipSnapshot);
        if (!SameDictionary(targetNegativeInvalidBefore, invalidReadback))
            throw new InvalidDataException("Readback changed the target negative-sentinel clip set or added invalid clips.");

        Dictionary<string, int> readbackTypeCounts = TypeCounts(readback);
        Dictionary<string, int> objectTypeDeltas = targetTypeCountsBefore.Keys
            .Union(readbackTypeCounts.Keys, StringComparer.Ordinal)
            .Select(type => new
            {
                Type = type,
                Delta = readbackTypeCounts.GetValueOrDefault(type) - targetTypeCountsBefore.GetValueOrDefault(type)
            }).Where(value => value.Delta != 0)
            .ToDictionary(value => value.Type, value => value.Delta, StringComparer.Ordinal);
        if (policy.ExpectedObjectTypeDeltas is not null
            && !SameDictionary(policy.ExpectedObjectTypeDeltas, objectTypeDeltas))
            throw new InvalidDataException("Readback object-type delta differs from policy: "
                + JsonSerializer.Serialize(new
                {
                    Expected = policy.ExpectedObjectTypeDeltas.OrderBy(pair => pair.Key),
                    Actual = objectTypeDeltas.OrderBy(pair => pair.Key)
                }));

        File.Move(temp, outputFull, true);
        var report = new
        {
            Schema = "EldenNR.HavokGraphMergeTool.CrossRegistrySelectedStateUnionReport.v1",
            SourceRegistry = new { Path = sourceRegistryFull, Sha256 = Sha256File(sourceRegistryFull) },
            TargetRegistry = new { Path = targetRegistryFull, Sha256 = Sha256File(targetRegistryFull) },
            Policy = new { Path = policyFull, Sha256 = Sha256File(policyFull) },
            Source = new { source.Path, source.Sha256, Objects = source.Objects.Count },
            Target = new { target.Path, target.Sha256, Objects = target.Objects.Count },
            Output = new { Path = outputFull, Sha256 = Sha256File(outputFull), Objects = readback.Objects.Count },
            TargetAnimationTableRepair = new
            {
                OriginalAnimationNames = targetOriginalAnimationNameCount,
                InvalidClipsBefore = targetInvalidAnimationClipsBefore.Length,
                NegativeSentinelClips = targetNegativeInvalidClipsBefore.Length,
                RepairEntries = targetAnimationTableRepairs.Count,
                PlaceholderEntries = targetAnimationPlaceholderCount,
                Repairs = targetAnimationTableRepairs
            },
            StateMachines = machineReports,
            AddedStates = selectedStates.Count,
            AddedWildcardTransitions = selectedWildcards.Count,
            ClosureObjectTypeCounts = closure.GroupBy(value => value.GetType().FullName ?? value.GetType().Name)
                .Select(group => new { Type = group.Key, Count = group.Count() })
                .OrderBy(value => value.Type, StringComparer.Ordinal).ToArray(),
            StringTableAppends = new
            {
                Events = appendedEvents,
                Variables = appendedVariables,
                CharacterProperties = appendedCharacterProperties,
                Attributes = appendedAttributes,
                AnimationNamesCount = appendedAnimations.Length,
                AnimationNamesSha256 = appendedAnimationHash,
                AnimationNames = appendedAnimations
            },
            IndexMaps = new
            {
                Events = eventNames.OrderBy(pair => pair.Key).Select(pair => new { Source = pair.Key, Name = pair.Value, Target = eventMap[pair.Key] }).ToArray(),
                Variables = variableIndexMappings,
                CharacterProperties = characterPropertyNames.OrderBy(pair => pair.Key).Select(pair => new { Source = pair.Key, Name = pair.Value, Target = characterPropertyMap[pair.Key] }).ToArray(),
                Attributes = attributeNames.OrderBy(pair => pair.Key).Select(pair => new { Source = pair.Key, Name = pair.Value, Target = attributeMap[pair.Key] }).ToArray(),
                Animations = animationNames.OrderBy(pair => pair.Key).Select(pair => new { Source = pair.Key, Name = pair.Value, Target = animationMap[pair.Key] }).ToArray(),
                States = policy.StateMachines.SelectMany(spec => spec.States.Select(state => new
                {
                    spec.SourceMachine,
                    Source = state.SourceStateId,
                    state.SourceStateName,
                    spec.TargetMachine,
                    Target = state.TargetStateId
                })).ToArray()
            },
            ObjectTypeDelta = objectTypeDeltas.OrderBy(pair => pair.Key, StringComparer.Ordinal).Select(pair => new
            {
                Type = pair.Key,
                Before = targetTypeCountsBefore.GetValueOrDefault(pair.Key),
                After = readbackTypeCounts.GetValueOrDefault(pair.Key),
                Delta = pair.Value
            }).ToArray(),
            Verification = new
            {
                SeparateSourceAndTargetRegistriesUsed = true,
                SourceObjectsSerializedWithTargetRegistry = true,
                ExactSelectedStatesAndWildcardTransitionsVerified = true,
                EventVariableCharacterPropertyAttributeAndAnimationIndicesMappedByExactName = true,
                ExactVariableIndexMappingVerified = policy.ExpectedVariableIndexMappings is not null,
                TargetPositiveInvalidAnimationIndicesRepairedFromDeclaredNames = true,
                ExistingTargetStringTablePrefixesAndMetadataPreserved = true,
                ExistingTargetStatesAndWildcardTransitionsPreserved = true,
                ExistingTargetCmsgPreserved = true,
                UnselectedStateMachinesPreserved = true,
                NoNewInvalidAnimationIndices = true,
                ParsedTargetRegistryReadback = true,
                ExactObjectTypeDeltaVerified = policy.ExpectedObjectTypeDeltas is not null
            }
        };
        File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine("HavokGraphCrossRegistrySelectedStateUnion|States=" + selectedStates.Count
            + "|Wildcard=" + selectedWildcards.Count + "|Events=" + appendedEvents.Length
            + "|Animations=" + appendedAnimations.Length + "|Output=" + outputFull + "|Report=" + reportFull);
        return 0;
    }
    finally
    {
        if (File.Exists(temp)) File.Delete(temp);
    }
}

static int AuditCrossRegistrySelection(
    string sourceRegistryPath,
    string sourcePath,
    string targetRegistryPath,
    string targetPath,
    string selectionPath,
    string reportPath)
{
    string sourceRegistryFull = FullFile(sourceRegistryPath, "Source registry");
    string targetRegistryFull = FullFile(targetRegistryPath, "Target registry");
    string selectionFull = FullFile(selectionPath, "Selection");
    CrossRegistrySelectionAuditPolicy selection = JsonSerializer.Deserialize<CrossRegistrySelectionAuditPolicy>(
        File.ReadAllText(selectionFull), new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
        ?? throw new InvalidDataException("Selection JSON is empty.");
    if (!string.Equals(selection.Schema, "EldenNR.HavokGraphMergeTool.CrossRegistrySelectionAuditPolicy.v1", StringComparison.Ordinal))
        throw new InvalidDataException("Unsupported selection schema: " + selection.Schema);
    RequireHash(Sha256File(sourceRegistryFull), selection.ExpectedSourceRegistrySha256, "Source registry");
    RequireHash(Sha256File(targetRegistryFull), selection.ExpectedTargetRegistrySha256, "Target registry");

    GraphView source = LoadGraph(HavokTypeRegistry.Load(sourceRegistryFull), sourcePath, "Source");
    GraphView target = LoadGraph(HavokTypeRegistry.Load(targetRegistryFull), targetPath, "Target");
    RequireHash(source.Sha256, selection.ExpectedSourceSha256, "Source");
    RequireHash(target.Sha256, selection.ExpectedTargetSha256, "Target");

    string EventName(GraphView graph, int id) => id < 0
        ? "<sentinel:" + id + ">"
        : id < graph.Strings.m_eventNames.Count
            ? graph.Strings.m_eventNames[id] ?? "<null:" + id + ">"
            : "<invalid:" + id + ">";

    var requestedStateNames = selection.StateNames.ToHashSet(StringComparer.Ordinal);
    var requestedCmsgNames = selection.CmsgNames.ToHashSet(StringComparer.Ordinal);
    var requestedEventNames = (selection.EventNames ?? []).ToHashSet(StringComparer.Ordinal);
    var requestedVariableNames = (selection.VariableNames ?? []).ToHashSet(StringComparer.Ordinal);
    var sourceStateOwners = source.Objects.OfType<hkbStateMachine>()
        .SelectMany(machine => machine.m_states.Where(state => state is not null)
            .Select(state => new { Machine = machine, State = state! }))
        .Where(value => requestedStateNames.Contains(value.State.m_name ?? string.Empty))
        .ToArray();
    string[] missingStates = requestedStateNames.Except(
        sourceStateOwners.Select(value => value.State.m_name ?? string.Empty), StringComparer.Ordinal)
        .Order(StringComparer.Ordinal).ToArray();
    string[] duplicateStates = sourceStateOwners.GroupBy(value => value.State.m_name ?? string.Empty, StringComparer.Ordinal)
        .Where(group => group.Count() != 1).Select(group => group.Key).Order(StringComparer.Ordinal).ToArray();
    if (missingStates.Length != 0 || duplicateStates.Length != 0)
        throw new InvalidDataException("Selected source state names are missing or ambiguous: "
            + JsonSerializer.Serialize(new { Missing = missingStates, Duplicates = duplicateStates }));

    var sourceCmsg = source.Objects.OfType<CustomManualSelectorGenerator>()
        .Where(node => requestedCmsgNames.Contains(node.m_name ?? string.Empty)).ToArray();
    string[] missingCmsg = requestedCmsgNames.Except(
        sourceCmsg.Select(value => value.m_name ?? string.Empty), StringComparer.Ordinal)
        .Order(StringComparer.Ordinal).ToArray();
    string[] duplicateCmsg = sourceCmsg.GroupBy(value => value.m_name ?? string.Empty, StringComparer.Ordinal)
        .Where(group => group.Count() != 1).Select(group => group.Key).Order(StringComparer.Ordinal).ToArray();
    if (missingCmsg.Length != 0 || duplicateCmsg.Length != 0)
        throw new InvalidDataException("Selected source CMSG names are missing or ambiguous: "
            + JsonSerializer.Serialize(new { Missing = missingCmsg, Duplicates = duplicateCmsg }));

    object[] machines = sourceStateOwners.GroupBy(value => value.Machine)
        .Select(group =>
        {
            hkbStateMachine machine = group.Key;
            int[] selectedIds = group.Select(value => value.State.m_stateId).Order().ToArray();
            return (object)new
            {
                machine.m_name,
                SelectedStates = group.OrderBy(value => value.State.m_stateId).Select(value => new
                {
                    value.State.m_stateId,
                    value.State.m_name,
                    Generator = GeneratorIdentity(value.State.m_generator),
                    VariableBindingCount = value.State.m_variableBindingSet?.m_bindings.Count ?? 0,
                    Listeners = value.State.m_listeners.Select(listener => listener?.GetType().Name ?? "<null>").ToArray(),
                    EnterNotifyEvents = value.State.m_enterNotifyEvents?.m_events.Select(item => new
                    {
                        item.m_id,
                        EventName = EventName(source, item.m_id),
                        Payload = item.m_payload?.GetType().Name
                    }).ToArray() ?? [],
                    ExitNotifyEvents = value.State.m_exitNotifyEvents?.m_events.Select(item => new
                    {
                        item.m_id,
                        EventName = EventName(source, item.m_id),
                        Payload = item.m_payload?.GetType().Name
                    }).ToArray() ?? [],
                    Transitions = value.State.m_transitions?.m_transitions.Select(transition => new
                    {
                        Snapshot = TransitionSnapshot(transition),
                        EventName = EventName(source, transition.m_eventId),
                        EnterEventName = EventName(source, transition.m_triggerInterval.m_enterEventId),
                        ExitEventName = EventName(source, transition.m_triggerInterval.m_exitEventId),
                        InitiateEnterEventName = EventName(source, transition.m_initiateInterval.m_enterEventId),
                        InitiateExitEventName = EventName(source, transition.m_initiateInterval.m_exitEventId)
                    }).ToArray() ?? []
                }).ToArray(),
                WildcardTransitionsToSelectedStates = (machine.m_wildcardTransitions?.m_transitions ?? [])
                    .Where(transition => selectedIds.Contains(transition.m_toStateId)).Select(transition => new
                    {
                        Snapshot = TransitionSnapshot(transition),
                        EventName = EventName(source, transition.m_eventId),
                        EnterEventName = EventName(source, transition.m_triggerInterval.m_enterEventId),
                        ExitEventName = EventName(source, transition.m_triggerInterval.m_exitEventId),
                        InitiateEnterEventName = EventName(source, transition.m_initiateInterval.m_enterEventId),
                        InitiateExitEventName = EventName(source, transition.m_initiateInterval.m_exitEventId)
                    }).ToArray()
            };
        }).OrderBy(value => JsonSerializer.Serialize(value), StringComparer.Ordinal).ToArray();

    object[] cmsg = sourceCmsg.OrderBy(node => node.m_name, StringComparer.Ordinal).Select(node =>
    {
        HashSet<IHavokObject> closure = ReachableHavokObjects([node]);
        return (object)new
        {
            Snapshot = CmsgSnapshot(node),
            Children = node.m_generators.Select((child, index) => new
            {
                Index = index,
                Type = child?.GetType().Name ?? "<null>",
                Name = child?.m_name,
                AnimationTableValue = child is hkbClipGenerator clip ? AnimationTableValueOrMarker(source, clip) : null,
                SemanticIdentity = GeneratorSemanticIdentity(child, source, (node.m_name ?? string.Empty) + "[" + index + "]")
            }).ToArray(),
            VariableBindings = closure.OfType<hkbVariableBindingSet.Binding>().Select(binding => new
            {
                binding.m_memberPath,
                binding.m_variableIndex,
                BindingType = (int)binding.m_bindingType,
                SourceName = binding.m_variableIndex < 0
                    ? "<sentinel:" + binding.m_variableIndex + ">"
                    : binding.m_bindingType == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE
                        ? binding.m_variableIndex < source.Strings.m_variableNames.Count
                            ? source.Strings.m_variableNames[binding.m_variableIndex]
                            : "<invalid-variable:" + binding.m_variableIndex + ">"
                        : binding.m_variableIndex < source.Strings.m_characterPropertyNames.Count
                            ? source.Strings.m_characterPropertyNames[binding.m_variableIndex]
                            : "<invalid-character-property:" + binding.m_variableIndex + ">"
            }).OrderBy(value => value.m_memberPath, StringComparer.Ordinal).ThenBy(value => value.m_variableIndex).ToArray(),
            ClosureTypeCounts = closure.GroupBy(value => value.GetType().Name)
                .Select(group => new { Type = group.Key, Count = group.Count() }).OrderBy(value => value.Type, StringComparer.Ordinal).ToArray()
        };
    }).ToArray();

    var targetStateNames = target.Objects.OfType<hkbStateMachine>()
        .SelectMany(machine => machine.m_states.Where(state => state is not null)
            .Select(state => new { Machine = machine.m_name, State = state!.m_name, state.m_stateId }))
        .Where(value => requestedStateNames.Contains(value.State ?? string.Empty)).ToArray();
    var targetCmsgNames = target.Objects.OfType<CustomManualSelectorGenerator>()
        .Where(node => requestedCmsgNames.Contains(node.m_name ?? string.Empty))
        .Select(node => node.m_name).ToArray();
    string[] selectedMachineNames = sourceStateOwners.Select(value => value.Machine.m_name ?? string.Empty)
        .Distinct(StringComparer.Ordinal).ToArray();
    object[] targetMachines = target.Objects.OfType<hkbStateMachine>()
        .Where(machine => selectedMachineNames.Contains(machine.m_name ?? string.Empty, StringComparer.Ordinal))
        .Select(machine => (object)new
        {
            machine.m_name,
            States = machine.m_states.Where(state => state is not null).Select(state => new
            {
                state!.m_stateId,
                state.m_name,
                Generator = GeneratorIdentity(state.m_generator)
            }).OrderBy(state => state.m_stateId).ToArray(),
            WildcardTransitionCount = machine.m_wildcardTransitions?.m_transitions.Count ?? 0
        }).ToArray();
    object[] WildcardRoutes(GraphView graph, int[] eventIds) => graph.Objects.OfType<hkbStateMachine>().SelectMany(machine =>
        (machine.m_wildcardTransitions?.m_transitions ?? [])
            .Where(transition => eventIds.Contains(transition.m_eventId))
            .Select(transition => (object)new
            {
                Machine = machine.m_name,
                Snapshot = TransitionSnapshot(transition),
                TargetState = machine.m_states.Where(state => state is not null
                    && state!.m_stateId == transition.m_toStateId).Select(state => new
                    { state!.m_stateId, state.m_name, Generator = GeneratorIdentity(state.m_generator) }).ToArray()
            })).ToArray();
    object[] LocalRoutes(GraphView graph, int[] eventIds) => graph.Objects.OfType<hkbStateMachine>().SelectMany(machine =>
        machine.m_states.Where(state => state is not null).SelectMany(state =>
            (state!.m_transitions?.m_transitions ?? [])
                .Where(transition => eventIds.Contains(transition.m_eventId))
                .Select(transition => (object)new
                {
                    Machine = machine.m_name,
                    OwnerState = new { state.m_stateId, state.m_name },
                    Snapshot = TransitionSnapshot(transition),
                    TargetState = machine.m_states.Where(targetState => targetState is not null
                        && targetState!.m_stateId == transition.m_toStateId).Select(targetState => new
                        { targetState!.m_stateId, targetState.m_name, Generator = GeneratorIdentity(targetState.m_generator) }).ToArray()
                }))).ToArray();
    object[] eventRoutes = requestedEventNames.Order(StringComparer.Ordinal).Select(eventName =>
    {
        int[] sourceIds = source.Strings.m_eventNames.Select((value, index) => new { value, index })
            .Where(item => string.Equals(item.value, eventName, StringComparison.Ordinal))
            .Select(item => item.index).ToArray();
        int[] targetIds = target.Strings.m_eventNames.Select((value, index) => new { value, index })
            .Where(item => string.Equals(item.value, eventName, StringComparison.Ordinal))
            .Select(item => item.index).ToArray();
        object[] sourceWildcard = WildcardRoutes(source, sourceIds);
        object[] sourceLocal = LocalRoutes(source, sourceIds);
        object[] targetWildcard = WildcardRoutes(target, targetIds);
        object[] targetLocal = LocalRoutes(target, targetIds);
        return (object)new
        {
            EventName = eventName,
            SourceIds = sourceIds,
            TargetIds = targetIds,
            SourceWildcard = sourceWildcard,
            SourceLocal = sourceLocal,
            TargetWildcard = targetWildcard,
            TargetLocal = targetLocal
        };
    }).ToArray();
    hkbBehaviorGraphData sourceData = source.Graph.m_data
        ?? throw new InvalidDataException("Source behavior graph has no data object.");
    hkbBehaviorGraphData targetData = target.Graph.m_data
        ?? throw new InvalidDataException("Target behavior graph has no data object.");
    hkbVariableValueSet sourceInitials = sourceData.m_variableInitialValues
        ?? throw new InvalidDataException("Source behavior graph has no variable initial values.");
    hkbVariableValueSet targetInitials = targetData.m_variableInitialValues
        ?? throw new InvalidDataException("Target behavior graph has no variable initial values.");
    object[] variableRoutes = requestedVariableNames.Order(StringComparer.Ordinal).Select(variableName =>
    {
        int[] sourceIds = source.Strings.m_variableNames.Select((value, index) => new { value, index })
            .Where(item => string.Equals(item.value, variableName, StringComparison.Ordinal))
            .Select(item => item.index).ToArray();
        int[] targetIds = target.Strings.m_variableNames.Select((value, index) => new { value, index })
            .Where(item => string.Equals(item.value, variableName, StringComparison.Ordinal))
            .Select(item => item.index).ToArray();
        object[] Entries(GraphView graph, hkbBehaviorGraphData data, hkbVariableValueSet initials, int[] ids) => ids.Select(index => (object)new
        {
            Index = index,
            Info = index < data.m_variableInfos.Count ? VariableInfoSnapshot(data.m_variableInfos[index]) : null,
            Bounds = index < data.m_variableBounds.Count ? VariableBoundsSnapshot(data.m_variableBounds[index]) : null,
            InitialValue = index < initials.m_wordVariableValues.Count ? VariableValueSnapshot(initials.m_wordVariableValues[index]) : null
        }).ToArray();
        return (object)new
        {
            VariableName = variableName,
            SourceIds = sourceIds,
            TargetIds = targetIds,
            SourceEntries = Entries(source, sourceData, sourceInitials, sourceIds),
            TargetEntries = Entries(target, targetData, targetInitials, targetIds)
        };
    }).ToArray();

    string reportFull = Path.GetFullPath(reportPath);
    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
    var report = new
    {
        Schema = "EldenNR.HavokGraphMergeTool.CrossRegistrySelectionAudit.v1",
        SourceRegistry = new { Path = sourceRegistryFull, Sha256 = Sha256File(sourceRegistryFull) },
        TargetRegistry = new { Path = targetRegistryFull, Sha256 = Sha256File(targetRegistryFull) },
        Source = new { source.Path, source.Sha256, Events = source.Strings.m_eventNames.Count, Variables = source.Strings.m_variableNames.Count, Animations = source.Strings.m_animationNames.Count },
        Target = new { target.Path, target.Sha256, Events = target.Strings.m_eventNames.Count, Variables = target.Strings.m_variableNames.Count, Animations = target.Strings.m_animationNames.Count },
        Machines = machines,
        Cmsg = cmsg,
        TargetSelectedMachines = targetMachines,
        EventRoutes = eventRoutes,
        VariableRoutes = variableRoutes,
        TargetExistingSelectedStates = targetStateNames,
        TargetExistingSelectedCmsg = targetCmsgNames,
        Verification = new { SeparateRegistriesUsed = true, ExactSelectionResolved = true }
    };
    File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine("HavokGraphCrossRegistrySelectionAudit|States=" + sourceStateOwners.Length
        + "|Cmsg=" + sourceCmsg.Length + "|Report=" + reportFull);
    return 0;
}

if (args.Length == 7 && args[0].Equals("reencode-registry", StringComparison.OrdinalIgnoreCase))
    return RegistryReencode.Run(args[1],args[2],args[3],args[4],args[5],args[6]);
if (args.Length == 4 && args[0].Equals("create-transition-conflict-fixture", StringComparison.OrdinalIgnoreCase))
    return BehaviorConflictFixture.Run(args[1],args[2],args[3]);
if (args.Length == 4 && args[0].Equals("create-exact-ambiguity-fixture", StringComparison.OrdinalIgnoreCase))
    return BehaviorConflictFixture.Ambiguity(args[1],args[2],args[3]);
if (args.Length == 6 && args[0].Equals("audit", StringComparison.OrdinalIgnoreCase))
    return Audit(args[1], args[2], args[3], args[4], args[5]);
if (args.Length == 4 && args[0].Equals("audit-cmsg-occurrences", StringComparison.OrdinalIgnoreCase))
    return AuditCmsgOccurrences(args[1], args[2], args[3]);
if (args.Length == 7 && args[0].Equals("append-blender-children", StringComparison.OrdinalIgnoreCase))
    return AppendBlenderChildren(args[1], args[2], args[3], args[4], args[5], args[6]);
if (args.Length == 8 && args[0].Equals("threeway-cmsg-clip-union", StringComparison.OrdinalIgnoreCase))
    return ThreeWayCmsgClipUnion(args[1], args[2], args[3], args[4], args[5], args[6], args[7]);
if (args.Length == 8 && args[0].Equals("threeway-primary-behavior-union", StringComparison.OrdinalIgnoreCase))
    return ThreeWayPrimaryBehaviorUnion(args[1], args[2], args[3], args[4], args[5], args[6], args[7]);
if (args.Length == 8 && args[0].Equals("selective-state-cmsg-union", StringComparison.OrdinalIgnoreCase))
    return SelectiveStateCmsgUnion(args[1], args[2], args[3], args[4], args[5], args[6], args[7]);
if (args.Length == 7 && args[0].Equals("audit-cross-registry-selection", StringComparison.OrdinalIgnoreCase))
    return AuditCrossRegistrySelection(args[1], args[2], args[3], args[4], args[5], args[6]);
if (args.Length == 8 && args[0].Equals("cross-registry-selected-state-union", StringComparison.OrdinalIgnoreCase))
    return CrossRegistrySelectedStateUnion(args[1], args[2], args[3], args[4], args[5], args[6], args[7]);
if (args.Length == 5 && args[0].Equals("relocate-character-resource-entries", StringComparison.OrdinalIgnoreCase))
    return CharacterResourceEntriesRelocate.Run(args[1], args[2], args[3], args[4]);
if (args.Length == 6 && args[0].Equals("rebind-character-entry", StringComparison.OrdinalIgnoreCase))
    return CharacterEntryRebind.Run(args[1], args[2], args[3], args[4], args[5]);
if (args.Length == 4 && args[0].Equals("inspect-offset-wrapper", StringComparison.OrdinalIgnoreCase))
    return CmsgOffsetWrapper.Inspect(args[1], args[2], args[3]);
if (args.Length == 4 && args[0].Equals("list-selector-bindings", StringComparison.OrdinalIgnoreCase))
    return RetypeVariable.ListSelectorBindings(args[1], args[2], args[3]);
if (args.Length == 6 && args[0].Equals("retype-unused-variables", StringComparison.OrdinalIgnoreCase))
    return RetypeVariable.Run(args[1], args[2], args[3], args[4], args[5]);
if (args.Length == 5 && args[0].Equals("inspect-variable-consumers", StringComparison.OrdinalIgnoreCase))
    return VariableConsumers.Inspect(args[1], args[2], args[3], args[4]);
if (args.Length == 6 && args[0].Equals("compact-selector-slots", StringComparison.OrdinalIgnoreCase))
    return SelectorCompaction.Run(args[1], args[2], args[3], args[4], args[5]);
if (args.Length == 6 && args[0].Equals("wrap-cmsg-offset", StringComparison.OrdinalIgnoreCase))
    return CmsgOffsetWrapper.Run(args[1], args[2], args[3], args[4], args[5]);
if (args.Length == 4 && args[0].Equals("classify-hkx", StringComparison.OrdinalIgnoreCase))
    return NamedSemanticGraph.Classify(args[1], args[2], args[3]);
if (args.Length == 4 && args[0].Equals("inspect-named-graph", StringComparison.OrdinalIgnoreCase))
    return NamedSemanticGraph.Inspect(args[1], args[2], args[3]);
if (args.Length == 7 && args[0].Equals("inspect-transition-target", StringComparison.OrdinalIgnoreCase))
    return TransitionTarget.Inspect(args[1], args[2], args[3], args[4], args[5], args[6]);
if (args.Length == 6 && args[0].Equals("transition-target", StringComparison.OrdinalIgnoreCase))
    return TransitionTarget.Run(args[1], args[2], args[3], args[4], args[5]);
if (args.Length == 5 && args[0].Equals("inspect-route-contract", StringComparison.OrdinalIgnoreCase))
    return RouteContract.Inspect(args[1], args[2], args[3], args[4]);
if (args.Length == 6 && args[0].Equals("append-native-route-clips", StringComparison.OrdinalIgnoreCase))
    return RouteContract.AppendClips(args[1], args[2], args[3], args[4], args[5]);
if (args.Length == 6 && args[0].Equals("append-manual-selector-cmsg-routes", StringComparison.OrdinalIgnoreCase))
    return CmsgConstantRoutes.AppendManualRoutes(args[1], args[2], args[3], args[4], args[5]);
if (args.Length == 5 && args[0].Equals("inspect-constant-cmsg-routes", StringComparison.OrdinalIgnoreCase))
    return CmsgConstantRoutes.Inspect(args[1], args[2], args[3], args[4]);
if (args.Length == 5 && args[0].Equals("inspect-dynamic-cmsg-logical-clips", StringComparison.OrdinalIgnoreCase))
    return CmsgConstantRoutes.InspectDynamicLogicalRepair(args[1], args[2], args[3], args[4]);
if (args.Length == 6 && args[0].Equals("repair-dynamic-cmsg-logical-clips", StringComparison.OrdinalIgnoreCase))
    return CmsgConstantRoutes.RepairDynamicLogicalNames(args[1], args[2], args[3], args[4], args[5]);
if (args.Length == 6 && args[0].Equals("constant-cmsg-routes", StringComparison.OrdinalIgnoreCase))
    return CmsgConstantRoutes.Run(args[1], args[2], args[3], args[4], args[5]);
if (args.Length == 5 && args[0].Equals("inspect-event-cmsg-routes", StringComparison.OrdinalIgnoreCase))
    return CmsgEventRoutes.Inspect(args[1], args[2], args[3], args[4]);
if (args.Length == 6 && args[0].Equals("direct-event-cmsg-routes", StringComparison.OrdinalIgnoreCase))
    return CmsgEventRoutes.Run(args[1], args[2], args[3], args[4], args[5]);
if (args.Length == 5 && args[0].Equals("dump-state-chains", StringComparison.OrdinalIgnoreCase))
    return CmsgDirectEventRoutes2.DumpChains(args[1], args[2], args[3], args[4]);
if (args.Length == 6 && args[0].Equals("repair-cmsg-state-bindings", StringComparison.OrdinalIgnoreCase))
    return CmsgStateBindingRepair.Run(args[1], args[2], args[3], args[4], args[5]);
if (args.Length == 6 && args[0].Equals("direct-event-cmsg-routes-v2", StringComparison.OrdinalIgnoreCase))
    return CmsgDirectEventRoutes2.Run(args[1], args[2], args[3], args[4], args[5]);
if (args.Length == 6 && args[0].Equals("clone-wildcard-event", StringComparison.OrdinalIgnoreCase))
    return WildcardEventClone.Run(args[1], args[2], args[3], args[4], args[5]);
if (args.Length == 6 && args[0].Equals("extend-existing-state-selector", StringComparison.OrdinalIgnoreCase))
    return SelectorTopologyExtension.Run(args[1], args[2], args[3], args[4], args[5]);
return Usage();

record GraphView(
    string Path,
    string Sha256,
    IReadOnlyList<IHavokObject> Objects,
    IHavokObject Root,
    hkbBehaviorGraph Graph,
    hkbBehaviorGraphStringData Strings);

record CmsgReferenceEdge(string OwnerType, string OwnerName, string Path);

record CmsgOccurrence(
    string StableId,
    string Name,
    string CoreFingerprint,
    int ChildCount,
    IReadOnlyList<CmsgReferenceEdge> Parents,
    CustomManualSelectorGenerator Node);

record AppendBlenderChildrenPolicy(
    string Schema,
    string ExpectedRegistrySha256,
    string ExpectedTargetSha256,
    string ExpectedSourceSha256,
    string BlenderName,
    int ExpectedTargetChildCount,
    int ExpectedSourceChildCount,
    List<AppendBlenderChildSpec> Append);

record AppendBlenderChildSpec(
    int WeightBits,
    string GeneratorName,
    int AnimId,
    string AnimationTableValue,
    string ClipAnimationName);

record ThreeWayCmsgClipUnionPolicy(
    string Schema,
    string ExpectedRegistrySha256,
    string ExpectedBaseSha256,
    string ExpectedTargetSha256,
    string ExpectedSourceSha256,
    int ExpectedSourceChangedNodes,
    int ExpectedAppendedClips,
    int ExpectedAppendedAnimationNames,
    List<string> TargetWinsNodes);

record ThreeWayPrimaryBehaviorUnionPolicy(
    string Schema,
    string ExpectedRegistrySha256,
    string ExpectedBaseSha256,
    string ExpectedPrimarySha256,
    string ExpectedExtensionSha256,
    int ExpectedAppendedAnimationNames,
    int ExpectedInvalidExtensionClipIds,
    int ExpectedRebasedClipIds,
    int ExpectedPrimaryChangedManualSelectors,
    int ExpectedPrimaryAddedManualSelectors,
    int ExpectedPrimaryMappedManualSelectors,
    int ExpectedExtensionExclusiveManualChildren,
    int ExpectedExtensionDuplicateCmsgGroups,
    int ExpectedPrimaryChangedCmsgNodes,
    int ExpectedPrimaryAddedCmsgNodes,
    int ExpectedPrimaryMappedCmsgNodes,
    int ExpectedExtensionExclusiveClips,
    int ExpectedPrimaryChangedStateMachines,
    List<string> PrimaryReplaceNodes);

record SelectiveStateCmsgUnionPolicy(
    string Schema,
    string ExpectedRegistrySha256,
    string ExpectedBaseSha256,
    string ExpectedPrimarySha256,
    string ExpectedSourceSha256,
    List<string> EventNameAppends,
    List<string> VariableNameAppends,
    Dictionary<string, List<int>> StateMachineStateIds,
    List<string> StateClosureCmsgNames,
    List<string> CmsgClipUnionNames,
    int ExpectedPrimaryInvalidAnimationClips,
    int ExpectedPrimaryAnimationTableRepairEntries,
    int ExpectedPrimaryAnimationTablePlaceholderEntries,
    int ExpectedAddedStates,
    int ExpectedAddedWildcardTransitions,
    int ExpectedAppendedClips,
    int ExpectedAppendedAnimationNames,
    Dictionary<string, int> ExpectedObjectTypeDeltas);

record CrossRegistrySelectionAuditPolicy(
    string Schema,
    string ExpectedSourceRegistrySha256,
    string ExpectedTargetRegistrySha256,
    string ExpectedSourceSha256,
    string ExpectedTargetSha256,
    List<string> StateNames,
    List<string> CmsgNames,
    List<string>? EventNames,
    List<string>? VariableNames);

record CrossRegistrySelectedStateUnionPolicy(
    string Schema,
    string ExpectedSourceRegistrySha256,
    string ExpectedTargetRegistrySha256,
    string ExpectedSourceSha256,
    string ExpectedTargetSha256,
    int ExpectedTargetInvalidAnimationClips,
    int ExpectedTargetAnimationTableRepairEntries,
    int ExpectedTargetAnimationTablePlaceholderEntries,
    List<CrossRegistryStateMachineSpec> StateMachines,
    List<int>? AdditionalSourceVariableIndices,
    List<CrossRegistryIndexMapping>? ExpectedVariableIndexMappings,
    List<string>? ExpectedAppendedEventNames,
    List<string>? ExpectedAppendedVariableNames,
    List<string>? ExpectedAppendedCharacterPropertyNames,
    List<string>? ExpectedAppendedAttributeNames,
    int ExpectedAppendedAnimationNames,
    string? ExpectedAppendedAnimationNamesSha256,
    int ExpectedAddedStates,
    int ExpectedAddedWildcardTransitions,
    Dictionary<string, int>? ExpectedObjectTypeDeltas);

record CrossRegistryIndexMapping(int Source, string Name, int Target);

record CrossRegistryStateMachineSpec(
    string SourceMachine,
    string TargetMachine,
    List<CrossRegistryStateSpec> States,
    List<string> ExpectedWildcardEventNames);

record CrossRegistryStateSpec(
    int SourceStateId,
    string SourceStateName,
    int TargetStateId,
    string ExpectedCmsgName);
