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

    private sealed record Route(string Cmsg, string SourceAnimationName, string TargetAnimationName);

    private static readonly (string Cmsg, string Suffix)[] RouteMap =
    [
        ("MagicLaunchRight_CMSG", "045000"),
        ("MagicLaunchRight_CMSG_Upper", "045000"),
        ("MagicFireRight_CMSG", "045010"),
        ("MagicFireRight_CMSG_Upper", "045010"),
        ("MagicLaunchLeft_CMSG", "045100"),
        ("MagicLaunchLeft_CMSG_Upper", "045100"),
        ("MagicFireLeft_CMSG", "045110"),
        ("MagicFireLeft_CMSG_Upper", "045110")
    ];

    private static readonly string[] CoreSuffixes = ["045000", "045010", "045100", "045110"];

    private static int Usage()
    {
        Console.Error.WriteLine("Usage:");
        Console.Error.WriteLine("  EldenNR-ERR-CastVisual-Port audit-source <source-registry.xml> <source.hkx> <source-action> <report.json>");
        Console.Error.WriteLine("  EldenNR-ERR-CastVisual-Port port-route <nr-registry.xml> <source-registry.xml> <target-nr.hkx> <source.hkx> <source-action> <target-action> <output.hkx> <report.json> [selector-index]");
        Console.Error.WriteLine("  EldenNR-ERR-CastVisual-Port audit-fxr <input.fxr> <report.json>");
        Console.Error.WriteLine("  EldenNR-ERR-CastVisual-Port clone-fxr <input.fxr> <config.json> <output.fxr> <report.json>");
        Console.Error.WriteLine("  EldenNR-ERR-CastVisual-Port edit-fxr <input.fxr> <config.json> <output.fxr> <report.json>");
        Console.Error.WriteLine("Actions accept 402 or a402. Magic.refType is the audited common CMSG insertion index, not an action-number formula.");
        return 2;
    }

    private static int ParseAction(string value, string role)
    {
        string text = value.Trim();
        if (text.StartsWith('a') || text.StartsWith('A')) text = text[1..];
        if (!int.TryParse(text, out int action) || action < 400 || action > 999)
            throw new ArgumentException($"{role} action must be in the player-magic range a400..a999; got {value}.");
        return action;
    }

    private static string Prefix(int action) => $"a{action:D3}";
    private static string AnimationName(int action, string suffix) => $"{Prefix(action)}_{suffix}";
    private static string AnimationPath(int action, string animationName) =>
        $"..\\..\\..\\..\\..\\Model\\chr\\c0000\\hkx\\{Prefix(action)}\\{animationName}.hkx";

    private static Route[] BuildRoutes(int sourceAction, int targetAction) =>
        RouteMap.Select(item => new Route(
            item.Cmsg,
            AnimationName(sourceAction, item.Suffix),
            AnimationName(targetAction, item.Suffix))).ToArray();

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

    private static object? BindingSnapshot(hkbClipGenerator clip) => clip.m_variableBindingSet is null ? null : new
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

    private static object? TriggerSnapshot(hkbClipGenerator clip) => clip.m_triggers is null ? null : new
    {
        Triggers = clip.m_triggers.m_triggers.Select(trigger => new
        {
            trigger.m_localTime,
            trigger.m_relativeToEndOfClip,
            trigger.m_acyclic,
            trigger.m_isAnnotation,
            trigger.m_event.m_id,
            trigger.m_event.m_payload
        }).ToArray()
    };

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
        VariableBindings = BindingSnapshot(clip),
        Triggers = TriggerSnapshot(clip)
    };

    private static string ClipFingerprint(LoadedGraph graph, hkbClipGenerator clip) =>
        JsonSerializer.Serialize(ClipSnapshot(graph, clip));

    private static object ChildSnapshot(LoadedGraph graph, hkbGenerator? child) => child switch
    {
        null => new { Type = "<null>", Name = "<null>", Data = "<null>" },
        hkbClipGenerator clip => new { Type = child.GetType().FullName ?? child.GetType().Name, Name = child.m_name ?? string.Empty, Data = ClipFingerprint(graph, clip) },
        _ => new { Type = child.GetType().FullName ?? child.GetType().Name, Name = child.m_name ?? string.Empty, Data = JsonSerializer.Serialize(new { child.m_userData, child.m_name }) }
    };

    private static string CmsgFingerprint(LoadedGraph graph, CustomManualSelectorGenerator node) =>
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

    private static void ValidatePortableBinding(hkbClipGenerator source)
    {
        if (source.m_variableBindingSet is null) return;
        hkbVariableBindingSet.Binding[] bindings = source.m_variableBindingSet.m_bindings.ToArray();
        if (source.m_variableBindingSet.m_indexOfBindingToEnable != -1
            || bindings.Length != 1
            || !string.Equals(bindings[0].m_memberPath, "playbackSpeed", StringComparison.Ordinal)
            || bindings[0].m_bitIndex != -1
            || bindings[0].m_bindingType != hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE)
            throw new InvalidDataException($"Source clip {source.m_animationName} has an unsupported variable-binding contract.");
        if (source.m_triggers is not null)
            throw new InvalidDataException($"Source clip {source.m_animationName} has triggers; automatic cross-registry cloning is blocked.");
    }

    private static hkbClipGenerator CloneClip(hkbClipGenerator source, string sourcePrefix, string targetPrefix, string targetAnimationName, short animationInternalId)
    {
        ValidatePortableBinding(source);
        string sourceName = source.m_name ?? source.m_animationName ?? string.Empty;
        string targetName = sourceName.Replace(sourcePrefix, targetPrefix, StringComparison.Ordinal);
        if (string.Equals(targetName, sourceName, StringComparison.Ordinal))
            targetName = targetAnimationName + "_hkx_AutoSet_ERRPort";

        return new hkbClipGenerator
        {
            m_userData = source.m_userData,
            m_name = targetName,
            m_animationName = targetAnimationName,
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

    private static Dictionary<string, hkbClipGenerator> GetUniqueCoreClips(LoadedGraph source, int sourceAction)
    {
        string prefix = Prefix(sourceAction);
        Dictionary<string, hkbClipGenerator> result = new(StringComparer.Ordinal);
        foreach (string suffix in CoreSuffixes)
        {
            string animationName = AnimationName(sourceAction, suffix);
            hkbClipGenerator[] matches = source.Objects.OfType<hkbClipGenerator>()
                .Where(clip => string.Equals(clip.m_animationName, animationName, StringComparison.Ordinal))
                .ToArray();
            if (matches.Length != 1)
                throw new InvalidDataException($"Source must contain exactly one clip for {animationName}; found {matches.Length}.");
            ValidatePortableBinding(matches[0]);
            result.Add(animationName, matches[0]);
        }

        foreach (Route route in BuildRoutes(sourceAction, sourceAction))
        {
            CustomManualSelectorGenerator[] nodes = source.Objects.OfType<CustomManualSelectorGenerator>()
                .Where(node => string.Equals(node.m_name, route.Cmsg, StringComparison.Ordinal)).ToArray();
            if (nodes.Length != 1)
                throw new InvalidDataException($"Source must contain exactly one {route.Cmsg}; found {nodes.Length}.");
            int membership = nodes[0].m_generators.OfType<hkbClipGenerator>()
                .Count(clip => string.Equals(clip.m_animationName, route.SourceAnimationName, StringComparison.Ordinal));
            if (membership != 1)
                throw new InvalidDataException($"Source {route.Cmsg} must contain exactly one {route.SourceAnimationName}; found {membership}.");
        }
        return result;
    }

    private static int AuditSource(string[] args)
    {
        if (args.Length != 5) return Usage();
        string registryPath = Path.GetFullPath(args[1]);
        string sourcePath = Path.GetFullPath(args[2]);
        int sourceAction = ParseAction(args[3], "source");
        string reportPath = Path.GetFullPath(args[4]);

        LoadedGraph source = Load(registryPath, sourcePath);
        Dictionary<string, hkbClipGenerator> core = GetUniqueCoreClips(source, sourceAction);
        string prefix = Prefix(sourceAction) + "_";
        object[] allRouteClips = source.Objects.OfType<hkbClipGenerator>()
            .Where(clip => (clip.m_animationName ?? string.Empty).StartsWith(prefix, StringComparison.Ordinal))
            .OrderBy(clip => clip.m_animationName, StringComparer.Ordinal)
            .Select(clip => ClipSnapshot(source, clip)).ToArray();

        var report = new
        {
            Schema = "EldenNR.ERRCastVisualPort.SourceAudit.v1",
            Registry = new { Path = registryPath, Sha256 = Sha256File(registryPath) },
            Source = new { Path = sourcePath, Sha256 = source.Sha256, Objects = source.Objects.Count, AnimationNames = source.Strings.m_animationNames.Count },
            SourceAction = Prefix(sourceAction),
            SuggestedRefType = sourceAction - 400,
            CoreCastClips = CoreSuffixes.Select(suffix => ClipSnapshot(source, core[AnimationName(sourceAction, suffix)])).ToArray(),
            AllRouteClips = allRouteClips,
            RoleBoundary = new
            {
                ImportedByPortRoute = CoreSuffixes,
                ExcludedByDefault = allRouteClips.Length - CoreSuffixes.Length,
                ExcludesCancelSecondFireThirdFireAndBodyRoutes = true
            },
            Verification = new
            {
                FourCoreClipsUnique = true,
                LeftRightLaunchAndFirePresent = true,
                EightSourceCmsgMembershipsProven = true,
                PortablePlaybackSpeedBindingOnly = true,
                NoCoreClipTriggers = true
            },
            StaticStatus = "STATIC_PASS"
        };
        Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"AuditSource|Action={Prefix(sourceAction)}|Core=4|AllRouteClips={allRouteClips.Length}|Report={reportPath}");
        return 0;
    }

    private static int PortRoute(string[] args)
    {
        if (args.Length is not (9 or 10)) return Usage();
        string nrRegistryPath = Path.GetFullPath(args[1]);
        string sourceRegistryPath = Path.GetFullPath(args[2]);
        string targetPath = Path.GetFullPath(args[3]);
        string sourcePath = Path.GetFullPath(args[4]);
        int sourceAction = ParseAction(args[5], "source");
        int targetAction = ParseAction(args[6], "target");
        string outputPath = Path.GetFullPath(args[7]);
        string reportPath = Path.GetFullPath(args[8]);
        int? requestedSelectorIndex = null;
        if (args.Length == 10)
        {
            if (!int.TryParse(args[9], out int parsedSelector) || parsedSelector < 0)
                throw new ArgumentException($"selector-index must be a nonnegative integer; got {args[9]}.");
            requestedSelectorIndex = parsedSelector;
        }
        if (sourceAction == targetAction)
            throw new ArgumentException("Source and target actions must differ for a private route port.");
        if (File.Exists(outputPath))
            throw new IOException($"Output already exists: {outputPath}");

        LoadedGraph target = Load(nrRegistryPath, targetPath);
        LoadedGraph source = Load(sourceRegistryPath, sourcePath);
        Route[] routes = BuildRoutes(sourceAction, targetAction);
        string sourcePrefix = Prefix(sourceAction);
        string targetPrefix = Prefix(targetAction);
        string[] targetAnimationNames = CoreSuffixes.Select(suffix => AnimationName(targetAction, suffix)).ToArray();
        Dictionary<string, hkbClipGenerator> sourceClips = GetUniqueCoreClips(source, sourceAction);

        string[] animationTableBefore = target.Strings.m_animationNames.Select(value => value ?? string.Empty).ToArray();
        Dictionary<string, int> targetTypesBefore = TypeCounts(target.Objects);
        HashSet<string> targetCmsgNames = routes.Select(route => route.Cmsg).ToHashSet(StringComparer.Ordinal);
        string[] nonTargetCmsgBefore = target.Objects.OfType<CustomManualSelectorGenerator>()
            .Where(node => node.m_name is null || !targetCmsgNames.Contains(node.m_name))
            .Select(node => CmsgFingerprint(target, node)).Order(StringComparer.Ordinal).ToArray();
        string[] targetClipFingerprintsBefore = target.Objects.OfType<hkbClipGenerator>()
            .Select(clip => ClipFingerprint(target, clip)).Order(StringComparer.Ordinal).ToArray();

        if (target.Objects.OfType<hkbClipGenerator>().Any(clip => (clip.m_animationName ?? string.Empty).StartsWith(targetPrefix + "_", StringComparison.OrdinalIgnoreCase)))
            throw new InvalidDataException($"Target already contains {targetPrefix} clip generators.");
        if (target.Strings.m_animationNames.Any(value => (value ?? string.Empty).Contains("\\" + targetPrefix + "\\", StringComparison.OrdinalIgnoreCase)))
            throw new InvalidDataException($"Target animation table already contains {targetPrefix} paths.");

        Dictionary<string, CustomManualSelectorGenerator> targetNodes = new(StringComparer.Ordinal);
        Dictionary<string, int> targetCountsBefore = new(StringComparer.Ordinal);
        Dictionary<string, string> targetCmsgBefore = new(StringComparer.Ordinal);
        foreach (Route route in routes)
        {
            CustomManualSelectorGenerator[] nodes = target.Objects.OfType<CustomManualSelectorGenerator>()
                .Where(node => string.Equals(node.m_name, route.Cmsg, StringComparison.Ordinal)).ToArray();
            if (nodes.Length != 1)
                throw new InvalidDataException($"Target must contain exactly one {route.Cmsg}; found {nodes.Length}.");
            targetNodes.Add(route.Cmsg, nodes[0]);
            targetCountsBefore.Add(route.Cmsg, nodes[0].m_generators.Count);
            targetCmsgBefore.Add(route.Cmsg, CmsgFingerprint(target, nodes[0]));
        }
        string selectorMode;
        int selectedMagicRefType;
        if (requestedSelectorIndex.HasValue)
        {
            selectedMagicRefType = requestedSelectorIndex.Value;
            string[] tooShort = targetCountsBefore
                .Where(pair => pair.Value <= selectedMagicRefType)
                .Select(pair => $"{pair.Key}:{pair.Value}")
                .Order(StringComparer.Ordinal)
                .ToArray();
            if (tooShort.Length != 0)
                throw new InvalidDataException($"Requested selector index {selectedMagicRefType} is outside one or more target CMSG lists: {string.Join(',', tooShort)}.");
            selectorMode = "ReplaceExistingSelectorSlot";
        }
        else
        {
            int[] insertionIndices = targetCountsBefore.Values.Distinct().Order().ToArray();
            if (insertionIndices.Length != 1)
                throw new InvalidDataException($"Target launch/fire CMSG child counts differ ({string.Join(',', insertionIndices)}); pass an audited unused selector-index instead of appending inconsistent slots.");
            selectedMagicRefType = insertionIndices[0];
            selectorMode = "AppendCommonTail";
        }

        Dictionary<string, hkbClipGenerator> clones = new(StringComparer.Ordinal);
        var appendedAnimationNames = new List<object>();
        foreach (string suffix in CoreSuffixes)
        {
            string sourceName = AnimationName(sourceAction, suffix);
            string targetName = AnimationName(targetAction, suffix);
            string path = AnimationPath(targetAction, targetName);
            if (target.Strings.m_animationNames.Contains(path, StringComparer.Ordinal))
                throw new InvalidDataException($"Target animation table already contains {path}.");
            if (target.Strings.m_animationNames.Count >= short.MaxValue)
                throw new InvalidDataException("Animation string table exceeds Int16 clip index capacity.");
            short newIndex = checked((short)target.Strings.m_animationNames.Count);
            target.Strings.m_animationNames.Add(path);
            hkbClipGenerator clone = CloneClip(sourceClips[sourceName], sourcePrefix, targetPrefix, targetName, newIndex);
            clones.Add(targetName, clone);
            appendedAnimationNames.Add(new
            {
                SourceAnimationName = sourceName,
                TargetAnimationName = targetName,
                Path = path,
                InternalId = newIndex,
                Source = ClipSnapshot(source, sourceClips[sourceName]),
                Clone = ClipSnapshot(target, clone)
            });
        }

        var cmsgChanges = new List<object>();
        var replacedChildren = new Dictionary<string, hkbGenerator?>(StringComparer.Ordinal);
        foreach (Route route in routes)
        {
            CustomManualSelectorGenerator node = targetNodes[route.Cmsg];
            int beforeCount = node.m_generators.Count;
            if (selectorMode == "AppendCommonTail")
            {
                node.m_generators.Add(clones[route.TargetAnimationName]);
                cmsgChanges.Add(new
                {
                    Kind = "AppendCommonTail",
                    route.Cmsg,
                    route.SourceAnimationName,
                    route.TargetAnimationName,
                    BeforeCount = beforeCount,
                    AfterCount = node.m_generators.Count,
                    SelectorIndex = selectedMagicRefType,
                    BeforeChild = (object?)null
                });
            }
            else
            {
                hkbGenerator? beforeChild = node.m_generators[selectedMagicRefType];
                replacedChildren.Add(route.Cmsg, beforeChild);
                node.m_generators[selectedMagicRefType] = clones[route.TargetAnimationName];
                cmsgChanges.Add(new
                {
                    Kind = "ReplaceExistingSelectorSlot",
                    route.Cmsg,
                    route.SourceAnimationName,
                    route.TargetAnimationName,
                    BeforeCount = beforeCount,
                    AfterCount = node.m_generators.Count,
                    SelectorIndex = selectedMagicRefType,
                    BeforeChild = ChildSnapshot(target, beforeChild)
                });
            }
        }

        Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
        string temp = outputPath + ".tmp-" + Guid.NewGuid().ToString("N");
        using (FileStream stream = File.Create(temp)) target.Serializer.Write(target.Root, stream);
        LoadedGraph readback = Load(nrRegistryPath, temp);

        Dictionary<string, int> readbackTypes = TypeCounts(readback.Objects);
        Dictionary<string, int> normalizedTargetTypes = new(targetTypesBefore, StringComparer.Ordinal);
        foreach (string wrapperType in new[] { typeof(hkRootLevelContainer).FullName!, typeof(hkRootLevelContainer.NamedVariant).FullName! })
        {
            int next = normalizedTargetTypes.GetValueOrDefault(wrapperType) - 1;
            if (next <= 0) normalizedTargetTypes.Remove(wrapperType); else normalizedTargetTypes[wrapperType] = next;
        }
        string clipType = typeof(hkbClipGenerator).FullName!;
        string[] nonClipTypeNames = normalizedTargetTypes.Keys
            .Union(readbackTypes.Keys, StringComparer.Ordinal)
            .Where(name => !string.Equals(name, clipType, StringComparison.Ordinal))
            .Order(StringComparer.Ordinal)
            .ToArray();
        string[] changedNonClipTypes = nonClipTypeNames
            .Where(name => normalizedTargetTypes.GetValueOrDefault(name) != readbackTypes.GetValueOrDefault(name))
            .ToArray();
        if (changedNonClipTypes.Length != 0)
            throw new InvalidDataException($"Readback changed non-clip object-type counts: {string.Join(',', changedNonClipTypes)}.");
        int clipObjectDelta = readbackTypes.GetValueOrDefault(clipType) - normalizedTargetTypes.GetValueOrDefault(clipType);
        if (selectorMode == "AppendCommonTail" && clipObjectDelta != CoreSuffixes.Length)
            throw new InvalidDataException($"Append mode expected exactly four added clip objects; delta={clipObjectDelta}.");
        if (selectorMode == "ReplaceExistingSelectorSlot" && (clipObjectDelta < 0 || clipObjectDelta > CoreSuffixes.Length))
            throw new InvalidDataException($"Replacement mode clip-object delta must be 0..4; delta={clipObjectDelta}.");

        if (readback.Strings.m_animationNames.Count != animationTableBefore.Length + CoreSuffixes.Length)
            throw new InvalidDataException("Readback animation string-table count mismatch.");
        if (!readback.Strings.m_animationNames.Take(animationTableBefore.Length).SequenceEqual(animationTableBefore, StringComparer.Ordinal))
            throw new InvalidDataException("Readback changed the pre-existing animation string-table prefix.");
        string[] expectedTail = targetAnimationNames.Select(name => AnimationPath(targetAction, name)).ToArray();
        if (!readback.Strings.m_animationNames.Skip(animationTableBefore.Length).SequenceEqual(expectedTail, StringComparer.Ordinal))
            throw new InvalidDataException("Readback animation string-table tail mismatch.");

        string[] nonTargetCmsgReadback = readback.Objects.OfType<CustomManualSelectorGenerator>()
            .Where(node => node.m_name is null || !targetCmsgNames.Contains(node.m_name))
            .Select(node => CmsgFingerprint(readback, node)).Order(StringComparer.Ordinal).ToArray();
        if (!nonTargetCmsgReadback.SequenceEqual(nonTargetCmsgBefore, StringComparer.Ordinal))
            throw new InvalidDataException("Readback changed the non-target CMSG fingerprint multiset.");

        foreach (Route route in routes)
        {
            CustomManualSelectorGenerator[] matches = readback.Objects.OfType<CustomManualSelectorGenerator>()
                .Where(node => string.Equals(node.m_name, route.Cmsg, StringComparison.Ordinal)).ToArray();
            if (matches.Length != 1)
                throw new InvalidDataException($"Readback target CMSG occurrence mismatch for {route.Cmsg}.");
            CustomManualSelectorGenerator node = matches[0];
            int beforeCount = targetCountsBefore[route.Cmsg];
            int expectedCount = selectorMode == "AppendCommonTail" ? beforeCount + 1 : beforeCount;
            if (node.m_generators.Count != expectedCount)
                throw new InvalidDataException($"Readback child count mismatch for {route.Cmsg}: {node.m_generators.Count}/{expectedCount}.");
            using JsonDocument beforeDocument = JsonDocument.Parse(targetCmsgBefore[route.Cmsg]);
            string[] beforeChildJson = beforeDocument.RootElement.GetProperty("Children").EnumerateArray().Select(element => element.GetRawText()).ToArray();
            string[] readbackChildren = node.m_generators.Select(child => JsonSerializer.Serialize(ChildSnapshot(readback, child))).ToArray();
            if (selectorMode == "AppendCommonTail")
            {
                if (!readbackChildren.Take(beforeCount).SequenceEqual(beforeChildJson, StringComparer.Ordinal))
                    throw new InvalidDataException($"Readback changed the existing child prefix of {route.Cmsg}.");
            }
            else
            {
                for (int index = 0; index < beforeCount; index++)
                {
                    if (index == selectedMagicRefType) continue;
                    if (!string.Equals(readbackChildren[index], beforeChildJson[index], StringComparison.Ordinal))
                        throw new InvalidDataException($"Readback changed undeclared child {index} of {route.Cmsg}.");
                }
            }
            int selectedIndex = selectorMode == "AppendCommonTail" ? node.m_generators.Count - 1 : selectedMagicRefType;
            if (node.m_generators[selectedIndex] is not hkbClipGenerator clip
                || !string.Equals(clip.m_animationName, route.TargetAnimationName, StringComparison.Ordinal)
                || !string.Equals(Resolve(readback, clip), AnimationPath(targetAction, route.TargetAnimationName), StringComparison.Ordinal))
                throw new InvalidDataException($"Readback selected clip mismatch for {route.Cmsg} at index {selectedIndex}.");
        }

        string[] cloneClipFingerprints = targetAnimationNames
            .Select(name => ClipFingerprint(target, clones[name]))
            .Order(StringComparer.Ordinal)
            .ToArray();
        string[] readbackClipFingerprints = readback.Objects.OfType<hkbClipGenerator>()
            .Select(clip => ClipFingerprint(readback, clip)).Order(StringComparer.Ordinal).ToArray();
        if (selectorMode == "AppendCommonTail")
        {
            string[] expectedClipFingerprints = targetClipFingerprintsBefore
                .Concat(cloneClipFingerprints)
                .Order(StringComparer.Ordinal)
                .ToArray();
            if (!expectedClipFingerprints.SequenceEqual(readbackClipFingerprints, StringComparer.Ordinal))
                throw new InvalidDataException("Readback clip fingerprint multiset mismatch in append mode.");
        }
        else
        {
            Dictionary<string, int> beforeCounts = targetClipFingerprintsBefore
                .GroupBy(value => value, StringComparer.Ordinal)
                .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);
            Dictionary<string, int> cloneCounts = cloneClipFingerprints
                .GroupBy(value => value, StringComparer.Ordinal)
                .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);
            var replacedUniqueClips = new List<hkbClipGenerator>();
            foreach (hkbClipGenerator clip in replacedChildren.Values.OfType<hkbClipGenerator>())
            {
                if (!replacedUniqueClips.Any(existing => ReferenceEquals(existing, clip)))
                    replacedUniqueClips.Add(clip);
            }
            Dictionary<string, int> replacedCounts = replacedUniqueClips
                .Select(clip => ClipFingerprint(target, clip))
                .GroupBy(value => value, StringComparer.Ordinal)
                .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);
            Dictionary<string, int> afterCounts = readbackClipFingerprints
                .GroupBy(value => value, StringComparer.Ordinal)
                .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);
            string[] allFingerprints = beforeCounts.Keys
                .Union(cloneCounts.Keys, StringComparer.Ordinal)
                .Union(afterCounts.Keys, StringComparer.Ordinal)
                .Order(StringComparer.Ordinal)
                .ToArray();
            foreach (string fingerprint in allFingerprints)
            {
                int before = beforeCounts.GetValueOrDefault(fingerprint);
                int clonesAdded = cloneCounts.GetValueOrDefault(fingerprint);
                int replacedUnique = replacedCounts.GetValueOrDefault(fingerprint);
                int actual = afterCounts.GetValueOrDefault(fingerprint);
                int minimum = before - replacedUnique + clonesAdded;
                int maximum = before + clonesAdded;
                if (actual < minimum || actual > maximum)
                    throw new InvalidDataException($"Readback clip fingerprint count is outside the exact replacement allowance: actual={actual}, allowed={minimum}..{maximum}.");
            }
        }

        File.Move(temp, outputPath, true);
        var report = new
        {
            Schema = "EldenNR.ERRCastVisualPort.BehaviorRoute.v1",
            Registries = new
            {
                Target = new { Path = nrRegistryPath, Sha256 = Sha256File(nrRegistryPath) },
                Source = new { Path = sourceRegistryPath, Sha256 = Sha256File(sourceRegistryPath) }
            },
            Route = new
            {
                SourceAction = sourcePrefix,
                TargetAction = targetPrefix,
                MagicRefType = selectedMagicRefType,
                SelectorMode = selectorMode,
                RequestedSelectorIndex = requestedSelectorIndex,
                TargetActionNumber = targetAction,
                ActionNumberDeltaFrom400 = targetAction - 400,
                CoreSuffixes
            },
            Target = new { Path = targetPath, Sha256 = target.Sha256, Objects = targetTypesBefore.Values.Sum(), AnimationNames = animationTableBefore.Length },
            Source = new { Path = sourcePath, Sha256 = source.Sha256, Objects = source.Objects.Count },
            Output = new { Path = outputPath, Sha256 = Sha256File(outputPath), Objects = readback.Objects.Count, AnimationNames = readback.Strings.m_animationNames.Count },
            AppendedAnimationNames = appendedAnimationNames,
            CmsgChanges = cmsgChanges,
            RoleBoundary = new
            {
                Imported = "launch/fire, right/left, normal/upper CMSG membership",
                Excluded = "cancel, second-fire, third-fire and spell-body routes",
                OnlyFourCoreClipsImported = true
            },
            Verification = new
            {
                SourceClipsUnique = true,
                SourceEightCmsgMembershipsProven = true,
                SourcePlaybackSpeedBindingValidatedAndDropped = true,
                SourceClipsHaveNoTriggers = true,
                TargetHadNoTargetRouteProvider = true,
                ExistingAnimationTablePrefixPreserved = true,
                ExactlyFourAnimationPathsAppended = true,
                ClipObjectDelta = clipObjectDelta,
                ClipObjectDeltaWithinDeclaredMode = true,
                EightCmsgListsChangedAtOneDeclaredSelector = true,
                AllUndeclaredCmsgChildrenPreserved = true,
                NonTargetCmsgPreserved = true,
                ReadbackParsed = true,
                SerializerRootWrappersNormalized = true
            },
            StaticStatus = "STATIC_PASS"
        };
        Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"PortRoute|Source={sourcePrefix}|Target={targetPrefix}|RefType={selectedMagicRefType}|Clips=4|CMSG=8|Output={outputPath}|SHA256={report.Output.Sha256}|Report={reportPath}");
        return 0;
    }

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length == 0) return Usage();
            return args[0].ToLowerInvariant() switch
            {
                "audit-source" => AuditSource(args),
                "port-route" => PortRoute(args),
                "audit-fxr" => FxrCommands.Audit(args),
                "clone-fxr" => FxrCommands.Clone(args),
                "edit-fxr" => FxrCommands.Clone(args, keepId: true),
                "remap-resources" => FxrResourceRemap.Run(args),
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
