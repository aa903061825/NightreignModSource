using HKLib.hk2018;

namespace EldenNR.HavokExactCmsgRouteTool;

internal sealed record NamedVariableReference(string Status, string Kind, string? Name,
    int? VariableType, int? Role, int? RoleFlags, int? UnresolvedIndex);
internal sealed record NamedEventReference(string Status, string? Name, int? Flags, int? UnresolvedIndex);

internal static partial class Program
{
    private static string GraphDataFingerprint(GraphView graph) => ReferenceClosureFingerprint(graph.Graph.m_data!,
        (value, field) => value is hkbBehaviorGraphStringData && field == "m_animationNames");

    private static bool IsKnownEmptyPropertyBag(hkPropertyBag? bag) => bag is null
        || bag.GetType() == typeof(hkPropertyBag) && InstanceFields(bag.GetType()).Length == 0;

    private static object PropertyBagEvidence(hkPropertyBag? bag) => new
    {
        Type = bag?.GetType().FullName,
        Status = bag is null ? "NULL" : IsKnownEmptyPropertyBag(bag)
            ? "KNOWN_EMPTY_HKLIB_ASSERTS_SERIALIZED_ZERO" : "UNKNOWN_CONTENT_REJECTED",
        PublicFieldCount = bag is null ? 0 : InstanceFields(bag.GetType()).Length
    };

    private static void RequireKnownEmptyPropertyBag(hkPropertyBag? bag, string label)
    {
        if (!IsKnownEmptyPropertyBag(bag))
            throw new InvalidDataException(label + " has unknown property-bag content/type: " + bag?.GetType().FullName);
    }

    private static NamedVariableReference VariableReference(
        GraphView graph, hkbVariableBindingSet.Binding.BindingType bindingType, int index)
    {
        bool variable = bindingType == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE;
        bool property = bindingType == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_CHARACTER_PROPERTY;
        string kind = variable ? "VARIABLE" : property ? "CHARACTER_PROPERTY" : "UNSUPPORTED_BINDING_TYPE";
        if (!variable && !property) return new("UNRESOLVED", kind, null, null, null, null, index);
        if (index < 0) return new("NEGATIVE_SENTINEL", kind, null, null, null, null, index);
        var names = variable ? graph.Strings.m_variableNames : graph.Strings.m_characterPropertyNames;
        var infos = variable ? graph.Graph.m_data!.m_variableInfos : graph.Graph.m_data!.m_characterPropertyInfos;
        if (index >= names.Count || string.IsNullOrWhiteSpace(names[index]) || index >= infos.Count)
            return new("UNRESOLVED", kind, index < names.Count ? names[index] : null, null, null, null, index);
        if (names.Count(name => name == names[index]) != 1)
            return new("UNRESOLVED", kind, names[index], null, null, null, index);
        hkbVariableInfo info = infos[index];
        return new("RESOLVED", kind, names[index], (int)info.m_type, (int)info.m_role.m_role,
            (int)info.m_role.m_flags, null);
    }

    private static NamedEventReference EventReference(GraphView graph, int index)
    {
        if (index < 0) return new("NEGATIVE_SENTINEL", null, null, index);
        var names = graph.Strings.m_eventNames;
        var infos = graph.Graph.m_data!.m_eventInfos;
        if (index >= names.Count || string.IsNullOrWhiteSpace(names[index]) || index >= infos.Count)
            return new("UNRESOLVED", index < names.Count ? names[index] : null, null, index);
        if (names.Count(name => name == names[index]) != 1)
            return new("UNRESOLVED", names[index], null, index);
        return new("RESOLVED", names[index], (int)infos[index].m_flags, null);
    }

    private static int MapTypedBindingIndex(hkbVariableBindingSet.Binding binding,
        GraphView source, GraphView target, string label)
    {
        var sourceReference = VariableReference(source, binding.m_bindingType, binding.m_variableIndex);
        if (sourceReference.Status == "UNRESOLVED")
            throw new InvalidDataException(label + " has an unresolved/unsupported variable reference.");
        bool variable = binding.m_bindingType == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE;
        int index = MapNamedIndex(variable ? source.Strings.m_variableNames : source.Strings.m_characterPropertyNames,
            variable ? target.Strings.m_variableNames : target.Strings.m_characterPropertyNames, binding.m_variableIndex, label);
        var targetReference = VariableReference(target, binding.m_bindingType, index);
        if (sourceReference != targetReference)
            throw new InvalidDataException(label + " named variable/property type or role differs in target.");
        return index;
    }

    private static int MapTypedEventIndex(GraphView source, GraphView target, int index, string label)
    {
        var sourceReference = EventReference(source, index);
        if (sourceReference.Status == "UNRESOLVED")
            throw new InvalidDataException(label + " has an unresolved event reference.");
        int mapped = MapNamedIndex(source.Strings.m_eventNames, target.Strings.m_eventNames, index, label);
        if (sourceReference != EventReference(target, mapped))
            throw new InvalidDataException(label + " named event flags differ in target.");
        return mapped;
    }

    private static bool HasUnknownPropertyBag(hkbClipGenerator clip) =>
        !IsKnownEmptyPropertyBag(clip.m_propertyBag)
        || clip.m_variableBindingSet is not null && !IsKnownEmptyPropertyBag(clip.m_variableBindingSet.m_propertyBag)
        || clip.m_triggers is not null && !IsKnownEmptyPropertyBag(clip.m_triggers.m_propertyBag);

    private static bool HasUnresolvedDependencyReferences(GraphView graph, hkbClipGenerator clip) =>
        clip.m_variableBindingSet?.m_bindings.Any(binding =>
            VariableReference(graph, binding.m_bindingType, binding.m_variableIndex).Status == "UNRESOLVED") == true
        || clip.m_triggers?.m_triggers.Any(trigger => EventReference(graph, trigger.m_event.m_id).Status == "UNRESOLVED") == true;

    private static void RequireClipAuthorization(hkbClipGenerator clip, bool bindings, bool triggers, string label)
    {
        RequireKnownEmptyPropertyBag(clip.m_propertyBag, label);
        if (clip.m_variableBindingSet is not null)
        {
            RequireKnownEmptyPropertyBag(clip.m_variableBindingSet.m_propertyBag, label + "/bindings");
            if (!bindings) throw new InvalidDataException(label + " variable bindings require explicit AllowDeepBindings.");
        }
        if (clip.m_triggers is not null)
        {
            RequireKnownEmptyPropertyBag(clip.m_triggers.m_propertyBag, label + "/triggers");
            if (!triggers) throw new InvalidDataException(label + " triggers require explicit AllowDeepTriggers.");
            if (clip.m_triggers.m_triggers.Any(trigger => trigger.m_event.m_payload is not null))
                throw new InvalidDataException(label + " trigger payload deep cloning is not authorized.");
        }
    }

    private static object ClipDependencyEvidence(GraphView graph, hkbClipGenerator clip) => new
    {
        PropertyBags = new
        {
            Clip = PropertyBagEvidence(clip.m_propertyBag),
            VariableBindingSet = clip.m_variableBindingSet is null ? null : PropertyBagEvidence(clip.m_variableBindingSet.m_propertyBag),
            TriggerArray = clip.m_triggers is null ? null : PropertyBagEvidence(clip.m_triggers.m_propertyBag)
        },
        VariableBindings = BindingSnapshot(graph, clip),
        RawVariableBindingIndices = clip.m_variableBindingSet?.m_bindings.Select(value => value.m_variableIndex).ToArray(),
        Triggers = TriggerSnapshot(graph, clip),
        RawTriggerEventIndices = clip.m_triggers?.m_triggers.Select(value => value.m_event.m_id).ToArray()
    };
}
