using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Security.Cryptography;
using System.Text.Json;

internal static class Program
{
    private sealed record LoadedGraph(
        string Path,
        string Sha256,
        HavokTypeRegistry Registry,
        HavokBinarySerializer Serializer,
        IReadOnlyList<IHavokObject> Objects,
        hkbBehaviorGraph Root,
        hkbBehaviorGraphStringData Strings);

    private sealed record Route(string Cmsg, string AnimationName);

    private static readonly Route[] Routes =
    [
        new("MagicLaunchRight_CMSG", "a446_045000"),
        new("MagicLaunchRight_CMSG_Upper", "a446_045000"),
        new("MagicFireRight_CMSG", "a446_045010"),
        new("MagicFireRight_CMSG_Upper", "a446_045010"),
        new("MagicLaunchLeft_CMSG", "a446_045100"),
        new("MagicLaunchLeft_CMSG_Upper", "a446_045100"),
        new("MagicFireLeft_CMSG", "a446_045110"),
        new("MagicFireLeft_CMSG_Upper", "a446_045110")
    ];

    private static readonly string[] AnimationNames =
    [
        "a446_045000",
        "a446_045010",
        "a446_045100",
        "a446_045110"
    ];

    private static int Usage()
    {
        Console.Error.WriteLine("Usage: EldenNR-HavokMagicClipPatchTool patch-a446 <nr-registry.xml> <er-registry.xml> <target-nr.hkx> <source-err.hkx> <output.hkx> <report.json>");
        return 2;
    }

    private static string Sha256File(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    private static LoadedGraph Load(string registryPath, string graphPath)
    {
        HavokTypeRegistry registry = HavokTypeRegistry.Load(registryPath);
        HavokBinarySerializer serializer = new(registry);
        IReadOnlyList<IHavokObject> objects = serializer.ReadAllObjects(graphPath).ToList();
        hkbBehaviorGraph root = objects.OfType<hkbBehaviorGraph>().Single();
        hkbBehaviorGraphStringData strings = root.m_data?.m_stringData
            ?? throw new InvalidDataException("Graph has no hkbBehaviorGraphStringData.");
        return new LoadedGraph(graphPath, Sha256File(graphPath), registry, serializer, objects, root, strings);
    }

    private static string Resolve(LoadedGraph graph, hkbClipGenerator clip)
    {
        int id = clip.m_animationInternalId;
        if (id >= 0 && id < graph.Strings.m_animationNames.Count)
            return graph.Strings.m_animationNames[id] ?? "<null>";
        return "<invalid:" + id + ">";
    }

    private static object ClipSnapshot(LoadedGraph graph, hkbClipGenerator clip) => new
    {
        clip.m_userData,
        clip.m_name,
        clip.m_animationName,
        clip.m_userPartitionMask,
        clip.m_cropStartAmountLocalTime,
        clip.m_cropEndAmountLocalTime,
        clip.m_startTime,
        clip.m_playbackSpeed,
        clip.m_enforcedDuration,
        clip.m_userControlledTimeFraction,
        Mode = (int)clip.m_mode,
        clip.m_flags,
        clip.m_animationInternalId,
        Resolved = Resolve(graph, clip),
        HasBindings = clip.m_variableBindingSet is not null,
        HasTriggers = clip.m_triggers is not null
    };

    private static string ClipFingerprint(LoadedGraph graph, hkbClipGenerator clip) =>
        JsonSerializer.Serialize(ClipSnapshot(graph, clip));

    private static object ChildSnapshot(LoadedGraph graph, hkbGenerator? child)
    {
        return child switch
        {
            null => new { Type = "<null>", Name = "<null>", Data = "<null>" },
            hkbClipGenerator clip => new { Type = child.GetType().FullName, Name = child.m_name, Data = ClipFingerprint(graph, clip) },
            _ => new { Type = child.GetType().FullName, Name = child.m_name, Data = JsonSerializer.Serialize(new { child.m_userData, child.m_name }) }
        };
    }

    private static string CmsgPrefixFingerprint(LoadedGraph graph, CustomManualSelectorGenerator node) =>
        JsonSerializer.Serialize(new
        {
            node.m_userData,
            node.m_name,
            OffsetType = (int)node.m_offsetType,
            node.m_animId,
            AnimeEndEventType = (int)node.m_animeEndEventType,
            node.m_enableScript,
            node.m_enableTae,
            ChangeType = (int)node.m_changeTypeOfSelectedIndexAfterActivate,
            node.m_checkAnimEndSlotNo,
            ReplanningAI = (int)node.m_replanningAI,
            RideSync = (int)node.m_rideSync,
            node.m_isBasePoseAnim,
            Children = node.m_generators.Select(child => ChildSnapshot(graph, child)).ToArray()
        });

    private static Dictionary<string, int> TypeCounts(IEnumerable<IHavokObject> objects) =>
        objects.GroupBy(value => value.GetType().FullName ?? value.GetType().Name, StringComparer.Ordinal)
            .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);

    private static hkbClipGenerator CloneClip(hkbClipGenerator source, short animationInternalId)
    {
        if (source.m_variableBindingSet is not null)
        {
            hkbVariableBindingSet.Binding[] bindings = source.m_variableBindingSet.m_bindings.ToArray();
            if (source.m_variableBindingSet.m_indexOfBindingToEnable != -1
                || bindings.Length != 1
                || !string.Equals(bindings[0].m_memberPath, "playbackSpeed", StringComparison.Ordinal)
                || bindings[0].m_bitIndex != -1
                || bindings[0].m_bindingType != hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE)
                throw new InvalidDataException($"Source clip {source.m_animationName} has an unsupported variable binding contract.");
        }
        if (source.m_triggers is not null)
            throw new InvalidDataException($"Source clip {source.m_animationName} has triggers; cross-registry cloning is intentionally blocked.");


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
            m_animationInternalId = animationInternalId,
            m_variableBindingSet = null,
            m_triggers = null
        };
    }

    private static string AnimationPath(string animationName) =>
        $"..\\..\\..\\..\\..\\Model\\chr\\c0000\\hkx\\a446\\{animationName}.hkx";

    private static int PatchA446(string[] args)
    {
        if (args.Length != 7) return Usage();
        string nrRegistryPath = Path.GetFullPath(args[1]);
        string erRegistryPath = Path.GetFullPath(args[2]);
        string targetPath = Path.GetFullPath(args[3]);
        string sourcePath = Path.GetFullPath(args[4]);
        string outputPath = Path.GetFullPath(args[5]);
        string reportPath = Path.GetFullPath(args[6]);

        LoadedGraph target = Load(nrRegistryPath, targetPath);
        LoadedGraph source = Load(erRegistryPath, sourcePath);

        string[] animationTableBefore = target.Strings.m_animationNames.ToArray();
        Dictionary<string, int> targetTypesBefore = TypeCounts(target.Objects);
        HashSet<string> targetCmsgNames = Routes.Select(route => route.Cmsg).ToHashSet(StringComparer.Ordinal);
        string[] nonTargetCmsgBefore = target.Objects.OfType<CustomManualSelectorGenerator>()
            .Where(node => node.m_name is null || !targetCmsgNames.Contains(node.m_name))
            .Select(node => CmsgPrefixFingerprint(target, node))
            .Order(StringComparer.Ordinal)
            .ToArray();
        string[] targetClipFingerprintsBefore = target.Objects.OfType<hkbClipGenerator>()
            .Select(clip => ClipFingerprint(target, clip)).Order(StringComparer.Ordinal).ToArray();

        if (target.Objects.OfType<hkbClipGenerator>().Any(clip => (clip.m_animationName ?? string.Empty).StartsWith("a446_", StringComparison.OrdinalIgnoreCase)))
            throw new InvalidDataException("Target already contains a446 clip generators.");
        if (target.Strings.m_animationNames.Any(value => (value ?? string.Empty).Contains("\\a446\\", StringComparison.OrdinalIgnoreCase)))
            throw new InvalidDataException("Target animation table already contains a446 paths.");

        Dictionary<string, hkbClipGenerator> sourceClips = new(StringComparer.Ordinal);
        foreach (string animationName in AnimationNames)
        {
            hkbClipGenerator[] matches = source.Objects.OfType<hkbClipGenerator>()
                .Where(clip => string.Equals(clip.m_animationName, animationName, StringComparison.Ordinal))
                .ToArray();
            if (matches.Length != 1)
                throw new InvalidDataException($"Source must contain exactly one clip for {animationName}; found {matches.Length}.");
            sourceClips.Add(animationName, matches[0]);
        }

        Dictionary<string, CustomManualSelectorGenerator> targetNodes = new(StringComparer.Ordinal);
        foreach (Route route in Routes)
        {
            CustomManualSelectorGenerator[] nodes = target.Objects.OfType<CustomManualSelectorGenerator>()
                .Where(node => string.Equals(node.m_name, route.Cmsg, StringComparison.Ordinal))
                .ToArray();
            if (nodes.Length != 1)
                throw new InvalidDataException($"Target must contain exactly one {route.Cmsg}; found {nodes.Length}.");
            targetNodes[route.Cmsg] = nodes[0];
        }

        Dictionary<string, string> targetCmsgBefore = targetNodes.ToDictionary(
            pair => pair.Key,
            pair => CmsgPrefixFingerprint(target, pair.Value),
            StringComparer.Ordinal);

        Dictionary<string, hkbClipGenerator> clones = new(StringComparer.Ordinal);
        var appendedAnimationNames = new List<object>();
        foreach (string animationName in AnimationNames)
        {
            string path = AnimationPath(animationName);
            if (target.Strings.m_animationNames.Contains(path, StringComparer.Ordinal))
                throw new InvalidDataException($"Target animation table already contains {path}.");
            if (target.Strings.m_animationNames.Count >= short.MaxValue)
                throw new InvalidDataException("Animation string table exceeds Int16 clip index capacity.");
            short newIndex = checked((short)target.Strings.m_animationNames.Count);
            target.Strings.m_animationNames.Add(path);
            hkbClipGenerator clone = CloneClip(sourceClips[animationName], newIndex);
            clones.Add(animationName, clone);
            appendedAnimationNames.Add(new { AnimationName = animationName, Path = path, InternalId = newIndex, Source = ClipSnapshot(source, sourceClips[animationName]), Clone = ClipSnapshot(target, clone) });
        }

        var cmsgAppends = new List<object>();
        foreach (Route route in Routes)
        {
            CustomManualSelectorGenerator node = targetNodes[route.Cmsg];
            int beforeCount = node.m_generators.Count;
            node.m_generators.Add(clones[route.AnimationName]);
            cmsgAppends.Add(new { route.Cmsg, route.AnimationName, BeforeCount = beforeCount, AfterCount = node.m_generators.Count, InsertIndex = beforeCount });
        }

        Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
        string temp = outputPath + ".tmp-" + Guid.NewGuid().ToString("N");
        using (FileStream stream = File.Create(temp))
            target.Serializer.Write(target.Root, stream);

        LoadedGraph readback = Load(nrRegistryPath, temp);
        Dictionary<string, int> readbackTypes = TypeCounts(readback.Objects);
        Dictionary<string, int> expectedTypes = new(targetTypesBefore, StringComparer.Ordinal);
        string rootContainerType = typeof(hkRootLevelContainer).FullName!;
        string namedVariantType = typeof(hkRootLevelContainer.NamedVariant).FullName!;
        foreach (string wrapperType in new[] { rootContainerType, namedVariantType })
        {
            int next = expectedTypes.GetValueOrDefault(wrapperType) - 1;
            if (next <= 0) expectedTypes.Remove(wrapperType);
            else expectedTypes[wrapperType] = next;
        }
        string clipType = typeof(hkbClipGenerator).FullName!;
        expectedTypes[clipType] = expectedTypes.GetValueOrDefault(clipType) + AnimationNames.Length;
        if (!expectedTypes.OrderBy(pair => pair.Key).SequenceEqual(readbackTypes.OrderBy(pair => pair.Key)))
            throw new InvalidDataException("Readback object-type counts are not target + exactly four hkbClipGenerator objects.");

        if (readback.Strings.m_animationNames.Count != animationTableBefore.Length + AnimationNames.Length)
            throw new InvalidDataException("Readback animation string table count mismatch.");
        if (!readback.Strings.m_animationNames.Take(animationTableBefore.Length).SequenceEqual(animationTableBefore, StringComparer.Ordinal))
            throw new InvalidDataException("Readback changed the pre-existing animation string table prefix.");
        string[] expectedTail = AnimationNames.Select(AnimationPath).ToArray();
        if (!readback.Strings.m_animationNames.Skip(animationTableBefore.Length).SequenceEqual(expectedTail, StringComparer.Ordinal))
            throw new InvalidDataException("Readback animation string table tail mismatch.");

        string[] nonTargetCmsgReadback = readback.Objects.OfType<CustomManualSelectorGenerator>()
            .Where(node => node.m_name is null || !targetCmsgNames.Contains(node.m_name))
            .Select(node => CmsgPrefixFingerprint(readback, node))
            .Order(StringComparer.Ordinal)
            .ToArray();
        if (!nonTargetCmsgReadback.SequenceEqual(nonTargetCmsgBefore, StringComparer.Ordinal))
            throw new InvalidDataException("Readback changed the non-target CMSG fingerprint multiset.");

        foreach (KeyValuePair<string, string> pair in targetCmsgBefore)
        {
            CustomManualSelectorGenerator[] matches = readback.Objects.OfType<CustomManualSelectorGenerator>()
                .Where(node => string.Equals(node.m_name, pair.Key, StringComparison.Ordinal)).ToArray();
            if (matches.Length != 1)
                throw new InvalidDataException($"Readback target CMSG occurrence mismatch for {pair.Key}.");
            CustomManualSelectorGenerator node = matches[0];
            Route route = Routes.Single(item => item.Cmsg == pair.Key);

            CustomManualSelectorGenerator beforeNode = targetNodes[pair.Key];
            int expectedCount = beforeNode.m_generators.Count;
            if (node.m_generators.Count != expectedCount)
                throw new InvalidDataException($"Readback child count mismatch for {pair.Key}.");
            string beforeJson = pair.Value;
            using JsonDocument beforeDocument = JsonDocument.Parse(beforeJson);
            JsonElement beforeChildren = beforeDocument.RootElement.GetProperty("Children");
            string[] beforeChildJson = beforeChildren.EnumerateArray().Select(element => element.GetRawText()).ToArray();
            string[] readbackPrefix = node.m_generators.Take(beforeChildJson.Length).Select(child => JsonSerializer.Serialize(ChildSnapshot(readback, child))).ToArray();
            if (!readbackPrefix.SequenceEqual(beforeChildJson, StringComparer.Ordinal))
                throw new InvalidDataException($"Readback changed the existing child prefix of {pair.Key}.");
            if (node.m_generators[^1] is not hkbClipGenerator clip
                || !string.Equals(clip.m_animationName, route.AnimationName, StringComparison.Ordinal)
                || !string.Equals(Resolve(readback, clip), AnimationPath(route.AnimationName), StringComparison.Ordinal))
                throw new InvalidDataException($"Readback appended clip mismatch for {pair.Key}.");
        }

        string[] expectedClipFingerprints = targetClipFingerprintsBefore
            .Concat(AnimationNames.Select(name => ClipFingerprint(target, clones[name])))
            .Order(StringComparer.Ordinal).ToArray();
        string[] readbackClipFingerprints = readback.Objects.OfType<hkbClipGenerator>()
            .Select(clip => ClipFingerprint(readback, clip)).Order(StringComparer.Ordinal).ToArray();
        if (!expectedClipFingerprints.SequenceEqual(readbackClipFingerprints, StringComparer.Ordinal))
            throw new InvalidDataException("Readback clip fingerprint multiset mismatch.");

        File.Move(temp, outputPath, true);
        var report = new
        {
            Schema = "EldenNR.HavokMagicClipPatchTool.A446.v1",
            Registries = new
            {
                Target = new { Path = nrRegistryPath, Sha256 = Sha256File(nrRegistryPath) },
                Source = new { Path = erRegistryPath, Sha256 = Sha256File(erRegistryPath) }
            },
            Target = new { Path = targetPath, Sha256 = target.Sha256, Objects = targetTypesBefore.Values.Sum(), AnimationNames = animationTableBefore.Length },
            Source = new { Path = sourcePath, Sha256 = source.Sha256, Objects = source.Objects.Count },
            Output = new { Path = outputPath, Sha256 = Sha256File(outputPath), Objects = readback.Objects.Count, AnimationNames = readback.Strings.m_animationNames.Count },
            AppendedAnimationNames = appendedAnimationNames,
            CmsgAppends = cmsgAppends,
            Verification = new
            {
                SourceClipsUnique = true,
                SourcePlaybackSpeedBindingValidatedAndDropped = true,
                SourceClipsHaveNoTriggers = true,
                TargetHadNoA446Provider = true,
                ExistingAnimationTablePrefixPreserved = true,
                ExactlyFourAnimationPathsAppended = true,
                ExactlyFourClipObjectsAdded = true,
                EightCmsgListsAppended = true,
                ExistingCmsgChildrenPreserved = true,
                NonTargetCmsgPreserved = true,
                ReadbackParsed = true,
                SerializerRootWrappersNormalized = true
            },
            StaticStatus = "STATIC_PASS"
        };
        Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"PatchA446|Clips=4|CMSG=8|Output={outputPath}|SHA256={report.Output.Sha256}|Report={reportPath}");
        return 0;
    }

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length == 0) return Usage();
            return args[0].ToLowerInvariant() switch
            {
                "patch-a446" => PatchA446(args),
                _ => Usage()
            };
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex);
            return 1;
        }
    }
}

