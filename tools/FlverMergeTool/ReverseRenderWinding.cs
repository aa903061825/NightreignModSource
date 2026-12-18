using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization;
using SoulsFormats;

// Exact NR triangle-list orientation edit. The established FLVER reader is the
// authority; only its independently cross-checked physical index words change.
// Positions, skin streams, material data, bounds and skeleton bytes are retained.
public static class ReverseRenderWinding
{
    public sealed record Pin(string Path, string Sha256);
    public sealed record Selection(int MeshIndex, string MaterialName, int ExpectedFaceSetCount);
    public sealed record Plan(string Schema, Pin Model, int ExpectedMeshCount,
        List<Selection> Meshes, string Output);
    private sealed record Block(int Offset, int Count, int Width, bool Selected);
    private static readonly JsonSerializerOptions Options = new()
    {
        PropertyNameCaseInsensitive = true, WriteIndented = true,
        UnmappedMemberHandling = JsonUnmappedMemberHandling.Disallow
    };
    private static void Need(bool condition, string message)
    {
        if (!condition) throw new InvalidDataException(message);
    }
    private static string Hash(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();

    public static int Run(string planPath, string reportPath)
    {
        var plan = JsonSerializer.Deserialize<Plan>(File.ReadAllText(planPath), Options)
            ?? throw new InvalidDataException("Missing winding plan");
        Need(plan.Schema == "EldenNR.ReverseRenderWinding.v1", "Unsupported winding schema");
        Need(!File.Exists(plan.Output) && !File.Exists(reportPath), "Fresh output and report required");
        Need(Path.GetFullPath(plan.Output) != Path.GetFullPath(plan.Model.Path), "Source must remain read-only");
        byte[] source = File.ReadAllBytes(plan.Model.Path);
        Need(Hash(source) == plan.Model.Sha256.ToLowerInvariant(), "Stale model pin");
        var model = FLVER2.Read(source);
        Need(model.Header.Version == 0x20021 && !model.Header.BigEndian,
            "Only little-endian native NR FLVER 0x20021 is supported");
        Need(model.Meshes.Count == plan.ExpectedMeshCount && plan.Meshes.Count > 0,
            "Explicit mesh coverage required");
        var selected = new HashSet<int>();
        foreach (var choice in plan.Meshes)
        {
            Need(choice.MeshIndex >= 0 && choice.MeshIndex < model.Meshes.Count && selected.Add(choice.MeshIndex),
                "Invalid or duplicate mesh selection");
            var mesh = model.Meshes[choice.MeshIndex];
            Need(model.Materials[mesh.MaterialIndex].Name == choice.MaterialName &&
                 mesh.FaceSets.Count == choice.ExpectedFaceSetCount, "Selected material/face-set identity differs");
        }
        void Range(int start, int size)
        {
            Need(start >= 0 && size >= 0 && (long)start + size <= source.Length, "Physical range outside FLVER");
        }
        int I32(int offset) { Range(offset, 4); return BinaryPrimitives.ReadInt32LittleEndian(source.AsSpan(offset, 4)); }
        Need(source.Length >= 128 && source.AsSpan(0, 8).SequenceEqual("FLVER\0L\0"u8), "Unsupported native container");
        Need(I32(20) == model.Dummies.Count && I32(24) == model.Materials.Count &&
             I32(28) == model.Nodes.Count && I32(32) == model.Meshes.Count, "Header/reader counts differ");
        int dataOffset = I32(12), faceCount = I32(80);
        int meshTable = checked(128 + I32(20) * 64 + I32(24) * 32 + I32(28) * 128);
        int faceTable = checked(meshTable + model.Meshes.Count * 48);
        int vertexTable = checked(faceTable + faceCount * 32);
        Range(faceTable, checked(faceCount * 32));
        Range(vertexTable, checked(I32(36) * 32));
        var vertexRanges = new List<(int Start, int End)>();
        for (int i = 0; i < I32(36); i++)
        {
            int row = vertexTable + i * 32;
            int length = I32(row + 24), offset = checked(dataOffset + I32(row + 28));
            Range(offset, length);
            vertexRanges.Add((offset, checked(offset + length)));
        }
        var blocks = new List<Block>();
        var records = new List<object>();
        for (int mi = 0; mi < model.Meshes.Count; mi++)
        {
            var mesh = model.Meshes[mi]; int row = meshTable + mi * 48;
            Need(I32(row + 4) == mesh.MaterialIndex && I32(row + 32) == mesh.FaceSets.Count,
                "Physical mesh identity differs from reader");
            int indicesTable = I32(row + 36); Range(indicesTable, checked(mesh.FaceSets.Count * 4));
            long triangleTotal = 0;
            for (int fi = 0; fi < mesh.FaceSets.Count; fi++)
            {
                int index = I32(indicesTable + fi * 4);
                Need(index >= 0 && index < faceCount, "Face-set reference outside table");
                int faceRow = faceTable + index * 32; var fs = mesh.FaceSets[fi];
                Need(!fs.TriangleStrip && source[faceRow + 4] == 0,
                    "Triangle strips require a separate topology conversion; refusing");
                Need(unchecked((uint)I32(faceRow)) == (uint)fs.Flags &&
                     (source[faceRow + 5] != 0) == fs.CullBackfaces &&
                     I32(faceRow + 8) == fs.Indices.Count && fs.Indices.Count % 3 == 0,
                    "Physical face-set contract differs");
                int bits = I32(faceRow + 24); if (bits == 0) bits = source[72];
                Need(bits is 16 or 32, "Only uncompressed 16/32-bit index words are supported");
                int width = bits / 8, count = fs.Indices.Count;
                int offset = checked(dataOffset + I32(faceRow + 12));
                int length = checked(count * width); Range(offset, length);
                Need(offset >= dataOffset && !vertexRanges.Any(r => offset < r.End && offset + length > r.Start),
                    "Index data overlaps a vertex stream");
                for (int k = 0; k < count; k++)
                {
                    int raw = width == 2 ? BinaryPrimitives.ReadUInt16LittleEndian(source.AsSpan(offset + k * width, 2)) : I32(offset + k * width);
                    Need(raw == fs.Indices[k] && raw >= 0 && raw < mesh.Vertices.Count,
                        "Physical index word differs from authoritative mesh reader");
                }
                blocks.Add(new(offset, count, width, selected.Contains(mi)));
                triangleTotal += count / 3;
            }
            if (selected.Contains(mi)) records.Add(new { meshIndex = mi,
                material = model.Materials[mesh.MaterialIndex].Name, faceSets = mesh.FaceSets.Count,
                trianglesAcrossAllLodsAndMotionSets = triangleTotal });
        }
        var ordered = blocks.OrderBy(b => b.Offset).ToArray();
        for (int i = 1; i < ordered.Length; i++)
        {
            var a = ordered[i - 1]; var b = ordered[i];
            if (b.Offset < a.Offset + a.Count * a.Width)
                Need(a.Offset == b.Offset && a.Count == b.Count && a.Width == b.Width && a.Selected == b.Selected,
                    "Partial index overlap or selection crossing a shared index block");
        }
        var edits = blocks.Where(b => b.Selected).Distinct().ToArray();
        byte[] output = (byte[])source.Clone();
        void Reverse(byte[] bytes)
        {
            foreach (var block in edits)
                for (int k = 0; k < block.Count; k += 3)
                    for (int j = 0; j < block.Width; j++)
                    {
                        int a = block.Offset + (k + 1) * block.Width + j;
                        int b = block.Offset + (k + 2) * block.Width + j;
                        (bytes[a], bytes[b]) = (bytes[b], bytes[a]);
                    }
        }
        Reverse(output);
        Need(!output.SequenceEqual(source), "Winding edit made no change");
        var parsed = FLVER2.Read(output);
        for (int mi = 0; mi < model.Meshes.Count; mi++)
            for (int fi = 0; fi < model.Meshes[mi].FaceSets.Count; fi++)
            {
                var old = model.Meshes[mi].FaceSets[fi]; var now = parsed.Meshes[mi].FaceSets[fi];
                Need(old.Flags == now.Flags && old.CullBackfaces == now.CullBackfaces && old.TriangleStrip == now.TriangleStrip,
                    "Face-set flags changed");
                for (int k = 0; k < old.Indices.Count; k++)
                {
                    int expectedIndex = selected.Contains(mi) ? k - k % 3 + (k % 3 == 0 ? 0 : 3 - k % 3) : k;
                    Need(now.Indices[k] == old.Indices[expectedIndex], "Triangle orientation readback differs");
                }
            }
        byte[] inverse = (byte[])output.Clone(); Reverse(inverse);
        Need(inverse.SequenceEqual(source), "Complete inverse is not byte-identical");
        Need(File.ReadAllBytes(plan.Model.Path).SequenceEqual(source), "Protected model changed during repair");
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(plan.Output))!);
        File.WriteAllBytes(plan.Output, output);
        Need(File.ReadAllBytes(plan.Output).SequenceEqual(output), "Disk output differs");
        File.WriteAllText(reportPath, JsonSerializer.Serialize(new {
            status = "EXACT_NATIVE_TRIANGLE_WINDING_REVERSED", source = plan.Model,
            output = plan.Output, sha256 = Hash(output), meshes = records,
            physicalIndexBlocks = edits.Length, bytes = output.Length,
            nonIndexBytesUnchanged = true, completeInverseByteIdentical = true,
            vertexMaterialRigBoundsAndSkinStreamsUnchanged = true,
            boundary = "Physical native index repair and complete readback; gameplay appearance is not accepted."
        }, Options));
        Console.WriteLine("EXACT_NATIVE_TRIANGLE_WINDING_REVERSED meshes=" + selected.Count);
        return 0;
    }
}
