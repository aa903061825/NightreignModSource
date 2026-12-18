using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;

if (args.Length != 6)
{
    Console.Error.WriteLine("Usage: BehaviorGraphMerge <fourhero|malenia> <registry.xml> <target.hkx> <provider.hkx> <output.hkx> <report.json>");
    return 2;
}

string mode = args[0].ToLowerInvariant();
string registryPath = Path.GetFullPath(args[1]);
string targetPath = Path.GetFullPath(args[2]);
string providerPath = Path.GetFullPath(args[3]);
string outputPath = Path.GetFullPath(args[4]);
string reportPath = Path.GetFullPath(args[5]);

string[] clipPrefixes = mode switch
{
    "fourhero" => ["a290_", "a291_", "a292_", "a293_", "a630_", "a631_", "a632_", "a633_", "a634_"],
    "malenia" => ["a991_", "a992_"],
    _ => throw new ArgumentException($"Unknown mode: {mode}")
};
string[] statePrefixes = mode == "fourhero" ? ["Armored", "DeathKnight", "Radahn", "Rellana"] : [];
int expectedOwnedStateCount = mode == "fourhero" ? 14 : 0;

HavokTypeRegistry registry = HavokTypeRegistry.Load(registryPath);
HavokBinarySerializer targetSerializer = new(registry);
HavokBinarySerializer providerSerializer = new(registry);
List<IHavokObject> targetObjectsBefore = targetSerializer.ReadAllObjects(targetPath).ToList();
List<IHavokObject> providerObjects = providerSerializer.ReadAllObjects(providerPath).ToList();
IHavokObject targetRoot = targetObjectsBefore.FirstOrDefault()
    ?? throw new InvalidDataException("Target behavior has no root object.");

var targetSelectorGroups = MultiIndex(targetObjectsBefore.OfType<CustomManualSelectorGenerator>(), SelectorKey);
var providerSelectorGroups = MultiIndex(providerObjects.OfType<CustomManualSelectorGenerator>(), SelectorKey);
List<hkbStateMachine.StateInfo> providerOwnedStates = providerObjects
    .OfType<hkbStateMachine.StateInfo>()
    .Where(state => Matches(state.m_name, statePrefixes))
    .OrderBy(state => state.m_stateId)
    .ToList();
if (providerOwnedStates.Count != expectedOwnedStateCount)
    throw new InvalidDataException($"Expected {expectedOwnedStateCount} owned provider states, found {providerOwnedStates.Count}.");

var stateOwnedSelectors = new HashSet<CustomManualSelectorGenerator>(ReferenceEqualityComparer.Instance);
foreach (CustomManualSelectorGenerator selector in providerOwnedStates
             .Select(state => state.m_generator)
             .OfType<CustomManualSelectorGenerator>())
    stateOwnedSelectors.Add(selector);

var selectorResults = new List<SelectorResult>();
var providerSelectors = new Dictionary<string, CustomManualSelectorGenerator>(StringComparer.Ordinal);
int totalClipReferencesAdded = 0;
foreach ((string key, List<CustomManualSelectorGenerator> providerGroup) in providerSelectorGroups.OrderBy(pair => pair.Key, StringComparer.Ordinal))
{
    List<CustomManualSelectorGenerator> affectedProviders = providerGroup
        .Where(selector => selector.m_generators.OfType<hkbClipGenerator>()
            .Any(clip => Matches(clip.m_animationName, clipPrefixes)))
        .ToList();
    if (affectedProviders.Count == 0) continue;
    if (affectedProviders.Count != 1)
        throw new InvalidDataException($"Owned provider selector is ambiguous ({affectedProviders.Count}): {key}");
    CustomManualSelectorGenerator providerSelector = affectedProviders[0];
    providerSelectors.Add(key, providerSelector);
    List<hkbGenerator> ownedDirect = providerSelector.m_generators
        .OfType<hkbClipGenerator>()
        .Where(clip => Matches(clip.m_animationName, clipPrefixes))
        .Cast<hkbGenerator>()
        .ToList();
    if (ownedDirect.Count == 0) continue;

    targetSelectorGroups.TryGetValue(key, out List<CustomManualSelectorGenerator>? targetGroup);
    targetGroup ??= [];
    if (targetGroup.Count == 0)
    {
        if (stateOwnedSelectors.Contains(providerSelector))
        {
            selectorResults.Add(new SelectorResult(key, "provided-by-owned-state", ownedDirect.Count, 0, []));
            continue;
        }
        throw new InvalidDataException($"Owned selector has no unique target and is not rooted in an owned state: {key}");
    }
    if (targetGroup.Count != 1)
        throw new InvalidDataException($"Owned target selector is ambiguous ({targetGroup.Count}): {key}");
    CustomManualSelectorGenerator targetSelector = targetGroup[0];

    List<string> beforeNonOwned = targetSelector.m_generators
        .Where(generator => generator is not hkbClipGenerator clip || !Matches(clip.m_animationName, clipPrefixes))
        .Select(GeneratorKey)
        .ToList();
    List<string> added = MergeOwnedByProviderOrder(
        providerSelector.m_generators,
        targetSelector.m_generators,
        generator => generator is hkbClipGenerator clip && Matches(clip.m_animationName, clipPrefixes),
        GeneratorAnchorKey,
        key);
    List<string> afterNonOwned = targetSelector.m_generators
        .Where(generator => generator is not hkbClipGenerator clip || !Matches(clip.m_animationName, clipPrefixes))
        .Select(GeneratorKey)
        .ToList();
    if (!beforeNonOwned.SequenceEqual(afterNonOwned, StringComparer.Ordinal))
        throw new InvalidDataException($"Non-owned generator order changed in selector {key}.");

    totalClipReferencesAdded += added.Count;
    selectorResults.Add(new SelectorResult(key, "merged", ownedDirect.Count, added.Count, added));
}

var targetMachineGroups = MultiIndex(targetObjectsBefore.OfType<hkbStateMachine>(), MachineKey);
var providerMachineGroups = MultiIndex(providerObjects.OfType<hkbStateMachine>(), MachineKey);
var providerMachines = new Dictionary<string, hkbStateMachine>(StringComparer.Ordinal);
var stateResults = new List<StateResult>();
foreach ((string machineKey, List<hkbStateMachine> providerGroup) in providerMachineGroups.OrderBy(pair => pair.Key, StringComparer.Ordinal))
{
    List<hkbStateMachine> affectedProviders = providerGroup
        .Where(machine => machine.m_states.Any(state => state is not null && Matches(state.m_name, statePrefixes)))
        .ToList();
    if (affectedProviders.Count == 0) continue;
    if (affectedProviders.Count != 1)
        throw new InvalidDataException($"Owned provider state machine is ambiguous ({affectedProviders.Count}): {machineKey}");
    hkbStateMachine providerMachine = affectedProviders[0];
    providerMachines.Add(machineKey, providerMachine);
    List<hkbStateMachine.StateInfo?> owned = providerMachine.m_states
        .Where(state => state is not null && Matches(state.m_name, statePrefixes))
        .ToList();
    if (owned.Count == 0) continue;
    targetMachineGroups.TryGetValue(machineKey, out List<hkbStateMachine>? targetGroup);
    targetGroup ??= [];
    if (targetGroup.Count != 1)
        throw new InvalidDataException($"Owned states have no unique target state machine: {machineKey}");
    hkbStateMachine targetMachine = targetGroup[0];

    List<string> before = targetMachine.m_states.OfType<hkbStateMachine.StateInfo>().Select(StateKey).ToList();
    List<string> added = MergeOwnedByProviderOrder(
        providerMachine.m_states,
        targetMachine.m_states,
        state => state is not null && Matches(state.m_name, statePrefixes),
        state => state is null ? "<null>" : StateKey(state),
        machineKey);
    if (added.Count != owned.Count)
        throw new InvalidDataException($"State collision or incomplete merge in {machineKey}: expected {owned.Count}, added {added.Count}.");
    List<string> afterNonOwned = targetMachine.m_states
        .OfType<hkbStateMachine.StateInfo>()
        .Where(state => !Matches(state.m_name, statePrefixes))
        .Select(StateKey)
        .ToList();
    if (!before.SequenceEqual(afterNonOwned, StringComparer.Ordinal))
        throw new InvalidDataException($"Non-owned state order changed in {machineKey}.");
    stateResults.Add(new StateResult(machineKey, added.Count, added));
}

Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
targetSerializer.Write(targetRoot, outputPath);

HavokBinarySerializer verifySerializer = new(registry);
List<IHavokObject> outputObjects = verifySerializer.ReadAllObjects(outputPath).ToList();
var outputSelectorGroups = MultiIndex(outputObjects.OfType<CustomManualSelectorGenerator>(), SelectorKey);
var outputMachineGroups = MultiIndex(outputObjects.OfType<hkbStateMachine>(), MachineKey);

foreach (SelectorResult result in selectorResults.Where(result => result.Status == "merged"))
{
    CustomManualSelectorGenerator provider = providerSelectors[result.Key];
    if (!outputSelectorGroups.TryGetValue(result.Key, out List<CustomManualSelectorGenerator>? outputGroup) || outputGroup.Count != 1)
        throw new InvalidDataException($"Output selector is not unique: {result.Key}");
    CustomManualSelectorGenerator output = outputGroup[0];
    List<string> expected = provider.m_generators
        .OfType<hkbClipGenerator>()
        .Where(clip => Matches(clip.m_animationName, clipPrefixes))
        .Select(GeneratorKey)
        .ToList();
    List<string> actual = output.m_generators
        .OfType<hkbClipGenerator>()
        .Where(clip => Matches(clip.m_animationName, clipPrefixes))
        .Select(GeneratorKey)
        .ToList();
    if (!expected.SequenceEqual(actual, StringComparer.Ordinal))
        throw new InvalidDataException($"Readback owned generator mismatch in selector {result.Key}. Expected=[{string.Join(";", expected)}] Actual=[{string.Join(";", actual)}]");
}

foreach (StateResult result in stateResults)
{
    if (!outputMachineGroups.TryGetValue(result.MachineKey, out List<hkbStateMachine>? outputGroup) || outputGroup.Count != 1)
        throw new InvalidDataException($"Output state machine is not unique: {result.MachineKey}");
    hkbStateMachine output = outputGroup[0];
    List<string> actual = output.m_states
        .OfType<hkbStateMachine.StateInfo>()
        .Where(state => Matches(state.m_name, statePrefixes))
        .Select(StateKey)
        .ToList();
    List<string> expected = providerMachines[result.MachineKey].m_states
        .OfType<hkbStateMachine.StateInfo>()
        .Where(state => Matches(state.m_name, statePrefixes))
        .Select(StateKey)
        .ToList();
    if (!expected.SequenceEqual(actual, StringComparer.Ordinal))
        throw new InvalidDataException($"Readback owned state mismatch in {result.MachineKey}.");
}

var report = new
{
    Schema = "EldenNR.BehaviorGraphMerge.v1",
    Mode = mode,
    Registry = registryPath,
    Target = FileRecord(targetPath),
    Provider = FileRecord(providerPath),
    Output = FileRecord(outputPath),
    TargetObjectCountBefore = targetObjectsBefore.Count,
    OutputObjectCount = outputObjects.Count,
    ClipReferencesAdded = totalClipReferencesAdded,
    OwnedStatesAdded = stateResults.Sum(result => result.AddedCount),
    SelectorResults = selectorResults,
    StateResults = stateResults,
    ReadbackVerified = true,
};
Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }), new UTF8Encoding(false));
Console.WriteLine($"Output: {outputPath}");
Console.WriteLine($"Report: {reportPath}");
return 0;

static List<string> MergeOwnedByProviderOrder<T>(
    IReadOnlyList<T?> provider,
    List<T?> target,
    Func<T?, bool> isOwned,
    Func<T?, string> keyOf,
    string ownerKey) where T : class
{
    List<string> providerKeys = provider.Select(item => isOwned(item) ? $"<owned:{keyOf(item)}>" : keyOf(item)).ToList();
    List<string> targetKeys = target.Select(keyOf).ToList();
    List<(int Provider, int Target)> anchors = LongestCommonSubsequence(providerKeys, targetKeys);
    if (anchors.Count == 0 && target.Count > 0)
        throw new InvalidDataException($"No stable sequence anchors found for {ownerKey}.");

    var added = new List<string>();
    int inserted = 0;
    foreach ((T? item, int providerIndex) in provider.Select((item, index) => (item, index)))
    {
        if (!isOwned(item)) continue;
        string itemKey = keyOf(item);
        if (target.Any(existing => keyOf(existing) == itemKey))
            throw new InvalidDataException($"Owned item collision in {ownerKey}: {itemKey}");

        (int Provider, int Target)? nextAnchor = null;
        foreach ((int Provider, int Target) anchor in anchors)
        {
            if (anchor.Provider <= providerIndex) continue;
            nextAnchor = anchor;
            break;
        }
        int insertionIndex = nextAnchor is not null
            ? nextAnchor.Value.Target + inserted
            : target.Count;
        target.Insert(insertionIndex, item);
        inserted++;
        added.Add(itemKey);
    }
    return added;
}

static List<(int Provider, int Target)> LongestCommonSubsequence(IReadOnlyList<string> provider, IReadOnlyList<string> target)
{
    int[,] lengths = new int[provider.Count + 1, target.Count + 1];
    for (int i = provider.Count - 1; i >= 0; i--)
        for (int j = target.Count - 1; j >= 0; j--)
            lengths[i, j] = provider[i] == target[j]
                ? lengths[i + 1, j + 1] + 1
                : Math.Max(lengths[i + 1, j], lengths[i, j + 1]);

    var result = new List<(int Provider, int Target)>();
    int providerIndex = 0;
    int targetIndex = 0;
    while (providerIndex < provider.Count && targetIndex < target.Count)
    {
        if (provider[providerIndex] == target[targetIndex])
        {
            result.Add((providerIndex, targetIndex));
            providerIndex++;
            targetIndex++;
        }
        else if (lengths[providerIndex + 1, targetIndex] >= lengths[providerIndex, targetIndex + 1])
            providerIndex++;
        else
            targetIndex++;
    }
    return result;
}

static Dictionary<string, List<T>> MultiIndex<T>(IEnumerable<T> values, Func<T, string> keyOf)
{
    var result = new Dictionary<string, List<T>>(StringComparer.Ordinal);
    foreach (T value in values)
    {
        string key = keyOf(value);
        if (!result.TryGetValue(key, out List<T>? group))
            result[key] = group = [];
        group.Add(value);
    }
    return result;
}

static bool Matches(string? value, IReadOnlyList<string> prefixes) =>
    value is not null && prefixes.Any(prefix => value.StartsWith(prefix, StringComparison.OrdinalIgnoreCase));

static string SelectorKey(CustomManualSelectorGenerator value) =>
    $"{value.m_name}|anim={value.m_animId}|user={value.m_userData}|offset={(int)value.m_offsetType}";

static string MachineKey(hkbStateMachine value) =>
    $"{value.m_name}|start={value.m_startStateId}|user={value.m_userData}";

static string StateKey(hkbStateMachine.StateInfo value) =>
    $"{value.m_name}|state={value.m_stateId}";

static string GeneratorKey(hkbGenerator? value) => value switch
{
    null => "<null>",
    hkbClipGenerator clip => $"{value.GetType().Name}|{value.m_name}|user={value.m_userData}|animation={clip.m_animationName}|internal={clip.m_animationInternalId}",
    CustomManualSelectorGenerator selector => $"{value.GetType().Name}|{SelectorKey(selector)}",
    _ => $"{value.GetType().Name}|{value.m_name}|user={value.m_userData}"
};

static string GeneratorAnchorKey(hkbGenerator? value) => value switch
{
    null => "<null>",
    hkbClipGenerator clip => $"{value.GetType().Name}|{value.m_name}|animation={clip.m_animationName}",
    CustomManualSelectorGenerator selector => $"{value.GetType().Name}|{SelectorKey(selector)}",
    _ => $"{value.GetType().Name}|{value.m_name}|user={value.m_userData}"
};

static object FileRecord(string path) => new
{
    Path = path,
    Length = new FileInfo(path).Length,
    Sha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))),
};

record SelectorResult(string Key, string Status, int ProviderOwnedDirectCount, int AddedCount, IReadOnlyList<string> Added);
record StateResult(string MachineKey, int AddedCount, IReadOnlyList<string> Added);
