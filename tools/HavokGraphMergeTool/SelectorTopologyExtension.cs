using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

internal static class SelectorTopologyExtension
{
    private sealed record GraphData(
        string Path,
        string Sha256,
        IReadOnlyList<IHavokObject> Objects,
        IHavokObject Root,
        hkbBehaviorGraph Graph,
        hkbBehaviorGraphStringData Strings);

    private sealed record ExistingStateSelectorExtensionPolicy(
        string Schema,
        string ExpectedRegistrySha256,
        string ExpectedInputSha256,
        string StateMachineName,
        int StateId,
        string StateName,
        string RootSelectorName,
        string CategoryVariableName,
        string DirectionVariableName,
        List<ExistingStateSelectorBranchSpec> Branches,
        int ExpectedAddedManualSelectors,
        int ExpectedAddedVariableBindingSets,
        int ExpectedAddedBindings,
        int ExpectedAddedCmsg,
        Dictionary<string, int>? ExpectedObjectTypeDeltas);

    private sealed record ExistingStateSelectorBranchSpec(
        int RootGeneratorIndex,
        string ExistingCategorySelectorName,
        string ExistingDirectionSelectorName,
        string WrapperName,
        string SpecialDirectionSelectorName,
        List<string> ExistingCmsgNames,
        List<string> SpecialCmsgNames,
        List<int> ExpectedAnimIds,
        ulong SpecialUserData,
        int ExpectedExistingChangeType,
        int SpecialChangeType);

    private static string Sha256File(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    private static string Sha256Text(string text) =>
        Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(text))).ToLowerInvariant();

    private static GraphData Load(HavokTypeRegistry registry, string path, string label)
    {
        string full = Path.GetFullPath(path);
        if (!File.Exists(full)) throw new FileNotFoundException(label + " does not exist: " + full);
        HavokBinarySerializer serializer = new(registry);
        IReadOnlyList<IHavokObject> objects = serializer.ReadAllObjects(full).ToList();
        hkbBehaviorGraph graph = objects.OfType<hkbBehaviorGraph>().Single();
        IHavokObject? container = objects.OfType<hkRootLevelContainer>().SingleOrDefault();
        IHavokObject root = container is not null ? container : graph;
        hkbBehaviorGraphStringData strings = graph.m_data?.m_stringData
            ?? throw new InvalidDataException(label + " behavior graph has no string data.");
        return new GraphData(full, Sha256File(full), objects, root, graph, strings);
    }

    private static Dictionary<string, int> ObjectTypeCounts(IEnumerable<IHavokObject> objects) =>
        objects.GroupBy(value => value.GetType().FullName ?? value.GetType().Name, StringComparer.Ordinal)
            .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal);

    private static Dictionary<string, int> TypeDelta(
        Dictionary<string, int> before,
        Dictionary<string, int> after)
    {
        return before.Keys.Union(after.Keys, StringComparer.Ordinal)
            .Select(name => new { name, delta = after.GetValueOrDefault(name) - before.GetValueOrDefault(name) })
            .Where(item => item.delta != 0)
            .OrderBy(item => item.name, StringComparer.Ordinal)
            .ToDictionary(item => item.name, item => item.delta, StringComparer.Ordinal);
    }

    private static T UniqueNamed<T>(IEnumerable<IHavokObject> objects, string name, string label)
        where T : hkbNode
    {
        T[] matches = objects.OfType<T>()
            .Where(value => string.Equals(value.m_name, name, StringComparison.Ordinal))
            .ToArray();
        if (matches.Length != 1)
            throw new InvalidDataException(label + " named node count for '" + name + "' is " + matches.Length + ", expected 1.");
        return matches[0];
    }

    private static hkbStateMachine.StateInfo UniqueState(
        IEnumerable<IHavokObject> objects,
        string machineName,
        int stateId,
        string stateName)
    {
        hkbStateMachine[] machines = objects.OfType<hkbStateMachine>()
            .Where(value => string.Equals(value.m_name, machineName, StringComparison.Ordinal))
            .ToArray();
        if (machines.Length != 1)
            throw new InvalidDataException("State machine count for '" + machineName + "' is " + machines.Length + ", expected 1.");
        hkbStateMachine.StateInfo[] states = machines[0].m_states
            .Where(value => value is not null
                && value.m_stateId == stateId
                && string.Equals(value.m_name, stateName, StringComparison.Ordinal))
            .ToArray();
        if (states.Length != 1)
            throw new InvalidDataException("State count for " + machineName + "/" + stateId + "/" + stateName + " is " + states.Length + ", expected 1.");
        return states[0];
    }

    private static int UniqueStringIndex(IReadOnlyList<string?> values, string value, string label)
    {
        int[] matches = values.Select((item, index) => new { item, index })
            .Where(item => string.Equals(item.item, value, StringComparison.Ordinal))
            .Select(item => item.index)
            .ToArray();
        if (matches.Length != 1)
            throw new InvalidDataException(label + " string-table count for '" + value + "' is " + matches.Length + ", expected 1.");
        return matches[0];
    }

    private static int BindingIndex(hkbVariableBindingSet? set, string nodeName)
    {
        if (set is null || set.m_bindings.Count != 1)
            throw new InvalidDataException(nodeName + " must have exactly one variable binding.");
        hkbVariableBindingSet.Binding binding = set.m_bindings[0];
        if (!string.Equals(binding.m_memberPath, "selectedGeneratorIndex", StringComparison.Ordinal)
            || binding.m_bindingType != hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE
            || binding.m_bitIndex != -1)
            throw new InvalidDataException(nodeName + " variable binding is not the expected selectedGeneratorIndex variable binding.");
        return binding.m_variableIndex;
    }

    private static hkbVariableBindingSet NewSelectorBindingSet(
        hkbVariableBindingSet template,
        int variableIndex)
    {
        return new hkbVariableBindingSet
        {
            m_propertyBag = template.m_propertyBag,
            m_bindings =
            [
                new hkbVariableBindingSet.Binding
                {
                    m_memberPath = "selectedGeneratorIndex",
                    m_variableIndex = variableIndex,
                    m_bitIndex = -1,
                    m_bindingType = hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE
                }
            ],
            m_indexOfBindingToEnable = -1
        };
    }

    private static hkbManualSelectorGenerator CloneManualShell(
        hkbManualSelectorGenerator template,
        string name,
        List<hkbGenerator> generators,
        hkbVariableBindingSet bindingSet,
        bool selectedIndexCanChangeAfterActivate)
    {
        return new hkbManualSelectorGenerator
        {
            m_propertyBag = template.m_propertyBag,
            m_variableBindingSet = bindingSet,
            m_userData = template.m_userData,
            m_name = name,
            m_generators = generators,
            m_selectedGeneratorIndex = 0,
            m_indexSelector = template.m_indexSelector,
            m_selectedIndexCanChangeAfterActivate = selectedIndexCanChangeAfterActivate,
            m_generatorChangedTransitionEffect = template.m_generatorChangedTransitionEffect,
            m_sentOnClipEnd = template.m_sentOnClipEnd,
            m_generatorPreDeleteIndex = template.m_generatorPreDeleteIndex is null
                ? []
                : new List<short>(template.m_generatorPreDeleteIndex),
            m_endOfClipEventId = template.m_endOfClipEventId
        };
    }

    private static CustomManualSelectorGenerator CloneSpecialCmsg(
        CustomManualSelectorGenerator template,
        string name,
        ulong userData,
        CustomManualSelectorGenerator.ChangeTypeOfSelectedIndexAfterActivate changeType)
    {
        return new CustomManualSelectorGenerator
        {
            m_propertyBag = template.m_propertyBag,
            m_variableBindingSet = template.m_variableBindingSet,
            m_userData = userData,
            m_name = name,
            m_generators = new List<hkbGenerator>(template.m_generators),
            m_offsetType = template.m_offsetType,
            m_animId = template.m_animId,
            m_animeEndEventType = template.m_animeEndEventType,
            m_enableScript = template.m_enableScript,
            m_enableTae = template.m_enableTae,
            m_changeTypeOfSelectedIndexAfterActivate = changeType,
            m_generatorChangedTransitionEffect = template.m_generatorChangedTransitionEffect,
            m_checkAnimEndSlotNo = template.m_checkAnimEndSlotNo,
            m_replanningAI = template.m_replanningAI,
            m_rideSync = template.m_rideSync,
            // The authored ER/ERR special branch predates this target-only field and maps to false.
            m_isBasePoseAnim = false
        };
    }

    private static object ManualSnapshot(hkbManualSelectorGenerator node) => new
    {
        node.m_name,
        node.m_userData,
        node.m_selectedGeneratorIndex,
        node.m_selectedIndexCanChangeAfterActivate,
        node.m_endOfClipEventId,
        BindingIndex = BindingIndex(node.m_variableBindingSet, node.m_name ?? "<unnamed>"),
        Children = node.m_generators.Select(child => new
        {
            Type = child.GetType().Name,
            child.m_name,
            child.m_userData
        }).ToArray()
    };

    private static object CmsgSnapshot(CustomManualSelectorGenerator node) => new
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
        ReplanningAI = (int)node.m_replanningAI,
        RideSync = (int)node.m_rideSync,
        node.m_isBasePoseAnim,
        Children = node.m_generators.Select(child => new
        {
            Type = child.GetType().Name,
            child.m_name,
            Animation = child is hkbClipGenerator clip ? clip.m_animationName : null,
            AnimationIndex = child is hkbClipGenerator clip2 ? clip2.m_animationInternalId : -1
        }).ToArray()
    };

    private static string Fingerprint(object value) =>
        Sha256Text(JsonSerializer.Serialize(value));

    public static int Run(
        string registryPath,
        string inputPath,
        string policyPath,
        string outputPath,
        string reportPath)
    {
        string registryFull = Path.GetFullPath(registryPath);
        string inputFull = Path.GetFullPath(inputPath);
        string policyFull = Path.GetFullPath(policyPath);
        string outputFull = Path.GetFullPath(outputPath);
        string reportFull = Path.GetFullPath(reportPath);
        if (!File.Exists(registryFull)) throw new FileNotFoundException("Registry does not exist: " + registryFull);
        if (!File.Exists(inputFull)) throw new FileNotFoundException("Input graph does not exist: " + inputFull);
        if (!File.Exists(policyFull)) throw new FileNotFoundException("Policy does not exist: " + policyFull);

        ExistingStateSelectorExtensionPolicy policy = JsonSerializer.Deserialize<ExistingStateSelectorExtensionPolicy>(
            File.ReadAllText(policyFull),
            new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
            ?? throw new InvalidDataException("Could not deserialize selector extension policy.");
        if (!string.Equals(policy.Schema, "EldenNR.HavokGraphMergeTool.ExistingStateSelectorExtensionPolicy.v1", StringComparison.Ordinal))
            throw new InvalidDataException("Unsupported policy schema: " + policy.Schema);
        string registrySha = Sha256File(registryFull);
        string inputSha = Sha256File(inputFull);
        if (!string.Equals(registrySha, policy.ExpectedRegistrySha256, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Registry SHA-256 mismatch. Expected " + policy.ExpectedRegistrySha256 + ", actual " + registrySha + ".");
        if (!string.Equals(inputSha, policy.ExpectedInputSha256, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Input SHA-256 mismatch. Expected " + policy.ExpectedInputSha256 + ", actual " + inputSha + ".");
        if (policy.Branches.Count != 2)
            throw new InvalidDataException("This policy version requires exactly two MP/NoMP branch extensions.");

        HavokTypeRegistry registry = HavokTypeRegistry.Load(registryFull);
        GraphData input = Load(registry, inputFull, "Input");
        Dictionary<string, int> beforeTypes = ObjectTypeCounts(input.Objects);
        string[] variableNamesBefore = input.Strings.m_variableNames.Select(value => value ?? "<null>").ToArray();
        string[] eventNamesBefore = input.Strings.m_eventNames.Select(value => value ?? "<null>").ToArray();
        string[] animationNamesBefore = input.Strings.m_animationNames.Select(value => value ?? "<null>").ToArray();

        int categoryVariableIndex = UniqueStringIndex(input.Strings.m_variableNames, policy.CategoryVariableName, "Input variable");
        int directionVariableIndex = UniqueStringIndex(input.Strings.m_variableNames, policy.DirectionVariableName, "Input variable");

        hkbStateMachine.StateInfo state = UniqueState(
            input.Objects, policy.StateMachineName, policy.StateId, policy.StateName);
        if (state.m_generator is not hkbManualSelectorGenerator root
            || !string.Equals(root.m_name, policy.RootSelectorName, StringComparison.Ordinal))
            throw new InvalidDataException("Target state generator is not the expected root selector '" + policy.RootSelectorName + "'.");
        if (root.m_generators.Count != policy.Branches.Count)
            throw new InvalidDataException("Root selector child count is " + root.m_generators.Count + ", expected " + policy.Branches.Count + ".");

        object rootBefore = ManualSnapshot(root);
        var branchReports = new List<object>();
        int addedManualSelectors = 0;
        int addedVariableBindingSets = 0;
        int addedBindings = 0;
        int addedCmsg = 0;

        foreach (ExistingStateSelectorBranchSpec branch in policy.Branches.OrderBy(value => value.RootGeneratorIndex))
        {
            if (branch.RootGeneratorIndex < 0 || branch.RootGeneratorIndex >= root.m_generators.Count)
                throw new InvalidDataException("Branch RootGeneratorIndex is outside the root selector: " + branch.RootGeneratorIndex);
            if (branch.ExistingCmsgNames.Count != 4
                || branch.SpecialCmsgNames.Count != 4
                || branch.ExpectedAnimIds.Count != 4)
                throw new InvalidDataException("Each branch must declare exactly four existing and special CMSG names and four action IDs.");
            if (input.Objects.OfType<hkbNode>().Any(node =>
                    string.Equals(node.m_name, branch.WrapperName, StringComparison.Ordinal)
                    || string.Equals(node.m_name, branch.SpecialDirectionSelectorName, StringComparison.Ordinal)
                    || branch.SpecialCmsgNames.Contains(node.m_name ?? string.Empty, StringComparer.Ordinal)))
                throw new InvalidDataException("Output-only selector/CMSG name already exists before extension for branch " + branch.RootGeneratorIndex + ".");

            if (root.m_generators[branch.RootGeneratorIndex] is not hkbManualSelectorGenerator existingCategory
                || !string.Equals(existingCategory.m_name, branch.ExistingCategorySelectorName, StringComparison.Ordinal))
                throw new InvalidDataException("Root branch " + branch.RootGeneratorIndex + " is not '" + branch.ExistingCategorySelectorName + "'.");
            hkbManualSelectorGenerator existingDirection = UniqueNamed<hkbManualSelectorGenerator>(
                input.Objects, branch.ExistingDirectionSelectorName, "Input");
            if (BindingIndex(existingDirection.m_variableBindingSet, branch.ExistingDirectionSelectorName) != directionVariableIndex)
                throw new InvalidDataException("Direction selector does not bind to " + policy.DirectionVariableName + ".");
            if (existingDirection.m_generators.Count != 4)
                throw new InvalidDataException(branch.ExistingDirectionSelectorName + " has " + existingDirection.m_generators.Count + " children, expected 4.");

            var existingCmsg = new List<CustomManualSelectorGenerator>();
            for (int i = 0; i < 4; i++)
            {
                if (existingDirection.m_generators[i] is not CustomManualSelectorGenerator cmsg
                    || !string.Equals(cmsg.m_name, branch.ExistingCmsgNames[i], StringComparison.Ordinal))
                    throw new InvalidDataException(branch.ExistingDirectionSelectorName + " child " + i + " is not '" + branch.ExistingCmsgNames[i] + "'.");
                if (cmsg.m_animId != branch.ExpectedAnimIds[i])
                    throw new InvalidDataException(cmsg.m_name + " action is " + cmsg.m_animId + ", expected " + branch.ExpectedAnimIds[i] + ".");
                if ((int)cmsg.m_changeTypeOfSelectedIndexAfterActivate != branch.ExpectedExistingChangeType)
                    throw new InvalidDataException(cmsg.m_name + " change type is " + (int)cmsg.m_changeTypeOfSelectedIndexAfterActivate
                        + ", expected " + branch.ExpectedExistingChangeType + ".");
                existingCmsg.Add(cmsg);
            }
            string[] existingCmsgFingerprints = existingCmsg.Select(value => Fingerprint(CmsgSnapshot(value))).ToArray();

            var specialCmsg = new List<CustomManualSelectorGenerator>();
            for (int i = 0; i < 4; i++)
            {
                specialCmsg.Add(CloneSpecialCmsg(
                    existingCmsg[i],
                    branch.SpecialCmsgNames[i],
                    branch.SpecialUserData,
                    (CustomManualSelectorGenerator.ChangeTypeOfSelectedIndexAfterActivate)branch.SpecialChangeType));
            }
            hkbManualSelectorGenerator specialDirection = CloneManualShell(
                existingDirection,
                branch.SpecialDirectionSelectorName,
                specialCmsg.Cast<hkbGenerator>().ToList(),
                existingDirection.m_variableBindingSet,
                selectedIndexCanChangeAfterActivate: true);
            hkbVariableBindingSet categoryBinding = NewSelectorBindingSet(
                existingCategory.m_variableBindingSet
                    ?? throw new InvalidDataException(branch.ExistingCategorySelectorName + " has no template binding set."),
                categoryVariableIndex);
            hkbManualSelectorGenerator wrapper = CloneManualShell(
                existingCategory,
                branch.WrapperName,
                [existingCategory, specialDirection],
                categoryBinding,
                selectedIndexCanChangeAfterActivate: true);
            root.m_generators[branch.RootGeneratorIndex] = wrapper;

            addedManualSelectors += 2;
            addedVariableBindingSets += 1;
            addedBindings += 1;
            addedCmsg += 4;
            branchReports.Add(new
            {
                branch.RootGeneratorIndex,
                ExistingCategory = ManualSnapshot(existingCategory),
                ExistingDirection = ManualSnapshot(existingDirection),
                ExistingCmsgFingerprints = existingCmsgFingerprints,
                Wrapper = ManualSnapshot(wrapper),
                SpecialDirection = ManualSnapshot(specialDirection),
                SpecialCmsg = specialCmsg.Select(CmsgSnapshot).ToArray()
            });
        }

        if (addedManualSelectors != policy.ExpectedAddedManualSelectors
            || addedVariableBindingSets != policy.ExpectedAddedVariableBindingSets
            || addedBindings != policy.ExpectedAddedBindings
            || addedCmsg != policy.ExpectedAddedCmsg)
            throw new InvalidDataException("Constructed object counts do not match policy expectations.");

        Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
        string temp = outputFull + ".tmp." + Guid.NewGuid().ToString("N");
        try
        {
            HavokBinarySerializer serializer = new(registry);
            using (FileStream stream = File.Create(temp)) serializer.Write(input.Root, stream);
            File.Move(temp, outputFull, true);
        }
        finally
        {
            if (File.Exists(temp)) File.Delete(temp);
        }

        GraphData output = Load(registry, outputFull, "Output");
        Dictionary<string, int> afterTypes = ObjectTypeCounts(output.Objects);
        Dictionary<string, int> typeDelta = TypeDelta(beforeTypes, afterTypes);
        if (policy.ExpectedObjectTypeDeltas is not null)
        {
            Dictionary<string, int> expected = policy.ExpectedObjectTypeDeltas
                .Where(item => item.Value != 0)
                .OrderBy(item => item.Key, StringComparer.Ordinal)
                .ToDictionary(item => item.Key, item => item.Value, StringComparer.Ordinal);
            if (!expected.OrderBy(item => item.Key, StringComparer.Ordinal)
                .SequenceEqual(typeDelta.OrderBy(item => item.Key, StringComparer.Ordinal)))
                throw new InvalidDataException("Object type deltas differ from policy. Expected "
                    + JsonSerializer.Serialize(expected) + ", actual " + JsonSerializer.Serialize(typeDelta) + ".");
        }

        string[] variableNamesAfter = output.Strings.m_variableNames.Select(value => value ?? "<null>").ToArray();
        string[] eventNamesAfter = output.Strings.m_eventNames.Select(value => value ?? "<null>").ToArray();
        string[] animationNamesAfter = output.Strings.m_animationNames.Select(value => value ?? "<null>").ToArray();
        if (!variableNamesBefore.SequenceEqual(variableNamesAfter, StringComparer.Ordinal)
            || !eventNamesBefore.SequenceEqual(eventNamesAfter, StringComparer.Ordinal)
            || !animationNamesBefore.SequenceEqual(animationNamesAfter, StringComparer.Ordinal))
            throw new InvalidDataException("Selector extension unexpectedly changed behavior string tables.");

        hkbStateMachine.StateInfo outputState = UniqueState(
            output.Objects, policy.StateMachineName, policy.StateId, policy.StateName);
        if (outputState.m_generator is not hkbManualSelectorGenerator outputRoot
            || !string.Equals(outputRoot.m_name, policy.RootSelectorName, StringComparison.Ordinal))
            throw new InvalidDataException("Output state root selector is invalid.");
        var outputBranchReports = new List<object>();
        foreach (ExistingStateSelectorBranchSpec branch in policy.Branches.OrderBy(value => value.RootGeneratorIndex))
        {
            if (outputRoot.m_generators[branch.RootGeneratorIndex] is not hkbManualSelectorGenerator wrapper
                || !string.Equals(wrapper.m_name, branch.WrapperName, StringComparison.Ordinal)
                || BindingIndex(wrapper.m_variableBindingSet, branch.WrapperName) != categoryVariableIndex
                || wrapper.m_generators.Count != 2)
                throw new InvalidDataException("Output wrapper validation failed for " + branch.WrapperName + ".");
            if (wrapper.m_generators[0] is not hkbManualSelectorGenerator existingCategory
                || !string.Equals(existingCategory.m_name, branch.ExistingCategorySelectorName, StringComparison.Ordinal))
                throw new InvalidDataException("Output existing branch was not preserved for " + branch.WrapperName + ".");
            if (wrapper.m_generators[1] is not hkbManualSelectorGenerator specialDirection
                || !string.Equals(specialDirection.m_name, branch.SpecialDirectionSelectorName, StringComparison.Ordinal)
                || BindingIndex(specialDirection.m_variableBindingSet, branch.SpecialDirectionSelectorName) != directionVariableIndex
                || specialDirection.m_generators.Count != 4)
                throw new InvalidDataException("Output special direction selector validation failed for " + branch.SpecialDirectionSelectorName + ".");
            var cmsgRows = new List<object>();
            for (int i = 0; i < 4; i++)
            {
                if (specialDirection.m_generators[i] is not CustomManualSelectorGenerator cmsg
                    || !string.Equals(cmsg.m_name, branch.SpecialCmsgNames[i], StringComparison.Ordinal)
                    || cmsg.m_animId != branch.ExpectedAnimIds[i]
                    || (int)cmsg.m_changeTypeOfSelectedIndexAfterActivate != branch.SpecialChangeType
                    || cmsg.m_userData != branch.SpecialUserData
                    || cmsg.m_isBasePoseAnim)
                    throw new InvalidDataException("Output special CMSG validation failed for " + branch.SpecialCmsgNames[i] + ".");
                cmsgRows.Add(CmsgSnapshot(cmsg));
            }
            outputBranchReports.Add(new
            {
                Wrapper = ManualSnapshot(wrapper),
                ExistingCategory = ManualSnapshot(existingCategory),
                SpecialDirection = ManualSnapshot(specialDirection),
                SpecialCmsg = cmsgRows
            });
        }

        object rootAfter = ManualSnapshot(outputRoot);
        string reportDirectory = Path.GetDirectoryName(reportFull)!;
        Directory.CreateDirectory(reportDirectory);
        var report = new
        {
            Schema = "EldenNR.HavokGraphMergeTool.ExistingStateSelectorExtensionReport.v1",
            Registry = new { Path = registryFull, Sha256 = registrySha },
            Policy = new { Path = policyFull, Sha256 = Sha256File(policyFull) },
            Input = new
            {
                input.Path,
                input.Sha256,
                Objects = input.Objects.Count,
                Variables = variableNamesBefore.Length,
                Events = eventNamesBefore.Length,
                Animations = animationNamesBefore.Length
            },
            Output = new
            {
                output.Path,
                output.Sha256,
                Objects = output.Objects.Count,
                Variables = variableNamesAfter.Length,
                Events = eventNamesAfter.Length,
                Animations = animationNamesAfter.Length
            },
            State = new
            {
                policy.StateMachineName,
                policy.StateId,
                policy.StateName,
                policy.RootSelectorName,
                RootBefore = rootBefore,
                RootAfter = rootAfter
            },
            Variables = new
            {
                Category = new { Name = policy.CategoryVariableName, Index = categoryVariableIndex },
                Direction = new { Name = policy.DirectionVariableName, Index = directionVariableIndex }
            },
            Added = new
            {
                ManualSelectors = addedManualSelectors,
                VariableBindingSets = addedVariableBindingSets,
                Bindings = addedBindings,
                Cmsg = addedCmsg
            },
            TypeDelta = typeDelta,
            BuildBranches = branchReports,
            ReadbackBranches = outputBranchReports,
            Verification = new
            {
                RegistryAndInputIdentityLocked = true,
                ExistingStateExtendedInPlace = true,
                OriginalBranchReferencesPreservedAtIndexZero = true,
                SpecialBranchesAddedAtIndexOne = true,
                OriginalCmsgObjectsNotMutated = true,
                StringTablesByteSemanticSequencePreserved = true,
                TargetCompatibleClipObjectsReused = true,
                ReadbackParsedWithTargetRegistry = true
            }
        };
        File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine("HavokGraphExistingStateSelectorExtension|State=" + policy.StateName
            + "|Branches=" + policy.Branches.Count
            + "|Cmsg=" + addedCmsg
            + "|Output=" + outputFull
            + "|Report=" + reportFull);
        return 0;
    }
}
