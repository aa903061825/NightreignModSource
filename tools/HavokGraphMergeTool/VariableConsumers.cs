using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Collections;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;

// Read-only, explicit variable-to-consumer inspection. Graph-local indices are
// resolved by name; this does not assert that a variable is network replicated.
internal static class VariableConsumers
{
    static string Hash(string path) => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant();
    static string Name(object value) => value.GetType().GetField("m_name")?.GetValue(value) as string ?? "";
    static object Identity(object value) => new { Type = value.GetType().Name, Name = Name(value) };
    static FieldInfo[] Fields(object value) => value.GetType().GetFields(BindingFlags.Instance | BindingFlags.Public);

    public static int Inspect(string registryPath, string inputPath, string selectionPath, string reportPath)
    {
        string inputHash = Hash(inputPath), registryHash = Hash(registryPath);
        var selected = JsonSerializer.Deserialize<string[]>(File.ReadAllText(selectionPath))
            ?? throw new InvalidDataException("Variable selection is null");
        if (selected.Length == 0 || selected.Distinct(StringComparer.Ordinal).Count() != selected.Length)
            throw new InvalidDataException("Variable selection must be nonempty and unique");
        var objects = new HavokBinarySerializer(HavokTypeRegistry.Load(registryPath)).ReadAllObjects(inputPath).ToList();
        var graph = objects.OfType<hkbBehaviorGraph>().Single();
        var data = graph.m_data ?? throw new InvalidDataException("Missing graph data");
        var strings = data.m_stringData ?? throw new InvalidDataException("Missing graph strings");
        var initials = data.m_variableInitialValues ?? throw new InvalidDataException("Missing variable initial values");
        if (data.m_variableInfos.Count != strings.m_variableNames.Count || data.m_variableBounds.Count != strings.m_variableNames.Count
            || initials.m_wordVariableValues.Count != strings.m_variableNames.Count)
            throw new InvalidDataException("Variable metadata dimensions differ");
        var indices = selected.ToDictionary(name => name, name =>
        {
            var matches = strings.m_variableNames.Select((value, index) => new { value, index }).Where(x => x.value == name).ToArray();
            if (matches.Length != 1) throw new InvalidDataException("Missing or ambiguous variable: " + name);
            return matches[0].index;
        }, StringComparer.Ordinal);
        // Direct incoming references identify unnamed blend children without
        // traversing back into the entire behavior graph.
        var incoming = new Dictionary<object, List<object>>(ReferenceEqualityComparer.Instance);
        foreach (var owner in objects)
            foreach (var field in Fields(owner))
            {
                var value = field.GetValue(owner);
                void Add(object? child, string path)
                {
                    if (child is not IHavokObject) return;
                    if (!incoming.TryGetValue(child, out var edges)) incoming[child] = edges = [];
                    edges.Add(new { Owner = Identity(owner), Path = path });
                }
                if (value is IList list) for (int i = 0; i < list.Count; i++) Add(list[i], field.Name + "[" + i + "]");
                else Add(value, field.Name);
            }
        object Summary(object owner, string memberPath)
        {
            var direct = Fields(owner).SingleOrDefault(f => f.Name == "m_" + memberPath);
            object? current = direct?.GetValue(owner);
            if (current is not null && !(current is string || current is bool || current.GetType().IsPrimitive || current.GetType().IsEnum)) current = Identity(current);
            object? selector = owner is hkbManualSelectorGenerator manual ? new
            {
                manual.m_selectedGeneratorIndex, manual.m_selectedIndexCanChangeAfterActivate,
                manual.m_endOfClipEventId, HasIndexSelector = manual.m_indexSelector is not null,
                Children = manual.m_generators.Select((child, index) => new
                {
                    Index = index, Generator = child is null ? null : Identity(child),
                    LogicalAnimation = child is CustomManualSelectorGenerator cmsg ? (int?)cmsg.m_animId : null,
                    Offset = child is CustomManualSelectorGenerator cmsg2 ? (int?)cmsg2.m_offsetType : null
                }).ToArray()
            } : null;
            return new { Consumer = Identity(owner), MemberPath = memberPath, CurrentValue = current, Selector = selector,
                Incoming = incoming.TryGetValue(owner, out var edges) ? edges.ToArray() : [] };
        }
        var bindings = objects.SelectMany(owner => Fields(owner).Where(field => field.GetValue(owner) is hkbVariableBindingSet)
            .SelectMany(field => ((hkbVariableBindingSet)field.GetValue(owner)!).m_bindings.Select(binding => new { owner, binding }))).ToArray();
        foreach (var row in bindings)
            if (row.binding.m_bindingType == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE
                && (row.binding.m_variableIndex < 0 || row.binding.m_variableIndex >= strings.m_variableNames.Count))
                throw new InvalidDataException("Out-of-range variable binding on " + Name(row.owner));
        var rows = selected.Select(name =>
        {
            int index = indices[name];
            var consumers = bindings.Where(row => row.binding.m_bindingType == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE
                && row.binding.m_variableIndex == index).Select(row => new
                {
                    row.binding.m_variableIndex, row.binding.m_bitIndex,
                    BindingType = (int)row.binding.m_bindingType, Detail = Summary(row.owner, row.binding.m_memberPath ?? throw new InvalidDataException("Null binding member path"))
                }).ToArray();
            var sync = objects.OfType<hkbStateMachine>().Where(machine => machine.m_syncVariableIndex == index).Select(Identity).ToArray();
            return new { Name = name, Index = index, Info = data.m_variableInfos[index], Bounds = data.m_variableBounds[index],
                Initial = initials.m_wordVariableValues[index], Consumers = consumers, StateMachineSyncConsumers = sync };
        }).ToArray();
        if (Hash(inputPath) != inputHash || Hash(registryPath) != registryHash) throw new InvalidDataException("Input changed during inspection");
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(new
        {
            Schema = "EldenNR.HavokVariableConsumers.v1", InputSha256 = inputHash, RegistrySha256 = registryHash,
            VariableCount = strings.m_variableNames.Count, Selected = rows, Writes = 0, NetworkReplicationProven = false
        }, new JsonSerializerOptions { WriteIndented = true, IncludeFields = true }));
        Console.WriteLine($"Read-only variable consumers: {selected.Length} variables; input unchanged");
        return 0;
    }
}
