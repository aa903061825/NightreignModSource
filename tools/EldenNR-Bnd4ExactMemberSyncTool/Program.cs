using SoulsFormats;
using System.Security.Cryptography;
using System.Text.Json;

namespace EldenNR.Bnd4ExactMemberSyncTool;

internal static class Program
{
    private sealed class Policy
    {
        public string Schema { get; set; } = string.Empty;
        public string ExpectedSourceSha256 { get; set; } = string.Empty;
        public string ExpectedTargetSha256 { get; set; } = string.Empty;
        public List<string> LeafNames { get; set; } = new();
    }

    private static string Sha(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
    private static string ShaFile(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    private static BinderFile UniqueLeaf(BND4 bnd, string leaf, string label)
    {
        BinderFile[] values = bnd.Files.Where(file => string.Equals(
            Path.GetFileName((file.Name ?? string.Empty).Replace('\\', Path.DirectorySeparatorChar)),
            leaf, StringComparison.OrdinalIgnoreCase)).ToArray();
        if (values.Length != 1) throw new InvalidDataException(label + " leaf '" + leaf
            + "' must resolve uniquely; found " + values.Length);
        return values[0];
    }

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length != 5)
            {
                Console.Error.WriteLine("Usage: EldenNR-Bnd4ExactMemberSyncTool <source.bnd.dcx> <target.bnd.dcx> <policy.json> <output.bnd.dcx> <report.json>");
                return 2;
            }
            string sourcePath = Path.GetFullPath(args[0]);
            string targetPath = Path.GetFullPath(args[1]);
            string policyPath = Path.GetFullPath(args[2]);
            string outputPath = Path.GetFullPath(args[3]);
            string reportPath = Path.GetFullPath(args[4]);
            foreach (string p in new[] { sourcePath, targetPath, policyPath })
                if (!File.Exists(p)) throw new FileNotFoundException("Input missing", p);
            if (File.Exists(outputPath) || File.Exists(reportPath)) throw new IOException("Output/report already exists");
            Policy policy = JsonSerializer.Deserialize<Policy>(File.ReadAllText(policyPath),
                new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
                ?? throw new InvalidDataException("Policy is empty");
            if (policy.Schema != "EldenNR.Bnd4ExactMemberSyncTool.Policy.v1")
                throw new InvalidDataException("Unsupported policy schema");
            if (policy.LeafNames.Count == 0 || policy.LeafNames.Distinct(StringComparer.OrdinalIgnoreCase).Count() != policy.LeafNames.Count)
                throw new InvalidDataException("LeafNames must be non-empty and unique");
            string sourceSha = ShaFile(sourcePath);
            string targetSha = ShaFile(targetPath);
            if (!string.Equals(sourceSha, policy.ExpectedSourceSha256, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Source binder SHA mismatch");
            if (!string.Equals(targetSha, policy.ExpectedTargetSha256, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Target binder SHA mismatch");

            BND4 source = BND4.Read(sourcePath);
            BND4 target = BND4.Read(targetPath);
            var before = target.Files.Select(file => new
            {
                file.ID,
                Name = file.Name ?? string.Empty,
                Sha256 = Sha(file.Bytes),
                Length = file.Bytes.Length
            }).ToArray();
            var synced = new List<object>();
            foreach (string leaf in policy.LeafNames)
            {
                BinderFile src = UniqueLeaf(source, leaf, "Source");
                BinderFile dst = UniqueLeaf(target, leaf, "Target");
                string beforeSha = Sha(dst.Bytes);
                string sourceMemberSha = Sha(src.Bytes);
                dst.Bytes = src.Bytes.ToArray();
                synced.Add(new
                {
                    LeafName = leaf,
                    SourceMember = src.Name,
                    TargetMember = dst.Name,
                    BeforeSha256 = beforeSha,
                    SourceSha256 = sourceMemberSha,
                    WasAlreadyExact = string.Equals(beforeSha, sourceMemberSha, StringComparison.Ordinal)
                });
            }
            Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
            Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
            target.Write(outputPath);
            BND4 readback = BND4.Read(outputPath);
            if (readback.Files.Count != before.Length) throw new InvalidDataException("Readback member count changed");
            var changedLeaves = new List<string>();
            for (int i = 0; i < before.Length; i++)
            {
                BinderFile rb = readback.Files[i];
                if (before[i].ID != rb.ID || !string.Equals(before[i].Name, rb.Name ?? string.Empty, StringComparison.Ordinal))
                    throw new InvalidDataException("Readback member identity/order changed at index " + i);
                if (!string.Equals(before[i].Sha256, Sha(rb.Bytes), StringComparison.Ordinal))
                    changedLeaves.Add(Path.GetFileName((rb.Name ?? string.Empty).Replace('\\', Path.DirectorySeparatorChar)));
            }
            HashSet<string> authorized = policy.LeafNames.ToHashSet(StringComparer.OrdinalIgnoreCase);
            string[] unauthorized = changedLeaves.Where(value => !authorized.Contains(value)).Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
            if (unauthorized.Length != 0) throw new InvalidDataException("Unauthorized binder members changed: " + JsonSerializer.Serialize(unauthorized));
            foreach (string leaf in policy.LeafNames)
            {
                BinderFile src = UniqueLeaf(source, leaf, "Source readback check");
                BinderFile rb = UniqueLeaf(readback, leaf, "Output readback check");
                if (!string.Equals(Sha(src.Bytes), Sha(rb.Bytes), StringComparison.Ordinal))
                    throw new InvalidDataException("Output member does not exactly equal ERR source: " + leaf);
            }
            var report = new
            {
                Schema = "EldenNR.Bnd4ExactMemberSyncTool.Report.v1",
                Source = new { Path = sourcePath, Sha256 = sourceSha, MemberCount = source.Files.Count },
                Target = new { Path = targetPath, Sha256 = targetSha, MemberCount = target.Files.Count },
                Output = new { Path = outputPath, Sha256 = ShaFile(outputPath), MemberCount = readback.Files.Count },
                Synced = synced,
                ChangedLeafNames = changedLeaves.Distinct(StringComparer.OrdinalIgnoreCase).Order().ToArray(),
                Verification = new
                {
                    InputsHashLocked = true,
                    ExactLeafNamesResolved = true,
                    OutputReadbackParsed = true,
                    EveryAuthorizedMemberEqualsErrSource = true,
                    NoUnauthorizedMemberChanged = true,
                    MemberIdentityAndOrderPreserved = true
                },
                StaticStatus = "STATIC_PASS"
            };
            File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
            Console.WriteLine("Bnd4ExactMemberSync|Members=" + policy.LeafNames.Count + "|Output=" + outputPath);
            return 0;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex);
            return 1;
        }
    }
}
