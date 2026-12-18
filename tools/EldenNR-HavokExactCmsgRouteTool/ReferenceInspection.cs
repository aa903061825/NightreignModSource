using HKLib.hk2018;
using System.Collections;
using System.Collections.Concurrent;
using System.Reflection;
using System.Runtime.CompilerServices;

namespace EldenNR.HavokExactCmsgRouteTool;

internal static partial class Program
{
    private static readonly ConditionalWeakTable<GraphView, ObjectReferenceIndex> ReferenceIndexes = new();

    private static ObjectReferenceIndex References(GraphView graph) =>
        ReferenceIndexes.GetValue(graph, value => new ObjectReferenceIndex(value));

    private static readonly ConcurrentDictionary<Type, FieldInfo[]> FieldsByType = new();
    private static FieldInfo[] InstanceFields(Type type) => FieldsByType.GetOrAdd(type, value => value
        .GetFields(BindingFlags.Instance | BindingFlags.Public)
        .OrderBy(field => field.Name, StringComparer.Ordinal).ToArray());

    private sealed class ObjectReferenceIndex
    {
        private readonly Dictionary<IHavokObject, int> indexes = new(ReferenceEqualityComparer.Instance);
        private readonly GraphView graph;
        private readonly List<IHavokObject> objects;
        public ObjectReferenceIndex(GraphView graph)
        {
            this.graph = graph;
            objects = graph.Objects.ToList();
            for (int index = 0; index < graph.Objects.Count; index++)
                if (!indexes.TryAdd(graph.Objects[index], index))
                    throw new InvalidDataException("ReadAllObjects returned a repeated object identity.");
            // Inline Havok values (for example hkPropertyBag) are absent from
            // ReadAllObjects. Give them extra IDs while preserving every file
            // object index; their outgoing references still participate in reachability.
            for (int index = 0; index < objects.Count; index++)
                foreach (IHavokObject value in InstanceFields(objects[index].GetType())
                    .SelectMany(field => ValueObjects(field.GetValue(objects[index]))))
                    if (indexes.TryAdd(value, objects.Count)) objects.Add(value);
        }

        public int? Index(IHavokObject? value) => value is null ? null :
            indexes.TryGetValue(value, out int index) ? index :
            throw new InvalidDataException("Object reference is absent from ReadAllObjects: " + value.GetType().FullName);

        private static IEnumerable<IHavokObject> ValueObjects(object? value)
        {
            if (value is IHavokObject havok)
                yield return havok;
            else if (value is IEnumerable sequence && value is not string)
                foreach (object? item in sequence)
                    foreach (IHavokObject child in ValueObjects(item))
                        yield return child;
        }

        public int[] Outgoing(IHavokObject value, string? exceptField = null) => InstanceFields(value.GetType())
            .Where(field => !string.Equals(field.Name, exceptField, StringComparison.Ordinal))
            .SelectMany(field => ValueObjects(field.GetValue(value))).Select(item => Index(item)!.Value).Distinct().Order().ToArray();

        public object Snapshot() => new
        {
            Schema = "EldenNR.HavokObjectReferences.v1",
            RootObjectIndex = Index(graph.Root),
            InlineObjectIndicesStart = graph.Objects.Count,
            ObjectTypes = objects.Select(value => value.GetType().FullName).ToArray(),
            ClipObjectIndices = graph.Objects.OfType<hkbClipGenerator>().Select(Index).ToArray(),
            Edges = objects.Select((value, index) => new { index, refs = Outgoing(value) })
                .Where(item => item.refs.Length != 0)
                .Select(item => new[] { item.index }.Concat(item.refs).ToArray()).ToArray()
        };
    }
}
