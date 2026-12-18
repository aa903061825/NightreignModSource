using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Collections;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;

// Read-only semantic inventory. Numeric symbol references are resolved through
// the graph's own tables; raw indices are retained only as diagnostic evidence.
internal static class NamedSemanticGraph
{
    static readonly JsonSerializerOptions Json = new() { WriteIndented = true };
    static readonly Dictionary<Type, FieldInfo[]> FieldCache = new();
    static FieldInfo[] Fields(Type t) {
        if (!FieldCache.TryGetValue(t, out var f)) FieldCache[t] = f = t.GetFields(BindingFlags.Instance | BindingFlags.Public).OrderBy(x => x.Name, StringComparer.Ordinal).ToArray();
        return f;
    }
    static string Hash(object? v) => Convert.ToHexString(SHA256.HashData(JsonSerializer.SerializeToUtf8Bytes(v))).ToLowerInvariant();
    static string FileHash(string p) => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(p))).ToLowerInvariant();

    sealed class View
    {
        public readonly List<IHavokObject> Objects;
        public readonly hkbBehaviorGraph Graph;
        public readonly hkbBehaviorGraphStringData Strings;
        public readonly Dictionary<object, int> Index = new(ReferenceEqualityComparer.Instance);
        public readonly Dictionary<object, string> Keys = new(ReferenceEqualityComparer.Instance);
        public readonly List<Dictionary<string, object?>> References = new();
        public View(string registry, string input) {
            Objects = new HavokBinarySerializer(HavokTypeRegistry.Load(registry)).ReadAllObjects(input).ToList();
            Graph = Objects.OfType<hkbBehaviorGraph>().Single(); Strings = Graph.m_data!.m_stringData!;
            for (int i = 0; i < Objects.Count; i++) Index[Objects[i]] = i;
            foreach (var node in Objects.OfType<hkbNode>()) Keys[node] = node.GetType().Name + ":" + (node.m_name ?? "<unnamed>");
            foreach (var machine in Objects.OfType<hkbStateMachine>()) foreach (var state in machine.m_states.Where(s => s != null))
                Keys[state!] = "STATE:" + machine.m_name + ":" + state!.m_name;
        }
        public int? Id(object? o) => o != null && Index.TryGetValue(o, out var n) ? n : null;
        public object Symbol(string table, int index, string unit, string path) {
            IList names = table switch { "Variable" => Strings.m_variableNames, "CharacterProperty" => Strings.m_characterPropertyNames, "Event" => Strings.m_eventNames, "Animation" => Strings.m_animationNames, _ => throw new InvalidDataException(table) };
            bool valid = index >= 0 && index < names.Count;
            object name = valid ? names[index] ?? "<null>" : index < 0 ? "<sentinel:" + index + ">" : "<invalid:" + index + ">";
            References.Add(new() { ["Unit"] = unit, ["Path"] = path, ["Table"] = table, ["Index"] = index, ["Name"] = name, ["Valid"] = valid, ["Sentinel"] = index < 0 });
            return new SortedDictionary<string, object?> { ["Table"] = table, ["Name"] = name };
        }
        public object? Value(object? value, object? root, string unit, string path, Dictionary<object, string> seen) {
            if (value == null || value is string || value is bool || value is char) return value;
            var type = value.GetType();
            if (value is float f) return new { FloatBits = BitConverter.SingleToInt32Bits(f) };
            if (value is double d) return new { DoubleBits = BitConverter.DoubleToInt64Bits(d) };
            if (type.IsEnum) return Convert.ToInt64(value);
            if (type.IsPrimitive || value is decimal) return value;
            if (!ReferenceEquals(value, root) && Keys.TryGetValue(value, out string? key)) return new { Ref = key };
            if (seen.TryGetValue(value, out var prior)) return new { LocalReference = prior };
            seen[value] = path;
            if (value is IList list) return list.Cast<object?>().Select((x, i) => Value(x, root, unit, path + "[" + i + "]", seen)).ToArray();
            var result = new SortedDictionary<string, object?> { ["$type"] = type.FullName };
            foreach (var field in Fields(type)) {
                if (value is hkbBehaviorGraph && field.Name == "m_data") { result[field.Name] = "<named-symbol-tables>"; continue; }
                object? x = field.GetValue(value); string p = path.Length == 0 ? field.Name : path + "." + field.Name;
                string? table = null;
                if (value is hkbClipGenerator && field.Name == "m_animationInternalId") table = "Animation";
                else if (value is hkbVariableBindingSet.Binding b && field.Name == "m_variableIndex") table = b.m_bindingType == hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE ? "Variable" : "CharacterProperty";
                else if (field.Name.EndsWith("EventId", StringComparison.OrdinalIgnoreCase) && x is not bool && x != null && x.GetType().IsPrimitive) table = "Event";
                else if (field.Name == "m_id" && (type.Name == "hkbEvent" || type.Name == "hkbEventBase" || type.Name == "hkbEventProperty")) table = "Event";
                else if (field.Name.EndsWith("VariableIndex", StringComparison.Ordinal) && x != null && x.GetType().IsPrimitive) table = "Variable";
                if (table != null) result[field.Name] = Symbol(table, Convert.ToInt32(x), unit, p);
                else if (field.Name == "m_eventIds" && x is IList ids) result[field.Name] = ids.Cast<object>().Select((id, i) => Symbol("Event", Convert.ToInt32(id), unit, p + "[" + i + "]")).ToArray();
                else result[field.Name] = Value(x, root, unit, p, seen);
            }
            return result;
        }
        public object? Snapshot(object x, string unit) => Value(x, x, unit, "", new(ReferenceEqualityComparer.Instance));
        public List<object> GeneratorChildren(object root) {
            var result = new List<object>(); var seen = new HashSet<object>(ReferenceEqualityComparer.Instance);
            void Visit(object? value, string path) {
                if (value == null || value is string || value.GetType().IsPrimitive || value.GetType().IsEnum) return;
                if (!ReferenceEquals(value, root) && value is hkbGenerator g) { result.Add(new { Path = path, ObjectIndex = Id(g), Key = Keys[g], Name = g.m_name, Type = g.GetType().Name }); return; }
                if (!seen.Add(value)) return;
                if (value is IList list) { for (int i = 0; i < list.Count; i++) Visit(list[i], path + "[" + i + "]"); return; }
                foreach (var f in Fields(value.GetType())) { if (value is hkbBehaviorGraph && f.Name == "m_data") continue; Visit(f.GetValue(value), path.Length == 0 ? f.Name : path + "." + f.Name); }
            }
            Visit(root, ""); return result;
        }
    }
    // Read-only type probe: callers must distinguish behavior graphs from
    // character/skeleton HKX members instead of guessing a conventional member ID.
    public static int Classify(string registry, string input, string output) {
        if (File.Exists(output)) throw new IOException("Output exists: " + output);
        var objects = new HavokBinarySerializer(HavokTypeRegistry.Load(registry)).ReadAllObjects(input).ToList();
        var report = new { Schema = "EldenNR.HavokMemberClassification.v1", InputSha256 = FileHash(input),
            BehaviorGraphCount = objects.OfType<hkbBehaviorGraph>().Count(),
            ObjectTypes = objects.GroupBy(o => o.GetType().Name).OrderBy(g => g.Key, StringComparer.Ordinal)
                .ToDictionary(g => g.Key, g => g.Count()) };
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);
        File.WriteAllText(output, JsonSerializer.Serialize(report, Json));
        Console.WriteLine($"HKX_CLASSIFIED behaviorGraphs={report.BehaviorGraphCount}"); return 0;
    }

    public static int Inspect(string registry, string input, string output) {
        if (File.Exists(output)) throw new IOException("Output exists: " + output);
        var v = new View(registry, input); var data = v.Graph.m_data!;
        var nodes = v.Keys.Select(row => { var fields = v.Snapshot(row.Key, row.Value); return new { ObjectIndex = v.Id(row.Key), Key = row.Value, Name = row.Key.GetType().GetField("m_name")?.GetValue(row.Key), Type = row.Key.GetType().Name, Fingerprint = Hash(fields), Fields = fields, GeneratorChildren = row.Key is hkbGenerator ? v.GeneratorChildren(row.Key) : new List<object>() }; }).ToArray();
        var states = v.Objects.OfType<hkbStateMachine>().SelectMany(m => m.m_states.Where(s => s != null).Select(s => new { Machine = m.m_name, Name = s!.m_name, StateId = s.m_stateId, Key = v.Keys[s], ObjectIndex = v.Id(s), GeneratorObjectIndex = v.Id(s.m_generator) })).ToArray();
        var variables = v.Strings.m_variableNames.Select((name, index) => new { Name = name, Index = index, Info = v.Snapshot(data.m_variableInfos[index], "VARIABLE:" + name), Bounds = v.Snapshot(data.m_variableBounds[index], "VARIABLE:" + name), Initial = v.Snapshot(data.m_variableInitialValues!.m_wordVariableValues[index], "VARIABLE:" + name) }).ToArray();
        var events = v.Strings.m_eventNames.Select((name, index) => new { Name = name, Index = index, Info = v.Snapshot(data.m_eventInfos[index], "EVENT:" + name) }).ToArray();
        var report = new { Schema = "EldenNR.NamedSemanticGraph.v1", RegistrySha256 = FileHash(registry), InputSha256 = FileHash(input), ObjectCount = v.Objects.Count,
            VariableNames = v.Strings.m_variableNames, EventNames = v.Strings.m_eventNames, AnimationNames = v.Strings.m_animationNames, CharacterPropertyNames = v.Strings.m_characterPropertyNames,
            Variables = variables, Events = events, Nodes = nodes, States = states, References = v.References,
            InvalidReferences = v.References.Where(r => !(bool)r["Valid"]! && !(bool)r["Sentinel"]!).ToArray() };
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);
        File.WriteAllText(output, JsonSerializer.Serialize(report, Json));
        Console.WriteLine($"NAMED_GRAPH_INSPECTED nodes={nodes.Length} references={v.References.Count}"); return 0;
    }
}
