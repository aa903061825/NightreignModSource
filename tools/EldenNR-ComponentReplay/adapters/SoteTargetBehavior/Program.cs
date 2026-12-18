using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Security.Cryptography;
using System.Text.Json;

sealed record GraphData(string Path, string Sha256, IReadOnlyList<IHavokObject> Objects, IHavokObject Root, hkbBehaviorGraph Graph, hkbBehaviorGraphStringData Strings);

sealed record TargetClipUnionPolicy(
    string Schema,
    string ExpectedInputSha256,
    string ExpectedAuthorSha256,
    Dictionary<string, List<string>> Nodes,
    int ExpectedAddedClips,
    int ExpectedAppendedAnimationNames);

static partial class Tool
{
    static string Sha256File(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    static GraphData Load(HavokTypeRegistry registry, string path, string label)
    {
        string full = Path.GetFullPath(path);
        if (!File.Exists(full)) throw new FileNotFoundException(label + " missing: " + full);
        HavokBinarySerializer serializer = new(registry);
        IReadOnlyList<IHavokObject> objects = serializer.ReadAllObjects(full).ToList();
        hkbBehaviorGraph graph = objects.OfType<hkbBehaviorGraph>().Single();
        IHavokObject? container = objects.OfType<hkRootLevelContainer>().SingleOrDefault();
        IHavokObject root = container ?? (IHavokObject)graph;
        hkbBehaviorGraphStringData strings = graph.m_data?.m_stringData
            ?? throw new InvalidDataException(label + " behavior graph has no string data.");
        return new GraphData(full, Sha256File(full), objects, root, graph, strings);
    }

    static hkbStateMachine StateMachine(GraphData g, string name)
    {
        hkbStateMachine[] matches = g.Objects.OfType<hkbStateMachine>()
            .Where(x => string.Equals(x.m_name, name, StringComparison.Ordinal)).ToArray();
        if (matches.Length != 1) throw new InvalidDataException($"State machine '{name}' count={matches.Length}, expected 1.");
        return matches[0];
    }

    static hkbStateMachine.StateInfo State(GraphData g, string machine, int id, string name)
    {
        hkbStateMachine.StateInfo[] states = StateMachine(g, machine).m_states
            .Where(x => x is not null && x.m_stateId == id && string.Equals(x.m_name, name, StringComparison.Ordinal))
            .ToArray();
        if (states.Length != 1) throw new InvalidDataException($"State {machine}/{id}/{name} count={states.Length}, expected 1.");
        return states[0];
    }

    static T UniqueNode<T>(GraphData g, string name) where T : hkbNode
    {
        T[] matches = g.Objects.OfType<T>().Where(x => string.Equals(x.m_name, name, StringComparison.Ordinal)).ToArray();
        if (matches.Length != 1) throw new InvalidDataException($"Node {typeof(T).Name}/{name} count={matches.Length}, expected 1.");
        return matches[0];
    }

    static int UniqueStringIndex(IReadOnlyList<string?> values, string name, string label)
    {
        int[] hits = values.Select((v, i) => new { v, i })
            .Where(x => string.Equals(x.v, name, StringComparison.Ordinal)).Select(x => x.i).ToArray();
        if (hits.Length != 1) throw new InvalidDataException($"{label} '{name}' count={hits.Length}, expected 1.");
        return hits[0];
    }

    static object SelectorSnapshot(hkbManualSelectorGenerator selector, GraphData graph)
    {
        int bindingIndex = selector.m_variableBindingSet?.m_bindings.Count == 1
            ? selector.m_variableBindingSet.m_bindings[0].m_variableIndex : -999;
        string bindingName = bindingIndex >= 0 && bindingIndex < graph.Strings.m_variableNames.Count
            ? graph.Strings.m_variableNames[bindingIndex] ?? "<null>" : $"<index:{bindingIndex}>";
        return new
        {
            selector.m_name,
            selector.m_userData,
            selector.m_selectedGeneratorIndex,
            selector.m_selectedIndexCanChangeAfterActivate,
            selector.m_endOfClipEventId,
            Children = selector.m_generators.Select(x => x.m_name).ToArray(),
            BindingIndex = bindingIndex,
            BindingName = bindingName,
            BindingPath = selector.m_variableBindingSet?.m_bindings.SingleOrDefault()?.m_memberPath,
            HasGeneratorChangedTransitionEffect = selector.m_generatorChangedTransitionEffect is not null,
            HasPropertyBag = selector.m_propertyBag is not null
        };
    }

    static void WriteGraph(HavokTypeRegistry registry, GraphData graph, string output)
    {
        string full = Path.GetFullPath(output);
        Directory.CreateDirectory(Path.GetDirectoryName(full)!);
        string temp = full + ".tmp-" + Guid.NewGuid().ToString("N");
        try
        {
            HavokBinarySerializer serializer = new(registry);
            using (FileStream stream = File.Create(temp)) serializer.Write(graph.Root, stream);
            File.Move(temp, full, true);
        }
        finally
        {
            if (File.Exists(temp)) File.Delete(temp);
        }
    }

    public static int Trim(string registryPath, string authorPath, string outputPath, string reportPath)
    {
        HavokTypeRegistry registry = HavokTypeRegistry.Load(Path.GetFullPath(registryPath));
        GraphData author = Load(registry, authorPath, "Author");
        hkbStateMachine.StateInfo state = State(author, "DrawStanceRight_Upper_SM", 0, "DrawStanceRightStart_Upper");
        if (state.m_generator is not hkbManualSelectorGenerator selector
            || !string.Equals(selector.m_name, "DrawStanceRightStart_Upper Selector", StringComparison.Ordinal))
            throw new InvalidDataException("Author state0 is not the expected DrawStanceRightStart_Upper Selector.");
        CustomManualSelectorGenerator replacement = UniqueNode<CustomManualSelectorGenerator>(author, "DrawStanceRightStart_CMSG00");
        object before = SelectorSnapshot(selector, author);
        state.m_generator = replacement;

        var state3Trim = new Dictionary<string, string>(StringComparer.Ordinal)
        {
            ["DrawStanceHalfRightAttackLight_CMSG01"] = "a978_040060",
            ["DrawStanceHalfRightAttackLight_Upper_CMSG"] = "a978_040065"
        };
        foreach ((string cmsgName, string animationName) in state3Trim)
        {
            CustomManualSelectorGenerator cmsg = UniqueNode<CustomManualSelectorGenerator>(author, cmsgName);
            hkbClipGenerator[] hits = cmsg.m_generators.OfType<hkbClipGenerator>()
                .Where(x => string.Equals(x.m_animationName, animationName, StringComparison.Ordinal)).ToArray();
            if (hits.Length != 1)
                throw new InvalidDataException($"Trim source {cmsgName}/{animationName} count={hits.Length}, expected 1.");
            cmsg.m_generators = [ hits[0] ];
        }
        WriteGraph(registry, author, outputPath);
        GraphData rb = Load(registry, outputPath, "Readback");
        hkbStateMachine.StateInfo rbState = State(rb, "DrawStanceRight_Upper_SM", 0, "DrawStanceRightStart_Upper");
        if (rbState.m_generator is not CustomManualSelectorGenerator rbCmsg
            || !string.Equals(rbCmsg.m_name, "DrawStanceRightStart_CMSG00", StringComparison.Ordinal))
            throw new InvalidDataException("Trim readback state0 replacement failed.");
        _ = State(rb, "DrawStanceRight_Upper_SM", 3, "DrawStanceHalfRightAttackLight_Upper");
        string reportFull = Path.GetFullPath(reportPath);
        Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
        File.WriteAllText(reportFull, JsonSerializer.Serialize(new
        {
            Schema = "EldenNR.SoteTargetBehaviorPatch.TrimSource.v1",
            RegistrySha256 = Sha256File(registryPath),
            AuthorSha256 = author.Sha256,
            BeforeSelector = before,
            OutputSha256 = rb.Sha256,
            State0Generator = rbCmsg.m_name,
            State3Preserved = true,
            Readback = true
        }, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"SoteTargetBehaviorPatch|trim-source|Output={Path.GetFullPath(outputPath)}|Sha256={rb.Sha256}");
        return 0;
    }

    static hkbVariableBindingSet CloneBindingSet(hkbVariableBindingSet source, int targetVariableIndex)
    {
        if (source.m_bindings.Count != 1) throw new InvalidDataException("Start selector binding set must contain exactly one binding.");
        hkbVariableBindingSet.Binding b = source.m_bindings[0];
        if (!string.Equals(b.m_memberPath, "selectedGeneratorIndex", StringComparison.Ordinal)
            || b.m_bindingType != hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE
            || b.m_bitIndex != -1)
            throw new InvalidDataException("Start selector binding is not selectedGeneratorIndex variable binding.");
        return new hkbVariableBindingSet
        {
            m_propertyBag = source.m_propertyBag,
            m_bindings = [ new hkbVariableBindingSet.Binding
            {
                m_memberPath = "selectedGeneratorIndex",
                m_variableIndex = targetVariableIndex,
                m_bitIndex = -1,
                m_bindingType = hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE
            } ],
            m_indexOfBindingToEnable = source.m_indexOfBindingToEnable
        };
    }

    static hkbManualSelectorGenerator CloneStartSelector(hkbManualSelectorGenerator source, List<hkbGenerator> targetChildren, hkbVariableBindingSet binding)
    {
        return new hkbManualSelectorGenerator
        {
            m_propertyBag = source.m_propertyBag,
            m_variableBindingSet = binding,
            m_userData = source.m_userData,
            m_name = source.m_name,
            m_generators = targetChildren,
            m_selectedGeneratorIndex = source.m_selectedGeneratorIndex,
            m_indexSelector = source.m_indexSelector,
            m_selectedIndexCanChangeAfterActivate = source.m_selectedIndexCanChangeAfterActivate,
            m_generatorChangedTransitionEffect = source.m_generatorChangedTransitionEffect,
            m_sentOnClipEnd = source.m_sentOnClipEnd,
            m_generatorPreDeleteIndex = source.m_generatorPreDeleteIndex is null ? [] : new List<short>(source.m_generatorPreDeleteIndex),
            m_endOfClipEventId = source.m_endOfClipEventId
        };
    }

    static CustomManualSelectorGenerator CloneCmsgForTarget(GraphData target, GraphData sourceGraph, CustomManualSelectorGenerator source, string label)
    {
        if (source.m_variableBindingSet is not null)
            throw new InvalidDataException(label + " source-only CMSG unexpectedly has a variable binding set.");
        var children = new List<hkbGenerator?>();
        foreach (hkbGenerator? generator in source.m_generators)
        {
            if (generator is not hkbClipGenerator clip)
                throw new InvalidDataException(label + " source-only CMSG has a non-clip child: " + (generator?.GetType().Name ?? "<null>"));
            int sourceId = clip.m_animationInternalId;
            if (sourceId < 0 || sourceId >= sourceGraph.Strings.m_animationNames.Count)
                throw new InvalidDataException(label + " animation index out of range: " + sourceId);
            string tableValue = sourceGraph.Strings.m_animationNames[sourceId]
                ?? throw new InvalidDataException(label + " animation table value is null at " + sourceId);
            int targetId = target.Strings.m_animationNames.FindIndex(x => string.Equals(x, tableValue, StringComparison.Ordinal));
            if (targetId < 0)
            {
                targetId = target.Strings.m_animationNames.Count;
                if (targetId > short.MaxValue) throw new InvalidDataException("Target animation table exceeds Int16 range.");
                target.Strings.m_animationNames.Add(tableValue);
            }
            children.Add(CloneClip(clip, checked((short)targetId), label + "/" + (clip.m_animationName ?? "<null>")));
        }
        return new CustomManualSelectorGenerator
        {
            m_propertyBag = source.m_propertyBag,
            m_variableBindingSet = null,
            m_userData = source.m_userData,
            m_name = source.m_name,
            m_generators = children,
            m_offsetType = source.m_offsetType,
            m_animId = source.m_animId,
            m_animeEndEventType = source.m_animeEndEventType,
            m_enableScript = source.m_enableScript,
            m_enableTae = source.m_enableTae,
            m_changeTypeOfSelectedIndexAfterActivate = source.m_changeTypeOfSelectedIndexAfterActivate,
            m_generatorChangedTransitionEffect = source.m_generatorChangedTransitionEffect,
            m_checkAnimEndSlotNo = source.m_checkAnimEndSlotNo,
            m_replanningAI = source.m_replanningAI,
            m_rideSync = source.m_rideSync,
            m_isBasePoseAnim = source.m_isBasePoseAnim
        };
    }

    static string CmsgCoreSignature(CustomManualSelectorGenerator node) => JsonSerializer.Serialize(new
    {
        node.m_name,
        node.m_userData,
        OffsetType = (int)node.m_offsetType,
        node.m_animId,
        AnimeEndEventType = (int)node.m_animeEndEventType,
        node.m_enableScript,
        node.m_enableTae,
        ChangeType = (int)node.m_changeTypeOfSelectedIndexAfterActivate,
        node.m_checkAnimEndSlotNo,
        node.m_replanningAI,
        node.m_rideSync,
        node.m_isBasePoseAnim
    });

    static string ClipIdentity(hkbClipGenerator clip) => string.Join("|",
        clip.m_name ?? string.Empty,
        clip.m_animationName ?? string.Empty,
        BitConverter.SingleToInt32Bits(clip.m_playbackSpeed),
        (int)clip.m_mode,
        clip.m_flags);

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

    public static int UnionTargetClips(string registryPath, string inputPath, string authorPath, string policyPath, string outputPath, string reportPath)
    {
        HavokTypeRegistry registry = HavokTypeRegistry.Load(Path.GetFullPath(registryPath));
        GraphData input = Load(registry, inputPath, "Input");
        GraphData author = Load(registry, authorPath, "Author");
        TargetClipUnionPolicy policy = JsonSerializer.Deserialize<TargetClipUnionPolicy>(
            File.ReadAllText(Path.GetFullPath(policyPath)),
            new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
            ?? throw new InvalidDataException("Target clip policy is empty.");
        if (!string.Equals(policy.Schema, "EldenNR.SoteTargetBehaviorPatch.TargetClipUnionPolicy.v1", StringComparison.Ordinal))
            throw new InvalidDataException("Unsupported target clip policy schema: " + policy.Schema);
        if (!string.Equals(input.Sha256, policy.ExpectedInputSha256, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"Input SHA mismatch expected={policy.ExpectedInputSha256} actual={input.Sha256}");
        if (!string.Equals(author.Sha256, policy.ExpectedAuthorSha256, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"Author SHA mismatch expected={policy.ExpectedAuthorSha256} actual={author.Sha256}");
        if (policy.Nodes.Count == 0) throw new InvalidDataException("Target clip policy has no nodes.");

        int animationCountBefore = input.Strings.m_animationNames.Count;
        int addedClips = 0;
        int appendedAnimationNames = 0;
        var nodeReports = new List<object>();
        foreach ((string nodeName, List<string> allowedAnimations) in policy.Nodes.OrderBy(x => x.Key, StringComparer.Ordinal))
        {
            if (allowedAnimations.Count == 0 || allowedAnimations.Distinct(StringComparer.Ordinal).Count() != allowedAnimations.Count)
                throw new InvalidDataException("Node policy has blank/duplicate animation list: " + nodeName);
            CustomManualSelectorGenerator targetNode = UniqueNode<CustomManualSelectorGenerator>(input, nodeName);
            CustomManualSelectorGenerator sourceNode = UniqueNode<CustomManualSelectorGenerator>(author, nodeName);
            string targetCore = CmsgCoreSignature(targetNode);
            string sourceCore = CmsgCoreSignature(sourceNode);
            if (!string.Equals(targetCore, sourceCore, StringComparison.Ordinal))
                throw new InvalidDataException("CMSG core differs for node " + nodeName + ": target=" + targetCore + " source=" + sourceCore);
            var additions = new List<object>();
            foreach (string animationName in allowedAnimations)
            {
                hkbClipGenerator[] sourceMatches = sourceNode.m_generators.OfType<hkbClipGenerator>()
                    .Where(x => string.Equals(x.m_animationName, animationName, StringComparison.Ordinal)).ToArray();
                if (sourceMatches.Length != 1)
                    throw new InvalidDataException($"Source node {nodeName} animation {animationName} count={sourceMatches.Length}, expected 1.");
                hkbClipGenerator sourceClip = sourceMatches[0];
                string identity = ClipIdentity(sourceClip);
                int existing = targetNode.m_generators.OfType<hkbClipGenerator>().Count(x => string.Equals(ClipIdentity(x), identity, StringComparison.Ordinal));
                if (existing > 1) throw new InvalidDataException($"Target node {nodeName} has duplicate target clip identity {identity}.");
                if (existing == 1)
                {
                    additions.Add(new { Animation = animationName, Resolution = "AlreadyPresent", Identity = identity });
                    continue;
                }
                int sourceAnimationId = sourceClip.m_animationInternalId;
                if (sourceAnimationId < 0 || sourceAnimationId >= author.Strings.m_animationNames.Count)
                    throw new InvalidDataException($"Source animation index out of range for {nodeName}/{animationName}: {sourceAnimationId}");
                string tableValue = author.Strings.m_animationNames[sourceAnimationId]
                    ?? throw new InvalidDataException($"Source animation table value is null for {nodeName}/{animationName}");
                int targetAnimationId = input.Strings.m_animationNames.FindIndex(x => string.Equals(x, tableValue, StringComparison.Ordinal));
                if (targetAnimationId < 0)
                {
                    targetAnimationId = input.Strings.m_animationNames.Count;
                    if (targetAnimationId > short.MaxValue) throw new InvalidDataException("Target animation table exceeds Int16 range.");
                    input.Strings.m_animationNames.Add(tableValue);
                    appendedAnimationNames++;
                }
                hkbClipGenerator clone = CloneClip(sourceClip, checked((short)targetAnimationId), nodeName + "/" + animationName);
                targetNode.m_generators.Add(clone);
                addedClips++;
                additions.Add(new
                {
                    Animation = animationName,
                    Resolution = "Added",
                    Identity = identity,
                    SourceAnimationInternalId = sourceAnimationId,
                    TargetAnimationInternalId = targetAnimationId,
                    AnimationTableValue = tableValue
                });
            }
            nodeReports.Add(new { Node = nodeName, AllowedAnimations = allowedAnimations, Additions = additions });
        }
        if (policy.ExpectedAddedClips >= 0 && addedClips != policy.ExpectedAddedClips)
            throw new InvalidDataException($"Added clip count mismatch expected={policy.ExpectedAddedClips} actual={addedClips}");
        if (policy.ExpectedAppendedAnimationNames >= 0 && appendedAnimationNames != policy.ExpectedAppendedAnimationNames)
            throw new InvalidDataException($"Appended animation-name count mismatch expected={policy.ExpectedAppendedAnimationNames} actual={appendedAnimationNames}");

        WriteGraph(registry, input, outputPath);
        GraphData rb = Load(registry, outputPath, "Readback");
        foreach ((string nodeName, List<string> allowedAnimations) in policy.Nodes)
        {
            CustomManualSelectorGenerator node = UniqueNode<CustomManualSelectorGenerator>(rb, nodeName);
            foreach (string animationName in allowedAnimations)
            {
                int count = node.m_generators.OfType<hkbClipGenerator>().Count(x => string.Equals(x.m_animationName, animationName, StringComparison.Ordinal));
                if (count != 1) throw new InvalidDataException($"Readback node {nodeName} animation {animationName} count={count}, expected 1.");
            }
        }
        string reportFull = Path.GetFullPath(reportPath);
        Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
        File.WriteAllText(reportFull, JsonSerializer.Serialize(new
        {
            Schema = "EldenNR.SoteTargetBehaviorPatch.TargetClipUnionReport.v1",
            RegistrySha256 = Sha256File(registryPath),
            InputSha256 = input.Sha256,
            AuthorSha256 = author.Sha256,
            OutputSha256 = rb.Sha256,
            AddedClips = addedClips,
            AppendedAnimationNames = appendedAnimationNames,
            AnimationTableBefore = animationCountBefore,
            AnimationTableAfter = rb.Strings.m_animationNames.Count,
            Nodes = nodeReports,
            Readback = true
        }, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"SoteTargetBehaviorPatch|union-target-clips|AddedClips={addedClips}|AnimationNames={appendedAnimationNames}|Output={Path.GetFullPath(outputPath)}|Sha256={rb.Sha256}");
        return 0;
    }

    public static int Apply(string registryPath, string inputPath, string authorPath, string outputPath, string reportPath)
    {
        HavokTypeRegistry registry = HavokTypeRegistry.Load(Path.GetFullPath(registryPath));
        GraphData input = Load(registry, inputPath, "Input");
        GraphData author = Load(registry, authorPath, "Author");
        hkbStateMachine.StateInfo targetState = State(input, "DrawStanceRight_Upper_SM", 0, "DrawStanceRightStart_Upper");
        if (targetState.m_generator is not CustomManualSelectorGenerator targetOld
            || !string.Equals(targetOld.m_name, "DrawStanceRightStart_CMSG00", StringComparison.Ordinal))
            throw new InvalidDataException("Input state0 is not the expected pre-patch DrawStanceRightStart_CMSG00.");
        hkbStateMachine.StateInfo sourceState = State(author, "DrawStanceRight_Upper_SM", 0, "DrawStanceRightStart_Upper");
        if (sourceState.m_generator is not hkbManualSelectorGenerator sourceSelector
            || !string.Equals(sourceSelector.m_name, "DrawStanceRightStart_Upper Selector", StringComparison.Ordinal))
            throw new InvalidDataException("Author state0 selector is missing.");
        string[] expectedChildren = ["DrawStanceRightStart_CMSG00", "DrawStanceRightStart_NoMP_CMSG00"];
        string[] sourceChildren = sourceSelector.m_generators.Select(x => x.m_name ?? "<null>").ToArray();
        if (!sourceChildren.SequenceEqual(expectedChildren, StringComparer.Ordinal))
            throw new InvalidDataException("Author start selector children differ: " + JsonSerializer.Serialize(sourceChildren));
        if (sourceSelector.m_variableBindingSet is null || sourceSelector.m_variableBindingSet.m_bindings.Count != 1)
            throw new InvalidDataException("Author start selector binding set is missing or ambiguous.");
        int sourceVarIndex = sourceSelector.m_variableBindingSet.m_bindings[0].m_variableIndex;
        if (sourceVarIndex < 0 || sourceVarIndex >= author.Strings.m_variableNames.Count)
            throw new InvalidDataException("Author selector variable index out of range: " + sourceVarIndex);
        string sourceVarName = author.Strings.m_variableNames[sourceVarIndex]
            ?? throw new InvalidDataException("Author selector variable name is null.");
        if (!string.Equals(sourceVarName, "IsEnoughArtPointsL2_DrawStanceRightStart", StringComparison.Ordinal))
            throw new InvalidDataException("Unexpected start-selector variable: " + sourceVarName);
        int targetVarIndex = UniqueStringIndex(input.Strings.m_variableNames, sourceVarName, "Input variable");
        CustomManualSelectorGenerator targetStart = UniqueNode<CustomManualSelectorGenerator>(input, "DrawStanceRightStart_CMSG00");
        CustomManualSelectorGenerator sourceNoMp = UniqueNode<CustomManualSelectorGenerator>(author, "DrawStanceRightStart_NoMP_CMSG00");
        CustomManualSelectorGenerator targetNoMp = CloneCmsgForTarget(input, author, sourceNoMp, "DrawStanceRightStart_NoMP_CMSG00");
        List<hkbGenerator> targetChildren = [ targetStart, targetNoMp ];
        hkbVariableBindingSet newBinding = CloneBindingSet(sourceSelector.m_variableBindingSet, targetVarIndex);
        hkbManualSelectorGenerator newSelector = CloneStartSelector(sourceSelector, targetChildren, newBinding);
        targetState.m_generator = newSelector;
        object expected = SelectorSnapshot(newSelector, input);
        WriteGraph(registry, input, outputPath);
        GraphData rb = Load(registry, outputPath, "Readback");
        hkbStateMachine.StateInfo rbState = State(rb, "DrawStanceRight_Upper_SM", 0, "DrawStanceRightStart_Upper");
        if (rbState.m_generator is not hkbManualSelectorGenerator rbSelector
            || !string.Equals(rbSelector.m_name, "DrawStanceRightStart_Upper Selector", StringComparison.Ordinal))
            throw new InvalidDataException("Readback start selector was not installed.");
        object actual = SelectorSnapshot(rbSelector, rb);
        string e = JsonSerializer.Serialize(expected);
        string a = JsonSerializer.Serialize(actual);
        if (!string.Equals(e, a, StringComparison.Ordinal))
            throw new InvalidDataException("Readback selector snapshot mismatch. Expected=" + e + " Actual=" + a);
        _ = State(rb, "DrawStanceRight_Upper_SM", 3, "DrawStanceHalfRightAttackLight_Upper");
        _ = State(rb, "SwordArtsStance_SM", 14, "DrawStanceRightAttackHeavyCancel");
        string reportFull = Path.GetFullPath(reportPath);
        Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
        File.WriteAllText(reportFull, JsonSerializer.Serialize(new
        {
            Schema = "EldenNR.SoteTargetBehaviorPatch.ApplyStartSelector.v1",
            RegistrySha256 = Sha256File(registryPath),
            InputSha256 = input.Sha256,
            AuthorSha256 = author.Sha256,
            SourceVariableIndex = sourceVarIndex,
            TargetVariableIndex = targetVarIndex,
            VariableName = sourceVarName,
            Selector = actual,
            OutputSha256 = rb.Sha256,
            State3Preserved = true,
            State14Preserved = true,
            Readback = true
        }, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"SoteTargetBehaviorPatch|apply-start-selector|Output={Path.GetFullPath(outputPath)}|Sha256={rb.Sha256}");
        return 0;
    }
}

static class Program
{
    public static int Main(string[] args)
    {
        try
        {
            if (args.Length == 5 && args[0].Equals("trim-source", StringComparison.OrdinalIgnoreCase))
                return Tool.Trim(args[1], args[2], args[3], args[4]);
            if (args.Length == 4 && args[0].Equals("inspect-selection", StringComparison.OrdinalIgnoreCase))
                return Tool.InspectSelection(args[1], args[2], args[3]);
            if (args.Length == 7 && args[0].Equals("union-target-clips", StringComparison.OrdinalIgnoreCase))
                return Tool.UnionTargetClips(args[1], args[2], args[3], args[4], args[5], args[6]);
            if (args.Length == 6 && args[0].Equals("apply-start-selector", StringComparison.OrdinalIgnoreCase))
                return Tool.Apply(args[1], args[2], args[3], args[4], args[5]);
            Console.Error.WriteLine("Usage:\n  SoteTargetBehaviorPatch trim-source <registry> <author.hkx> <output.hkx> <report.json>\n  SoteTargetBehaviorPatch union-target-clips <registry> <input.hkx> <author.hkx> <policy.json> <output.hkx> <report.json>\n  SoteTargetBehaviorPatch apply-start-selector <registry> <input.hkx> <author.hkx> <output.hkx> <report.json>");
            return 2;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex.ToString());
            return 1;
        }
    }
}
