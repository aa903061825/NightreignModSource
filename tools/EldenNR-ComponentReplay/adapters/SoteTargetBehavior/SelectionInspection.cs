using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using System.Collections;
using System.Reflection;
using System.Text.Json;

static partial class Tool
{
    // Inspect only this accepted recipe's two states and one selector. Normalize
    // remappable table indices by their actual names, and preserve every other
    // serialized field in the closure. Unknown/cyclic shapes are rejected.
    static object? SemanticValue(GraphData graph, hkbStateMachine machine, object? value,
        HashSet<object> stack, bool sharedStart = false)
    {
        if (value is null) return null;
        Type type = value.GetType();
        if (type.IsEnum) return Convert.ToInt64(value);
        if (value is float single) return new { FloatBits = BitConverter.SingleToInt32Bits(single) };
        if (value is double dbl) return new { DoubleBits = BitConverter.DoubleToInt64Bits(dbl) };
        if (type.IsPrimitive || value is string || value is decimal) return value;
        if (value is IEnumerable items && value is not IHavokObject)
            return items.Cast<object?>().Select(v => SemanticValue(graph, machine, v, stack, sharedStart)).ToArray();
        if (value is not IHavokObject) throw new InvalidDataException("Unrecognized semantic value " + type.FullName);
        if (sharedStart && value is CustomManualSelectorGenerator shared && shared.m_name == "DrawStanceRightStart_CMSG00")
            return new { Type = type.FullName, SharedReference = shared.m_name, Core = CmsgCoreSignature(shared) };
        if (!stack.Add(value)) throw new InvalidDataException("Cyclic selected state closure: " + type.FullName);
        try
        {
            var data = new SortedDictionary<string, object?> { ["Type"] = type.FullName };
            var fields = type.GetFields(BindingFlags.Public | BindingFlags.Instance).Where(f => f.Name.StartsWith("m_")).Select(f => (Name:f.Name, Value:f.GetValue(value)));
            var properties = type.GetProperties().Where(p => p.CanRead && p.Name.StartsWith("m_") && p.GetIndexParameters().Length == 0).Select(p => (Name:p.Name, Value:p.GetValue(value)));
            foreach (var p in fields.Concat(properties).GroupBy(p => p.Name).Select(g => g.Single()))
            {
                object? field = p.Value;
                string? category = p.Name switch
                {
                    "m_animationInternalId" => "animation",
                    "m_eventId" or "m_enterEventId" or "m_exitEventId" or "m_endOfClipEventId" => "event",
                    "m_id" when value is hkbEventProperty => "event",
                    "m_variableIndex" when value is hkbVariableBindingSet.Binding b => b.m_bindingType == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_CHARACTER_PROPERTY ? "property" : "variable",
                    "m_toStateId" => "state",
                    _ => null
                };
                if (category is not null && field is not null)
                {
                    int index = Convert.ToInt32(field);
                    if (index < 0) data[p.Name] = index;
                    else if (category == "state")
                    {
                        var states = machine.m_states.Where(s => s is not null && s.m_stateId == index).ToArray();
                        if (states.Length != 1) throw new InvalidDataException("Unresolved state reference " + index);
                        data[p.Name] = states[0].m_name;
                    }
                    else
                    {
                        var names = category switch { "animation" => graph.Strings.m_animationNames, "event" => graph.Strings.m_eventNames, "property" => graph.Strings.m_characterPropertyNames, _ => graph.Strings.m_variableNames };
                        if (index >= names.Count || names[index] is null) throw new InvalidDataException("Unresolved " + category + " reference " + index);
                        data[p.Name] = names[index];
                    }
                }
                else data[p.Name] = SemanticValue(graph, machine, field, stack, sharedStart);
            }
            return data;
        }
        finally { stack.Remove(value); }
    }

    public static int InspectSelection(string registryPath, string graphPath, string reportPath)
    {
        GraphData graph = Load(HavokTypeRegistry.Load(Path.GetFullPath(registryPath)), graphPath, "Selection");
        var records = new List<object>();
        foreach (var selection in new[] {
            (Machine:"DrawStanceRight_Upper_SM", Id:3, Name:"DrawStanceHalfRightAttackLight_Upper", Event:"W_DrawStanceHalfRightAttackLight_Upper"),
            (Machine:"SwordArtsStance_SM", Id:14, Name:"DrawStanceRightAttackHeavyCancel", Event:"W_DrawStanceRightAttackHeavyCancel"),
            (Machine:"DrawStanceRight_Upper_SM", Id:0, Name:"DrawStanceRightStart_Upper", Event:"") })
        {
            var machine = StateMachine(graph, selection.Machine);
            var hits = machine.m_states.Where(s => s is not null && (s.m_stateId == selection.Id || s.m_name == selection.Name)).ToArray();
            if (hits.Length > 1 || hits.Length == 1 && (hits[0].m_stateId != selection.Id || hits[0].m_name != selection.Name))
                throw new InvalidDataException("State ID/name collision: " + selection);
            var state = hits.SingleOrDefault();
            var events = machine.m_wildcardTransitions?.m_transitions.Where(t => t.m_eventId >= 0 && t.m_eventId < graph.Strings.m_eventNames.Count && graph.Strings.m_eventNames[t.m_eventId] == selection.Event).ToArray() ?? [];
            records.Add(new { selection.Machine, selection.Id, selection.Name, Present = state is not null,
                GeneratorType = state?.m_generator?.GetType().Name, GeneratorName = state?.m_generator?.m_name,
                State = state is null ? null : SemanticValue(graph, machine, state, new HashSet<object>(ReferenceEqualityComparer.Instance), selection.Id == 0),
                Wildcards = events.Select(t => SemanticValue(graph, machine, t, new HashSet<object>(ReferenceEqualityComparer.Instance))).ToArray() });
        }
        File.WriteAllText(reportPath, JsonSerializer.Serialize(new { GraphSha256 = graph.Sha256, States = records }, new JsonSerializerOptions { WriteIndented = true }));
        return 0;
    }
}
