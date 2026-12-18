using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace EldenNR.HavokExactCmsgRouteTool;

internal static partial class Program
{
    private const string PolicySchema = "EldenNR.HavokExactCmsgRouteTool.Policy.v1";

    private static string RouteSelectionKey(RouteNodeSpec spec) => spec.TargetName + "|"
        + spec.ExpectedTargetFullFingerprint + "|" + (spec.ExpectedTargetObjectIndex?.ToString(System.Globalization.CultureInfo.InvariantCulture) ?? "auto");
    private const string InspectSchema = "EldenNR.HavokExactCmsgRouteTool.Inspect.v1";
    private const string ReportSchema = "EldenNR.HavokExactCmsgRouteTool.Report.v1";

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length == 1 && args[0] == "--self-test-binding-consumer-anchors")
                return BindingConsumerSelfTest();
            if (args.Length == 4 && args[0].Equals("inspect", StringComparison.OrdinalIgnoreCase))
                return Inspect(args[1], args[2], args[3]);
            if (args.Length == 6 && args[0].Equals("patch", StringComparison.OrdinalIgnoreCase))
                return Patch(args[1], args[2], args[3], args[4], args[5]);
            if (args.Length == 6 && args[0].Equals("fields", StringComparison.OrdinalIgnoreCase))
                return Fields(args[1], args[2], args[3], args[4], args[5]);
            return Usage();
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex);
            return 1;
        }
    }

    private static int Usage()
    {
        Console.Error.WriteLine("Usage:");
        Console.Error.WriteLine("  EldenNR-HavokExactCmsgRouteTool inspect <registry.xml> <graph.hkx> <report.json>");
        Console.Error.WriteLine("  EldenNR-HavokExactCmsgRouteTool patch <registry.xml> <target.hkx> <policy.json> <output.hkx> <report.json>");
        Console.Error.WriteLine("  EldenNR-HavokExactCmsgRouteTool fields <registry.xml> <target.hkx> <policy.json> <output.hkx> <report.json>");
        return 2;
    }

    private static string Sha256File(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    private static string Sha256Text(string text) =>
        Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(text))).ToLowerInvariant();

    private static string Fingerprint(object snapshot) =>
        Sha256Text(JsonSerializer.Serialize(snapshot));

    private static string FullFile(string path, string label)
    {
        string full = Path.GetFullPath(path);
        if (!File.Exists(full))
            throw new FileNotFoundException(label + " does not exist: " + full);
        return full;
    }

    private static void RequireHash(string actual, string expected, string label)
    {
        if (!string.Equals(actual, expected, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException(label + " SHA-256 mismatch. Expected "
                + expected.ToLowerInvariant() + ", got " + actual.ToLowerInvariant() + ".");
    }

    private static GraphView LoadGraph(HavokTypeRegistry registry, string path, string label)
    {
        string full = FullFile(path, label);
        HavokBinarySerializer serializer = new(registry);
        IReadOnlyList<IHavokObject> objects = serializer.ReadAllObjects(full).ToList();
        hkbBehaviorGraph graph = objects.OfType<hkbBehaviorGraph>().Single();
        IHavokObject? container = objects.OfType<hkRootLevelContainer>().SingleOrDefault();
        IHavokObject root = container ?? graph;
        hkbBehaviorGraphStringData strings = graph.m_data?.m_stringData
            ?? throw new InvalidDataException(label + " graph has no string data.");
        return new GraphView(full, Sha256File(full), objects, root, graph, strings);
    }

    private static string ResolveAnimationTableValue(GraphView graph, hkbClipGenerator clip)
    {
        int index = clip.m_animationInternalId;
        if (index < 0 || index >= graph.Strings.m_animationNames.Count)
            return "<invalid:" + index + ">";
        return graph.Strings.m_animationNames[index] ?? "<null:" + index + ">";
    }

    private static object? BindingSnapshot(GraphView graph, hkbClipGenerator clip) =>
        clip.m_variableBindingSet is null ? null : new
        {
            clip.m_variableBindingSet.m_indexOfBindingToEnable,
            Bindings = clip.m_variableBindingSet.m_bindings.Select(binding => new
            {
                binding.m_memberPath,
                VariableReference = VariableReference(graph, binding.m_bindingType, binding.m_variableIndex),
                binding.m_bitIndex,
                BindingType = (int)binding.m_bindingType
            }).ToArray()
        };

    private static object? TriggerSnapshot(GraphView graph, hkbClipGenerator clip) =>
        clip.m_triggers is null ? null : new
        {
            Triggers = clip.m_triggers.m_triggers.Select(trigger => new
            {
                LocalTimeBits = BitConverter.SingleToInt32Bits(trigger.m_localTime),
                trigger.m_relativeToEndOfClip,
                trigger.m_acyclic,
                trigger.m_isAnnotation,
                EventReference = EventReference(graph, trigger.m_event.m_id),
                PayloadType = trigger.m_event.m_payload?.GetType().FullName
            }).ToArray()
        };

    private static object ClipSemanticSnapshot(GraphView graph, hkbClipGenerator clip) => new
    {
        Type = clip.GetType().FullName,
        clip.m_userData,
        clip.m_name,
        clip.m_animationName,
        AnimationTableValue = ResolveAnimationTableValue(graph, clip),
        clip.m_userPartitionMask,
        CropStartBits = BitConverter.SingleToInt32Bits(clip.m_cropStartAmountLocalTime),
        CropEndBits = BitConverter.SingleToInt32Bits(clip.m_cropEndAmountLocalTime),
        StartTimeBits = BitConverter.SingleToInt32Bits(clip.m_startTime),
        PlaybackSpeedBits = BitConverter.SingleToInt32Bits(clip.m_playbackSpeed),
        EnforcedDurationBits = BitConverter.SingleToInt32Bits(clip.m_enforcedDuration),
        UserControlledTimeFractionBits = BitConverter.SingleToInt32Bits(clip.m_userControlledTimeFraction),
        Mode = (int)clip.m_mode,
        clip.m_flags,
        PropertyBagType = clip.m_propertyBag?.GetType().FullName,
        VariableBindings = BindingSnapshot(graph, clip),
        Triggers = TriggerSnapshot(graph, clip)
    };

    private static string GeneratorStructuralIdentity(hkbGenerator? generator)
    {
        if (generator is null) return "<null>";
        string name = generator.m_name ?? string.Empty;
        return generator switch
        {
            hkbClipGenerator clip => string.Join("|", generator.GetType().FullName, name,
                clip.m_animationName, BitConverter.SingleToInt32Bits(clip.m_playbackSpeed),
                (int)clip.m_mode, clip.m_flags),
            CustomManualSelectorGenerator selector => string.Join("|", generator.GetType().FullName,
                name, (int)selector.m_offsetType, selector.m_animId,
                (int)selector.m_animeEndEventType, selector.m_enableScript, selector.m_enableTae),
            hkbManualSelectorGenerator manual => string.Join("|", generator.GetType().FullName,
                name, manual.m_selectedGeneratorIndex, manual.m_selectedIndexCanChangeAfterActivate,
                manual.m_endOfClipEventId),
            hkbStateMachine machine => string.Join("|", generator.GetType().FullName, name,
                machine.m_startStateId, (int)machine.m_startStateMode, (int)machine.m_selfTransitionMode),
            _ => string.Join("|", generator.GetType().FullName, name, generator.m_userData)
        };
    }

    private static object GeneratorSemanticSnapshot(GraphView graph, hkbGenerator? generator) =>
        generator switch
        {
            null => new { Type = "<null>", Identity = "<null>" },
            hkbClipGenerator clip => ClipSemanticSnapshot(graph, clip),
            _ => new
            {
                Type = generator.GetType().FullName,
                Identity = GeneratorStructuralIdentity(generator)
            }
        };

    private static string ChildSemanticFingerprint(GraphView graph, hkbGenerator? generator) =>
        Fingerprint(GeneratorSemanticSnapshot(graph, generator));

    private static string EffectIdentity(hkbTransitionEffect? effect) =>
        effect is null ? "<null>" : string.Join("|", effect.GetType().FullName,
            effect.m_name, effect.m_userData);

    private static object CmsgCoreSnapshot(CustomManualSelectorGenerator node) => new
    {
        node.m_name,
        node.m_userData,
        VariableBindingSet = node.m_variableBindingSet?.GetType().FullName,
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

    private static object CmsgSemanticSnapshot(GraphView graph, CustomManualSelectorGenerator node) => new
    {
        Core = CmsgCoreSnapshot(node),
        Children = node.m_generators.Select(child => ChildSemanticFingerprint(graph, child)).ToArray()
    };

    private static string CmsgCoreFingerprint(CustomManualSelectorGenerator node) =>
        Fingerprint(CmsgCoreSnapshot(node));

    private static string CmsgFullFingerprint(GraphView graph, CustomManualSelectorGenerator node) =>
        Fingerprint(CmsgSemanticSnapshot(graph, node));

    private static string ConditionIdentity(hkbCondition? condition) =>
        condition is null ? "<null>" : condition.GetType().FullName ?? condition.GetType().Name;

    private static object TransitionSnapshot(hkbStateMachine.TransitionInfo transition) => new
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

    private static object StateMachineSnapshot(hkbStateMachine machine) => new
    {
        machine.m_name,
        machine.m_userData,
        VariableBindingSet = machine.m_variableBindingSet?.GetType().FullName,
        EventToSend = new
        {
            machine.m_eventToSendWhenStateOrTransitionChanges.m_id,
            PayloadType = machine.m_eventToSendWhenStateOrTransitionChanges.m_payload?.GetType().FullName
        },
        StartStateIdSelector = machine.m_startStateIdSelector?.GetType().FullName,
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
                VariableBindingSet = state.m_variableBindingSet?.GetType().FullName,
                Listeners = state.m_listeners.Select(value => value?.GetType().FullName ?? "<null>").ToArray(),
                EnterNotifyEvents = state.m_enterNotifyEvents?.m_events.Select(value => new
                {
                    value.m_id,
                    PayloadType = value.m_payload?.GetType().FullName
                }).ToArray() ?? [],
                ExitNotifyEvents = state.m_exitNotifyEvents?.m_events.Select(value => new
                {
                    value.m_id,
                    PayloadType = value.m_payload?.GetType().FullName
                }).ToArray() ?? [],
                Transitions = state.m_transitions?.m_transitions.Select(TransitionSnapshot).ToArray() ?? [],
                Generator = GeneratorStructuralIdentity(state.m_generator),
                state.m_name,
                state.m_stateId,
                ProbabilityBits = BitConverter.SingleToInt32Bits(state.m_probability),
                state.m_enable
            }).ToArray(),
        WildcardTransitions = machine.m_wildcardTransitions?.m_transitions.Select(TransitionSnapshot).ToArray() ?? []
    };

    private static Dictionary<string, int> FingerprintMultiset<T>(
        IEnumerable<T> values, Func<T, object> snapshot) => values
        .Select(value => Fingerprint(snapshot(value)))
        .GroupBy(value => value, StringComparer.Ordinal)
        .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);

    private static Dictionary<string, int> TypeCounts(IEnumerable<IHavokObject> objects) =>
        objects.GroupBy(value => value.GetType().FullName ?? value.GetType().Name, StringComparer.Ordinal)
            .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);

    private static bool SameDictionary<TKey, TValue>(
        IReadOnlyDictionary<TKey, TValue> left,
        IReadOnlyDictionary<TKey, TValue> right) where TKey : notnull =>
        left.Count == right.Count && left.All(pair => right.TryGetValue(pair.Key, out TValue? value)
            && EqualityComparer<TValue>.Default.Equals(pair.Value, value));

    private static bool SameStrings(IReadOnlyList<string?> left, IReadOnlyList<string?> right) =>
        left.Count == right.Count && left.SequenceEqual(right, StringComparer.Ordinal);

    private static int MapNamedIndex(
        IReadOnlyList<string?> sourceNames,
        IReadOnlyList<string?> targetNames,
        int sourceIndex,
        string label)
    {
        if (sourceIndex < 0) return sourceIndex;
        if (sourceIndex >= sourceNames.Count || string.IsNullOrWhiteSpace(sourceNames[sourceIndex]))
            throw new InvalidDataException(label + " source index is invalid or blank: " + sourceIndex + ".");
        string name = sourceNames[sourceIndex]!;
        int[] targets = targetNames.Select((value, index) => new { value, index })
            .Where(item => string.Equals(item.value, name, StringComparison.Ordinal))
            .Select(item => item.index).ToArray();
        if (targets.Length != 1)
            throw new InvalidDataException(label + " name '" + name + "' maps to " + targets.Length
                + " target indices: " + JsonSerializer.Serialize(targets));
        return targets[0];
    }

    private static readonly Dictionary<(GraphView Source, GraphView Target, hkbVariableBindingSet Binding), hkbVariableBindingSet> BindingClones = new();

    private static hkbVariableBindingSet? CloneBindingSet(
        hkbVariableBindingSet? source,
        GraphView sourceGraph,
        GraphView targetGraph,
        string label)
    {
        if (source is null) return null;
        RequireKnownEmptyPropertyBag(source.m_propertyBag, label);
        var key = (sourceGraph, targetGraph, source);
        if (BindingClones.TryGetValue(key, out var cached)) return cached;
        var result = new hkbVariableBindingSet
        {
            m_propertyBag = source.m_propertyBag,
            m_indexOfBindingToEnable = source.m_indexOfBindingToEnable,
            m_bindings = []
        };
        foreach (hkbVariableBindingSet.Binding binding in source.m_bindings)
        {
            int mappedIndex = MapTypedBindingIndex(binding, sourceGraph, targetGraph, label);
            result.m_bindings.Add(new hkbVariableBindingSet.Binding
            {
                m_memberPath = binding.m_memberPath,
                m_variableIndex = mappedIndex,
                m_bitIndex = binding.m_bitIndex,
                m_bindingType = binding.m_bindingType
            });
        }
        // Preserve a source alias to an unchanged native clip when that exact
        // clip exists in the target. Equal binding values alone are not enough:
        // the source must actually share this object with the matching clip.
        var anchors = sourceGraph.Objects.OfType<hkbClipGenerator>()
            .Where(clip => ReferenceEquals(clip.m_variableBindingSet, source))
            .Select(clip => ChildSemanticFingerprint(sourceGraph, clip)).ToHashSet();
        var targetSets = targetGraph.Objects.OfType<hkbClipGenerator>()
            .Where(clip => clip.m_variableBindingSet is not null
                && anchors.Contains(ChildSemanticFingerprint(targetGraph, clip)))
            .Select(clip => clip.m_variableBindingSet!).Distinct().ToArray();
        if (targetSets.Length > 1)
        {
            var owned = ResolveOwnedBindingAnchors(sourceGraph, targetGraph, source, targetSets);
            if (owned.Length != 1)
                throw new InvalidDataException(label + " source-shared binding has ambiguous native target anchors; exact consumer anchors=" + owned.Length + ".");
            Console.WriteLine("BINDING_ANCHOR_OWNER_RESOLVED " + label + " candidates=" + targetSets.Length);
            targetSets = owned;
        }
        if (targetSets.Length == 1)
        {
            var candidate = targetSets[0];
            if (ReferenceClosureFingerprint(candidate, (_, _) => false)
                != ReferenceClosureFingerprint(result, (_, _) => false))
                throw new InvalidDataException(label + " native binding anchor differs from mapped source.");
            result = candidate;
        }
        BindingClones.Add(key, result);
        return result;
    }

    private static hkbClipTriggerArray? CloneTriggers(
        hkbClipTriggerArray? source,
        GraphView sourceGraph,
        GraphView targetGraph,
        string label)
    {
        if (source is null) return null;
        RequireKnownEmptyPropertyBag(source.m_propertyBag, label);
        var result = new hkbClipTriggerArray
        {
            m_propertyBag = source.m_propertyBag,
            m_triggers = []
        };
        foreach (hkbClipTrigger trigger in source.m_triggers)
        {
            if (trigger.m_event.m_payload is not null)
                throw new InvalidDataException(label + " trigger payload deep cloning is not authorized: "
                    + trigger.m_event.m_payload.GetType().FullName);
            int eventId = MapTypedEventIndex(sourceGraph, targetGraph, trigger.m_event.m_id, label + "/event");
            result.m_triggers.Add(new hkbClipTrigger
            {
                m_localTime = trigger.m_localTime,
                m_event = new hkbEventProperty { m_id = eventId, m_payload = null },
                m_relativeToEndOfClip = trigger.m_relativeToEndOfClip,
                m_acyclic = trigger.m_acyclic,
                m_isAnnotation = trigger.m_isAnnotation
            });
        }
        return result;
    }

    private static hkbClipGenerator CloneClip(
        hkbClipGenerator source,
        GraphView sourceGraph,
        GraphView targetGraph,
        short targetAnimationInternalId,
        string label,
        bool allowDeepBindings,
        bool allowDeepTriggers)
    {
        RequireClipAuthorization(source, allowDeepBindings, allowDeepTriggers, label);
        return new hkbClipGenerator
        {
            m_propertyBag = source.m_propertyBag,
            m_variableBindingSet = CloneBindingSet(source.m_variableBindingSet, sourceGraph, targetGraph,
                label + "/bindings"),
            m_userData = source.m_userData,
            m_name = source.m_name,
            m_animationName = source.m_animationName,
            m_triggers = CloneTriggers(source.m_triggers, sourceGraph, targetGraph, label + "/triggers"),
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

    private static object InspectChild(GraphView graph, hkbGenerator? child, int index)
    {
        if (child is hkbClipGenerator clip)
        {
            return new
            {
                Index = index,
                ObjectIndex = References(graph).Index(child),
                Type = clip.GetType().FullName,
                SemanticFingerprint = ChildSemanticFingerprint(graph, clip),
                clip.m_name,
                clip.m_animationName,
                clip.m_animationInternalId,
                AnimationTableValue = ResolveAnimationTableValue(graph, clip),
                PlaybackSpeedBits = BitConverter.SingleToInt32Bits(clip.m_playbackSpeed),
                Mode = (int)clip.m_mode,
                clip.m_flags,
                HasPropertyBag = clip.m_propertyBag is not null,
                HasVariableBindings = clip.m_variableBindingSet is not null,
                HasTriggers = clip.m_triggers is not null,
                HasUnsupportedTriggerPayload = clip.m_triggers?.m_triggers.Any(trigger => trigger.m_event.m_payload is not null) ?? false,
                HasUnknownPropertyBag = HasUnknownPropertyBag(clip),
                HasUnresolvedDependencyReferences = HasUnresolvedDependencyReferences(graph, clip),
                DependencyEvidence = ClipDependencyEvidence(graph, clip)
            };
        }
        return new
        {
            Index = index,
            ObjectIndex = References(graph).Index(child),
            Type = child?.GetType().FullName ?? "<null>",
            SemanticFingerprint = ChildSemanticFingerprint(graph, child),
            Name = child?.m_name ?? "<null>",
            StructuralIdentity = GeneratorStructuralIdentity(child)
        };
    }

    private static int Inspect(string registryPath, string graphPath, string reportPath)
    {
        string registryFull = FullFile(registryPath, "Registry");
        string graphFull = FullFile(graphPath, "Graph");
        string reportFull = Path.GetFullPath(reportPath);
        if (File.Exists(reportFull)) throw new IOException("Report already exists: " + reportFull);

        HavokTypeRegistry registry = HavokTypeRegistry.Load(registryFull);
        GraphView graph = LoadGraph(registry, graphFull, "Graph");
        CustomManualSelectorGenerator[] nodes = graph.Objects.OfType<CustomManualSelectorGenerator>()
            .Where(node => !string.IsNullOrEmpty(node.m_name)).ToArray();
        string[] duplicateNames = nodes.GroupBy(node => node.m_name!, StringComparer.Ordinal)
            .Where(group => group.Count() > 1).Select(group => group.Key)
            .Order(StringComparer.Ordinal).ToArray();
        var report = new
        {
            Schema = InspectSchema,
            Registry = new { Path = registryFull, Sha256 = Sha256File(registryFull) },
            Graph = new
            {
                Path = graph.Path,
                graph.Sha256,
                Objects = graph.Objects.Count,
                EventNames = graph.Strings.m_eventNames.Count,
                AttributeNames = graph.Strings.m_attributeNames.Count,
                VariableNames = graph.Strings.m_variableNames.Count,
                CharacterPropertyNames = graph.Strings.m_characterPropertyNames.Count,
                AnimationNames = graph.Strings.m_animationNames.Count,
                AnimationNameValues = graph.Strings.m_animationNames.ToArray(),
                ObjectReferences = References(graph).Snapshot(),
                CloneCacheKeyFields = new[] { "m_name", "m_animationName", "AnimationTableValue", "TargetAnimationInternalId" },
                ClipSemanticFingerprintMode = "NAMED_TYPED_DEPENDENCIES_V1",
                TypeCounts = TypeCounts(graph.Objects)
            },
            DuplicateNames = duplicateNames,
            Nodes = nodes.OrderBy(node => node.m_name, StringComparer.Ordinal)
                .ThenBy(node => CmsgFullFingerprint(graph, node), StringComparer.Ordinal)
                .Select(node => new
                {
                    Name = node.m_name,
                    ObjectIndex = References(graph).Index(node),
                    NonChildReferencedObjectIndices = References(graph).Outgoing(node, "m_generators"),
                    CoreFingerprint = CmsgCoreFingerprint(node),
                    FullFingerprint = CmsgFullFingerprint(graph, node),
                    ChildCount = node.m_generators.Count,
                    OffsetType = (int)node.m_offsetType,
                    node.m_animId,
                    node.m_isBasePoseAnim,
                    node.m_enableScript,
                    node.m_enableTae,
                    Children = node.m_generators.Select((child, index) => InspectChild(graph, child, index)).ToArray()
                }).ToArray(),
            StaticStatus = "STATIC_PASS"
        };
        Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
        File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine("HavokExactCmsgInspect|Nodes=" + nodes.Length + "|Duplicates="
            + duplicateNames.Length + "|Report=" + reportFull);
        return 0;
    }

    private static int Patch(
        string registryPath,
        string targetPath,
        string policyPath,
        string outputPath,
        string reportPath)
    {
        string registryFull = FullFile(registryPath, "Registry");
        string targetFull = FullFile(targetPath, "Target");
        string policyFull = FullFile(policyPath, "Policy");
        string outputFull = Path.GetFullPath(outputPath);
        string reportFull = Path.GetFullPath(reportPath);
        if (targetFull.Equals(outputFull, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Output path must differ from target.");
        if (File.Exists(outputFull)) throw new IOException("Output already exists: " + outputFull);
        if (File.Exists(reportFull)) throw new IOException("Report already exists: " + reportFull);

        ExactCmsgRoutePatchPolicy policy = JsonSerializer.Deserialize<ExactCmsgRoutePatchPolicy>(
            File.ReadAllText(policyFull), new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
            ?? throw new InvalidDataException("Policy JSON is empty.");
        if (!string.Equals(policy.Schema, PolicySchema, StringComparison.Ordinal))
            throw new InvalidDataException("Unsupported policy schema: " + policy.Schema);
        RequireHash(Sha256File(registryFull), policy.ExpectedRegistrySha256, "Registry");
        RequireHash(Sha256File(targetFull), policy.ExpectedTargetSha256, "Target");
        if (policy.Nodes.Count == 0)
            throw new InvalidDataException("Policy must contain at least one target node.");
        string[] duplicateTargetNames = policy.Nodes.GroupBy(RouteSelectionKey, StringComparer.Ordinal)
            .Where(group => group.Count() != 1).Select(group => group.Key).Order(StringComparer.Ordinal).ToArray();
        if (duplicateTargetNames.Length != 0)
            throw new InvalidDataException("Policy target names must be unique: "
                + JsonSerializer.Serialize(duplicateTargetNames));
        string[] duplicateSourceLabels = policy.Sources.GroupBy(value => value.Label, StringComparer.Ordinal)
            .Where(group => group.Count() != 1).Select(group => group.Key).Order(StringComparer.Ordinal).ToArray();
        if (duplicateSourceLabels.Length != 0
            || policy.Sources.Any(value => string.Equals(value.Label, "Target", StringComparison.Ordinal)))
            throw new InvalidDataException("Policy source labels must be unique and may not use reserved label 'Target'.");

        HavokTypeRegistry registry = HavokTypeRegistry.Load(registryFull);
        GraphView target = LoadGraph(registry, targetFull, "Target");
        string policyDirectory = Path.GetDirectoryName(policyFull)!;
        var sources = new Dictionary<string, GraphView>(StringComparer.Ordinal);
        foreach (RouteSourceSpec sourceSpec in policy.Sources)
        {
            if (string.IsNullOrWhiteSpace(sourceSpec.Label))
                throw new InvalidDataException("Source label may not be empty.");
            string sourcePath = Path.IsPathRooted(sourceSpec.Path)
                ? Path.GetFullPath(sourceSpec.Path)
                : Path.GetFullPath(Path.Combine(policyDirectory, sourceSpec.Path));
            GraphView source = LoadGraph(registry, sourcePath, "Source/" + sourceSpec.Label);
            RequireHash(source.Sha256, sourceSpec.ExpectedSha256, "Source/" + sourceSpec.Label);
            sources.Add(sourceSpec.Label, source);
        }
        string?[] eventNamesBefore = target.Strings.m_eventNames.ToArray();
        string?[] attributeNamesBefore = target.Strings.m_attributeNames.ToArray();
        string?[] variableNamesBefore = target.Strings.m_variableNames.ToArray();
        string?[] characterPropertyNamesBefore = target.Strings.m_characterPropertyNames.ToArray();
        string?[] animationNamesBefore = target.Strings.m_animationNames.ToArray();
        Dictionary<string, int> typeCountsBefore = TypeCounts(target.Objects);
        string graphDataBefore = GraphDataFingerprint(target);
        hkbClipGenerator[] positiveInvalidClipsBefore = target.Objects.OfType<hkbClipGenerator>()
            .Where(clip => clip.m_animationInternalId >= animationNamesBefore.Length).ToArray();
        if (positiveInvalidClipsBefore.Length != 0)
            throw new InvalidDataException("Target contains clips with positive out-of-range animation-table indices: "
                + positiveInvalidClipsBefore.Length + ". Repair the target animation table before patching routes.");
        Dictionary<string, int> negativeSentinelClipsBefore = FingerprintMultiset(
            target.Objects.OfType<hkbClipGenerator>().Where(clip => clip.m_animationInternalId < 0),
            clip => ClipSemanticSnapshot(target, clip));
        Dictionary<string, int> stateMachinesBefore = FingerprintMultiset(
            target.Objects.OfType<hkbStateMachine>(), StateMachineSnapshot);
        HashSet<string> targetNames = policy.Nodes.Select(value => value.TargetName + "|" + value.ExpectedTargetCoreFingerprint)
            .ToHashSet(StringComparer.Ordinal);
        Dictionary<string, int> nonTargetCmsgBefore = FingerprintMultiset(
            target.Objects.OfType<CustomManualSelectorGenerator>()
                .Where(node => !targetNames.Contains((node.m_name ?? string.Empty) + "|" + CmsgCoreFingerprint(node))),
            node => CmsgSemanticSnapshot(target, node));

        var targetNodes = new Dictionary<string, CustomManualSelectorGenerator>(StringComparer.Ordinal);
        foreach (RouteNodeSpec nodeSpec in policy.Nodes)
        {
            CustomManualSelectorGenerator[] matches = target.Objects.OfType<CustomManualSelectorGenerator>()
                .Where(node => string.Equals(node.m_name, nodeSpec.TargetName, StringComparison.Ordinal)
                    && string.Equals(CmsgCoreFingerprint(node), nodeSpec.ExpectedTargetCoreFingerprint, StringComparison.OrdinalIgnoreCase)
                    && string.Equals(CmsgFullFingerprint(target, node), nodeSpec.ExpectedTargetFullFingerprint, StringComparison.OrdinalIgnoreCase)
                    && (!nodeSpec.ExpectedTargetObjectIndex.HasValue || References(target).Index(node) == nodeSpec.ExpectedTargetObjectIndex.Value)).ToArray();
            if (matches.Length != 1)
                throw new InvalidDataException("Target node name '" + nodeSpec.TargetName
                    + "' must resolve uniquely; found " + matches.Length + ".");
            CustomManualSelectorGenerator node = matches[0];
            if (!string.Equals(CmsgCoreFingerprint(node), nodeSpec.ExpectedTargetCoreFingerprint,
                    StringComparison.OrdinalIgnoreCase)
                || !string.Equals(CmsgFullFingerprint(target, node), nodeSpec.ExpectedTargetFullFingerprint,
                    StringComparison.OrdinalIgnoreCase)
                || node.m_generators.Count != nodeSpec.ExpectedTargetChildCount)
                throw new InvalidDataException("Target node lock mismatch for '" + nodeSpec.TargetName + "'.");
            if (targetNodes.Values.Contains(node, ReferenceEqualityComparer.Instance))
                throw new InvalidDataException("Target occurrence selected twice: " + nodeSpec.TargetName);
            targetNodes.Add(RouteSelectionKey(nodeSpec), node);
        }

        // Scope preservation to actual selected objects, not every same-name sibling.
        var selectedObjects = targetNodes.Values.ToHashSet(ReferenceEqualityComparer.Instance);
        nonTargetCmsgBefore = FingerprintMultiset(target.Objects.OfType<CustomManualSelectorGenerator>()
            .Where(node => !selectedObjects.Contains(node)), node => CmsgSemanticSnapshot(target, node));

        var animationIndexes = target.Strings.m_animationNames
            .Select((value, index) => new { value, index })
            .Where(item => item.value is not null)
            .GroupBy(item => item.value!, StringComparer.Ordinal)
            .ToDictionary(group => group.Key, group => group.Select(item => item.index).ToList(), StringComparer.Ordinal);
        var appendedAnimationNames = new List<string>();
        var cloneCache = new Dictionary<hkbClipGenerator, Dictionary<string, hkbClipGenerator>>(
            ReferenceEqualityComparer.Instance);
        var planDrafts = new List<(RouteNodeSpec Spec, CustomManualSelectorGenerator Node,
            List<hkbGenerator?> Children, object[] ChildReports)>();
        int uniqueCloneCount = 0;

        int ResolveTargetAnimationIndex(string value, int? explicitIndex)
        {
            if (explicitIndex.HasValue)
            {
                int index = explicitIndex.Value;
                if (index < 0 || index >= target.Strings.m_animationNames.Count)
                    throw new InvalidDataException("Explicit target animation-table index is out of range: " + index + ".");
                if (!string.Equals(target.Strings.m_animationNames[index], value, StringComparison.Ordinal))
                    throw new InvalidDataException("Explicit target animation-table index " + index
                        + " does not contain the locked value '" + value + "'.");
                return index;
            }
            if (animationIndexes.TryGetValue(value, out List<int>? existing))
            {
                if (existing.Count != 1)
                    throw new InvalidDataException("Target animation-table value is ambiguous; specify TargetAnimationInternalId: "
                        + value + " -> " + JsonSerializer.Serialize(existing));
                return existing[0];
            }
            if (target.Strings.m_animationNames.Count >= short.MaxValue)
                throw new InvalidDataException("Target animation table exceeds Int16 clip index capacity.");
            int addedIndex = target.Strings.m_animationNames.Count;
            target.Strings.m_animationNames.Add(value);
            animationIndexes.Add(value, [addedIndex]);
            appendedAnimationNames.Add(value);
            return addedIndex;
        }

        foreach (RouteNodeSpec nodeSpec in policy.Nodes)
        {
            if (nodeSpec.OutputChildren.Count == 0)
                throw new InvalidDataException("Target node '" + nodeSpec.TargetName + "' must retain at least one child.");
            var children = new List<hkbGenerator?>();
            var childReports = new List<object>();
            foreach ((RouteChildSpec childSpec, int outputIndex) in
                nodeSpec.OutputChildren.Select((value, index) => (value, index)))
            {
                GraphView providerGraph;
                if (string.Equals(childSpec.Provider, "Target", StringComparison.Ordinal))
                    providerGraph = target;
                else if (!sources.TryGetValue(childSpec.Provider, out providerGraph!))
                    throw new InvalidDataException("Unknown provider label '" + childSpec.Provider + "'.");

                CustomManualSelectorGenerator[] sourceNodes = providerGraph.Objects
                    .OfType<CustomManualSelectorGenerator>()
                    .Where(node => string.Equals(node.m_name, childSpec.SourceCmsgName, StringComparison.Ordinal)
                        && string.Equals(CmsgFullFingerprint(providerGraph, node),
                            childSpec.ExpectedSourceCmsgFullFingerprint, StringComparison.OrdinalIgnoreCase)
                        && (!childSpec.ExpectedSourceCmsgObjectIndex.HasValue || References(providerGraph).Index(node) == childSpec.ExpectedSourceCmsgObjectIndex.Value))
                    .ToArray();
                if (sourceNodes.Length != 1)
                    throw new InvalidDataException("Source CMSG selector did not resolve uniquely for provider '"
                        + childSpec.Provider + "', node '" + childSpec.SourceCmsgName
                        + "'; found " + sourceNodes.Length + ".");
                CustomManualSelectorGenerator sourceNode = sourceNodes[0];
                if (childSpec.SourceChildIndex < 0 || childSpec.SourceChildIndex >= sourceNode.m_generators.Count)
                    throw new InvalidDataException("Source child index out of range for '"
                        + childSpec.SourceCmsgName + "'.");
                hkbGenerator? sourceChild = sourceNode.m_generators[childSpec.SourceChildIndex];
                string sourceFingerprint = ChildSemanticFingerprint(providerGraph, sourceChild);
                if (!string.Equals(sourceFingerprint, childSpec.ExpectedSourceChildSemanticFingerprint,
                    StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("Source child semantic fingerprint mismatch for provider '"
                        + childSpec.Provider + "', node '" + childSpec.SourceCmsgName
                        + "', child " + childSpec.SourceChildIndex + ".");
                AnimationRemapSpec? remap = childSpec.AnimationRemap;
                bool exactTargetReuse = string.Equals(childSpec.Provider, "Target", StringComparison.Ordinal)
                    && remap is null;
                if (exactTargetReuse && childSpec.TargetAnimationInternalId.HasValue)
                    throw new InvalidDataException("TargetAnimationInternalId is not allowed for exact Target reuse.");

                hkbGenerator? outputChild;
                string? outputClipName = null;
                string? outputAnimationName = null;
                string? outputAnimationTableValue = null;
                if (exactTargetReuse)
                {
                    outputChild = sourceChild;
                    if (sourceChild is hkbClipGenerator exactTargetClip)
                    {
                        string exactTargetTableValue = ResolveAnimationTableValue(providerGraph, exactTargetClip);
                        if (exactTargetClip.m_animationInternalId >= 0 &&
                            (exactTargetTableValue.StartsWith("<invalid:", StringComparison.Ordinal)
                            || exactTargetTableValue.StartsWith("<null:", StringComparison.Ordinal)))
                            throw new InvalidDataException("Exact Target clip has an invalid animation-table value: "
                                + exactTargetTableValue + ".");
                        outputClipName = exactTargetClip.m_name;
                        outputAnimationName = exactTargetClip.m_animationName;
                        outputAnimationTableValue = exactTargetTableValue;
                    }
                }
                else
                {
                    if (sourceChild is not hkbClipGenerator sourceClip)
                        throw new InvalidDataException("Cross-provider or remapped route children must be hkbClipGenerator objects.");
                    RequireClipAuthorization(sourceClip, childSpec.AllowDeepBindings, childSpec.AllowDeepTriggers,
                        "ExactRoute/" + childSpec.Provider + "/" + childSpec.SourceCmsgName + "[" + childSpec.SourceChildIndex + "]");
                    string sourceTableValue = ResolveAnimationTableValue(providerGraph, sourceClip);
                    if (sourceTableValue.StartsWith("<invalid:", StringComparison.Ordinal)
                        || sourceTableValue.StartsWith("<null:", StringComparison.Ordinal))
                    {
                        // A source mod may intentionally omit the tail of its serialized table.
                        // Repair only the selected clone, with exact source fields and a real
                        // hash-locked physical carrier resolved by the caller's TAE dependency audit.
                        if (sourceClip.m_animationInternalId < providerGraph.Strings.m_animationNames.Count
                            || remap is null || remap.ExpectedAnimationTableValue != sourceTableValue
                            || string.IsNullOrWhiteSpace(remap.DeclaredPhysicalAnimationPath)
                            || string.IsNullOrWhiteSpace(remap.ExpectedPhysicalAnimationSha256)
                            || remap.ExpectedPhysicalAnimationSha256.Length != 64
                            || !Path.IsPathFullyQualified(remap.DeclaredPhysicalAnimationPath)
                            || !File.Exists(remap.DeclaredPhysicalAnimationPath)
                            || !remap.DeclaredPhysicalAnimationPath.EndsWith(".hkx", StringComparison.OrdinalIgnoreCase)
                            || string.IsNullOrWhiteSpace(remap.NewAnimationTableValue)
                            || remap.NewAnimationTableValue.StartsWith("<", StringComparison.Ordinal))
                            throw new InvalidDataException("Incomplete source table requires an exact remap and hash-locked physical HKX: " + sourceTableValue);
                        byte[] physicalBytes = File.ReadAllBytes(remap.DeclaredPhysicalAnimationPath);
                        if (physicalBytes.Length < 16 || !string.Equals(
                            Convert.ToHexString(SHA256.HashData(physicalBytes)), remap.ExpectedPhysicalAnimationSha256,
                            StringComparison.OrdinalIgnoreCase))
                            throw new InvalidDataException("Declared physical animation proof differs.");
                    }

                    string targetClipName = sourceClip.m_name ?? string.Empty;
                    string targetAnimationName = sourceClip.m_animationName ?? string.Empty;
                    string targetTableValue = sourceTableValue;
                    if (remap is not null)
                    {
                        if (!string.Equals(sourceClip.m_name, remap.ExpectedClipName, StringComparison.Ordinal)
                            || !string.Equals(sourceClip.m_animationName, remap.ExpectedAnimationName, StringComparison.Ordinal)
                            || !string.Equals(sourceTableValue, remap.ExpectedAnimationTableValue, StringComparison.Ordinal))
                            throw new InvalidDataException("Animation remap source lock mismatch for provider '"
                                + childSpec.Provider + "', node '" + childSpec.SourceCmsgName
                                + "', child " + childSpec.SourceChildIndex + ".");
                        targetClipName = remap.NewClipName;
                        targetAnimationName = remap.NewAnimationName;
                        targetTableValue = string.IsNullOrEmpty(remap.NewAnimationTableValue)
                            ? sourceTableValue : remap.NewAnimationTableValue;
                        if (string.IsNullOrWhiteSpace(targetClipName)
                            || string.IsNullOrWhiteSpace(targetAnimationName))
                            throw new InvalidDataException("Animation remap target names may not be empty.");
                    }
                    int targetAnimationIndex = ResolveTargetAnimationIndex(
                        targetTableValue, childSpec.TargetAnimationInternalId);
                    string cacheKey = string.Join("\u001f", targetClipName, targetAnimationName,
                        targetTableValue, targetAnimationIndex);
                    if (!cloneCache.TryGetValue(sourceClip,
                        out Dictionary<string, hkbClipGenerator>? remappedClones))
                    {
                        remappedClones = new Dictionary<string, hkbClipGenerator>(StringComparer.Ordinal);
                        cloneCache.Add(sourceClip, remappedClones);
                    }
                    if (!remappedClones.TryGetValue(cacheKey, out hkbClipGenerator? outputClip))
                    {
                        outputClip = CloneClip(sourceClip, providerGraph, target,
                            checked((short)targetAnimationIndex),
                            "ExactRoute/" + childSpec.Provider + "/" + childSpec.SourceCmsgName
                            + "[" + childSpec.SourceChildIndex + "]", childSpec.AllowDeepBindings, childSpec.AllowDeepTriggers);
                        outputClip.m_name = targetClipName;
                        outputClip.m_animationName = targetAnimationName;
                        remappedClones.Add(cacheKey, outputClip);
                        uniqueCloneCount++;
                    }
                    outputChild = outputClip;
                    outputClipName = outputClip.m_name;
                    outputAnimationName = outputClip.m_animationName;
                    outputAnimationTableValue = ResolveAnimationTableValue(target, outputClip);
                }

                children.Add(outputChild);
                childReports.Add(new
                {
                    OutputIndex = outputIndex,
                    childSpec.Provider,
                    childSpec.SourceCmsgName,
                    childSpec.SourceChildIndex,
                    SourceSemanticFingerprint = sourceFingerprint,
                    OutputChildType = outputChild?.GetType().FullName ?? "<null>",
                    OutputClipName = outputClipName,
                    OutputAnimationName = outputAnimationName,
                    OutputAnimationTableValue = outputAnimationTableValue,
                    ReusedTargetObject = exactTargetReuse,
                    Remapped = remap is not null
                });
            }
            planDrafts.Add((nodeSpec, targetNodes[RouteSelectionKey(nodeSpec)], children,
                childReports.ToArray()));
        }

        if (uniqueCloneCount != policy.ExpectedAddedClipObjects)
            throw new InvalidDataException("Unique added clip-object count mismatch. Expected "
                + policy.ExpectedAddedClipObjects + ", got " + uniqueCloneCount + ".");
        if (appendedAnimationNames.Count != policy.ExpectedAppendedAnimationNames)
            throw new InvalidDataException("Appended animation-name count mismatch. Expected "
                + policy.ExpectedAppendedAnimationNames + ", got " + appendedAnimationNames.Count + ".");

        var plans = new List<PlannedNode>();
        foreach (var draft in planDrafts)
        {
            draft.Node.m_generators.Clear();
            draft.Node.m_generators.AddRange(draft.Children);
            string[] expectedChildren = draft.Node.m_generators
                .Select(child => ChildSemanticFingerprint(target, child)).ToArray();
            plans.Add(new PlannedNode(draft.Spec, draft.Node, draft.Children,
                expectedChildren, draft.ChildReports));
        }
        string?[] expectedAnimationNames = target.Strings.m_animationNames.ToArray();
        var expectedNodes = plans.ToDictionary(plan => RouteSelectionKey(plan.Spec), plan => new
        {
            Name = plan.Spec.TargetName,
            CoreFingerprint = CmsgCoreFingerprint(plan.Node),
            FullFingerprint = CmsgFullFingerprint(target, plan.Node),
            EquivalentOccurrenceCount = target.Objects.OfType<CustomManualSelectorGenerator>().Count(node =>
                node.m_name == plan.Node.m_name && CmsgFullFingerprint(target, node) == CmsgFullFingerprint(target, plan.Node)),
            Children = plan.ExpectedChildFingerprints
        }, StringComparer.Ordinal);
        string completePlannedGraph = ReferenceClosureFingerprint(target.Root, (_, _) => false);

        Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
        Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
        string tempOutput = outputFull + ".tmp-" + Guid.NewGuid().ToString("N");
        string tempReport = reportFull + ".tmp-" + Guid.NewGuid().ToString("N");
        try
        {
            HavokBinarySerializer serializer = new(registry);
            using (FileStream stream = File.Create(tempOutput))
                serializer.Write(target.Root, stream);
            GraphView readback = LoadGraph(registry, tempOutput, "Readback");
            if (ReferenceClosureFingerprint(readback.Root, (_, _) => false) != completePlannedGraph)
                throw new InvalidDataException("Complete planned rooted graph/reference-sharing readback differs.");

            if (!SameStrings(readback.Strings.m_eventNames, eventNamesBefore)
                || !SameStrings(readback.Strings.m_attributeNames, attributeNamesBefore)
                || !SameStrings(readback.Strings.m_variableNames, variableNamesBefore)
                || !SameStrings(readback.Strings.m_characterPropertyNames, characterPropertyNamesBefore))
                throw new InvalidDataException("Readback changed a non-animation string table.");
            if (!SameStrings(readback.Strings.m_animationNames, expectedAnimationNames)
                || !readback.Strings.m_animationNames.Take(animationNamesBefore.Length)
                    .SequenceEqual(animationNamesBefore, StringComparer.Ordinal))
                throw new InvalidDataException("Readback animation string table differs from the declared prefix plus exact appends.");
            if (GraphDataFingerprint(readback) != graphDataBefore)
                throw new InvalidDataException("Readback changed non-animation graph data values or external references.");

            Dictionary<string, int> stateMachinesAfter = FingerprintMultiset(
                readback.Objects.OfType<hkbStateMachine>(), StateMachineSnapshot);
            if (!SameDictionary(stateMachinesBefore, stateMachinesAfter))
                throw new InvalidDataException("Readback changed the state-machine fingerprint multiset.");
            Dictionary<string, int> nonTargetCmsgAfter = FingerprintMultiset(
                readback.Objects.OfType<CustomManualSelectorGenerator>(), node => CmsgSemanticSnapshot(readback, node));
            foreach (PlannedNode plan in plans)
            {
                string fingerprint = CmsgFullFingerprint(target, plan.Node);
                if (!nonTargetCmsgAfter.TryGetValue(fingerprint, out int count) || count < 1)
                    throw new InvalidDataException("Planned target occurrence absent from full readback multiset.");
                if (count == 1) nonTargetCmsgAfter.Remove(fingerprint); else nonTargetCmsgAfter[fingerprint] = count - 1;
            }
            if (!SameDictionary(nonTargetCmsgBefore, nonTargetCmsgAfter))
                throw new InvalidDataException("Readback changed the non-target CMSG fingerprint multiset.");

            foreach ((string name, var expected) in expectedNodes)
            {
                CustomManualSelectorGenerator[] nodes = readback.Objects
                    .OfType<CustomManualSelectorGenerator>()
                    .Where(node => string.Equals(node.m_name, expected.Name, StringComparison.Ordinal)
                        && string.Equals(CmsgCoreFingerprint(node), expected.CoreFingerprint, StringComparison.OrdinalIgnoreCase)
                        && string.Equals(CmsgFullFingerprint(readback, node), expected.FullFingerprint, StringComparison.OrdinalIgnoreCase)).ToArray();
                if (nodes.Length != expected.EquivalentOccurrenceCount)
                    throw new InvalidDataException("Readback target node occurrence mismatch for '" + name + "'.");
                CustomManualSelectorGenerator node = nodes[0];
                string[] children = node.m_generators
                    .Select(child => ChildSemanticFingerprint(readback, child)).ToArray();
                if (!string.Equals(CmsgCoreFingerprint(node), expected.CoreFingerprint,
                        StringComparison.Ordinal)
                    || !string.Equals(CmsgFullFingerprint(readback, node), expected.FullFingerprint,
                        StringComparison.Ordinal)
                    || !children.SequenceEqual(expected.Children, StringComparer.Ordinal))
                    throw new InvalidDataException("Readback target CMSG semantic mismatch for '" + name + "'.");
            }

            Dictionary<string, int> typeCountsAfter = TypeCounts(readback.Objects);
            string clipType = typeof(hkbClipGenerator).FullName!;
            Dictionary<string, int> objectTypeDeltas = typeCountsBefore.Keys
                .Union(typeCountsAfter.Keys, StringComparer.Ordinal)
                .Select(key => new
                {
                    Key = key,
                    Delta = typeCountsAfter.GetValueOrDefault(key) - typeCountsBefore.GetValueOrDefault(key)
                })
                .Where(value => value.Delta != 0)
                .ToDictionary(value => value.Key, value => value.Delta, StringComparer.Ordinal);
            int clipObjectDelta = typeCountsAfter.GetValueOrDefault(clipType)
                - typeCountsBefore.GetValueOrDefault(clipType);
            if (clipObjectDelta != policy.ExpectedReadbackClipObjectDelta)
                throw new InvalidDataException("Readback hkbClipGenerator object delta mismatch. Expected "
                    + policy.ExpectedReadbackClipObjectDelta + ", got " + clipObjectDelta
                    + ". Full object deltas=" + JsonSerializer.Serialize(objectTypeDeltas.OrderBy(pair => pair.Key)));
            string[] disallowedClosureTypes = objectTypeDeltas.Keys.Where(type =>
                    !string.Equals(type, typeof(hkbClipGenerator).FullName, StringComparison.Ordinal)
                    && !string.Equals(type, typeof(hkbVariableBindingSet).FullName, StringComparison.Ordinal)
                    && !string.Equals(type, typeof(hkbVariableBindingSet.Binding).FullName, StringComparison.Ordinal)
                    && !string.Equals(type, typeof(hkbClipTriggerArray).FullName, StringComparison.Ordinal)
                    && !string.Equals(type, typeof(hkbClipTrigger).FullName, StringComparison.Ordinal)
                    && !string.Equals(type, typeof(hkbEventProperty).FullName, StringComparison.Ordinal)
                    && !string.Equals(type, typeof(hkPropertyBag).FullName, StringComparison.Ordinal))
                .Order(StringComparer.Ordinal).ToArray();
            if (disallowedClosureTypes.Length != 0)
                throw new InvalidDataException("Selected clip closure added unsupported object types: "
                    + JsonSerializer.Serialize(disallowedClosureTypes));

            hkbClipGenerator[] positiveInvalidClipsAfter = readback.Objects.OfType<hkbClipGenerator>()
                .Where(clip => clip.m_animationInternalId >= readback.Strings.m_animationNames.Count).ToArray();
            if (positiveInvalidClipsAfter.Length != 0)
                throw new InvalidDataException("Readback contains clips with positive out-of-range animation-table indices: "
                    + positiveInvalidClipsAfter.Length + ".");
            Dictionary<string, int> negativeSentinelClipsAfter = FingerprintMultiset(
                readback.Objects.OfType<hkbClipGenerator>().Where(clip => clip.m_animationInternalId < 0),
                clip => ClipSemanticSnapshot(readback, clip));
            if (!SameDictionary(negativeSentinelClipsBefore, negativeSentinelClipsAfter))
                throw new InvalidDataException("Readback changed the target's pre-existing negative-sentinel clip multiset.");

            RequireHash(Sha256File(targetFull), policy.ExpectedTargetSha256, "Target after patch");
            foreach (RouteSourceSpec sourceSpec in policy.Sources)
                RequireHash(Sha256File(sources[sourceSpec.Label].Path), sourceSpec.ExpectedSha256,
                    "Source after patch/" + sourceSpec.Label);

            string outputSha256 = Sha256File(tempOutput);
            var report = new
            {
                Schema = ReportSchema,
                Registry = new { Path = registryFull, Sha256 = Sha256File(registryFull) },
                Policy = new { Path = policyFull, Sha256 = Sha256File(policyFull) },
                Target = new
                {
                    Path = targetFull,
                    Sha256 = policy.ExpectedTargetSha256,
                    Objects = target.Objects.Count,
                    AnimationNames = animationNamesBefore.Length,
                    NegativeSentinelClips = negativeSentinelClipsBefore.Values.Sum()
                },
                Sources = policy.Sources.Select(spec => new
                {
                    spec.Label,
                    Path = sources[spec.Label].Path,
                    Sha256 = sources[spec.Label].Sha256,
                    Objects = sources[spec.Label].Objects.Count
                }).ToArray(),
                Output = new
                {
                    Path = outputFull,
                    Sha256 = outputSha256,
                    Objects = readback.Objects.Count,
                    AnimationNames = readback.Strings.m_animationNames.Count,
                    NegativeSentinelClips = negativeSentinelClipsAfter.Values.Sum()
                },
                AddedClipObjectsConstructed = uniqueCloneCount,
                ReadbackClipObjectDelta = clipObjectDelta,
                ObjectTypeDelta = objectTypeDeltas.OrderBy(pair => pair.Key, StringComparer.Ordinal)
                    .Select(pair => new
                    {
                        Type = pair.Key,
                        Before = typeCountsBefore.GetValueOrDefault(pair.Key),
                        After = typeCountsAfter.GetValueOrDefault(pair.Key),
                        Delta = pair.Value
                    }).ToArray(),
                AppendedAnimationNames = appendedAnimationNames,
                Nodes = plans.Select(plan => new
                {
                    plan.Spec.TargetName,
                    BeforeChildren = plan.Spec.ExpectedTargetChildCount,
                    AfterChildren = plan.Children.Count,
                    Children = plan.ChildReports
                }).ToArray(),
                Verification = new
                {
                    InputsHashLockedAndUnchanged = true,
                    BinaryHkLibReadWrite = true,
                    NonAnimationStringTablesPreserved = true,
                    NonAnimationGraphDataValuesAndReferencesPreserved = true,
                    AnimationTablePrefixPreserved = true,
                    ExactAnimationTableAppends = true,
                    NonTargetCmsgPreserved = true,
                    TargetCmsgCoreFieldsPreserved = true,
                    ExactOrderedTargetChildrenVerified = true,
                    StateMachinesPreserved = true,
                    SelectedClipClosureObjectTypesOnly = true,
                    ExactReadbackClipObjectDelta = true,
                    NoPositiveOutOfRangeClipAnimationIndices = true,
                    PreExistingNegativeSentinelClipsPreserved = true,
                    ReadbackParsed = true
                },
                StaticStatus = "STATIC_PASS"
            };
            File.WriteAllText(tempReport,
                JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
            File.Move(tempOutput, outputFull);
            try
            {
                File.Move(tempReport, reportFull);
            }
            catch
            {
                if (File.Exists(outputFull)) File.Delete(outputFull);
                throw;
            }
            Console.WriteLine("HavokExactCmsgPatch|Nodes=" + plans.Count
                + "|Clones=" + uniqueCloneCount + "|ClipDelta=" + clipObjectDelta
                + "|AnimationNames=" + appendedAnimationNames.Count
                + "|Output=" + outputFull + "|Report=" + reportFull);
            return 0;
        }
        finally
        {
            if (File.Exists(tempOutput)) File.Delete(tempOutput);
            if (File.Exists(tempReport)) File.Delete(tempReport);
        }
    }
}
