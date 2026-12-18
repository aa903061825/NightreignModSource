using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using System.Collections;
using System.Text.Json;

namespace EldenNR.HavokExactCmsgRouteTool;

internal static partial class Program
{
    // Compare rooted typed values and reference sharing, ignoring only physical
    // object storage addresses/order. Unknown or unreachable objects fail closed.
    private static int CompareComplete(string registryPath, string leftPath, string rightPath, string reportPath, IReadOnlyList<ClipFlagsChange>? allowedClipFlags = null)
    {
        var registry = HavokTypeRegistry.Load(FullFile(registryPath, "Registry"));
        var left = LoadGraph(registry, leftPath, "Left");
        var right = LoadGraph(registry, rightPath, "Right");
        var forward = new Dictionary<IHavokObject, IHavokObject>(ReferenceEqualityComparer.Instance);
        var reverse = new Dictionary<IHavokObject, IHavokObject>(ReferenceEqualityComparer.Instance);
        string? failure = null;
        bool Fail(string path, string reason) { failure ??= path + ": " + reason; return false; }
        bool Equal(object? a, object? b, string path)
        {
            if (a is null || b is null) return a is null && b is null || Fail(path, "null differs");
            var type = a.GetType();
            if (type != b.GetType()) return Fail(path, "type differs");
            if (a is float af) return BitConverter.SingleToInt32Bits(af) == BitConverter.SingleToInt32Bits((float)b) || Fail(path, "float bits differ");
            if (a is double ad) return BitConverter.DoubleToInt64Bits(ad) == BitConverter.DoubleToInt64Bits((double)b) || Fail(path, "double bits differ");
            if (type.IsPrimitive || type.IsEnum || a is string || a is decimal)
                return a.Equals(b) || Fail(path, "value differs");
            if (a is IHavokObject ha)
            {
                var hb = (IHavokObject)b;
                if (forward.TryGetValue(ha, out var mapped))
                    return ReferenceEquals(mapped, hb) || Fail(path, "shared reference differs");
                if (reverse.ContainsKey(hb)) return Fail(path, "distinct objects collapsed");
                forward.Add(ha, hb); reverse.Add(hb, ha);
            }
            if (a is IEnumerable ea && b is IEnumerable eb)
            {
                var ai = ea.GetEnumerator(); var bi = eb.GetEnumerator(); int i = 0;
                while (true)
                {
                    bool am = ai.MoveNext(), bm = bi.MoveNext();
                    if (am != bm) return Fail(path, "sequence length differs");
                    if (!am) return true;
                    if (!Equal(ai.Current, bi.Current, path + "[" + i++ + "]")) return false;
                }
            }
            var fields = InstanceFields(type);
            if (fields.Length == 0 && a is not IHavokObject) return Fail(path, "unsupported fieldless value " + type.FullName);
            foreach (var field in fields)
            {
                if (a is hkbBehaviorGraphStringData && field.Name == "m_animationNames")
                {
                    if (!left.Strings.m_animationNames.OrderBy(x => x, StringComparer.Ordinal)
                        .SequenceEqual(right.Strings.m_animationNames.OrderBy(x => x, StringComparer.Ordinal)))
                        return Fail(path + ".m_animationNames", "animation string multiset differs");
                    continue;
                }
                if (a is hkbClipGenerator ac && b is hkbClipGenerator bc && field.Name == "m_animationInternalId")
                {
                    if (ResolveAnimationTableValue(left, ac) != ResolveAnimationTableValue(right, bc))
                        return Fail(path + ".m_animationInternalId", "resolved animation differs");
                    continue;
                }
                if (field.Name == "m_flags" && a is hkbClipGenerator flagA && b is hkbClipGenerator flagB && allowedClipFlags is not null)
                {
                    var change = allowedClipFlags.SingleOrDefault(x => x.ClipName == flagA.m_name && x.AnimationName == flagA.m_animationName);
                    if (change is not null)
                    {
                        if (flagA.m_flags != change.ExpectedFlags || flagB.m_flags != change.Flags)
                            return Fail(path + ".m_flags", "declared exact flag transition differs");
                        continue;
                    }
                }
                if (!Equal(field.GetValue(a), field.GetValue(b), path + "." + field.Name)) return false;
            }
            return true;
        }
        bool equal = Equal(left.Root, right.Root, "$root");
        int leftUnreachable = left.Objects.Count(x => !forward.ContainsKey(x));
        int rightUnreachable = right.Objects.Count(x => !reverse.ContainsKey(x));
        if (equal && (leftUnreachable != 0 || rightUnreachable != 0))
            equal = Fail("$objects", "unreachable serialized objects require explicit comparison");
        var report = new { equal, verification = allowedClipFlags is null ? "COMPLETE_TYPED_HAVOK_GRAPH_AND_REFERENCE_SHARING" : "COMPLETE_TYPED_GRAPH_WITH_EXACT_DECLARED_FLAG_DELTAS", failure,
            allowedClipFlagChanges = allowedClipFlags,
            leftSha256 = left.Sha256, rightSha256 = right.Sha256,
            comparedObjects = forward.Count, leftUnreachable, rightUnreachable,
            normalization = "Animation string table order only; complete multiset and typed clip references preserved" };
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        return 0;
    }
}
