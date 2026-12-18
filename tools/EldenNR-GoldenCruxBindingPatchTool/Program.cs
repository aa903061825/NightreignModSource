using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace EldenNR.GoldenCruxBindingPatchTool;

internal static class Program
{
    private const string Schema = "EldenNR.GoldenCruxBindingPatchTool.Report.v1";

    private sealed record GraphView(
        string Path,
        string Sha256,
        IReadOnlyList<IHavokObject> Objects,
        IHavokObject Root,
        hkbBehaviorGraph Graph,
        hkbBehaviorGraphStringData Strings);

    private sealed record NodeSpec(string Name, params string[] ClipAnimationNames);

    private static readonly NodeSpec[] Specs =
    [
        new("SwordArtsOneShot_CMSG", "a923_040000"),
        new("SwordArtsOneShot_CMSG00", "a923_040000"),
        new("SwordArtsOneShot_CMSG01", "a923_040000"),
        new("SwordArtsOneShot_CMSG_NoMP", "a923_040005"),
        new("SwordArtsOneShot_CMSG_NoMP00", "a923_040005"),
        new("SwordArtsOneShot_CMSG_NoMP01", "a923_040005"),
        new("SwordArtsLoopEnd_CMSG", "a923_040004"),
        new("SwordArtsLoopEnd_CMSG00", "a923_040004"),
        new("SwordArtsLoopEnd_CMSG01", "a923_040004"),
        new("SwordArtsLoopEnd_NoMP_CMSG", "a923_040009"),
        new("SwordArtsLoopEnd_NoMP_CMSG00", "a923_040009"),
        new("SwordArtsLoopEnd_NoMP_CMSG01", "a923_040009"),
        new("SwordArtsOneshotComboEnd_CMSG", "a923_040010"),
        new("SwordArtsOneshotComboEnd_CMSG00", "a923_040010"),
        new("SwordArtsOneshotComboEnd_CMSG01", "a923_040010"),
        new("SwordArtsOneshotComboEnd_CMSG_NoMP", "a923_040015"),
        new("SwordArtsOneshotComboEnd_CMSG_NoMP00", "a923_040015"),
        new("SwordArtsOneshotComboEnd_CMSG_NoMP01", "a923_040015"),
        new("Throw40090_CMSG", "a655_040090", "a923_040090")
    ];

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length != 5)
            {
                Console.Error.WriteLine("Usage: EldenNR-GoldenCruxBindingPatchTool <registry.xml> <err-source.hkx> <target-v23.hkx> <output.hkx> <report.json>");
                return 2;
            }
            Patch(args[0], args[1], args[2], args[3], args[4]);
            return 0;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex);
            return 1;
        }
    }

    private static string Sha256File(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    private static string Sha256Text(string text) =>
        Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(text))).ToLowerInvariant();

    private static string RequireFile(string path, string label)
    {
        string full = Path.GetFullPath(path);
        if (!File.Exists(full)) throw new FileNotFoundException(label + " does not exist", full);
        return full;
    }

    private static GraphView Load(HavokTypeRegistry registry, string path, string label)
    {
        string full = RequireFile(path, label);
        HavokBinarySerializer serializer = new(registry);
        IReadOnlyList<IHavokObject> objects = serializer.ReadAllObjects(full).ToList();
        hkbBehaviorGraph graph = objects.OfType<hkbBehaviorGraph>().Single();
        IHavokObject root = (IHavokObject?)objects.OfType<hkRootLevelContainer>().SingleOrDefault() ?? graph;
        hkbBehaviorGraphStringData strings = graph.m_data?.m_stringData
            ?? throw new InvalidDataException(label + " graph has no string data");
        return new GraphView(full, Sha256File(full), objects, root, graph, strings);
    }

    private static CustomManualSelectorGenerator UniqueNode(GraphView graph, string name, string label)
    {
        CustomManualSelectorGenerator[] values = graph.Objects.OfType<CustomManualSelectorGenerator>()
            .Where(value => string.Equals(value.m_name, name, StringComparison.Ordinal)).ToArray();
        if (values.Length != 1)
            throw new InvalidDataException(label + " node '" + name + "' occurrence mismatch: " + values.Length);
        return values[0];
    }

    private static hkbClipGenerator UniqueClip(CustomManualSelectorGenerator node, string animationName, string label)
    {
        hkbClipGenerator[] values = node.m_generators.OfType<hkbClipGenerator>()
            .Where(value => string.Equals(value.m_animationName, animationName, StringComparison.Ordinal)).ToArray();
        if (values.Length != 1)
            throw new InvalidDataException(label + " clip '" + animationName + "' occurrence mismatch: " + values.Length);
        return values[0];
    }

    private static int MapName(IReadOnlyList<string?> sourceNames, IReadOnlyList<string?> targetNames,
        int sourceIndex, string label)
    {
        if (sourceIndex < 0 || sourceIndex >= sourceNames.Count)
            throw new InvalidDataException(label + " source index out of range: " + sourceIndex);
        string name = sourceNames[sourceIndex]
            ?? throw new InvalidDataException(label + " source name is null at " + sourceIndex);
        int[] matches = targetNames.Select((value, index) => new { value, index })
            .Where(value => string.Equals(value.value, name, StringComparison.Ordinal))
            .Select(value => value.index).ToArray();
        if (matches.Length != 1)
            throw new InvalidDataException(label + " target name mapping for '" + name
                + "' must be unique; found " + matches.Length);
        return matches[0];
    }

    private static hkbVariableBindingSet? CloneBindings(
        hkbVariableBindingSet? source,
        GraphView sourceGraph,
        GraphView targetGraph,
        string label)
    {
        if (source is null) return null;
        var result = new hkbVariableBindingSet
        {
            m_indexOfBindingToEnable = source.m_indexOfBindingToEnable
        };
        foreach ((hkbVariableBindingSet.Binding binding, int index) in
            source.m_bindings.Select((value, index) => (value, index)))
        {
            int mapped = binding.m_bindingType switch
            {
                hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE => MapName(
                    sourceGraph.Strings.m_variableNames,
                    targetGraph.Strings.m_variableNames,
                    binding.m_variableIndex,
                    label + "/binding[" + index + "]/variable"),
                hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_CHARACTER_PROPERTY => MapName(
                    sourceGraph.Strings.m_characterPropertyNames,
                    targetGraph.Strings.m_characterPropertyNames,
                    binding.m_variableIndex,
                    label + "/binding[" + index + "]/characterProperty"),
                _ => throw new InvalidDataException(label + "/binding[" + index
                    + "] unsupported binding type " + (int)binding.m_bindingType)
            };
            result.m_bindings.Add(new hkbVariableBindingSet.Binding
            {
                m_memberPath = binding.m_memberPath,
                m_variableIndex = mapped,
                m_bitIndex = binding.m_bitIndex,
                m_bindingType = binding.m_bindingType
            });
        }
        return result;
    }

    private static object BindingSnapshot(hkbVariableBindingSet? value, GraphView graph)
    {
        if (value is null) return new { Present = false };
        return new
        {
            Present = true,
            value.m_indexOfBindingToEnable,
            Bindings = value.m_bindings.Select(binding => new
            {
                binding.m_memberPath,
                VariableName = binding.m_bindingType == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE
                    ? graph.Strings.m_variableNames[binding.m_variableIndex]
                    : graph.Strings.m_characterPropertyNames[binding.m_variableIndex],
                binding.m_bitIndex,
                BindingType = (int)binding.m_bindingType
            }).ToArray()
        };
    }

    private static string BindingFingerprint(hkbVariableBindingSet? value, GraphView graph) =>
        Sha256Text(JsonSerializer.Serialize(BindingSnapshot(value, graph)));

    private static object ClipSnapshot(hkbClipGenerator clip, GraphView graph) => new
    {
        clip.m_name,
        clip.m_animationName,
        AnimationTableValue = clip.m_animationInternalId >= 0
            && clip.m_animationInternalId < graph.Strings.m_animationNames.Count
            ? graph.Strings.m_animationNames[clip.m_animationInternalId] : "<invalid>",
        clip.m_userData,
        clip.m_userPartitionMask,
        CropStartBits = BitConverter.SingleToInt32Bits(clip.m_cropStartAmountLocalTime),
        CropEndBits = BitConverter.SingleToInt32Bits(clip.m_cropEndAmountLocalTime),
        StartTimeBits = BitConverter.SingleToInt32Bits(clip.m_startTime),
        PlaybackBits = BitConverter.SingleToInt32Bits(clip.m_playbackSpeed),
        DurationBits = BitConverter.SingleToInt32Bits(clip.m_enforcedDuration),
        UserTimeBits = BitConverter.SingleToInt32Bits(clip.m_userControlledTimeFraction),
        Mode = (int)clip.m_mode,
        clip.m_flags,
        HasTriggers = clip.m_triggers is not null,
        Binding = BindingSnapshot(clip.m_variableBindingSet, graph)
    };

    private static object CoreSnapshot(CustomManualSelectorGenerator node, GraphView graph) => new
    {
        node.m_name,
        node.m_userData,
        NodeBinding = BindingSnapshot(node.m_variableBindingSet, graph),
        OffsetType = (int)node.m_offsetType,
        node.m_animId,
        AnimeEndEventType = (int)node.m_animeEndEventType,
        node.m_enableScript,
        node.m_enableTae,
        ChangeType = (int)node.m_changeTypeOfSelectedIndexAfterActivate,
        TransitionType = node.m_generatorChangedTransitionEffect?.GetType().FullName,
        node.m_checkAnimEndSlotNo,
        ReplanningAI = (int)node.m_replanningAI,
        RideSync = (int)node.m_rideSync,
        node.m_isBasePoseAnim
    };

    private static string NodeFingerprint(CustomManualSelectorGenerator node, GraphView graph) =>
        Sha256Text(JsonSerializer.Serialize(new
        {
            Core = CoreSnapshot(node, graph),
            Children = node.m_generators.Select(child => child is hkbClipGenerator clip
                ? JsonSerializer.Serialize(ClipSnapshot(clip, graph))
                : (child?.GetType().FullName ?? "<null>") + "|" + (child?.m_name ?? string.Empty)).ToArray()
        }));

    private static Dictionary<string, int> NonTargetNodeMultiset(GraphView graph, HashSet<string> targetNames) =>
        graph.Objects.OfType<CustomManualSelectorGenerator>()
            .Where(node => !targetNames.Contains(node.m_name ?? string.Empty))
            .Select(node => NodeFingerprint(node, graph))
            .GroupBy(value => value, StringComparer.Ordinal)
            .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);

    private static bool SameDictionary<TKey, TValue>(IReadOnlyDictionary<TKey, TValue> a,
        IReadOnlyDictionary<TKey, TValue> b) where TKey : notnull =>
        a.Count == b.Count && a.All(pair => b.TryGetValue(pair.Key, out TValue? value)
            && EqualityComparer<TValue>.Default.Equals(pair.Value, value));

    private static void RequirePrimitiveCoreCompatibility(
        CustomManualSelectorGenerator source,
        CustomManualSelectorGenerator target,
        string label)
    {
        var mismatches = new List<string>();
        if (source.m_offsetType != target.m_offsetType) mismatches.Add(nameof(source.m_offsetType));
        if (source.m_animId != target.m_animId) mismatches.Add(nameof(source.m_animId));
        if (source.m_animeEndEventType != target.m_animeEndEventType) mismatches.Add(nameof(source.m_animeEndEventType));
        if (source.m_enableScript != target.m_enableScript) mismatches.Add(nameof(source.m_enableScript));
        if (source.m_enableTae != target.m_enableTae) mismatches.Add(nameof(source.m_enableTae));
        if (source.m_changeTypeOfSelectedIndexAfterActivate != target.m_changeTypeOfSelectedIndexAfterActivate)
            mismatches.Add(nameof(source.m_changeTypeOfSelectedIndexAfterActivate));
        if (source.m_checkAnimEndSlotNo != target.m_checkAnimEndSlotNo) mismatches.Add(nameof(source.m_checkAnimEndSlotNo));
        if (source.m_replanningAI != target.m_replanningAI) mismatches.Add(nameof(source.m_replanningAI));
        if (source.m_rideSync != target.m_rideSync) mismatches.Add(nameof(source.m_rideSync));
        string? sourceTransition = source.m_generatorChangedTransitionEffect?.GetType().FullName;
        string? targetTransition = target.m_generatorChangedTransitionEffect?.GetType().FullName;
        if (!string.Equals(sourceTransition, targetTransition, StringComparison.Ordinal))
            mismatches.Add(nameof(source.m_generatorChangedTransitionEffect));
        if (mismatches.Count != 0)
            throw new InvalidDataException(label + " primitive core mismatch outside authorized base-pose/binding fields: "
                + JsonSerializer.Serialize(mismatches));
    }

    private static void CopyClipRuntimeFields(hkbClipGenerator source, hkbClipGenerator target)
    {
        if (source.m_triggers is not null)
            throw new InvalidDataException("Source ERR clip has triggers; this patch is intentionally binding-only and refuses an incomplete clone.");
        if (source.m_propertyBag is not null)
            throw new InvalidDataException("Source ERR clip has a property bag; this patch refuses an incomplete clone.");
        target.m_userData = source.m_userData;
        target.m_userPartitionMask = source.m_userPartitionMask;
        target.m_cropStartAmountLocalTime = source.m_cropStartAmountLocalTime;
        target.m_cropEndAmountLocalTime = source.m_cropEndAmountLocalTime;
        target.m_startTime = source.m_startTime;
        target.m_playbackSpeed = source.m_playbackSpeed;
        target.m_enforcedDuration = source.m_enforcedDuration;
        target.m_userControlledTimeFraction = source.m_userControlledTimeFraction;
        target.m_mode = source.m_mode;
        target.m_flags = source.m_flags;
    }

    private static void Patch(string registryPath, string sourcePath, string targetPath,
        string outputPath, string reportPath)
    {
        string registryFull = RequireFile(registryPath, "Registry");
        string sourceFull = RequireFile(sourcePath, "ERR source graph");
        string targetFull = RequireFile(targetPath, "Target v23 graph");
        string outputFull = Path.GetFullPath(outputPath);
        string reportFull = Path.GetFullPath(reportPath);
        if (string.Equals(targetFull, outputFull, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Output must differ from target");
        if (File.Exists(outputFull) || File.Exists(reportFull))
            throw new IOException("Output/report already exists; refusing overwrite");

        HavokTypeRegistry registry = HavokTypeRegistry.Load(registryFull);
        GraphView source = Load(registry, sourceFull, "ERR source graph");
        GraphView target = Load(registry, targetFull, "Target v23 graph");

        string?[] eventNamesBefore = target.Strings.m_eventNames.ToArray();
        string?[] attributeNamesBefore = target.Strings.m_attributeNames.ToArray();
        string?[] variableNamesBefore = target.Strings.m_variableNames.ToArray();
        string?[] characterNamesBefore = target.Strings.m_characterPropertyNames.ToArray();
        string?[] animationNamesBefore = target.Strings.m_animationNames.ToArray();
        HashSet<string> targetNames = Specs.Select(value => value.Name).ToHashSet(StringComparer.Ordinal);
        Dictionary<string, int> nonTargetBefore = NonTargetNodeMultiset(target, targetNames);
        var edits = new List<object>();

        foreach (NodeSpec spec in Specs)
        {
            CustomManualSelectorGenerator sourceNode = UniqueNode(source, spec.Name, "ERR");
            CustomManualSelectorGenerator targetNode = UniqueNode(target, spec.Name, "Target");
            RequirePrimitiveCoreCompatibility(sourceNode, targetNode, spec.Name);
            bool basePoseBefore = targetNode.m_isBasePoseAnim;
            string nodeBindingBefore = BindingFingerprint(targetNode.m_variableBindingSet, target);
            targetNode.m_isBasePoseAnim = sourceNode.m_isBasePoseAnim;
            targetNode.m_variableBindingSet = CloneBindings(sourceNode.m_variableBindingSet, source, target,
                spec.Name + "/node");
            var clipEdits = new List<object>();
            foreach (string animationName in spec.ClipAnimationNames)
            {
                hkbClipGenerator sourceClip = UniqueClip(sourceNode, animationName, "ERR/" + spec.Name);
                hkbClipGenerator targetClip = UniqueClip(targetNode, animationName, "Target/" + spec.Name);
                if (sourceClip.m_variableBindingSet is null)
                    throw new InvalidDataException("ERR authoritative clip has no variable bindings: "
                        + spec.Name + "/" + animationName);
                string before = BindingFingerprint(targetClip.m_variableBindingSet, target);
                CopyClipRuntimeFields(sourceClip, targetClip);
                targetClip.m_variableBindingSet = CloneBindings(sourceClip.m_variableBindingSet, source, target,
                    spec.Name + "/" + animationName);
                string after = BindingFingerprint(targetClip.m_variableBindingSet, target);
                string expected = BindingFingerprint(sourceClip.m_variableBindingSet, source);
                if (!string.Equals(after, expected, StringComparison.Ordinal))
                    throw new InvalidDataException("Mapped binding fingerprint mismatch before serialization: "
                        + spec.Name + "/" + animationName);
                clipEdits.Add(new
                {
                    animationName,
                    BeforeBindingFingerprint = before,
                    ExpectedErrBindingFingerprint = expected,
                    AfterMappedBindingFingerprint = after,
                    BindingCount = targetClip.m_variableBindingSet.m_bindings.Count
                });
            }
            edits.Add(new
            {
                spec.Name,
                BasePoseBefore = basePoseBefore,
                BasePoseErr = sourceNode.m_isBasePoseAnim,
                BasePoseAfter = targetNode.m_isBasePoseAnim,
                NodeBindingBefore = nodeBindingBefore,
                NodeBindingAfter = BindingFingerprint(targetNode.m_variableBindingSet, target),
                Clips = clipEdits
            });
        }

        if (!eventNamesBefore.SequenceEqual(target.Strings.m_eventNames, StringComparer.Ordinal)
            || !attributeNamesBefore.SequenceEqual(target.Strings.m_attributeNames, StringComparer.Ordinal)
            || !variableNamesBefore.SequenceEqual(target.Strings.m_variableNames, StringComparer.Ordinal)
            || !characterNamesBefore.SequenceEqual(target.Strings.m_characterPropertyNames, StringComparer.Ordinal)
            || !animationNamesBefore.SequenceEqual(target.Strings.m_animationNames, StringComparer.Ordinal))
            throw new InvalidDataException("Patch mutated a graph string table before serialization");

        Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
        Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
        string temp = outputFull + ".tmp-" + Guid.NewGuid().ToString("N");
        try
        {
            HavokBinarySerializer serializer = new(registry);
            using (FileStream stream = File.Create(temp)) serializer.Write(target.Root, stream);
            GraphView readback = Load(registry, temp, "Readback");
            if (!eventNamesBefore.SequenceEqual(readback.Strings.m_eventNames, StringComparer.Ordinal)
                || !attributeNamesBefore.SequenceEqual(readback.Strings.m_attributeNames, StringComparer.Ordinal)
                || !variableNamesBefore.SequenceEqual(readback.Strings.m_variableNames, StringComparer.Ordinal)
                || !characterNamesBefore.SequenceEqual(readback.Strings.m_characterPropertyNames, StringComparer.Ordinal)
                || !animationNamesBefore.SequenceEqual(readback.Strings.m_animationNames, StringComparer.Ordinal))
                throw new InvalidDataException("Readback changed a graph string table");

            Dictionary<string, int> nonTargetAfter = NonTargetNodeMultiset(readback, targetNames);
            if (!SameDictionary(nonTargetBefore, nonTargetAfter))
                throw new InvalidDataException("Readback changed non-target CMSG semantics");

            var readbackChecks = new List<object>();
            foreach (NodeSpec spec in Specs)
            {
                CustomManualSelectorGenerator sourceNode = UniqueNode(source, spec.Name, "ERR recheck");
                CustomManualSelectorGenerator resultNode = UniqueNode(readback, spec.Name, "Readback");
                if (resultNode.m_isBasePoseAnim != sourceNode.m_isBasePoseAnim)
                    throw new InvalidDataException("Readback base-pose mismatch: " + spec.Name);
                if (!string.Equals(BindingFingerprint(resultNode.m_variableBindingSet, readback),
                    BindingFingerprint(sourceNode.m_variableBindingSet, source), StringComparison.Ordinal))
                    throw new InvalidDataException("Readback node binding mismatch: " + spec.Name);
                var clips = new List<object>();
                foreach (string animationName in spec.ClipAnimationNames)
                {
                    hkbClipGenerator sourceClip = UniqueClip(sourceNode, animationName, "ERR recheck/" + spec.Name);
                    hkbClipGenerator resultClip = UniqueClip(resultNode, animationName, "Readback/" + spec.Name);
                    string expected = BindingFingerprint(sourceClip.m_variableBindingSet, source);
                    string actual = BindingFingerprint(resultClip.m_variableBindingSet, readback);
                    if (!string.Equals(expected, actual, StringComparison.Ordinal))
                        throw new InvalidDataException("Readback mapped binding mismatch: "
                            + spec.Name + "/" + animationName);
                    clips.Add(new { animationName, Expected = expected, Actual = actual,
                        BindingCount = resultClip.m_variableBindingSet?.m_bindings.Count ?? 0 });
                }
                readbackChecks.Add(new { spec.Name, BasePose = resultNode.m_isBasePoseAnim, Clips = clips });
            }

            string outputSha = Sha256File(temp);
            var report = new
            {
                Schema,
                Registry = new { Path = registryFull, Sha256 = Sha256File(registryFull) },
                ErrSource = new { Path = source.Path, source.Sha256, Objects = source.Objects.Count },
                Target = new { Path = target.Path, target.Sha256, Objects = target.Objects.Count },
                Output = new { Path = outputFull, Sha256 = outputSha, Objects = readback.Objects.Count },
                AuthorizedNodes = Specs.Select(value => value.Name).ToArray(),
                Edits = edits,
                ReadbackChecks = readbackChecks,
                Verification = new
                {
                    ErrAndTargetParsed = true,
                    ExactNamedNodesResolved = true,
                    PrimitiveCoreCompatibilityChecked = true,
                    ErrClipBindingsRequired = true,
                    BindingsMappedByVariableOrCharacterPropertyName = true,
                    SourceClipRuntimeFieldsCopied = true,
                    BasePoseCopiedFromErr = true,
                    AllStringTablesPreserved = true,
                    NonTargetCmsgSemanticMultisetPreserved = true,
                    ReadbackParsed = true,
                    ReadbackBindingsEqualErrByName = true
                },
                StaticStatus = "STATIC_PASS"
            };
            File.WriteAllText(reportFull, JsonSerializer.Serialize(report,
                new JsonSerializerOptions { WriteIndented = true }));
            File.Move(temp, outputFull);
            Console.WriteLine("GoldenCruxBindingPatch|Nodes=" + Specs.Length
                + "|Output=" + outputFull + "|Report=" + reportFull);
        }
        finally
        {
            if (File.Exists(temp)) File.Delete(temp);
        }
    }
}
