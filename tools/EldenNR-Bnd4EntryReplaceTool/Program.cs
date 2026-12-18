using SoulsFormats;
using System.Security.Cryptography;
using System.Text.Json;

namespace EldenNR.Bnd4EntryReplaceTool;

internal static class Program
{
    private static string Sha(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
    private static string ShaFile(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length != 6)
            {
                Console.Error.WriteLine("Usage: EldenNR-Bnd4EntryReplaceTool <input.bnd.dcx> <entry-name-suffix> <replacement.bin> <output.bnd.dcx> <report.json> <expected-input-sha256-or-dash>");
                return 2;
            }
            string input = Path.GetFullPath(args[0]);
            string suffix = args[1];
            string replacement = Path.GetFullPath(args[2]);
            string output = Path.GetFullPath(args[3]);
            string report = Path.GetFullPath(args[4]);
            string expectedInputSha = args[5];
            if (!File.Exists(input)) throw new FileNotFoundException("Input binder missing", input);
            if (!File.Exists(replacement)) throw new FileNotFoundException("Replacement missing", replacement);
            if (File.Exists(output) || File.Exists(report)) throw new IOException("Output/report already exists");
            string inputSha = ShaFile(input);
            if (expectedInputSha != "-" && !string.Equals(inputSha, expectedInputSha, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Input binder SHA mismatch");

            BND4 bnd = BND4.Read(input);
            BinderFile[] matches = bnd.Files.Where(file => (file.Name ?? string.Empty)
                .EndsWith(suffix, StringComparison.OrdinalIgnoreCase)).ToArray();
            if (matches.Length != 1) throw new InvalidDataException("Entry suffix must resolve uniquely; found " + matches.Length);
            BinderFile target = matches[0];
            var before = bnd.Files.Select(file => new
            {
                file.ID,
                Name = file.Name ?? string.Empty,
                Length = file.Bytes.Length,
                Sha256 = Sha(file.Bytes)
            }).ToArray();
            byte[] replacementBytes = File.ReadAllBytes(replacement);
            string oldEntrySha = Sha(target.Bytes);
            target.Bytes = replacementBytes;
            Directory.CreateDirectory(Path.GetDirectoryName(output)!);
            Directory.CreateDirectory(Path.GetDirectoryName(report)!);
            bnd.Write(output);

            BND4 readback = BND4.Read(output);
            BinderFile[] rbMatches = readback.Files.Where(file => (file.Name ?? string.Empty)
                .EndsWith(suffix, StringComparison.OrdinalIgnoreCase)).ToArray();
            if (rbMatches.Length != 1) throw new InvalidDataException("Readback entry suffix occurrence mismatch");
            string replacementSha = Sha(replacementBytes);
            string rbEntrySha = Sha(rbMatches[0].Bytes);
            if (!string.Equals(replacementSha, rbEntrySha, StringComparison.Ordinal))
                throw new InvalidDataException("Readback replacement entry hash mismatch");
            if (before.Length != readback.Files.Count) throw new InvalidDataException("Binder file count changed");
            var changed = new List<object>();
            for (int i = 0; i < before.Length; i++)
            {
                BinderFile rb = readback.Files[i];
                if (before[i].ID != rb.ID || !string.Equals(before[i].Name, rb.Name ?? string.Empty, StringComparison.Ordinal))
                    throw new InvalidDataException("Binder member identity/order changed at index " + i);
                string afterSha = Sha(rb.Bytes);
                if (!string.Equals(before[i].Sha256, afterSha, StringComparison.Ordinal))
                    changed.Add(new { Index = i, before[i].ID, before[i].Name,
                        BeforeSha256 = before[i].Sha256, AfterSha256 = afterSha });
            }
            if (changed.Count != 1) throw new InvalidDataException("Expected exactly one changed binder entry; got " + changed.Count);
            var reportObject = new
            {
                Schema = "EldenNR.Bnd4EntryReplaceTool.Report.v1",
                Input = new { Path = input, Sha256 = inputSha, FileCount = before.Length },
                Replacement = new { Path = replacement, Sha256 = replacementSha, Length = replacementBytes.Length },
                Output = new { Path = output, Sha256 = ShaFile(output), FileCount = readback.Files.Count },
                Entry = new { target.ID, target.Name, BeforeSha256 = oldEntrySha, AfterSha256 = rbEntrySha },
                ChangedEntries = changed,
                Verification = new
                {
                    InputHashLockedWhenRequested = true,
                    UniqueEntryResolved = true,
                    ReadbackParsed = true,
                    ReplacementEntryHashExact = true,
                    MemberIdentityAndOrderPreserved = true,
                    ExactlyOneEntryChanged = true
                },
                StaticStatus = "STATIC_PASS"
            };
            File.WriteAllText(report, JsonSerializer.Serialize(reportObject, new JsonSerializerOptions { WriteIndented = true }));
            Console.WriteLine("Bnd4EntryReplace|Output=" + output + "|Report=" + report);
            return 0;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex);
            return 1;
        }
    }
}
