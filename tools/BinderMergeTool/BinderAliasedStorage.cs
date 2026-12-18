using SoulsFormats;
using System.Buffers.Binary;
using System.Reflection;
using Binder = SoulsFormats.Binder;

// Replacing a few members must not expand existing overlapping data ranges.
// Native shader binders can share a plain program pool across member BNDs.
internal static class BinderAliasedStorage
{
    private sealed record Range(int Index, long Start, long End);
    private sealed class Region(long start, long end)
    {
        public long Start = start;
        public long End = end;
        public readonly List<int> Members = [];
    }

    public static object? TryWrite(string input, BND4 desired, string output)
    {
        using var source = new BND4Reader(input);
        var ranges = source.Files.Select((f, i) => new Range(i, f.DataOffset,
            checked(f.DataOffset + f.CompressedSize))).OrderBy(r => r.Start).ToArray();
        long end = 0;
        int overlaps = 0;
        foreach (var range in ranges)
        {
            if (range.End > range.Start && range.Start < end) overlaps++;
            end = Math.Max(end, range.End);
        }
        if (overlaps == 0) return null;

        var reader = (BinaryReaderEx)typeof(BinderReader).GetField("DataBR",
            BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(source)!;
        if (source.BigEndian || source.BitBigEndian || reader.GetInt64(0x20) != 0x24
            || !Binder.HasCompression(source.Format)
            || source.Files.Any(f => Binder.IsCompressed(f.Flags))
            || source.Files.Count != desired.Files.Count)
            throw new InvalidDataException("Aliased BND4 upsert requires unchanged plain LE member slots (0x24 headers).");
        long prefixSize = reader.GetInt64(0x28);
        byte[] prefix = reader.GetBytes(0, checked((int)prefixSize));
        var unchanged = new HashSet<int>();
        for (int i = 0; i < source.Files.Count; i++)
        {
            var before = source.Files[i];
            var after = desired.Files[i];
            if (before.ID != after.ID || before.Name != after.Name || before.Flags != after.Flags)
                throw new InvalidDataException("Aliased BND4 upsert cannot add, remove, rename, reorder or change member flags.");
            if (before.DataOffset < prefixSize || before.CompressedSize < 0
                || before.DataOffset + before.CompressedSize > reader.Stream.Length
                || before.DataOffset % 16 != 0)
                throw new InvalidDataException("Invalid aliased member range/alignment.");
            if (before.CompressedSize == after.Bytes.LongLength
                && source.ReadFile(i).AsSpan().SequenceEqual(after.Bytes))
                unchanged.Add(i);
        }

        // Copy each union of unchanged source ranges once. A member's relative
        // pointers stay valid because the entire connected range moves together.
        var regions = new List<Region>();
        foreach (var range in ranges.Where(r => unchanged.Contains(r.Index) && r.End > r.Start))
        {
            if (regions.Count == 0 || range.Start > regions[^1].End)
                regions.Add(new Region(range.Start, range.End));
            else
                regions[^1].End = Math.Max(regions[^1].End, range.End);
            regions[^1].Members.Add(range.Index);
        }
        string rawPath = output + ".alias-raw-writing";
        string packedPath = output + ".alias-packed-writing";
        if (File.Exists(rawPath) || File.Exists(packedPath))
            throw new IOException("Aliased upsert staging output already exists.");
        long rawLength;
        using (var destination = new FileStream(rawPath, FileMode.CreateNew, FileAccess.ReadWrite, FileShare.None))
        {
            destination.Write(prefix);
            byte[] buffer = new byte[8 * 1024 * 1024];
            void Pad() { while (destination.Position % 16 != 0) destination.WriteByte(0); }
            void Offset(int index, long offset) => BinaryPrimitives.WriteUInt32LittleEndian(
                prefix.AsSpan(0x40 + index * 0x24 + 24), checked((uint)offset));
            foreach (var region in regions)
            {
                Pad();
                long at = destination.Position;
                reader.Stream.Position = region.Start;
                long remaining = region.End - region.Start;
                while (remaining > 0)
                {
                    int read = reader.Stream.Read(buffer, 0, (int)Math.Min(buffer.Length, remaining));
                    if (read == 0) throw new EndOfStreamException("Truncated aliased source region.");
                    destination.Write(buffer, 0, read);
                    remaining -= read;
                }
                foreach (int index in region.Members)
                    Offset(index, at + source.Files[index].DataOffset - region.Start);
            }
            for (int i = 0; i < desired.Files.Count; i++)
            {
                if (unchanged.Contains(i) && source.Files[i].CompressedSize > 0) continue;
                Pad();
                Offset(i, destination.Position);
                byte[] bytes = desired.Files[i].Bytes;
                destination.Write(bytes);
                int record = 0x40 + i * 0x24;
                BinaryPrimitives.WriteInt64LittleEndian(prefix.AsSpan(record + 8), bytes.LongLength);
                BinaryPrimitives.WriteInt64LittleEndian(prefix.AsSpan(record + 16), bytes.LongLength);
            }
            rawLength = destination.Length;
            destination.Position = 0;
            destination.Write(prefix);
            destination.Flush(true);
        }
        if (source.Compression.Type == DCX.Type.None)
            File.Move(rawPath, packedPath);
        else
            DCX.Compress(File.ReadAllBytes(rawPath), source.Compression, packedPath);
        File.Move(packedPath, output, true);
        if (File.Exists(rawPath)) File.Delete(rawPath);
        return new
        {
            Mode = "PRESERVED_ALIASED_PLAIN_REGIONS", SourceOverlaps = overlaps,
            UnchangedMembers = unchanged.Count, CopiedRegions = regions.Count,
            RawBytesBefore = reader.Stream.Length, RawBytesAfter = rawLength,
            HeaderNamesIdsOrderFlagsAndCodecPreserved = true,
        };
    }
}
