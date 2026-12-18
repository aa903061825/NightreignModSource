using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Text.Json;

namespace EldenNR.HavokExactCmsgRouteTool;

internal sealed record ClipFlagsChange(string ClipName, string AnimationName, sbyte ExpectedFlags,
    sbyte Flags, int ExpectedClipCount, List<string> ExpectedConsumerNames);
internal sealed record ClipFlagsPolicy(string Schema, string ExpectedTargetSha256,
    string ExpectedRegistrySha256, List<ClipFlagsChange> Changes);

internal static partial class Program
{
    private static int PatchClipFlags(string registryPath, string inputPath, string policyPath,
        string outputPath, string reportPath)
    {
        string registryFile = FullFile(registryPath, "Registry");
        string input = FullFile(inputPath, "Input");
        string output = Path.GetFullPath(outputPath);
        string report = Path.GetFullPath(reportPath);
        if (string.Equals(input, output, StringComparison.OrdinalIgnoreCase)
            || string.Equals(report, input, StringComparison.OrdinalIgnoreCase)
            || string.Equals(report, output, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Input, output, and report must be distinct.");
        var policy = JsonSerializer.Deserialize<ClipFlagsPolicy>(File.ReadAllText(FullFile(policyPath, "Policy")),
            new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
            ?? throw new InvalidDataException("Empty clip flag policy.");
        if (policy.Schema != "EldenNR.HavokExactCmsgRouteTool.ClipFlagsPolicy.v1"
            || policy.Changes.Count == 0
            || policy.Changes.Select(x => (x.ClipName, x.AnimationName)).Distinct().Count() != policy.Changes.Count)
            throw new InvalidDataException("Invalid clip flag policy schema or duplicate selectors.");
        RequireHash(Sha256File(input), policy.ExpectedTargetSha256, "Input");
        RequireHash(Sha256File(registryFile), policy.ExpectedRegistrySha256, "Registry");
        var registry = HavokTypeRegistry.Load(registryFile);
        var graph = LoadGraph(registry, input, "Target");
        var edits = new List<(hkbClipGenerator Clip, ClipFlagsChange Spec)>();
        foreach (var spec in policy.Changes)
        {
            var clips = graph.Objects.OfType<hkbClipGenerator>()
                .Where(c => c.m_name == spec.ClipName && c.m_animationName == spec.AnimationName).ToArray();
            if (spec.ExpectedClipCount < 1 || clips.Length != spec.ExpectedClipCount || spec.Flags == spec.ExpectedFlags)
                throw new InvalidDataException("Clip count or no-op flag policy: " + spec.ClipName);
            if (clips.Any(c => c.m_flags != spec.ExpectedFlags))
                throw new InvalidDataException("Clip flags preimage differs: " + spec.ClipName);
            var consumers = graph.Objects.OfType<CustomManualSelectorGenerator>()
                .Where(n => n.m_generators.Any(g => clips.Any(c => ReferenceEquals(c, g))))
                .Select(n => n.m_name).Distinct().OrderBy(x => x, StringComparer.Ordinal).ToArray();
            if (!consumers.SequenceEqual(spec.ExpectedConsumerNames.Distinct().OrderBy(x => x, StringComparer.Ordinal)))
                throw new InvalidDataException("Exact CMSG consumer set differs: " + spec.ClipName);
            edits.AddRange(clips.Select(c => (c, spec)));
        }
        foreach (var edit in edits) edit.Clip.m_flags = edit.Spec.Flags;
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);
        string temp = output + ".clip-flags-tmp";
        string comparison = report + ".complete-graph.json";
        try
        {
            using (var stream = File.Create(temp)) new HavokBinarySerializer(registry).Write(graph.Root, stream);
            var readback = LoadGraph(registry, temp, "Readback");
            foreach (var spec in policy.Changes)
            {
                var clips = readback.Objects.OfType<hkbClipGenerator>()
                    .Where(c => c.m_name == spec.ClipName && c.m_animationName == spec.AnimationName).ToArray();
                if (clips.Length != spec.ExpectedClipCount || clips.Any(c => c.m_flags != spec.Flags))
                    throw new InvalidDataException("Written clip flags/count differs: " + spec.ClipName);
            }
            CompareComplete(registryFile, input, temp, comparison, policy.Changes);
            using var check = JsonDocument.Parse(File.ReadAllText(comparison));
            if (!check.RootElement.GetProperty("equal").GetBoolean())
                throw new InvalidDataException("Undeclared graph change: " + File.ReadAllText(comparison));
            RequireHash(Sha256File(input), policy.ExpectedTargetSha256, "Protected input after readback");
            File.Move(temp, output, true);
            Directory.CreateDirectory(Path.GetDirectoryName(report)!);
            File.WriteAllText(report, JsonSerializer.Serialize(new
            {
                schema = "EldenNR.HavokExactCmsgRouteTool.ClipFlagsReport.v1", status = "PASS",
                input, inputSha256 = policy.ExpectedTargetSha256, output, outputSha256 = Sha256File(output),
                changedClipObjects = edits.Count, changes = policy.Changes,
                completeTypedGraphAndSharingVerified = true,
                preserved = "All unselected typed values, reference sharing, animation table values, clip timing, binding and triggers",
                comparisonReport = comparison
            }, new JsonSerializerOptions { WriteIndented = true }));
            Console.WriteLine("ClipFlagsPatch|PASS|Objects=" + edits.Count + "|Report=" + report);
            return 0;
        }
        finally { if (File.Exists(temp)) File.Delete(temp); }
    }
}
