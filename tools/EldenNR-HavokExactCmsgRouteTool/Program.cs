using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace EldenNR.HavokExactCmsgRouteTool;

internal static partial class Program
{
    private const string PolicySchemaV1 = "EldenNR.HavokExactCmsgRouteTool.Policy.v1";
    private const string PolicySchemaV2 = "EldenNR.HavokExactCmsgRouteTool.Policy.v2";
    private const string PolicySchemaV3 = "EldenNR.HavokExactCmsgRouteTool.Policy.v3";
    private const string InspectSchema = "EldenNR.HavokExactCmsgRouteTool.Inspect.v1";
    private const string ReportSchemaV1 = "EldenNR.HavokExactCmsgRouteTool.Report.v1";
    private const string ReportSchemaV2 = "EldenNR.HavokExactCmsgRouteTool.Report.v2";
    private const string ReportSchemaV3 = "EldenNR.HavokExactCmsgRouteTool.Report.v3";
    private const string PreserveTruncatedTableMode =
        "PRESERVE_EXISTING_ALLOW_DECLARED_CONTIGUOUS_APPEND";
    private const string ExactDeepDependencyMode =
        "COPY_EXACT_DEEP_CLIP_DEPENDENCIES_WITH_IDENTICAL_NON_ANIMATION_TABLES";
    private const string ReuseTargetDeepDependencyMode =
        "REUSE_TARGET_DEEP_CLIP_DEPENDENCIES_WITH_NO_NON_CLIP_DELTAS";
    private const string PruneTargetDeepDependencyMode =
        "REUSE_TARGET_DEEP_CLIP_DEPENDENCIES_WITH_DECLARED_ORPHAN_BINDING_PRUNING";

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length == 4 && args[0].Equals("inspect", StringComparison.OrdinalIgnoreCase))
                return Inspect(args[1], args[2], args[3]);
            if (args.Length == 6 && args[0].Equals("patch-clip-speeds", StringComparison.OrdinalIgnoreCase))
                return PatchClipSpeeds(args[1], args[2], args[3], args[4], args[5]);
            if (args.Length == 6 && args[0].Equals("bind-clip-speeds", StringComparison.OrdinalIgnoreCase))
                return BindClipSpeeds(args[1], args[2], args[3], args[4], args[5]);
            if (args.Length == 6 && args[0].Equals("pin-selectors", StringComparison.OrdinalIgnoreCase))
                return PinSelectors(args[1], args[2], args[3], args[4], args[5]);
            if (args.Length == 6 && args[0].Equals("patch-clip-flags", StringComparison.OrdinalIgnoreCase))
                return PatchClipFlags(args[1], args[2], args[3], args[4], args[5]);
            if (args.Length == 5 && args[0].Equals("compare-complete", StringComparison.OrdinalIgnoreCase))
                return CompareComplete(args[1], args[2], args[3], args[4]);
            if (args.Length == 6 && args[0].Equals("patch", StringComparison.OrdinalIgnoreCase))
                return Patch(args[1], args[2], args[3], args[4], args[5]);
            if (args.Length == 6 && args[0].Equals("append-animation-tail", StringComparison.OrdinalIgnoreCase))
                return AppendAnimationTail(args[1], args[2], args[3], args[4], args[5]);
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
        Console.Error.WriteLine("  EldenNR-HavokExactCmsgRouteTool patch-clip-flags <registry.xml> <target.hkx> <policy.json> <output.hkx> <report.json>");
        Console.Error.WriteLine("  EldenNR-HavokExactCmsgRouteTool inspect <registry.xml> <graph.hkx> <report.json>");
        Console.Error.WriteLine("  EldenNR-HavokExactCmsgRouteTool pin-selectors <registry.xml> <target.hkx> <policy.json> <output.hkx> <report.json>");
        Console.Error.WriteLine("  EldenNR-HavokExactCmsgRouteTool patch <registry.xml> <target.hkx> <policy.json> <output.hkx> <report.json>");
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

    private static object? BindingSnapshot(hkbClipGenerator clip) =>
        clip.m_variableBindingSet is null ? null : new
        {
            clip.m_variableBindingSet.m_indexOfBindingToEnable,
            Bindings = clip.m_variableBindingSet.m_bindings.Select(binding => new
            {
                binding.m_memberPath,
                binding.m_variableIndex,
                binding.m_bitIndex,
                BindingType = (int)binding.m_bindingType
            }).ToArray()
        };

    private static object? TriggerSnapshot(hkbClipGenerator clip) =>
        clip.m_triggers is null ? null : new
        {
            Triggers = clip.m_triggers.m_triggers.Select(trigger => new
            {
                LocalTimeBits = BitConverter.SingleToInt32Bits(trigger.m_localTime),
                trigger.m_relativeToEndOfClip,
                trigger.m_acyclic,
                trigger.m_isAnnotation,
                trigger.m_event.m_id,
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
        VariableBindings = BindingSnapshot(clip),
        Triggers = TriggerSnapshot(clip)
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

    private static Dictionary<string, int> AddMultisets(
        IReadOnlyDictionary<string, int> left,
        IReadOnlyDictionary<string, int> right)
    {
        var result = new Dictionary<string, int>(left, StringComparer.Ordinal);
        foreach ((string fingerprint, int count) in right)
            result[fingerprint] = result.GetValueOrDefault(fingerprint) + count;
        return result;
    }

    private static hkbClipGenerator CloneClip(
        hkbClipGenerator source,
        short targetAnimationInternalId,
        string label,
        bool copyDeepDependencies)
    {
        if (source.m_variableBindingSet is not null && !copyDeepDependencies)
            throw new InvalidDataException(label + " source clip has variable bindings; deep cloning is not authorized.");
        if (source.m_triggers is not null && !copyDeepDependencies)
            throw new InvalidDataException(label + " source clip has triggers; deep cloning is not authorized.");
        return new hkbClipGenerator
        {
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
            m_animationInternalId = targetAnimationInternalId,
            m_variableBindingSet = copyDeepDependencies ? source.m_variableBindingSet : null,
            m_triggers = copyDeepDependencies ? source.m_triggers : null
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
                ClipSemantics = ClipSemanticSnapshot(graph, clip),
                clip.m_name,
                clip.m_animationName,
                clip.m_animationInternalId,
                clip.m_userData,
                clip.m_userPartitionMask,
                AnimationTableValue = ResolveAnimationTableValue(graph, clip),
                PlaybackSpeedBits = BitConverter.SingleToInt32Bits(clip.m_playbackSpeed),
                Mode = (int)clip.m_mode,
                clip.m_flags,
                HasPropertyBag = clip.m_propertyBag is not null,
                HasVariableBindings = clip.m_variableBindingSet is not null,
                HasTriggers = clip.m_triggers is not null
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
                EventNameValues = graph.Strings.m_eventNames.ToArray(),
                VariableNameValues = graph.Strings.m_variableNames.ToArray(),
                CharacterPropertyNameValues = graph.Strings.m_characterPropertyNames.ToArray(),
                ObjectReferences = References(graph).Snapshot(),
                CloneCacheKeyFields = new[] { "m_name", "m_animationName", "AnimationTableValue", "TargetAnimationInternalId", "DeclaredPhysicalAnimationPath" },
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
                    Core = CmsgCoreSnapshot(node),
                    FullFingerprint = CmsgFullFingerprint(graph, node),
                    ChildCount = node.m_generators.Count,
                    OffsetType = (int)node.m_offsetType,
                    node.m_animId,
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
        bool preserveTruncatedAnimationTable = string.Equals(policy.Schema, PolicySchemaV2, StringComparison.Ordinal);
        bool copyExactDeepDependencies = string.Equals(policy.Schema, PolicySchemaV3, StringComparison.Ordinal);
        if (!preserveTruncatedAnimationTable
            && !copyExactDeepDependencies
            && !string.Equals(policy.Schema, PolicySchemaV1, StringComparison.Ordinal))
            throw new InvalidDataException("Unsupported policy schema: " + policy.Schema);
        PositiveOutOfRangeContractSpec? positiveOutOfRangeContract =
            policy.PositiveOutOfRangeContract;
        DeepClipDependencyContractSpec? deepClipDependencyContract = policy.DeepClipDependencyContract;
        if (!preserveTruncatedAnimationTable && positiveOutOfRangeContract is not null)
            throw new InvalidDataException("Policy v1 may not declare PositiveOutOfRangeContract.");
        if (preserveTruncatedAnimationTable)
        {
            if (positiveOutOfRangeContract is null)
                throw new InvalidDataException("Policy v2 requires PositiveOutOfRangeContract.");
            if (!string.Equals(positiveOutOfRangeContract.Mode,
                    PreserveTruncatedTableMode, StringComparison.Ordinal))
                throw new InvalidDataException("Unsupported positive out-of-range contract mode: "
                    + positiveOutOfRangeContract.Mode);
            if (!positiveOutOfRangeContract.PreserveAnimationTable
                || policy.ExpectedAppendedAnimationNames != 0)
                throw new InvalidDataException("Policy v2 must preserve the animation table and append zero names.");
            if (positiveOutOfRangeContract.ExpectedAddedCount != policy.ExpectedAddedClipObjects
                || positiveOutOfRangeContract.ExpectedAddedCount != policy.ExpectedReadbackClipObjectDelta
                || positiveOutOfRangeContract.ExpectedAddedCount <= 0)
                throw new InvalidDataException("Policy v2 added-count locks must be equal and positive.");
            if (positiveOutOfRangeContract.RequiredFirstAddedIndex
                    != positiveOutOfRangeContract.ExpectedExistingMaximumIndex + 1)
                throw new InvalidDataException("Policy v2 first added index must immediately follow the locked existing maximum.");
            int finalDeclaredIndex = checked(positiveOutOfRangeContract.RequiredFirstAddedIndex
                + positiveOutOfRangeContract.ExpectedAddedCount - 1);
            if (positiveOutOfRangeContract.RequiredFirstAddedIndex < 0
                || finalDeclaredIndex > short.MaxValue)
                throw new InvalidDataException("Policy v2 declared positive out-of-range index range exceeds Int16 capacity.");
        }
        if (copyExactDeepDependencies)
        {
            if (positiveOutOfRangeContract is not null)
                throw new InvalidDataException("Policy v3 may not declare PositiveOutOfRangeContract.");
            bool targetOnlyReuse = deepClipDependencyContract is not null
                && string.Equals(deepClipDependencyContract.Mode, ReuseTargetDeepDependencyMode, StringComparison.Ordinal)
                && policy.Sources.Count == 0
                && policy.Nodes.SelectMany(node => node.OutputChildren).All(child => child.Provider == "Target")
                && deepClipDependencyContract.ExpectedNonClipObjectTypeDeltas is not null
                && deepClipDependencyContract.ExpectedNonClipObjectTypeDeltas.Count == 0;
            bool targetBindingPruning = deepClipDependencyContract is not null
                && deepClipDependencyContract.Mode == PruneTargetDeepDependencyMode
                && policy.Sources.Count == 0
                && policy.Nodes.SelectMany(node => node.OutputChildren).All(child => child.Provider == "Target")
                && deepClipDependencyContract.ExpectedNonClipObjectTypeDeltas is { Count: > 0 }
                && deepClipDependencyContract.ExpectedNonClipObjectTypeDeltas.All(pair =>
                    pair.Value < 0 && pair.Key is "HKLib.hk2018.hkbVariableBindingSet"
                        or "HKLib.hk2018.hkbVariableBindingSet+Binding");
            if (deepClipDependencyContract is null
                || (!targetOnlyReuse && !targetBindingPruning && !string.Equals(deepClipDependencyContract.Mode, ExactDeepDependencyMode, StringComparison.Ordinal))
                || deepClipDependencyContract.ExpectedDeepClipObjects <= 0
                || deepClipDependencyContract.ExpectedNonClipObjectTypeDeltas is null
                || (!targetOnlyReuse && !targetBindingPruning && deepClipDependencyContract.ExpectedNonClipObjectTypeDeltas.Count == 0)
                || (!targetBindingPruning && deepClipDependencyContract.ExpectedNonClipObjectTypeDeltas.Any(pair =>
                    string.IsNullOrWhiteSpace(pair.Key) || pair.Value <= 0)))
                throw new InvalidDataException("Policy v3 requires a positive exact deep-dependency contract, or target-only reference reuse with zero non-clip deltas.");
        }
        else if (deepClipDependencyContract is not null)
            throw new InvalidDataException("Only policy v3 may declare DeepClipDependencyContract.");
        RequireHash(Sha256File(registryFull), policy.ExpectedRegistrySha256, "Registry");
        RequireHash(Sha256File(targetFull), policy.ExpectedTargetSha256, "Target");
        if (policy.Nodes.Count == 0)
            throw new InvalidDataException("Policy must contain at least one target node.");
        string SelectionKey(string? name, string fingerprint, int? objectIndex) =>
            (name ?? string.Empty) + "|" + fingerprint.ToLowerInvariant() + "|"
            + (objectIndex.HasValue ? objectIndex.Value.ToString(System.Globalization.CultureInfo.InvariantCulture) : "*");
        string[] duplicateTargetNames = policy.Nodes.GroupBy(value => SelectionKey(value.TargetName, value.ExpectedTargetFullFingerprint, value.ExpectedTargetObjectIndex), StringComparer.Ordinal)
            .Where(group => group.Count() != 1).Select(group => group.Key).Order(StringComparer.Ordinal).ToArray();
        if (duplicateTargetNames.Length != 0)
            throw new InvalidDataException("Policy target name/fingerprint selectors must be unique: "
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
            HavokTypeRegistry sourceRegistry = registry;
            if (sourceSpec.RegistryPath is not null)
            {
                if (policy.Schema == PolicySchemaV3 || string.IsNullOrWhiteSpace(sourceSpec.ExpectedRegistrySha256))
                    throw new InvalidDataException("Separate source registry requires a hash-locked plain-clip policy.");
                string sourceRegistryPath = FullFile(Path.IsPathRooted(sourceSpec.RegistryPath)
                    ? sourceSpec.RegistryPath : Path.Combine(policyDirectory, sourceSpec.RegistryPath), "Source registry");
                RequireHash(Sha256File(sourceRegistryPath), sourceSpec.ExpectedRegistrySha256, "Source registry");
                sourceRegistry = HavokTypeRegistry.Load(sourceRegistryPath);
            }
            GraphView source = LoadGraph(sourceRegistry, sourcePath, "Source/" + sourceSpec.Label);
            RequireHash(source.Sha256, sourceSpec.ExpectedSha256, "Source/" + sourceSpec.Label);
            sources.Add(sourceSpec.Label, source);
        }
        if (copyExactDeepDependencies)
            foreach ((string label, GraphView source) in sources)
                if (!SameStrings(source.Strings.m_eventNames, target.Strings.m_eventNames)
                    || !SameStrings(source.Strings.m_attributeNames, target.Strings.m_attributeNames)
                    || !SameStrings(source.Strings.m_variableNames, target.Strings.m_variableNames)
                    || !SameStrings(source.Strings.m_characterPropertyNames, target.Strings.m_characterPropertyNames))
                    throw new InvalidDataException("Policy v3 source '" + label
                        + "' does not exactly match the target non-animation string tables.");

        string?[] eventNamesBefore = target.Strings.m_eventNames.ToArray();
        string?[] attributeNamesBefore = target.Strings.m_attributeNames.ToArray();
        string?[] variableNamesBefore = target.Strings.m_variableNames.ToArray();
        string?[] characterPropertyNamesBefore = target.Strings.m_characterPropertyNames.ToArray();
        string?[] animationNamesBefore = target.Strings.m_animationNames.ToArray();
        Dictionary<string, int> typeCountsBefore = TypeCounts(target.Objects);
        hkbClipGenerator[] positiveInvalidClipsBefore = target.Objects.OfType<hkbClipGenerator>()
            .Where(clip => clip.m_animationInternalId >= animationNamesBefore.Length).ToArray();
        int positiveInvalidMaximumBefore = positiveInvalidClipsBefore.Length == 0
            ? -1 : positiveInvalidClipsBefore.Max(clip => (int)clip.m_animationInternalId);
        Dictionary<string, int> positiveInvalidClipsBeforeFingerprints = FingerprintMultiset(
            positiveInvalidClipsBefore, clip => ClipSemanticSnapshot(target, clip));
        if (!preserveTruncatedAnimationTable && positiveInvalidClipsBefore.Length != 0)
            throw new InvalidDataException("Target contains clips with positive out-of-range animation-table indices: "
                + positiveInvalidClipsBefore.Length + ". Repair the target animation table before patching routes.");
        if (preserveTruncatedAnimationTable
            && (positiveInvalidClipsBefore.Length != positiveOutOfRangeContract!.ExpectedExistingCount
                || positiveInvalidMaximumBefore != positiveOutOfRangeContract.ExpectedExistingMaximumIndex))
            throw new InvalidDataException("Target positive out-of-range inventory lock mismatch. Expected Count="
                + positiveOutOfRangeContract.ExpectedExistingCount + ", Max="
                + positiveOutOfRangeContract.ExpectedExistingMaximumIndex + "; got Count="
                + positiveInvalidClipsBefore.Length + ", Max=" + positiveInvalidMaximumBefore + ".");
        Dictionary<string, int> negativeSentinelClipsBefore = FingerprintMultiset(
            target.Objects.OfType<hkbClipGenerator>().Where(clip => clip.m_animationInternalId < 0),
            clip => ClipSemanticSnapshot(target, clip));
        Dictionary<string, int> stateMachinesBefore = FingerprintMultiset(
            target.Objects.OfType<hkbStateMachine>(), StateMachineSnapshot);
        var targetNodes = new Dictionary<string, CustomManualSelectorGenerator>(StringComparer.Ordinal);
        var targetNodeIndices = new HashSet<int>();
        foreach (RouteNodeSpec nodeSpec in policy.Nodes)
        {
            var matches = target.Objects.Select((value, index) => new { value, index })
                .Where(item => item.value is CustomManualSelectorGenerator node
                    && (!nodeSpec.ExpectedTargetObjectIndex.HasValue
                        || item.index == nodeSpec.ExpectedTargetObjectIndex.Value)
                    && string.Equals(node.m_name, nodeSpec.TargetName, StringComparison.Ordinal)
                    && string.Equals(CmsgFullFingerprint(target, node), nodeSpec.ExpectedTargetFullFingerprint,
                        StringComparison.OrdinalIgnoreCase))
                .Select(item => new { Node = (CustomManualSelectorGenerator)item.value, Index = item.index })
                .ToArray();
            if (matches.Length != 1)
                throw new InvalidDataException("Target node selector '" + nodeSpec.TargetName
                    + "' at object index " + (nodeSpec.ExpectedTargetObjectIndex?.ToString()
                        ?? "<unspecified>") + " must resolve uniquely; found " + matches.Length + ".");
            CustomManualSelectorGenerator node = matches[0].Node;
            int nodeIndex = matches[0].Index;
            if (nodeSpec.ExpectedTargetObjectIndex.HasValue
                && nodeIndex != nodeSpec.ExpectedTargetObjectIndex.Value)
                throw new InvalidDataException("Target node object-index lock mismatch for '"
                    + nodeSpec.TargetName + "'.");
            if (!string.Equals(CmsgCoreFingerprint(node), nodeSpec.ExpectedTargetCoreFingerprint,
                    StringComparison.OrdinalIgnoreCase)
                || !string.Equals(CmsgFullFingerprint(target, node), nodeSpec.ExpectedTargetFullFingerprint,
                    StringComparison.OrdinalIgnoreCase)
                || node.m_generators.Count != nodeSpec.ExpectedTargetChildCount)
                throw new InvalidDataException("Target node lock mismatch for '" + nodeSpec.TargetName + "'.");
            targetNodes.Add(SelectionKey(nodeSpec.TargetName, nodeSpec.ExpectedTargetFullFingerprint,
                nodeSpec.ExpectedTargetObjectIndex), node);
            if (!targetNodeIndices.Add(nodeIndex))
                throw new InvalidDataException("Target node object index selected more than once: " + nodeIndex + ".");
        }
        Dictionary<string, int> nonTargetCmsgBefore = FingerprintMultiset(
            target.Objects.Select((value, index) => new { value, index })
                .Where(item => item.value is CustomManualSelectorGenerator
                    && !targetNodeIndices.Contains(item.index))
                .Select(item => (CustomManualSelectorGenerator)item.value),
            node => CmsgSemanticSnapshot(target, node));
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
        int deepCloneCount = 0;

        int ResolveTargetAnimationIndex(string value, int? explicitIndex)
        {
            if (preserveTruncatedAnimationTable)
            {
                if (!explicitIndex.HasValue)
                    throw new InvalidDataException("Policy v2 requires an explicit target animation ID for every cloned clip.");
                int rawIndex = explicitIndex.Value;
                int first = positiveOutOfRangeContract!.RequiredFirstAddedIndex;
                int last = checked(first + positiveOutOfRangeContract.ExpectedAddedCount - 1);
                if (rawIndex < first || rawIndex > last)
                    throw new InvalidDataException("Policy v2 explicit target animation ID is outside the declared contiguous range: "
                        + rawIndex + " not in [" + first + ", " + last + "].");
                if (rawIndex < target.Strings.m_animationNames.Count)
                    throw new InvalidDataException("Policy v2 explicit target animation ID is not out of range: " + rawIndex + ".");
                return rawIndex;
            }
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

                var sourceMatches = providerGraph.Objects.Select((value, index) => new { value, index })
                    .Where(item => item.value is CustomManualSelectorGenerator node
                        && (!childSpec.ExpectedSourceCmsgObjectIndex.HasValue
                            || item.index == childSpec.ExpectedSourceCmsgObjectIndex.Value)
                        && string.Equals(node.m_name, childSpec.SourceCmsgName, StringComparison.Ordinal)
                        && string.Equals(CmsgFullFingerprint(providerGraph, node),
                            childSpec.ExpectedSourceCmsgFullFingerprint, StringComparison.OrdinalIgnoreCase))
                    .Select(item => new { Node = (CustomManualSelectorGenerator)item.value, Index = item.index })
                    .ToArray();
                if (sourceMatches.Length != 1)
                    throw new InvalidDataException("Source CMSG selector did not resolve uniquely for provider '"
                        + childSpec.Provider + "', node '" + childSpec.SourceCmsgName
                        + "' at object index " + (childSpec.ExpectedSourceCmsgObjectIndex?.ToString()
                            ?? "<unspecified>") + "; found " + sourceMatches.Length + ".");
                CustomManualSelectorGenerator sourceNode = sourceMatches[0].Node;
                int sourceNodeIndex = sourceMatches[0].Index;
                if (childSpec.ExpectedSourceCmsgObjectIndex.HasValue
                    && sourceNodeIndex != childSpec.ExpectedSourceCmsgObjectIndex.Value)
                    throw new InvalidDataException("Source CMSG object-index lock mismatch for provider '"
                        + childSpec.Provider + "', node '" + childSpec.SourceCmsgName + "'.");                if (childSpec.SourceChildIndex < 0 || childSpec.SourceChildIndex >= sourceNode.m_generators.Count)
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
                string? declaredPhysicalAnimationPath = null;
                if (exactTargetReuse)
                {
                    outputChild = sourceChild;
                    if (sourceChild is hkbClipGenerator exactTargetClip)
                    {
                        string exactTargetTableValue = ResolveAnimationTableValue(providerGraph, exactTargetClip);
                        bool exactTargetPositiveOutOfRange = exactTargetClip.m_animationInternalId
                            >= providerGraph.Strings.m_animationNames.Count;
                        if (exactTargetTableValue.StartsWith("<null:", StringComparison.Ordinal)
                            || (!preserveTruncatedAnimationTable && exactTargetPositiveOutOfRange))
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
                    string sourceTableValue = ResolveAnimationTableValue(providerGraph, sourceClip);
                    bool sourceTableValueIsInvalid = sourceTableValue.StartsWith("<invalid:", StringComparison.Ordinal)
                        || sourceTableValue.StartsWith("<null:", StringComparison.Ordinal);
                    // A hash-locked AnimationRemap may explicitly bridge a source graph whose
                    // animation-name table is truncated while the clip still declares its exact
                    // semantic animation name. The invalid marker remains part of the policy lock;
                    // unremapped cross-provider reuse is still rejected.
                    if (sourceTableValueIsInvalid && remap is null)
                        throw new InvalidDataException("Source clip has an invalid animation-table value without an explicit remap: "
                            + sourceTableValue + ".");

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
                        declaredPhysicalAnimationPath = remap.DeclaredPhysicalAnimationPath;
                        targetTableValue = string.IsNullOrEmpty(remap.NewAnimationTableValue)
                            ? sourceTableValue : remap.NewAnimationTableValue;
                        if (string.IsNullOrWhiteSpace(targetClipName)
                            || string.IsNullOrWhiteSpace(targetAnimationName))
                            throw new InvalidDataException("Animation remap target names may not be empty.");
                    }
                    if (preserveTruncatedAnimationTable)
                    {
                        if (remap is null
                            || !string.IsNullOrEmpty(remap.NewAnimationTableValue)
                            || string.IsNullOrWhiteSpace(declaredPhysicalAnimationPath)
                            || !declaredPhysicalAnimationPath.EndsWith(".hkx", StringComparison.OrdinalIgnoreCase))
                            throw new InvalidDataException("Policy v2 clones require an explicit remap, an empty NewAnimationTableValue, and a declared physical .hkx path.");
                        targetTableValue = sourceTableValue;
                    }
                    int targetAnimationIndex = ResolveTargetAnimationIndex(
                        targetTableValue, childSpec.TargetAnimationInternalId);
                    string cacheKey = string.Join("\u001f", targetClipName, targetAnimationName,
                        targetTableValue, targetAnimationIndex, declaredPhysicalAnimationPath);
                    if (!cloneCache.TryGetValue(sourceClip,
                        out Dictionary<string, hkbClipGenerator>? remappedClones))
                    {
                        remappedClones = new Dictionary<string, hkbClipGenerator>(StringComparer.Ordinal);
                        cloneCache.Add(sourceClip, remappedClones);
                    }
                    if (!remappedClones.TryGetValue(cacheKey, out hkbClipGenerator? outputClip))
                    {
                        bool hasDeepDependencies = sourceClip.m_variableBindingSet is not null
                            || sourceClip.m_triggers is not null;
                        outputClip = CloneClip(sourceClip, checked((short)targetAnimationIndex),
                            "ExactRoute/" + childSpec.Provider + "/" + childSpec.SourceCmsgName
                            + "[" + childSpec.SourceChildIndex + "]", copyExactDeepDependencies);
                        outputClip.m_name = targetClipName;
                        outputClip.m_animationName = targetAnimationName;
                        remappedClones.Add(cacheKey, outputClip);
                        uniqueCloneCount++;
                        if (hasDeepDependencies) deepCloneCount++;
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
                    SourceCmsgObjectIndex = sourceNodeIndex,
                    childSpec.SourceChildIndex,
                    SourceSemanticFingerprint = sourceFingerprint,
                    OutputChildType = outputChild?.GetType().FullName ?? "<null>",
                    OutputClipName = outputClipName,
                    OutputAnimationName = outputAnimationName,
                    OutputAnimationTableValue = outputAnimationTableValue,
                    DeclaredPhysicalAnimationPath = declaredPhysicalAnimationPath,
                    ReusedTargetObject = exactTargetReuse,
                    Remapped = remap is not null
                });
            }
            planDrafts.Add((nodeSpec, targetNodes[SelectionKey(nodeSpec.TargetName, nodeSpec.ExpectedTargetFullFingerprint, nodeSpec.ExpectedTargetObjectIndex)], children,
                childReports.ToArray()));
        }

        if (uniqueCloneCount != policy.ExpectedAddedClipObjects)
            throw new InvalidDataException("Unique added clip-object count mismatch. Expected "
                + policy.ExpectedAddedClipObjects + ", got " + uniqueCloneCount + ".");
        if (copyExactDeepDependencies
            && deepCloneCount != deepClipDependencyContract!.ExpectedDeepClipObjects)
            throw new InvalidDataException("Deep clip-object count mismatch. Expected "
                + deepClipDependencyContract.ExpectedDeepClipObjects + ", got " + deepCloneCount + ".");
        if (appendedAnimationNames.Count != policy.ExpectedAppendedAnimationNames)
            throw new InvalidDataException("Appended animation-name count mismatch. Expected "
                + policy.ExpectedAppendedAnimationNames + ", got " + appendedAnimationNames.Count + ".");
        hkbClipGenerator[] constructedClips = cloneCache.Values
            .SelectMany(value => value.Values).ToArray();
        Dictionary<string, int> addedPositiveInvalidClipFingerprints = new(StringComparer.Ordinal);
        int[] declaredPositiveOutOfRangeIds = [];
        if (preserveTruncatedAnimationTable)
        {
            if (!SameStrings(target.Strings.m_animationNames, animationNamesBefore))
                throw new InvalidDataException("Policy v2 changed the animation table before serialization.");
            if (constructedClips.Length != positiveOutOfRangeContract!.ExpectedAddedCount
                || constructedClips.Any(clip => clip.m_animationInternalId < animationNamesBefore.Length))
                throw new InvalidDataException("Policy v2 must construct exactly the declared number of positive out-of-range clips.");
            declaredPositiveOutOfRangeIds = constructedClips
                .Select(clip => (int)clip.m_animationInternalId).Distinct().Order().ToArray();
            int[] expectedIds = Enumerable.Range(positiveOutOfRangeContract.RequiredFirstAddedIndex,
                positiveOutOfRangeContract.ExpectedAddedCount).ToArray();
            if (!declaredPositiveOutOfRangeIds.SequenceEqual(expectedIds))
                throw new InvalidDataException("Policy v2 added clip IDs are not the exact declared contiguous range. Expected "
                    + JsonSerializer.Serialize(expectedIds) + ", got "
                    + JsonSerializer.Serialize(declaredPositiveOutOfRangeIds) + ".");
            addedPositiveInvalidClipFingerprints = FingerprintMultiset(
                constructedClips, clip => ClipSemanticSnapshot(target, clip));
        }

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
        Dictionary<string, int> expectedTargetCmsgAfter = FingerprintMultiset(
            plans.Select(plan => plan.Node), node => CmsgSemanticSnapshot(target, node));
        Dictionary<string, int> expectedAllCmsgAfter = AddMultisets(
            nonTargetCmsgBefore, expectedTargetCmsgAfter);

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

            if (!SameStrings(readback.Strings.m_eventNames, eventNamesBefore)
                || !SameStrings(readback.Strings.m_attributeNames, attributeNamesBefore)
                || !SameStrings(readback.Strings.m_variableNames, variableNamesBefore)
                || !SameStrings(readback.Strings.m_characterPropertyNames, characterPropertyNamesBefore))
                throw new InvalidDataException("Readback changed a non-animation string table.");
            if (!SameStrings(readback.Strings.m_animationNames, expectedAnimationNames)
                || !readback.Strings.m_animationNames.Take(animationNamesBefore.Length)
                    .SequenceEqual(animationNamesBefore, StringComparer.Ordinal))
                throw new InvalidDataException("Readback animation string table differs from the declared prefix plus exact appends.");

            Dictionary<string, int> stateMachinesAfter = FingerprintMultiset(
                readback.Objects.OfType<hkbStateMachine>(), StateMachineSnapshot);
            if (!SameDictionary(stateMachinesBefore, stateMachinesAfter))
                throw new InvalidDataException("Readback changed the state-machine fingerprint multiset.");
            Dictionary<string, int> actualAllCmsgAfter = FingerprintMultiset(
                readback.Objects.OfType<CustomManualSelectorGenerator>(),
                node => CmsgSemanticSnapshot(readback, node));
            if (!SameDictionary(expectedAllCmsgAfter, actualAllCmsgAfter))
                throw new InvalidDataException("Readback CMSG fingerprint multiset differs from unchanged non-target nodes plus exact target replacements.");
            Dictionary<string, int> typeCountsAfter = TypeCounts(readback.Objects);
            string clipType = typeof(hkbClipGenerator).FullName!;
            int clipObjectDelta = typeCountsAfter.GetValueOrDefault(clipType)
                - typeCountsBefore.GetValueOrDefault(clipType);
            if (clipObjectDelta != policy.ExpectedReadbackClipObjectDelta)
                throw new InvalidDataException("Readback hkbClipGenerator object delta mismatch. Expected "
                    + policy.ExpectedReadbackClipObjectDelta + ", got " + clipObjectDelta + ".");
            Dictionary<string, int> actualObjectTypeDeltas = typeCountsBefore.Keys
                .Union(typeCountsAfter.Keys, StringComparer.Ordinal)
                .Select(key => new
                {
                    Type = key,
                    Delta = typeCountsAfter.GetValueOrDefault(key) - typeCountsBefore.GetValueOrDefault(key)
                })
                .Where(value => value.Delta != 0)
                .ToDictionary(value => value.Type, value => value.Delta, StringComparer.Ordinal);
            var expectedObjectTypeDeltas = new Dictionary<string, int>(StringComparer.Ordinal);
            if (policy.ExpectedReadbackClipObjectDelta != 0)
                expectedObjectTypeDeltas[clipType] = policy.ExpectedReadbackClipObjectDelta;
            if (copyExactDeepDependencies)
                foreach ((string type, int delta) in deepClipDependencyContract!.ExpectedNonClipObjectTypeDeltas)
                    expectedObjectTypeDeltas[type] = delta;
            if (!SameDictionary(expectedObjectTypeDeltas, actualObjectTypeDeltas))
                throw new InvalidDataException("Readback object-type deltas differ from policy: "
                    + JsonSerializer.Serialize(new
                    {
                        Expected = expectedObjectTypeDeltas.OrderBy(pair => pair.Key),
                        Actual = actualObjectTypeDeltas.OrderBy(pair => pair.Key)
                    }));

            hkbClipGenerator[] positiveInvalidClipsAfter = readback.Objects.OfType<hkbClipGenerator>()
                .Where(clip => clip.m_animationInternalId >= readback.Strings.m_animationNames.Count).ToArray();
            Dictionary<string, int> positiveInvalidClipsAfterFingerprints = FingerprintMultiset(
                positiveInvalidClipsAfter, clip => ClipSemanticSnapshot(readback, clip));
            if (!preserveTruncatedAnimationTable && positiveInvalidClipsAfter.Length != 0)
                throw new InvalidDataException("Readback contains clips with positive out-of-range animation-table indices: "
                    + positiveInvalidClipsAfter.Length + ".");
            if (preserveTruncatedAnimationTable)
            {
                int expectedCount = checked(positiveOutOfRangeContract!.ExpectedExistingCount
                    + positiveOutOfRangeContract.ExpectedAddedCount);
                int maximumAfter = positiveInvalidClipsAfter.Length == 0
                    ? -1 : positiveInvalidClipsAfter.Max(clip => (int)clip.m_animationInternalId);
                int expectedMaximum = checked(positiveOutOfRangeContract.RequiredFirstAddedIndex
                    + positiveOutOfRangeContract.ExpectedAddedCount - 1);
                Dictionary<string, int> expectedFingerprints = AddMultisets(
                    positiveInvalidClipsBeforeFingerprints, addedPositiveInvalidClipFingerprints);
                if (positiveInvalidClipsAfter.Length != expectedCount
                    || maximumAfter != expectedMaximum
                    || !SameDictionary(expectedFingerprints, positiveInvalidClipsAfterFingerprints))
                    throw new InvalidDataException("Readback positive out-of-range clips differ from the preserved existing multiset plus the exact declared additions.");
            }
            Dictionary<string, int> negativeSentinelClipsAfter = FingerprintMultiset(
                readback.Objects.OfType<hkbClipGenerator>().Where(clip => clip.m_animationInternalId < 0),
                clip => ClipSemanticSnapshot(readback, clip));
            var expectedNegativeClips = new Dictionary<string,int>(negativeSentinelClipsBefore);
            if (policy.RetiredNegativeClipFingerprints is { Count: > 0 } retiredNegative) {
                if (!copyExactDeepDependencies || policy.Sources.Count != 0
                    || policy.Nodes.SelectMany(n=>n.OutputChildren).Any(c=>c.Provider!="Target"))
                    throw new InvalidDataException("Sentinel retirement requires target-only exact CMSG preimages.");
                foreach(var pair in retiredNegative) {
                    if (pair.Value <= 0 || !expectedNegativeClips.TryGetValue(pair.Key,out int count) || count < pair.Value)
                        throw new InvalidDataException("Sentinel retirement does not match the actual input multiset.");
                    if(count==pair.Value)expectedNegativeClips.Remove(pair.Key);
                    else expectedNegativeClips[pair.Key]=count-pair.Value;
                }
            }
            if (!SameDictionary(expectedNegativeClips, negativeSentinelClipsAfter))
                throw new InvalidDataException("Readback changed the target's pre-existing negative-sentinel clip multiset.");

            RequireHash(Sha256File(targetFull), policy.ExpectedTargetSha256, "Target after patch");
            foreach (RouteSourceSpec sourceSpec in policy.Sources)
                RequireHash(Sha256File(sources[sourceSpec.Label].Path), sourceSpec.ExpectedSha256,
                    "Source after patch/" + sourceSpec.Label);

            string outputSha256 = Sha256File(tempOutput);
            var report = new
            {
                Schema = preserveTruncatedAnimationTable ? ReportSchemaV2
                    : copyExactDeepDependencies ? ReportSchemaV3 : ReportSchemaV1,
                Registry = new { Path = registryFull, Sha256 = Sha256File(registryFull) },
                Policy = new { Path = policyFull, Sha256 = Sha256File(policyFull) },
                PositiveOutOfRangeContract = positiveOutOfRangeContract,
                DeepClipDependencyContract = deepClipDependencyContract,
                Target = new
                {
                    Path = targetFull,
                    Sha256 = policy.ExpectedTargetSha256,
                    Objects = target.Objects.Count,
                    AnimationNames = animationNamesBefore.Length,
                    PositiveOutOfRangeClips = positiveInvalidClipsBefore.Length,
                    PositiveOutOfRangeMaximumIndex = positiveInvalidMaximumBefore,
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
                    PositiveOutOfRangeClips = positiveInvalidClipsAfter.Length,
                    PositiveOutOfRangeMaximumIndex = positiveInvalidClipsAfter.Length == 0
                        ? -1 : positiveInvalidClipsAfter.Max(clip => (int)clip.m_animationInternalId),
                    NegativeSentinelClips = negativeSentinelClipsAfter.Values.Sum()
                },
                AddedClipObjectsConstructed = uniqueCloneCount,
                DeepClipObjectsConstructed = deepCloneCount,
                ReadbackClipObjectDelta = clipObjectDelta,
                ObjectTypeDeltas = actualObjectTypeDeltas.OrderBy(pair => pair.Key).Select(pair => new
                {
                    Type = pair.Key,
                    Delta = pair.Value
                }).ToArray(),
                AppendedAnimationNames = appendedAnimationNames,
                DeclaredPositiveOutOfRangeIds = declaredPositiveOutOfRangeIds,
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
                    AnimationTablePrefixPreserved = true,
                    ExactAnimationTableAppends = true,
                    AnimationTablePreservedWithoutAppend = preserveTruncatedAnimationTable,
                    NonTargetCmsgPreserved = true,
                    TargetCmsgCoreFieldsPreserved = true,
                    ExactOrderedTargetChildrenVerified = true,
                    StateMachinesPreserved = true,
                    OnlyClipObjectTypeCountMayChange = true,
                    ExactReadbackClipObjectDelta = true,
                    NoPositiveOutOfRangeClipAnimationIndices = !preserveTruncatedAnimationTable,
                    PreExistingPositiveOutOfRangeClipsPreserved = preserveTruncatedAnimationTable,
                    ExactDeclaredPositiveOutOfRangeClipsAdded = preserveTruncatedAnimationTable,
                    PreExistingNegativeSentinelClipsPreserved = policy.RetiredNegativeClipFingerprints is null or { Count: 0 },
                    NonRetiredNegativeSentinelClipsPreserved = true,
                    DeclaredRetiredNegativeClips = policy.RetiredNegativeClipFingerprints?.Values.Sum() ?? 0,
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
