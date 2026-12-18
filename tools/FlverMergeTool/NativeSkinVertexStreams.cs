using System.Buffers.Binary;
using SoulsFormats;

/// <summary>Single maintained writer for native FLVER edits that retain sparse vertex slots.</summary>
public static class NativeSkinVertexStreams
{
    public static void Write(FLVER2 model, string path)
    {
        model.Write(path);
        Preserve(path, model);
        var disk = FLVER2.Read(path);
        if (disk.Meshes.Count != model.Meshes.Count || disk.Meshes.Where((m, i) =>
            !m.VertexBuffers.Select(v => v.BufferIndex).SequenceEqual(model.Meshes[i].VertexBuffers.Select(v => v.BufferIndex))).Any())
            throw new InvalidDataException("Native stream slots changed in final bytes.");
    }
    public static void Preserve(string path, FLVER2 original)
    {
        if (original.Header.Version != 0x20021) return;
        var buffers = original.Meshes.SelectMany(m => m.VertexBuffers).ToArray();
        if (!original.Meshes.Any(m => m.VertexBuffers.Where((b, i) => b.BufferIndex != i).Any())) return;
        if (original.Header.BigEndian || buffers.Any(b => b.EdgeCompressed))
            throw new InvalidDataException("Sparse slot preservation requires uncompressed little-endian native buffers.");
        var bytes = File.ReadAllBytes(path);
        int Read(int o) => BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(o, 4));
        if (bytes.Length < 128 || !bytes.AsSpan(0, 8).SequenceEqual("FLVER\0L\0"u8) || Read(8) != 0x20021
            || Read(20) != original.Dummies.Count || Read(24) != original.Materials.Count
            || Read(28) != original.Nodes.Count || Read(32) != original.Meshes.Count || Read(36) != buffers.Length)
            throw new InvalidDataException("Native stream write header mismatch.");
        int offset = checked(128 + Read(20)*64 + Read(24)*32 + Read(28)*128 + Read(32)*48 + Read(80)*32);
        if (offset < 128 || checked(offset + buffers.Length*32) > bytes.Length)
            throw new InvalidDataException("Native stream table outside file.");
        foreach (var mesh in original.Meshes)
        for (int i = 0; i < mesh.VertexBuffers.Count; i++, offset += 32)
        {
            var b = mesh.VertexBuffers[i];
            if ((Read(offset) != i && Read(offset) != b.BufferIndex) || Read(offset+4) != b.LayoutIndex || Read(offset+12) != mesh.Vertices.Count)
                throw new InvalidDataException("Native stream record differs from expected writer output.");
            BinaryPrimitives.WriteInt32LittleEndian(bytes.AsSpan(offset,4), b.BufferIndex);
        }
        File.WriteAllBytes(path, bytes);
    }
}
