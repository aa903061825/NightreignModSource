using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Collections;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace EldenNR.HavokBoundCmsgRouteTool;

internal static class Program
{
    private const string SelectionSchema = "EldenNR.HavokBoundCmsgRouteTool.Selection.v1";
    private const string InspectSchema = "EldenNR.HavokBoundCmsgRouteTool.Inspect.v1";
    private const string PolicySchema = "EldenNR.HavokBoundCmsgRouteTool.Policy.v1";
    private const string ReportSchema = "EldenNR.HavokBoundCmsgRouteTool.Report.v1";

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length == 7 && args[0].Equals("inspect", StringComparison.OrdinalIgnoreCase))
                return Inspect(args[1], args[2], args[3], args[4], args[5], args[6]);
            if (args.Length == 8 && args[0].Equals("patch", StringComparison.OrdinalIgnoreCase))
                return Patch(args[1], args[2], args[3], args[4], args[5], args[6], args[7]);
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
        Console.Error.WriteLine("  EldenNR-HavokBoundCmsgRouteTool inspect <source-registry.xml> <source.hkx> <target-registry.xml> <target.hkx> <selection.json> <report.json>");
        Console.Error.WriteLine("  EldenNR-HavokBoundCmsgRouteTool patch <source-registry.xml> <source.hkx> <target-registry.xml> <target.hkx> <policy.json> <output.hkx> <report.json>");
        return 2;
    }

    private static string FullFile(string path, string label)
    {
        string full = Path.GetFullPath(path);
        if (!File.Exists(full)) throw new FileNotFoundException(label + " does not exist: " + full);
        return full;
    }

    private static string Sha256File(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    private static string Sha256Text(string text) =>
        Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(text))).ToLowerInvariant();

    private static string Fingerprint(object value) => Sha256Text(JsonSerializer.Serialize(value));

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

    private static Dictionary<string, CustomManualSelectorGenerator> UniqueCmsg(GraphView graph, string label)
    {
        var groups = graph.Objects.OfType<CustomManualSelectorGenerator>()
            .Where(node => !string.IsNullOrEmpty(node.m_name))
            .GroupBy(node => node.m_name!, StringComparer.Ordinal).ToArray();
        return groups.Where(group => group.Count() == 1)
            .ToDictionary(group => group.Key, group => group.Single(), StringComparer.Ordinal);
    }

    private static string TableValue(IReadOnlyList<string?> table, int index, string label)
    {
        if (index < 0 || index >= table.Count || string.IsNullOrEmpty(table[index]))
            throw new InvalidDataException(label + " index " + index + " is out of range, null, or blank.");
        return table[index]!;
    }

    private static string AnimationValue(GraphView graph, hkbClipGenerator clip)
    {
        int index = clip.m_animationInternalId;
        if (index < 0 || index >= graph.Strings.m_animationNames.Count)
            return "<invalid:" + index + ">";
        return graph.Strings.m_animationNames[index] ?? "<null:" + index + ">";
    }

    private static string BindingKind(hkbVariableBindingSet.Binding binding) => binding.m_bindingType switch
    {
        hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE => "VARIABLE",
        hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_CHARACTER_PROPERTY => "CHARACTER_PROPERTY",
        _ => throw new InvalidDataException("Unsupported variable-binding type "
            + (int)binding.m_bindingType + " at member path '" + binding.m_memberPath + "'.")
    };

    private static IReadOnlyList<string?> TableFor(GraphView graph, string kind) => kind switch
    {
        "EVENT" => graph.Strings.m_eventNames,
        "VARIABLE" => graph.Strings.m_variableNames,
        "CHARACTER_PROPERTY" => graph.Strings.m_characterPropertyNames,
        "ATTRIBUTE" => graph.Strings.m_attributeNames,
        _ => throw new InvalidDataException("Unsupported dependency kind: " + kind)
    };

    private static string ReferenceName(GraphView graph, string kind, int index) =>
        TableValue(TableFor(graph, kind), index, kind);

    private static object? ScalarFields(IHavokObject? value)
    {
        if (value is null) return null;
        return value.GetType().GetFields(BindingFlags.Instance | BindingFlags.Public)
            .Where(field => field.FieldType.IsPrimitive || field.FieldType.IsEnum
                || field.FieldType == typeof(string) || field.FieldType == typeof(decimal))
            .OrderBy(field => field.Name, StringComparer.Ordinal)
            .ToDictionary(field => field.Name, field => field.GetValue(value));
    }

    private static object BindingSnapshot(GraphView graph, hkbVariableBindingSet? set) => set is null
        ? new { Present = false }
        : new
        {
            Present = true,
            set.m_indexOfBindingToEnable,
            Bindings = set.m_bindings.Select(binding =>
            {
                string kind = BindingKind(binding);
                return new
                {
                    binding.m_memberPath,
                    binding.m_variableIndex,
                    SourceName = binding.m_variableIndex < 0 ? "<sentinel:" + binding.m_variableIndex + ">"
                        : ReferenceName(graph, kind, binding.m_variableIndex),
                    binding.m_bitIndex,
                    BindingType = (int)binding.m_bindingType
                };
            }).ToArray()
        };

    private static object TriggerSnapshot(GraphView graph, hkbClipTriggerArray? array) => array is null
        ? new { Present = false }
        : new
        {
            Present = true,
            Triggers = array.m_triggers.Select(trigger => new
            {
                LocalTimeBits = BitConverter.SingleToInt32Bits(trigger.m_localTime),
                trigger.m_relativeToEndOfClip,
                trigger.m_acyclic,
                trigger.m_isAnnotation,
                trigger.m_event.m_id,
                EventName = trigger.m_event.m_id < 0 ? "<sentinel:" + trigger.m_event.m_id + ">"
                    : ReferenceName(graph, "EVENT", trigger.m_event.m_id),
                PayloadType = trigger.m_event.m_payload?.GetType().FullName,
                PayloadScalarFields = ScalarFields(trigger.m_event.m_payload)
            }).ToArray()
        };

    private static object ClipSnapshot(GraphView graph, hkbClipGenerator clip) => new
    {
        Type = clip.GetType().FullName,
        clip.m_userData,
        clip.m_name,
        clip.m_animationName,
        AnimationTableValue = AnimationValue(graph, clip),
        clip.m_userPartitionMask,
        CropStartBits = BitConverter.SingleToInt32Bits(clip.m_cropStartAmountLocalTime),
        CropEndBits = BitConverter.SingleToInt32Bits(clip.m_cropEndAmountLocalTime),
        StartTimeBits = BitConverter.SingleToInt32Bits(clip.m_startTime),
        PlaybackSpeedBits = BitConverter.SingleToInt32Bits(clip.m_playbackSpeed),
        EnforcedDurationBits = BitConverter.SingleToInt32Bits(clip.m_enforcedDuration),
        UserControlledTimeFractionBits = BitConverter.SingleToInt32Bits(clip.m_userControlledTimeFraction),
        Mode = (int)clip.m_mode,
        clip.m_flags,
        VariableBindings = BindingSnapshot(graph, clip.m_variableBindingSet),
        Triggers = TriggerSnapshot(graph, clip.m_triggers)
    };

    private static string GeneratorIdentity(GraphView graph, hkbGenerator? generator) => generator switch
    {
        null => "<null>",
        hkbClipGenerator clip => Fingerprint(ClipSnapshot(graph, clip)),
        CustomManualSelectorGenerator selector => string.Join("|", selector.GetType().FullName,
            selector.m_name, selector.m_userData, (int)selector.m_offsetType, selector.m_animId,
            (int)selector.m_animeEndEventType, selector.m_enableScript, selector.m_enableTae),
        hkbManualSelectorGenerator manual => string.Join("|", manual.GetType().FullName,
            manual.m_name, manual.m_userData, manual.m_selectedGeneratorIndex,
            manual.m_selectedIndexCanChangeAfterActivate, manual.m_endOfClipEventId),
        hkbStateMachine machine => string.Join("|", machine.GetType().FullName,
            machine.m_name, machine.m_userData, machine.m_startStateId,
            (int)machine.m_startStateMode, (int)machine.m_selfTransitionMode),
        _ => string.Join("|", generator.GetType().FullName, generator.m_name, generator.m_userData)
    };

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
        TransitionEffect = node.m_generatorChangedTransitionEffect?.GetType().FullName,
        node.m_checkAnimEndSlotNo,
        ReplanningAI = (int)node.m_replanningAI,
        RideSync = (int)node.m_rideSync,
        node.m_isBasePoseAnim
    };

    private static object CmsgSnapshot(GraphView graph, CustomManualSelectorGenerator node) => new
    {
        Core = CmsgCoreSnapshot(node),
        Children = node.m_generators.Select(child => GeneratorIdentity(graph, child)).ToArray()
    };

    private static string CmsgCoreFingerprint(CustomManualSelectorGenerator node) =>
        Fingerprint(CmsgCoreSnapshot(node));

    private static string CmsgFullFingerprint(GraphView graph, CustomManualSelectorGenerator node) =>
        Fingerprint(CmsgSnapshot(graph, node));

    private static object TransitionSnapshot(hkbStateMachine.TransitionInfo transition) => new
    {
        transition.m_eventId,
        transition.m_toStateId,
        transition.m_fromNestedStateId,
        transition.m_toNestedStateId,
        transition.m_priority,
        Flags = (int)transition.m_flags,
        TriggerEnter = transition.m_triggerInterval.m_enterEventId,
        TriggerExit = transition.m_triggerInterval.m_exitEventId,
        TriggerEnterTime = BitConverter.SingleToInt32Bits(transition.m_triggerInterval.m_enterTime),
        TriggerExitTime = BitConverter.SingleToInt32Bits(transition.m_triggerInterval.m_exitTime),
        InitiateEnter = transition.m_initiateInterval.m_enterEventId,
        InitiateExit = transition.m_initiateInterval.m_exitEventId,
        InitiateEnterTime = BitConverter.SingleToInt32Bits(transition.m_initiateInterval.m_enterTime),
        InitiateExitTime = BitConverter.SingleToInt32Bits(transition.m_initiateInterval.m_exitTime),
        Condition = transition.m_condition?.GetType().FullName,
        Effect = transition.m_transition?.GetType().FullName
    };

    private static object StateMachineSnapshot(hkbStateMachine machine) => new
    {
        Core = new
        {
            machine.m_name,
            machine.m_userData,
            VariableBindingSet = machine.m_variableBindingSet?.GetType().FullName,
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
        },
        States = machine.m_states.Select((state, index) => state is null
            ? (object)new { Index = index, Null = true }
            : new
            {
                Index = index,
                state.m_name,
                state.m_stateId,
                ProbabilityBits = BitConverter.SingleToInt32Bits(state.m_probability),
                state.m_enable,
                GeneratorType = state.m_generator?.GetType().FullName,
                GeneratorName = state.m_generator?.m_name,
                Transitions = state.m_transitions?.m_transitions.Select(TransitionSnapshot).ToArray() ?? []
            }).ToArray(),
        Wildcards = machine.m_wildcardTransitions?.m_transitions.Select(TransitionSnapshot).ToArray() ?? []
    };

    private static Dictionary<string, int> FingerprintMultiset<T>(IEnumerable<T> values, Func<T, object> snapshot) =>
        values.Select(value => Fingerprint(snapshot(value)))
            .GroupBy(value => value, StringComparer.Ordinal)
            .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);

    private static Dictionary<string, int> TypeCounts(IEnumerable<IHavokObject> objects) => objects
        .GroupBy(value => value.GetType().FullName ?? value.GetType().Name, StringComparer.Ordinal)
        .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);

    private static Dictionary<string, int> TypeDelta(
        IReadOnlyDictionary<string, int> before, IReadOnlyDictionary<string, int> after) =>
        before.Keys.Union(after.Keys, StringComparer.Ordinal)
            .Select(key => new { key, delta = after.GetValueOrDefault(key) - before.GetValueOrDefault(key) })
            .Where(value => value.delta != 0)
            .ToDictionary(value => value.key, value => value.delta, StringComparer.Ordinal);

    private static object AnimationIndexInventory(GraphView graph)
    {
        int[] positiveOutOfRange = graph.Objects.OfType<hkbClipGenerator>()
            .Select(clip => (int)clip.m_animationInternalId)
            .Where(index => index >= graph.Strings.m_animationNames.Count).ToArray();
        return new
        {
            AnimationNameCount = graph.Strings.m_animationNames.Count,
            PositiveOutOfRangeClipCount = positiveOutOfRange.Length,
            PositiveOutOfRangeMaximumIndex = positiveOutOfRange.Length == 0
                ? -1 : positiveOutOfRange.Max()
        };
    }

    private static bool SameDictionary<TKey, TValue>(
        IReadOnlyDictionary<TKey, TValue> left,
        IReadOnlyDictionary<TKey, TValue> right) where TKey : notnull =>
        left.Count == right.Count && left.All(pair => right.TryGetValue(pair.Key, out TValue? value)
            && EqualityComparer<TValue>.Default.Equals(pair.Value, value));

    private static bool SameStrings(IReadOnlyList<string?> left, IReadOnlyList<string?> right) =>
        left.Count == right.Count && left.SequenceEqual(right, StringComparer.Ordinal);

    private static bool SameNonAnimationTables(GraphView left, GraphView right) =>
        SameStrings(left.Strings.m_eventNames, right.Strings.m_eventNames)
        && SameStrings(left.Strings.m_variableNames, right.Strings.m_variableNames)
        && SameStrings(left.Strings.m_characterPropertyNames, right.Strings.m_characterPropertyNames)
        && SameStrings(left.Strings.m_attributeNames, right.Strings.m_attributeNames);

    private static HashSet<IHavokObject> ReachableDependencies(hkbClipGenerator clip)
    {
        var roots = new IHavokObject?[] { clip.m_propertyBag, clip.m_variableBindingSet, clip.m_triggers };
        var visited = new HashSet<IHavokObject>(ReferenceEqualityComparer.Instance);
        var pending = new Stack<IHavokObject>(roots.Where(value => value is not null).Select(value => value!));
        while (pending.Count != 0)
        {
            IHavokObject current = pending.Pop();
            if (!visited.Add(current)) continue;
            foreach (FieldInfo field in current.GetType().GetFields(BindingFlags.Instance | BindingFlags.Public))
            {
                object? fieldValue = field.GetValue(current);
                if (fieldValue is IHavokObject child)
                {
                    pending.Push(child);
                    continue;
                }
                if (fieldValue is not IEnumerable sequence || fieldValue is string) continue;
                foreach (object? item in sequence)
                    if (item is IHavokObject listChild) pending.Push(listChild);
            }
        }
        return visited;
    }

    private static Dictionary<ReferenceKey, DependencyReference> DependencyReferences(
        GraphView source, IEnumerable<IHavokObject> dependencies)
    {
        var result = new Dictionary<ReferenceKey, DependencyReference>();
        void Add(string kind, int index, string owner)
        {
            if (index < 0) return;
            string name = ReferenceName(source, kind, index);
            var key = new ReferenceKey(kind, index);
            if (result.TryGetValue(key, out DependencyReference? existing))
            {
                if (!string.Equals(existing.SourceName, name, StringComparison.Ordinal))
                    throw new InvalidDataException("Dependency index resolves inconsistently: " + key);
                existing.Owners.Add(owner);
            }
            else
            {
                result[key] = new DependencyReference(kind, index, name, [owner]);
            }
        }

        foreach (IHavokObject value in dependencies)
        {
            if (value is hkbEventBase eventValue)
                Add("EVENT", eventValue.m_id, value.GetType().Name + ".m_id");
            if (value is hkbVariableBindingSet.Binding binding)
            {
                Add(BindingKind(binding), binding.m_variableIndex,
                    value.GetType().Name + ".m_variableIndex:" + binding.m_memberPath);
                continue;
            }
            foreach (FieldInfo field in value.GetType().GetFields(BindingFlags.Instance | BindingFlags.Public))
            {
                if (field.FieldType != typeof(int) || field.GetValue(value) is not int index || index < 0) continue;
                if (field.Name.EndsWith("EventId", StringComparison.OrdinalIgnoreCase)
                    || field.Name.EndsWith("EventIndex", StringComparison.OrdinalIgnoreCase))
                    Add("EVENT", index, value.GetType().Name + "." + field.Name);
                else if (field.Name.EndsWith("VariableIndex", StringComparison.OrdinalIgnoreCase))
                    Add("VARIABLE", index, value.GetType().Name + "." + field.Name);
                else if (field.Name.EndsWith("AttributeIndex", StringComparison.OrdinalIgnoreCase))
                    Add("ATTRIBUTE", index, value.GetType().Name + "." + field.Name);
            }
        }
        return result;
    }

    private static int[] TargetMatches(GraphView target, string kind, string name) =>
        TableFor(target, kind).Select((value, index) => new { value, index })
            .Where(item => string.Equals(item.value, name, StringComparison.Ordinal))
            .Select(item => item.index).ToArray();

    private static ResolvedRoute ResolveRoute(
        GraphView source,
        GraphView target,
        IReadOnlyDictionary<string, CustomManualSelectorGenerator> sourceCmsg,
        IReadOnlyDictionary<string, CustomManualSelectorGenerator> targetCmsg,
        string targetName,
        string sourceName,
        int sourceChildIndex)
    {
        if (!targetCmsg.TryGetValue(targetName, out CustomManualSelectorGenerator? targetNode))
            throw new InvalidDataException("Target CMSG is missing or not unique: " + targetName);
        if (!sourceCmsg.TryGetValue(sourceName, out CustomManualSelectorGenerator? sourceNode))
            throw new InvalidDataException("Source CMSG is missing or not unique: " + sourceName);
        if (sourceChildIndex < 0 || sourceChildIndex >= sourceNode.m_generators.Count)
            throw new InvalidDataException("Source child index is out of range: "
                + sourceName + "[" + sourceChildIndex + "]");
        if (sourceNode.m_generators[sourceChildIndex] is not hkbClipGenerator clip)
            throw new InvalidDataException("Source child is not a direct hkbClipGenerator: "
                + sourceName + "[" + sourceChildIndex + "]");
        HashSet<IHavokObject> dependencies = ReachableDependencies(clip);
        Dictionary<ReferenceKey, DependencyReference> references = DependencyReferences(source, dependencies);
        return new ResolvedRoute(targetNode, sourceNode, clip, dependencies, references);
    }

    private static object RouteInspect(GraphView source, GraphView target, ResolvedRoute route, SelectionRouteSpec spec)
    {
        object[] references = route.References.Values
            .OrderBy(value => value.Kind, StringComparer.Ordinal).ThenBy(value => value.SourceIndex)
            .Select(value => new
            {
                value.Kind,
                value.SourceIndex,
                value.SourceName,
                TargetMatches = TargetMatches(target, value.Kind, value.SourceName),
                Owners = value.Owners.Order(StringComparer.Ordinal).ToArray()
            }).Cast<object>().ToArray();
        string animation = AnimationValue(source, route.SourceClip);
        int[] animationMatches = target.Strings.m_animationNames
            .Select((value, index) => new { value, index })
            .Where(item => string.Equals(item.value, animation, StringComparison.Ordinal))
            .Select(item => item.index).ToArray();
        int variableBindingCount = route.SourceClip.m_variableBindingSet?.m_bindings.Count ?? 0;
        int triggerCount = route.SourceClip.m_triggers?.m_triggers.Count ?? 0;
        bool requiredReferencesExist = references.All(value =>
            ((JsonElement)JsonSerializer.SerializeToElement(value)).GetProperty("TargetMatches").GetArrayLength() > 0);
        bool nonAnimationTablesIdentical = SameNonAnimationTables(source, target);
        string dependencyShape = variableBindingCount > 0 && triggerCount > 0 ? "BOUND_AND_TRIGGERED"
            : variableBindingCount > 0 ? "BOUND"
            : triggerCount > 0 ? "TRIGGERED"
            : route.SourceClip.m_variableBindingSet is not null || route.SourceClip.m_triggers is not null
                ? "EMPTY_DEEP_OBJECTS" : "PLAIN";
        string tableRelation = nonAnimationTablesIdentical ? "IDENTICAL"
            : requiredReferencesExist ? "DIFFERENT_REQUIRED_REFS_PRESENT"
            : "DIFFERENT_REQUIRED_REFS_MISSING";
        return new
        {
            spec.TargetCmsgName,
            TargetCoreFingerprint = CmsgCoreFingerprint(route.TargetNode),
            TargetFullFingerprint = CmsgFullFingerprint(target, route.TargetNode),
            TargetChildCount = route.TargetNode.m_generators.Count,
            spec.SourceCmsgName,
            SourceCmsgFullFingerprint = CmsgFullFingerprint(source, route.SourceNode),
            spec.SourceChildIndex,
            SourceChildSemanticFingerprint = Fingerprint(ClipSnapshot(source, route.SourceClip)),
            route.SourceClip.m_name,
            route.SourceClip.m_animationName,
            SourceAnimationTableValue = animation,
            TargetAnimationMatches = animationMatches,
            SourceClipDependencyShape = dependencyShape,
            HasVariableBindingSetObject = route.SourceClip.m_variableBindingSet is not null,
            VariableBindingCount = variableBindingCount,
            HasTriggerArrayObject = route.SourceClip.m_triggers is not null,
            TriggerCount = triggerCount,
            DependencyReferences = references,
            DependencyClosureTypeCounts = TypeCounts(route.Dependencies),
            NonAnimationTablesIdentical = nonAnimationTablesIdentical,
            NonAnimationTableRelation = tableRelation,
            ExistingTargetTableMappingPossible = requiredReferencesExist
        };
    }

    private static int Inspect(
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
        string reportFull = Path.GetFullPath(reportPath);
        if (File.Exists(reportFull)) throw new IOException("Report already exists: " + reportFull);
        SelectionPolicy selection = JsonSerializer.Deserialize<SelectionPolicy>(
            File.ReadAllText(selectionFull), JsonOptions())
            ?? throw new InvalidDataException("Selection JSON is empty.");
        if (!string.Equals(selection.Schema, SelectionSchema, StringComparison.Ordinal))
            throw new InvalidDataException("Unsupported selection schema: " + selection.Schema);
        if (selection.Routes.Count == 0) throw new InvalidDataException("Selection has no routes.");

        HavokTypeRegistry sourceRegistry = HavokTypeRegistry.Load(sourceRegistryFull);
        HavokTypeRegistry targetRegistry = HavokTypeRegistry.Load(targetRegistryFull);
        GraphView source = LoadGraph(sourceRegistry, sourcePath, "Source");
        GraphView target = LoadGraph(targetRegistry, targetPath, "Target");
        Dictionary<string, CustomManualSelectorGenerator> sourceCmsg = UniqueCmsg(source, "Source");
        Dictionary<string, CustomManualSelectorGenerator> targetCmsg = UniqueCmsg(target, "Target");
        var resolvedSelections = selection.Routes.Select(spec => new
        {
            Spec = spec,
            Route = ResolveRoute(source, target, sourceCmsg, targetCmsg,
                spec.TargetCmsgName, spec.SourceCmsgName, spec.SourceChildIndex)
        }).ToArray();
        object[] routes = resolvedSelections.Select(item =>
            RouteInspect(source, target, item.Route, item.Spec)).ToArray();
        object[] policyNodes = resolvedSelections.GroupBy(item => item.Spec.TargetCmsgName, StringComparer.Ordinal)
            .Select(group =>
            {
                ResolvedRoute first = group.First().Route;
                return new
                {
                    TargetCmsgName = group.Key,
                    ExpectedTargetCoreFingerprint = CmsgCoreFingerprint(first.TargetNode),
                    ExpectedTargetFullFingerprint = CmsgFullFingerprint(target, first.TargetNode),
                    ExpectedTargetChildCount = first.TargetNode.m_generators.Count,
                    Insertions = group.Select(item =>
                    {
                        string sourceAnimationValue = AnimationValue(source, item.Route.SourceClip);
                        int[] targetAnimationMatches = target.Strings.m_animationNames
                            .Select((value, index) => new { value, index })
                            .Where(entry => string.Equals(entry.value, sourceAnimationValue, StringComparison.Ordinal))
                            .Select(entry => entry.index).ToArray();
                        return new
                        {
                            item.Spec.SourceCmsgName,
                            item.Spec.SourceChildIndex,
                            ExpectedSourceCmsgFullFingerprint = CmsgFullFingerprint(source, item.Route.SourceNode),
                            ExpectedSourceChildSemanticFingerprint = Fingerprint(ClipSnapshot(source, item.Route.SourceClip)),
                            InsertBeforeTargetChildIndex = -1,
                            ExpectedSourceClipName = item.Route.SourceClip.m_name ?? string.Empty,
                            ExpectedSourceAnimationName = item.Route.SourceClip.m_animationName ?? string.Empty,
                            ExpectedSourceAnimationTableValue = sourceAnimationValue,
                            OutputClipName = item.Route.SourceClip.m_name ?? string.Empty,
                            OutputAnimationName = item.Route.SourceClip.m_animationName ?? string.Empty,
                            OutputAnimationTableValue = sourceAnimationValue.StartsWith("<", StringComparison.Ordinal)
                                ? string.Empty : sourceAnimationValue,
                            ExpectedTargetAnimationIndex = targetAnimationMatches.Length == 1
                                ? targetAnimationMatches[0] : (int?)null,
                            DeclaredPhysicalAnimationPath = string.Empty
                        };
                    }).ToArray()
                };
            }).Cast<object>().ToArray();
        IndexMappingSpec[] mappingTemplate = resolvedSelections
            .SelectMany(item => item.Route.References.Values)
            .GroupBy(value => new ReferenceKey(value.Kind, value.SourceIndex))
            .Select(group =>
            {
                string[] names = group.Select(value => value.SourceName).Distinct(StringComparer.Ordinal).ToArray();
                if (names.Length != 1)
                    throw new InvalidDataException("Selected dependency key has inconsistent source names: " + group.Key);
                int[] matches = TargetMatches(target, group.Key.Kind, names[0]);
                return new IndexMappingSpec(group.Key.Kind, group.Key.SourceIndex, names[0], names[0],
                    matches.Length == 1 ? matches[0] : -1);
            }).OrderBy(value => value.Kind, StringComparer.Ordinal)
            .ThenBy(value => value.SourceIndex).ToArray();
        string[] suggestedAnimationAppends = resolvedSelections.Select(item => AnimationValue(source, item.Route.SourceClip))
            .Where(value => !value.StartsWith("<", StringComparison.Ordinal)
                && !target.Strings.m_animationNames.Contains(value, StringComparer.Ordinal))
            .Distinct(StringComparer.Ordinal).ToArray();
        var selectedDependencies = new HashSet<IHavokObject>(ReferenceEqualityComparer.Instance);
        foreach (var selected in resolvedSelections)
            selectedDependencies.UnionWith(selected.Route.Dependencies);
        var expectedTypeDelta = TypeCounts(selectedDependencies);
        expectedTypeDelta[typeof(hkbClipGenerator).FullName!] = routes.Length;
        var report = new
        {
            Schema = InspectSchema,
            SourceRegistry = new { Path = sourceRegistryFull, Sha256 = Sha256File(sourceRegistryFull) },
            Source = new { Path = source.Path, source.Sha256, AnimationIndexInventory = AnimationIndexInventory(source) },
            TargetRegistry = new { Path = targetRegistryFull, Sha256 = Sha256File(targetRegistryFull) },
            Target = new { Path = target.Path, target.Sha256, AnimationIndexInventory = AnimationIndexInventory(target) },
            Routes = routes,
            SelectedDependencyUnionTypeCounts = expectedTypeDelta,
            PolicyTemplate = new
            {
                Schema = PolicySchema,
                ExpectedSourceRegistrySha256 = Sha256File(sourceRegistryFull),
                ExpectedSourceSha256 = source.Sha256,
                ExpectedTargetRegistrySha256 = Sha256File(targetRegistryFull),
                ExpectedTargetSha256 = target.Sha256,
                Nodes = policyNodes,
                IndexMappings = mappingTemplate,
                ExpectedAppendedAnimationNames = suggestedAnimationAppends,
                ExpectedObjectTypeDeltas = new Dictionary<string, int>()
            },
            PolicyCompletionRequired = new[]
            {
                "Set every InsertBeforeTargetChildIndex.",
                "Set every DeclaredPhysicalAnimationPath and verify its SHA out of band.",
                "Resolve every IndexMapping whose ExpectedTargetIndex is -1; do not append missing non-animation semantics.",
                "Confirm output clip/animation identities and the exact animation append list.",
                "Fill the exact serialized ExpectedObjectTypeDeltas from the selected dependency closure contract."
            },
            StaticStatus = "INSPECT_ONLY"
        };
        Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
        File.WriteAllText(reportFull, JsonSerializer.Serialize(report, PrettyJson()));
        Console.WriteLine("HavokBoundCmsgInspect|Routes=" + routes.Length + "|Report=" + reportFull);
        return 0;
    }

    private static int Patch(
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
        string sourceFull = FullFile(sourcePath, "Source");
        string targetFull = FullFile(targetPath, "Target");
        string policyFull = FullFile(policyPath, "Policy");
        string outputFull = Path.GetFullPath(outputPath);
        string reportFull = Path.GetFullPath(reportPath);
        if (targetFull.Equals(outputFull, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Output path must differ from target.");
        if (File.Exists(outputFull)) throw new IOException("Output already exists: " + outputFull);
        if (File.Exists(reportFull)) throw new IOException("Report already exists: " + reportFull);

        BoundCmsgPatchPolicy policy = JsonSerializer.Deserialize<BoundCmsgPatchPolicy>(
            File.ReadAllText(policyFull), JsonOptions())
            ?? throw new InvalidDataException("Policy JSON is empty.");
        if (!string.Equals(policy.Schema, PolicySchema, StringComparison.Ordinal))
            throw new InvalidDataException("Unsupported policy schema: " + policy.Schema);
        RequireHash(Sha256File(sourceRegistryFull), policy.ExpectedSourceRegistrySha256, "Source registry");
        RequireHash(Sha256File(targetRegistryFull), policy.ExpectedTargetRegistrySha256, "Target registry");
        RequireHash(Sha256File(sourceFull), policy.ExpectedSourceSha256, "Source");
        RequireHash(Sha256File(targetFull), policy.ExpectedTargetSha256, "Target");
        if (policy.Nodes.Count == 0) throw new InvalidDataException("Policy has no target nodes.");

        HavokTypeRegistry sourceRegistry = HavokTypeRegistry.Load(sourceRegistryFull);
        HavokTypeRegistry targetRegistry = HavokTypeRegistry.Load(targetRegistryFull);
        GraphView source = LoadGraph(sourceRegistry, sourceFull, "Source");
        GraphView target = LoadGraph(targetRegistry, targetFull, "Target");
        Dictionary<string, CustomManualSelectorGenerator> sourceCmsg = UniqueCmsg(source, "Source");
        Dictionary<string, CustomManualSelectorGenerator> targetCmsg = UniqueCmsg(target, "Target");

        string[] duplicateNodeNames = policy.Nodes.GroupBy(node => node.TargetCmsgName, StringComparer.Ordinal)
            .Where(group => group.Count() != 1).Select(group => group.Key).ToArray();
        if (duplicateNodeNames.Length != 0)
            throw new InvalidDataException("Policy target CMSG nodes are duplicated: "
                + JsonSerializer.Serialize(duplicateNodeNames));

        var planned = new List<PlannedInsertion>();
        foreach (BoundCmsgNodeSpec nodeSpec in policy.Nodes)
        {
            if (!targetCmsg.TryGetValue(nodeSpec.TargetCmsgName, out CustomManualSelectorGenerator? targetNode))
                throw new InvalidDataException("Target CMSG is missing: " + nodeSpec.TargetCmsgName);
            if (targetNode.m_generators.Count != nodeSpec.ExpectedTargetChildCount)
                throw new InvalidDataException("Target child count mismatch for '" + nodeSpec.TargetCmsgName + "'.");
            if (!string.Equals(CmsgCoreFingerprint(targetNode), nodeSpec.ExpectedTargetCoreFingerprint, StringComparison.OrdinalIgnoreCase)
                || !string.Equals(CmsgFullFingerprint(target, targetNode), nodeSpec.ExpectedTargetFullFingerprint, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Target CMSG fingerprint mismatch for '" + nodeSpec.TargetCmsgName + "'.");
            foreach ((BoundCmsgInsertionSpec insertion, int order) in nodeSpec.Insertions.Select((value, index) => (value, index)))
            {
                if (insertion.InsertBeforeTargetChildIndex < 0
                    || insertion.InsertBeforeTargetChildIndex > targetNode.m_generators.Count)
                    throw new InvalidDataException("Insertion position is out of range for '" + nodeSpec.TargetCmsgName + "'.");
                ResolvedRoute route = ResolveRoute(source, target, sourceCmsg, targetCmsg,
                    nodeSpec.TargetCmsgName, insertion.SourceCmsgName, insertion.SourceChildIndex);
                if (!string.Equals(CmsgFullFingerprint(source, route.SourceNode),
                        insertion.ExpectedSourceCmsgFullFingerprint, StringComparison.OrdinalIgnoreCase)
                    || !string.Equals(Fingerprint(ClipSnapshot(source, route.SourceClip)),
                        insertion.ExpectedSourceChildSemanticFingerprint, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("Source route fingerprint mismatch for '"
                        + insertion.SourceCmsgName + "[" + insertion.SourceChildIndex + "]'.");
                if (!string.Equals(route.SourceClip.m_name, insertion.ExpectedSourceClipName, StringComparison.Ordinal)
                    || !string.Equals(route.SourceClip.m_animationName, insertion.ExpectedSourceAnimationName, StringComparison.Ordinal)
                    || !string.Equals(AnimationValue(source, route.SourceClip),
                        insertion.ExpectedSourceAnimationTableValue, StringComparison.Ordinal))
                    throw new InvalidDataException("Source clip identity mismatch for '"
                        + insertion.SourceCmsgName + "[" + insertion.SourceChildIndex + "]'.");
                if (string.IsNullOrWhiteSpace(insertion.OutputClipName)
                    || string.IsNullOrWhiteSpace(insertion.OutputAnimationName)
                    || string.IsNullOrWhiteSpace(insertion.OutputAnimationTableValue))
                    throw new InvalidDataException("Output clip and animation identities must be nonblank.");
                string physical = FullFile(insertion.DeclaredPhysicalAnimationPath, "Declared physical animation");
                planned.Add(new PlannedInsertion(nodeSpec, targetNode, insertion, order, route, physical));
            }
        }
        if (planned.Count == 0) throw new InvalidDataException("Policy has no insertions.");

        var actualReferences = new Dictionary<ReferenceKey, DependencyReference>();
        var dependencyUnion = new HashSet<IHavokObject>(ReferenceEqualityComparer.Instance);
        foreach (PlannedInsertion item in planned)
        {
            dependencyUnion.UnionWith(item.Route.Dependencies);
            foreach ((ReferenceKey key, DependencyReference value) in item.Route.References)
            {
                if (!actualReferences.TryGetValue(key, out DependencyReference? existing))
                    actualReferences[key] = new DependencyReference(value.Kind, value.SourceIndex,
                        value.SourceName, [.. value.Owners]);
                else
                    existing.Owners.UnionWith(value.Owners);
            }
        }

        Dictionary<ReferenceKey, IndexMappingSpec> declaredMappings = policy.IndexMappings
            .GroupBy(value => new ReferenceKey(value.Kind, value.SourceIndex))
            .ToDictionary(group => group.Key, group => group.Single());
        if (declaredMappings.Count != actualReferences.Count
            || actualReferences.Keys.Any(key => !declaredMappings.ContainsKey(key)))
            throw new InvalidDataException("Policy dependency mapping set differs from selected clip closure: "
                + JsonSerializer.Serialize(new
                {
                    Actual = actualReferences.Keys.OrderBy(key => key.Kind).ThenBy(key => key.SourceIndex),
                    Declared = declaredMappings.Keys.OrderBy(key => key.Kind).ThenBy(key => key.SourceIndex)
                }));
        var resolvedIndexes = new Dictionary<ReferenceKey, int>();
        foreach ((ReferenceKey key, DependencyReference actual) in actualReferences)
        {
            IndexMappingSpec declared = declaredMappings[key];
            if (!string.Equals(declared.Kind, actual.Kind, StringComparison.Ordinal)
                || !string.Equals(declared.SourceName, actual.SourceName, StringComparison.Ordinal))
                throw new InvalidDataException("Source dependency mapping identity mismatch for " + key + ".");
            IReadOnlyList<string?> table = TableFor(target, key.Kind);
            if (declared.ExpectedTargetIndex < 0 || declared.ExpectedTargetIndex >= table.Count
                || !string.Equals(table[declared.ExpectedTargetIndex], declared.TargetName, StringComparison.Ordinal))
                throw new InvalidDataException("Target dependency mapping does not resolve exactly for " + key
                    + ": " + JsonSerializer.Serialize(declared));
            resolvedIndexes[key] = declared.ExpectedTargetIndex;
        }

        string[] plannedAnimationNames = planned.Select(item => item.Spec.OutputAnimationTableValue)
            .Distinct(StringComparer.Ordinal)
            .Where(name => !target.Strings.m_animationNames.Contains(name, StringComparer.Ordinal)).ToArray();
        if (!plannedAnimationNames.SequenceEqual(policy.ExpectedAppendedAnimationNames, StringComparer.Ordinal))
            throw new InvalidDataException("Animation append list differs from policy: "
                + JsonSerializer.Serialize(new { Actual = plannedAnimationNames, policy.ExpectedAppendedAnimationNames }));
        var animationIndexes = new Dictionary<string, int>(StringComparer.Ordinal);
        foreach (PlannedInsertion item in planned)
        {
            string name = item.Spec.OutputAnimationTableValue;
            if (item.Spec.ExpectedTargetAnimationIndex is int expectedIndex)
            {
                if (expectedIndex < 0 || expectedIndex >= target.Strings.m_animationNames.Count
                    || !string.Equals(target.Strings.m_animationNames[expectedIndex], name, StringComparison.Ordinal))
                    throw new InvalidDataException("Expected target animation index does not resolve: "
                        + JsonSerializer.Serialize(new { name, expectedIndex }));
                animationIndexes[name] = expectedIndex;
            }
            else
            {
                int[] existing = target.Strings.m_animationNames.Select((value, index) => new { value, index })
                    .Where(entry => string.Equals(entry.value, name, StringComparison.Ordinal))
                    .Select(entry => entry.index).ToArray();
                if (existing.Length != 0)
                    throw new InvalidDataException("Animation already exists but policy did not lock its target index: "
                        + JsonSerializer.Serialize(new { name, existing }));
            }
        }
        foreach (string name in plannedAnimationNames)
        {
            if (target.Strings.m_animationNames.Count > short.MaxValue)
                throw new InvalidDataException("Target animation-name table exceeds Int16 range.");
            int index = target.Strings.m_animationNames.Count;
            target.Strings.m_animationNames.Add(name);
            animationIndexes[name] = index;
        }

        foreach (IHavokObject value in dependencyUnion)
        {
            if (value is hkbEventBase eventValue && eventValue.m_id >= 0)
                eventValue.m_id = resolvedIndexes[new ReferenceKey("EVENT", eventValue.m_id)];
            if (value is hkbVariableBindingSet.Binding binding)
            {
                if (binding.m_variableIndex >= 0)
                    binding.m_variableIndex = resolvedIndexes[new ReferenceKey(BindingKind(binding), binding.m_variableIndex)];
                continue;
            }
            foreach (FieldInfo field in value.GetType().GetFields(BindingFlags.Instance | BindingFlags.Public))
            {
                if (field.FieldType != typeof(int) || field.GetValue(value) is not int index || index < 0) continue;
                string? kind = field.Name.EndsWith("EventId", StringComparison.OrdinalIgnoreCase)
                    || field.Name.EndsWith("EventIndex", StringComparison.OrdinalIgnoreCase) ? "EVENT"
                    : field.Name.EndsWith("VariableIndex", StringComparison.OrdinalIgnoreCase) ? "VARIABLE"
                    : field.Name.EndsWith("AttributeIndex", StringComparison.OrdinalIgnoreCase) ? "ATTRIBUTE" : null;
                if (kind is not null)
                    field.SetValue(value, resolvedIndexes[new ReferenceKey(kind, index)]);
            }
        }

        var outputClips = new Dictionary<PlannedInsertion, hkbClipGenerator>();
        foreach (PlannedInsertion item in planned)
        {
            if (!animationIndexes.TryGetValue(item.Spec.OutputAnimationTableValue, out int animationIndex))
                throw new InvalidDataException("Output animation index was not resolved: "
                    + item.Spec.OutputAnimationTableValue);
            if (animationIndex > short.MaxValue)
                throw new InvalidDataException("Output animation index exceeds Int16 range: " + animationIndex);
            hkbClipGenerator sourceClip = item.Route.SourceClip;
            outputClips[item] = new hkbClipGenerator
            {
                m_propertyBag = sourceClip.m_propertyBag,
                m_variableBindingSet = sourceClip.m_variableBindingSet,
                m_userData = sourceClip.m_userData,
                m_name = item.Spec.OutputClipName,
                m_animationName = item.Spec.OutputAnimationName,
                m_triggers = sourceClip.m_triggers,
                m_userPartitionMask = sourceClip.m_userPartitionMask,
                m_cropStartAmountLocalTime = sourceClip.m_cropStartAmountLocalTime,
                m_cropEndAmountLocalTime = sourceClip.m_cropEndAmountLocalTime,
                m_startTime = sourceClip.m_startTime,
                m_playbackSpeed = sourceClip.m_playbackSpeed,
                m_enforcedDuration = sourceClip.m_enforcedDuration,
                m_userControlledTimeFraction = sourceClip.m_userControlledTimeFraction,
                m_mode = sourceClip.m_mode,
                m_flags = sourceClip.m_flags,
                m_animationInternalId = checked((short)animationIndex)
            };
        }

        string?[] eventNamesBefore = target.Strings.m_eventNames.ToArray();
        string?[] variableNamesBefore = target.Strings.m_variableNames.ToArray();
        string?[] characterPropertiesBefore = target.Strings.m_characterPropertyNames.ToArray();
        string?[] attributesBefore = target.Strings.m_attributeNames.ToArray();
        string?[] expectedAnimations = target.Strings.m_animationNames.ToArray();
        Dictionary<string, int> typeCountsBefore = TypeCounts(target.Objects);
        Dictionary<string, int> stateMachinesBefore = FingerprintMultiset(
            target.Objects.OfType<hkbStateMachine>(), StateMachineSnapshot);
        var selectedNames = policy.Nodes.Select(node => node.TargetCmsgName).ToHashSet(StringComparer.Ordinal);
        Dictionary<string, int> unselectedCmsgBefore = FingerprintMultiset(
            target.Objects.OfType<CustomManualSelectorGenerator>()
                .Where(node => !selectedNames.Contains(node.m_name ?? string.Empty)),
            node => CmsgSnapshot(target, node));
        Dictionary<string, int> invalidClipsBefore = FingerprintMultiset(
            target.Objects.OfType<hkbClipGenerator>().Where(clip => clip.m_animationInternalId < 0
                || clip.m_animationInternalId >= expectedAnimations.Length),
            clip => ClipInvalidSnapshot(clip));

        foreach (BoundCmsgNodeSpec nodeSpec in policy.Nodes)
        {
            CustomManualSelectorGenerator node = targetCmsg[nodeSpec.TargetCmsgName];
            hkbGenerator?[] original = node.m_generators.ToArray();
            PlannedInsertion[] nodeInsertions = planned.Where(item => ReferenceEquals(item.TargetNode, node))
                .OrderBy(item => item.Spec.InsertBeforeTargetChildIndex).ThenBy(item => item.PolicyOrder).ToArray();
            node.m_generators.Clear();
            for (int index = 0; index <= original.Length; index++)
            {
                foreach (PlannedInsertion insertion in nodeInsertions
                    .Where(item => item.Spec.InsertBeforeTargetChildIndex == index))
                    node.m_generators.Add(outputClips[insertion]);
                if (index < original.Length) node.m_generators.Add(original[index]);
            }
        }

        var expectedNodes = policy.Nodes.ToDictionary(node => node.TargetCmsgName, node => new
        {
            Core = CmsgCoreFingerprint(targetCmsg[node.TargetCmsgName]),
            Children = targetCmsg[node.TargetCmsgName].m_generators
                .Select(child => GeneratorIdentity(target, child)).ToArray()
        }, StringComparer.Ordinal);

        string outputDirectory = Path.GetDirectoryName(outputFull)
            ?? throw new InvalidDataException("Output path has no parent directory.");
        string reportDirectory = Path.GetDirectoryName(reportFull)
            ?? throw new InvalidDataException("Report path has no parent directory.");
        Directory.CreateDirectory(outputDirectory);
        Directory.CreateDirectory(reportDirectory);
        string temp = outputFull + ".tmp-" + Guid.NewGuid().ToString("N");
        try
        {
            HavokBinarySerializer serializer = new(targetRegistry);
            using (FileStream stream = File.Create(temp)) serializer.Write(target.Root, stream);
            GraphView readback = LoadGraph(targetRegistry, temp, "Readback");
            Dictionary<string, CustomManualSelectorGenerator> readbackCmsg = UniqueCmsg(readback, "Readback");
            if (!SameStrings(readback.Strings.m_eventNames, eventNamesBefore)
                || !SameStrings(readback.Strings.m_variableNames, variableNamesBefore)
                || !SameStrings(readback.Strings.m_characterPropertyNames, characterPropertiesBefore)
                || !SameStrings(readback.Strings.m_attributeNames, attributesBefore))
                throw new InvalidDataException("Readback changed a protected non-animation string table.");
            if (!SameStrings(readback.Strings.m_animationNames, expectedAnimations))
                throw new InvalidDataException("Readback animation table differs from the declared output.");
            Dictionary<string, int> stateMachinesAfter = FingerprintMultiset(
                readback.Objects.OfType<hkbStateMachine>(), StateMachineSnapshot);
            if (!SameDictionary(stateMachinesBefore, stateMachinesAfter))
                throw new InvalidDataException("Readback changed a state machine.");
            Dictionary<string, int> unselectedCmsgAfter = FingerprintMultiset(
                readback.Objects.OfType<CustomManualSelectorGenerator>()
                    .Where(node => !selectedNames.Contains(node.m_name ?? string.Empty)),
                node => CmsgSnapshot(readback, node));
            if (!SameDictionary(unselectedCmsgBefore, unselectedCmsgAfter))
                throw new InvalidDataException("Readback changed a non-selected CMSG.");
            foreach ((string name, var expected) in expectedNodes)
            {
                if (!readbackCmsg.TryGetValue(name, out CustomManualSelectorGenerator? node)
                    || !string.Equals(CmsgCoreFingerprint(node), expected.Core, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("Readback changed selected CMSG core: " + name);
                string[] children = node.m_generators.Select(child => GeneratorIdentity(readback, child)).ToArray();
                if (!children.SequenceEqual(expected.Children, StringComparer.Ordinal))
                    throw new InvalidDataException("Readback selected CMSG child sequence mismatch: " + name);
            }
            Dictionary<string, int> invalidClipsAfter = FingerprintMultiset(
                readback.Objects.OfType<hkbClipGenerator>().Where(clip => clip.m_animationInternalId < 0
                    || clip.m_animationInternalId >= readback.Strings.m_animationNames.Count),
                clip => ClipInvalidSnapshot(clip));
            if (!SameDictionary(invalidClipsBefore, invalidClipsAfter))
                throw new InvalidDataException("Readback changed or introduced invalid animation-index clips.");
            Dictionary<string, int> actualTypeDelta = TypeDelta(typeCountsBefore, TypeCounts(readback.Objects));
            if (!SameDictionary(actualTypeDelta, policy.ExpectedObjectTypeDeltas))
                throw new InvalidDataException("Serialized object-type delta differs from policy: "
                    + JsonSerializer.Serialize(new { Actual = actualTypeDelta, policy.ExpectedObjectTypeDeltas }));
            RequireHash(Sha256File(sourceRegistryFull), policy.ExpectedSourceRegistrySha256, "Source registry after write");
            RequireHash(Sha256File(targetRegistryFull), policy.ExpectedTargetRegistrySha256, "Target registry after write");
            RequireHash(Sha256File(sourceFull), policy.ExpectedSourceSha256, "Source after write");
            RequireHash(Sha256File(targetFull), policy.ExpectedTargetSha256, "Target after write");
            File.Move(temp, outputFull);
            var report = new
            {
                Schema = ReportSchema,
                SourceRegistry = new { Path = sourceRegistryFull, Sha256 = Sha256File(sourceRegistryFull) },
                Source = new { Path = sourceFull, Sha256 = Sha256File(sourceFull) },
                TargetRegistry = new { Path = targetRegistryFull, Sha256 = Sha256File(targetRegistryFull) },
                Target = new { Path = targetFull, Sha256 = Sha256File(targetFull) },
                Output = new { Path = outputFull, Sha256 = Sha256File(outputFull) },
                AppendedAnimationNames = plannedAnimationNames,
                IndexMappings = policy.IndexMappings,
                ObjectTypeDeltas = actualTypeDelta,
                Insertions = planned.Select(item => new
                {
                    item.NodeSpec.TargetCmsgName,
                    item.Spec.SourceCmsgName,
                    item.Spec.SourceChildIndex,
                    item.Spec.InsertBeforeTargetChildIndex,
                    item.Spec.OutputClipName,
                    item.Spec.OutputAnimationName,
                    item.Spec.OutputAnimationTableValue,
                    PhysicalAnimationPath = item.PhysicalAnimationPath,
                    PhysicalAnimationSha256 = Sha256File(item.PhysicalAnimationPath)
                }).ToArray(),
                Assertions = new
                {
                    ExactDependencyMappingsVerified = true,
                    ProtectedNonAnimationTablesPreserved = true,
                    OnlyDeclaredAnimationNamesAppended = true,
                    StateMachinesPreserved = true,
                    NonSelectedCmsgPreserved = true,
                    SelectedCmsgCoresAndChildOrderVerified = true,
                    ExactObjectTypeDeltaVerified = true,
                    NoNewInvalidAnimationIndices = true,
                    InputsUnchanged = true
                },
                StaticStatus = "STATIC_PASS_GAMEPLAY_PENDING"
            };
            File.WriteAllText(reportFull, JsonSerializer.Serialize(report, PrettyJson()));
            Console.WriteLine("HavokBoundCmsgPatch|Insertions=" + planned.Count
                + "|Animations=" + plannedAnimationNames.Length + "|Output=" + outputFull
                + "|Report=" + reportFull);
            return 0;
        }
        finally
        {
            if (File.Exists(temp)) File.Delete(temp);
        }
    }

    private static object ClipInvalidSnapshot(hkbClipGenerator clip) => new
    {
        clip.m_name,
        clip.m_animationName,
        clip.m_animationInternalId,
        PlaybackSpeedBits = BitConverter.SingleToInt32Bits(clip.m_playbackSpeed),
        Mode = (int)clip.m_mode,
        clip.m_flags
    };

    private static JsonSerializerOptions JsonOptions() => new() { PropertyNameCaseInsensitive = true };
    private static JsonSerializerOptions PrettyJson() => new() { WriteIndented = true };

    private sealed record GraphView(
        string Path,
        string Sha256,
        IReadOnlyList<IHavokObject> Objects,
        IHavokObject Root,
        hkbBehaviorGraph Graph,
        hkbBehaviorGraphStringData Strings);

    private sealed record SelectionPolicy(string Schema, List<SelectionRouteSpec> Routes);
    private sealed record SelectionRouteSpec(string TargetCmsgName, string SourceCmsgName, int SourceChildIndex);

    private sealed record BoundCmsgPatchPolicy(
        string Schema,
        string ExpectedSourceRegistrySha256,
        string ExpectedSourceSha256,
        string ExpectedTargetRegistrySha256,
        string ExpectedTargetSha256,
        List<BoundCmsgNodeSpec> Nodes,
        List<IndexMappingSpec> IndexMappings,
        List<string> ExpectedAppendedAnimationNames,
        Dictionary<string, int> ExpectedObjectTypeDeltas);

    private sealed record BoundCmsgNodeSpec(
        string TargetCmsgName,
        string ExpectedTargetCoreFingerprint,
        string ExpectedTargetFullFingerprint,
        int ExpectedTargetChildCount,
        List<BoundCmsgInsertionSpec> Insertions);

    private sealed record BoundCmsgInsertionSpec(
        string SourceCmsgName,
        int SourceChildIndex,
        string ExpectedSourceCmsgFullFingerprint,
        string ExpectedSourceChildSemanticFingerprint,
        int InsertBeforeTargetChildIndex,
        string ExpectedSourceClipName,
        string ExpectedSourceAnimationName,
        string ExpectedSourceAnimationTableValue,
        string OutputClipName,
        string OutputAnimationName,
        string OutputAnimationTableValue,
        int? ExpectedTargetAnimationIndex,
        string DeclaredPhysicalAnimationPath);

    private sealed record IndexMappingSpec(
        string Kind,
        int SourceIndex,
        string SourceName,
        string TargetName,
        int ExpectedTargetIndex);

    private readonly record struct ReferenceKey(string Kind, int SourceIndex);

    private sealed record DependencyReference(
        string Kind,
        int SourceIndex,
        string SourceName,
        HashSet<string> Owners);

    private sealed record ResolvedRoute(
        CustomManualSelectorGenerator TargetNode,
        CustomManualSelectorGenerator SourceNode,
        hkbClipGenerator SourceClip,
        HashSet<IHavokObject> Dependencies,
        Dictionary<ReferenceKey, DependencyReference> References);

    private sealed record PlannedInsertion(
        BoundCmsgNodeSpec NodeSpec,
        CustomManualSelectorGenerator TargetNode,
        BoundCmsgInsertionSpec Spec,
        int PolicyOrder,
        ResolvedRoute Route,
        string PhysicalAnimationPath);
}
