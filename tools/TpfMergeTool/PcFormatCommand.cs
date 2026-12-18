using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using SoulsFormats;

public static class PcFormatCommand
{
    public sealed record Edit(string Name, byte ExpectedFormat, byte TargetFormat, string ExpectedDdsSha256, bool AllowSrgbVariant = false);
    public sealed record Policy(string ExpectedInputSha256, List<Edit> Edits);
    static string Hash(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes));
    static void Need(bool ok, string message) { if (!ok) throw new InvalidDataException(message); }

    // Native PC TPFs can name the linear compression format while their DDS
    // names its sRGB variant. Opt-in never permits crossing BC families.
    static bool SameCompressedFamily(int left, int right) => (left, right) switch
    {
        (71, 72) or (72, 71) or (74, 75) or (75, 74)
            or (77, 78) or (78, 77) or (98, 99) or (99, 98) => true,
        _ => false
    };

    // Headered PC DDS only. Unsupported formats fail rather than infer metadata.
    static int DdsFormat(byte[] bytes)
    {
        Need(bytes.Length >= 128 && Encoding.ASCII.GetString(bytes, 0, 4) == "DDS "
            && BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(4, 4)) == 124
            && BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(76, 4)) == 32, "Invalid DDS header");
        string fourcc = Encoding.ASCII.GetString(bytes, 84, 4);
        if (fourcc == "DX10")
        {
            Need(bytes.Length >= 148, "Truncated DDS DX10 header");
            int format = BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(128, 4));
            Need(format is 28 or 71 or 72 or 74 or 75 or 77 or 78 or 80 or 83 or 87 or 95 or 98 or 99,
                "Unsupported DDS DXGI format: " + format);
            return format;
        }
        if (fourcc == "\0\0\0\0")
        {
            uint flags = BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(80, 4));
            uint bits = BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(88, 4));
            uint r = BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(92, 4));
            uint g = BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(96, 4));
            uint b = BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(100, 4));
            uint a = BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(104, 4));
            Need((flags & 0x41) == 0x41 && bits == 32 && g == 0xFF00 && a == 0xFF000000, "Unsupported uncompressed DDS masks");
            if (r == 0xFF && b == 0xFF0000) return 28;
            if (r == 0xFF0000 && b == 0xFF) return 87;
            throw new InvalidDataException("Unsupported uncompressed DDS channel order");
        }
        return fourcc switch { "DXT1" => 71, "DXT3" => 74, "DXT5" => 77,
            "ATI1" or "BC4U" => 80, "ATI2" or "BC5U" => 83,
            _ => throw new InvalidDataException("Unsupported DDS FourCC: " + fourcc) };
    }

    public static int Run(string input, string policyPath, string output, string report)
    {
        Need(!string.Equals(Path.GetFullPath(input), Path.GetFullPath(output), StringComparison.OrdinalIgnoreCase), "Output cannot overwrite input");
        Need(!File.Exists(output), "Output already exists");
        byte[] bytes = File.ReadAllBytes(input);
        Policy policy = JsonSerializer.Deserialize<Policy>(File.ReadAllText(policyPath), new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
            ?? throw new InvalidDataException("Missing policy");
        Need(Hash(bytes).Equals(policy.ExpectedInputSha256, StringComparison.OrdinalIgnoreCase), "Input SHA256 mismatch");
        Need(policy.Edits.Count > 0 && policy.Edits.Select(x => x.Name).Distinct(StringComparer.Ordinal).Count() == policy.Edits.Count, "Empty or duplicate edits");
        TPF tpf = TPF.Read(bytes);
        Need(tpf.Platform == TPF.TPFPlatform.PC, "Only PC TPF is supported");
        byte[] canonicalBefore = tpf.Write();
        foreach (Edit edit in policy.Edits)
        {
            var selected = tpf.Textures.Where(t => t.Name == edit.Name).ToArray();
            Need(selected.Length == 1, "Ambiguous texture name: " + edit.Name);
            var texture = selected[0];
            Need(texture.Format == edit.ExpectedFormat, "Texture format preimage mismatch");
            Need(Hash(texture.Bytes).Equals(edit.ExpectedDdsSha256, StringComparison.OrdinalIgnoreCase), "DDS SHA256 mismatch");
            int actual = DdsFormat(texture.Bytes);
            Need(Headerizer.textureFormatMap.TryGetValue(edit.TargetFormat, out var target)
                && ((int)target == actual || (edit.AllowSrgbVariant && SameCompressedFamily((int)target, actual))),
                "Target TPF format does not describe its DDS payload");
            texture.Format = edit.TargetFormat;
        }
        byte[] result = tpf.Write();
        TPF readback = TPF.Read(result);
        foreach (Edit edit in policy.Edits)
        {
            var texture = readback.Textures.Single(t => t.Name == edit.Name);
            Need(texture.Format == edit.TargetFormat && Hash(texture.Bytes).Equals(edit.ExpectedDdsSha256, StringComparison.OrdinalIgnoreCase), "Texture readback mismatch");
            texture.Format = edit.ExpectedFormat;
        }
        Need(readback.Write().SequenceEqual(canonicalBefore), "An undeclared TPF field or texture changed");
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);
        string temporary = output + ".tmp-" + Guid.NewGuid().ToString("N");
        try
        {
            File.WriteAllBytes(temporary, result);
            TPF diskReadback = TPF.Read(temporary);
            Need(diskReadback.Write().SequenceEqual(result), "On-disk TPF readback differs");
            File.Move(temporary, output);
        }
        finally
        {
            if (File.Exists(temporary)) File.Delete(temporary);
        }
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(report))!);
        File.WriteAllText(report, JsonSerializer.Serialize(new { Status = "PASS", Input = Path.GetFullPath(input), InputSha256 = Hash(bytes), Output = Path.GetFullPath(output), OutputSha256 = Hash(result), Changes = policy.Edits, DdsPayloadsAndOtherMetadataPreserved = true }, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"PcFormatNormalize|Textures={policy.Edits.Count}|Readback=PASS");
        return 0;
    }
}
