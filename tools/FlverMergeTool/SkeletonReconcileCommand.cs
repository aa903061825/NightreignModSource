using SoulsFormats;
using System.Security.Cryptography;
using System.Text.Json;

public static class SkeletonReconcileCommand
{
    public sealed class Policy
    {
        public string ExpectedTargetSha256 { get; set; } = "";
        public string ExpectedSourceSha256 { get; set; } = "";
        public int ExpectedTargetCount { get; set; }
        public int ExpectedSourceCount { get; set; }
    }
    static string Hash(string p) => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(p)));
    static string Snapshot(FLVER2 m) => JsonSerializer.Serialize(new {
        Base = m.Skeletons.BaseSkeleton.Select(Bone), All = m.Skeletons.AllSkeletons.Select(Bone) });
    static object Bone(FLVER2.SkeletonSet.Bone b) => new { b.NodeIndex, b.ParentIndex, b.FirstChildIndex, b.NextSiblingIndex, b.PreviousSiblingIndex };
    static void Validate(FLVER2 m, int count)
    {
        if (m.Skeletons is null || m.Skeletons.BaseSkeleton.Count != count || m.Skeletons.AllSkeletons.Count != count)
            throw new InvalidDataException("Skeleton count gate failed.");
        foreach (var list in new[] { m.Skeletons.BaseSkeleton, m.Skeletons.AllSkeletons })
        {
            foreach (var b in list)
            {
                if (b.NodeIndex < 0 || b.NodeIndex >= m.Nodes.Count) throw new InvalidDataException("Invalid node index.");
                foreach (var i in new[] { b.ParentIndex, b.FirstChildIndex, b.NextSiblingIndex, b.PreviousSiblingIndex })
                    if (i < -1 || i >= list.Count) throw new InvalidDataException("Invalid skeleton relation.");
                var seen = new HashSet<int>();
                int parent = b.ParentIndex;
                while (parent >= 0)
                {
                    if (!seen.Add(parent)) throw new InvalidDataException("Skeleton parent cycle.");
                    parent = list[parent].ParentIndex;
                }
            }
        }
    }
    public static int Run(string targetPath, string sourcePath, string policyPath, string outputPath, string reportPath)
    {
        var paths = new[] { targetPath, sourcePath, policyPath, outputPath, reportPath }.Select(Path.GetFullPath).ToArray();
        if (paths.Distinct(StringComparer.OrdinalIgnoreCase).Count() != paths.Length || File.Exists(outputPath) || File.Exists(reportPath))
            throw new InvalidDataException("Inputs and outputs must be distinct; outputs must be new.");
        var p = JsonSerializer.Deserialize<Policy>(File.ReadAllText(policyPath)) ?? throw new InvalidDataException("Empty policy.");
        string th = Hash(targetPath), sh = Hash(sourcePath);
        if (!th.Equals(p.ExpectedTargetSha256, StringComparison.OrdinalIgnoreCase) || !sh.Equals(p.ExpectedSourceSha256, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Input hash gate failed.");
        var t = FLVER2.Read(targetPath); var s = FLVER2.Read(sourcePath);
        if (!t.Nodes.Select(n => n.Name).SequenceEqual(s.Nodes.Select(n => n.Name))) throw new InvalidDataException("Ordered node names differ.");
        Validate(t, p.ExpectedTargetCount); Validate(s, p.ExpectedSourceCount);
        byte[] canonical = t.Write(); var old = t.Skeletons; string before = Snapshot(t), expected = Snapshot(s);
        t.Skeletons = s.Skeletons;
        Directory.CreateDirectory(Path.GetDirectoryName(paths[3])!);
        string temp = paths[3] + ".tmp-" + Guid.NewGuid().ToString("N");
        try
        {
            t.Write(temp); var r = FLVER2.Read(temp); Validate(r, p.ExpectedSourceCount);
            if (Snapshot(r) != expected) throw new InvalidDataException("Skeleton readback mismatch.");
            r.Skeletons = old;
            if (!r.Write().SequenceEqual(canonical)) throw new InvalidDataException("Non-skeleton domain changed.");
            if (Hash(targetPath) != th || Hash(sourcePath) != sh) throw new InvalidDataException("Input changed during execution.");
            File.Move(temp, paths[3]);
            Directory.CreateDirectory(Path.GetDirectoryName(paths[4])!);
            File.WriteAllText(paths[4], JsonSerializer.Serialize(new { Target = paths[0], Source = paths[1], TargetHash = th, SourceHash = sh,
                Before = JsonSerializer.Deserialize<JsonElement>(before), After = JsonSerializer.Deserialize<JsonElement>(expected),
                OutputHash = Hash(paths[3]), ParsedReadback = true, NonSkeletonDomainsPreserved = true }, new JsonSerializerOptions { WriteIndented = true }));
            Console.WriteLine("Skeleton restored; all other domains preserved: " + outputPath);
            return 0;
        }
        finally { if (File.Exists(temp)) File.Delete(temp); }
    }
}
