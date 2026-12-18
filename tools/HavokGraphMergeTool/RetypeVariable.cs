using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Collections;
using System.Reflection;
using System.Security.Cryptography;

// Turns graph variables that nothing reads (e.g. the unused Debug01–Debug20 vector slots)
// into integer route variables shaped like a native template, so ported content can bind
// selectors to them without appending VariableNameId entries.
internal static class RetypeVariable
{
    static void Need(bool ok, string message) { if (!ok) throw new InvalidDataException(message); }

    static bool References(object owner, int vi, HashSet<object> seen)
    {
        if (owner is null || owner is string || owner.GetType().IsPrimitive || owner.GetType().IsEnum) return false;
        if (!seen.Add(owner)) return false;
        if (owner is hkbVariableBindingSet.Binding b && b.m_variableIndex == vi
            && b.m_bindingType == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE) return true;
        foreach (var f in owner.GetType().GetFields(BindingFlags.Instance | BindingFlags.Public))
        {
            var v = f.GetValue(owner);
            if (f.Name.Contains("variableIndex", StringComparison.OrdinalIgnoreCase) && v is int i && i == vi) return true;
            if (v is IList list) { foreach (var x in list) if (x is not null && References(x, vi, seen)) return true; }
            else if (v is IHavokObject || (v is not null && v.GetType().IsClass && v.GetType().Namespace == typeof(hkbBehaviorGraph).Namespace))
                if (References(v, vi, seen)) return true;
        }
        return false;
    }

    public static int Run(string registryPath, string inputPath, string templateName, string names, string outputPath)
    {
        Need(!File.Exists(outputPath), "output already exists");
        var registry = HavokTypeRegistry.Load(registryPath);
        var objects = new HavokBinarySerializer(registry).ReadAllObjects(inputPath).ToList();
        var data = objects.OfType<hkbBehaviorGraph>().Single().m_data!;
        var strings = data.m_stringData!;
        var initials = data.m_variableInitialValues!;
        int ti = strings.m_variableNames.IndexOf(templateName);
        Need(ti >= 0 && strings.m_variableNames.Count(n => n == templateName) == 1, "template missing or ambiguous");
        Need(data.m_variableInfos[ti].m_type is hkbVariableInfo.VariableType.VARIABLE_TYPE_INT8
            or hkbVariableInfo.VariableType.VARIABLE_TYPE_INT16 or hkbVariableInfo.VariableType.VARIABLE_TYPE_INT32, "template must be a signed integer");
        Need(initials.m_wordVariableValues[ti].m_value == 0, "template initial must be 0");
        var targets = names.Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries);
        Need(targets.Length > 0 && targets.Distinct().Count() == targets.Length, "names");
        foreach (var name in targets)
        {
            int vi = strings.m_variableNames.IndexOf(name);
            Need(vi >= 0 && strings.m_variableNames.Count(n => n == name) == 1, "variable missing or ambiguous: " + name);
            Need(!objects.Any(o => References(o, vi, new HashSet<object>(ReferenceEqualityComparer.Instance))), "variable has consumers: " + name);
            data.m_variableInfos[vi].m_type = data.m_variableInfos[ti].m_type;
            data.m_variableInfos[vi].m_role.m_role = data.m_variableInfos[ti].m_role.m_role;
            data.m_variableInfos[vi].m_role.m_flags = data.m_variableInfos[ti].m_role.m_flags;
            data.m_variableBounds[vi].m_min.m_value = data.m_variableBounds[ti].m_min.m_value;
            data.m_variableBounds[vi].m_max.m_value = data.m_variableBounds[ti].m_max.m_value;
            initials.m_wordVariableValues[vi].m_value = 0;
        }
        new HavokBinarySerializer(registry).Write((IHavokObject)CmsgOffsetWrapper.Root(objects), outputPath);
        var back = new HavokBinarySerializer(registry).ReadAllObjects(outputPath).OfType<hkbBehaviorGraph>().Single().m_data!;
        foreach (var name in targets)
        {
            int vi = back.m_stringData!.m_variableNames.IndexOf(name);
            Need(back.m_variableInfos[vi].m_type == data.m_variableInfos[ti].m_type
                && back.m_variableBounds[vi].m_max.m_value == data.m_variableBounds[ti].m_max.m_value
                && back.m_variableInitialValues!.m_wordVariableValues[vi].m_value == 0, "readback: " + name);
        }
        Console.WriteLine($"Retyped {targets.Length} unused variables as {data.m_variableInfos[ti].m_type} like {templateName}; readback PASS; sha256 {Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(outputPath))).ToLowerInvariant()}");
        return 0;
    }
    // Every manual selector whose selectedGeneratorIndex is bound to a variable: the route
    // consumers PortKit's route-chain gate pairs with the HKS producers.
    public static int ListSelectorBindings(string registryPath, string inputPath, string outputPath)
    {
        var objects = new HavokBinarySerializer(HavokTypeRegistry.Load(registryPath)).ReadAllObjects(inputPath).ToList();
        var names = objects.OfType<hkbBehaviorGraph>().Single().m_data!.m_stringData!.m_variableNames;
        var rows = new List<object>();
        foreach (var m in objects.OfType<hkbManualSelectorGenerator>())
            foreach (var b in m.m_variableBindingSet?.m_bindings ?? [])
                if (b.m_memberPath == "selectedGeneratorIndex" && b.m_bindingType == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE)
                    rows.Add(new { Selector = m.m_name, Variable = b.m_variableIndex >= 0 && b.m_variableIndex < names.Count ? names[b.m_variableIndex] : null,
                        b.m_variableIndex, Generators = m.m_generators.Count });
        File.WriteAllText(outputPath, System.Text.Json.JsonSerializer.Serialize(new { Schema = "EldenNR.SelectorBindings.v1", Bindings = rows }));
        Console.WriteLine($"{rows.Count} bound manual selectors");
        return 0;
    }
}
