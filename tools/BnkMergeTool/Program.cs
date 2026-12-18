using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

if (args.Length != 7 || !args[0].Equals("threewaymerge", StringComparison.OrdinalIgnoreCase))
{
    Console.Error.WriteLine("BnkMergeTool threewaymerge <base.bnk> <mod.bnk> <current.bnk> <out.bnk> <report.json> <Current|Mod>");
    return 2;
}

try
{
    string choice = args[6];
    if (!choice.Equals("Current", StringComparison.OrdinalIgnoreCase) && !choice.Equals("Mod", StringComparison.OrdinalIgnoreCase))
        throw new ArgumentException("Conflict choice must be Current or Mod.");

    Bank baseline = Bank.Read(args[1]);
    Bank mod = Bank.Read(args[2]);
    Bank current = Bank.Read(args[3]);
    var mediaReport = Merge(
        baseline.Media,
        mod.Media,
        current.Media,
        current.MediaOrder,
        choice,
        "Media");
    var objectReport = Merge(
        baseline.Objects,
        mod.Objects,
        current.Objects,
        current.ObjectOrder,
        choice,
        "HircObject");

    current.Media = mediaReport.Output;
    current.MediaOrder = mediaReport.Order;
    current.Objects = objectReport.Output;
    current.ObjectOrder = objectReport.Order;
    current.Write(args[4]);

    Bank verified = Bank.Read(args[4]);
    VerifyEqual(current.Media, verified.Media, "media");
    VerifyEqual(current.Objects, verified.Objects, "HIRC objects");
    if (verified.MediaOrder.Count != verified.MediaOrder.Distinct().Count() ||
        verified.ObjectOrder.Count != verified.ObjectOrder.Distinct().Count())
        throw new InvalidDataException("Duplicate keys remained after BNK readback.");

    var report = new
    {
        Schema = "eldennr-bnk-merge-v1",
        Mode = "ThreeWayMerge",
        Base = args[1],
        Mod = args[2],
        Current = args[3],
        Output = args[4],
        ConflictChoice = choice,
        Media = mediaReport.Summary,
        HircObjects = objectReport.Summary,
        Verification = new
        {
            MediaCount = verified.Media.Count,
            HircObjectCount = verified.Objects.Count,
            MediaOffsetsAligned16 = verified.MediaOffsetsAligned16,
            ReadbackEqual = true,
            Sha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(args[4])))
        }
    };
    Directory.CreateDirectory(Path.GetDirectoryName(args[5])!);
    File.WriteAllText(args[5], JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"BNK|Media={verified.Media.Count}|HIRC={verified.Objects.Count}|MediaConflicts={mediaReport.Summary.Conflicts}|HircConflicts={objectReport.Summary.Conflicts}|Aligned16={verified.MediaOffsetsAligned16}");
    Console.WriteLine($"Report|{args[5]}");
    Console.WriteLine($"Wrote|{args[4]}");
    return 0;
}
catch (Exception ex)
{
    Console.Error.WriteLine(ex);
    return 1;
}

static MergeResult<TKey> Merge<TKey>(
    Dictionary<TKey, byte[]> baseline,
    Dictionary<TKey, byte[]> mod,
    Dictionary<TKey, byte[]> current,
    List<TKey> currentOrder,
    string choice,
    string label) where TKey : notnull
{
    var output = current.ToDictionary(kv => kv.Key, kv => kv.Value.ToArray());
    var order = currentOrder.ToList();
    int added = 0, changed = 0, removed = 0, already = 0, conflicts = 0, resolvedCurrent = 0, resolvedMod = 0;
    foreach (TKey key in baseline.Keys.Union(mod.Keys))
    {
        baseline.TryGetValue(key, out byte[]? b);
        mod.TryGetValue(key, out byte[]? m);
        output.TryGetValue(key, out byte[]? c);
        if (b is null)
        {
            if (m is null)
                continue;
            if (c is null)
            {
                output.Add(key, m.ToArray());
                order.Add(key);
                added++;
            }
            else if (c.AsSpan().SequenceEqual(m))
                already++;
            else
                ResolveValue(key, m, output, choice, ref conflicts, ref resolvedCurrent, ref resolvedMod, ref changed);
            continue;
        }
        if (m is null)
        {
            if (c is null)
                already++;
            else if (c.AsSpan().SequenceEqual(b))
            {
                output.Remove(key);
                order.Remove(key);
                removed++;
            }
            else
            {
                conflicts++;
                if (choice.Equals("Mod", StringComparison.OrdinalIgnoreCase))
                {
                    output.Remove(key);
                    order.Remove(key);
                    removed++;
                    resolvedMod++;
                }
                else
                    resolvedCurrent++;
            }
            continue;
        }
        if (b.AsSpan().SequenceEqual(m))
            continue;
        if (c is null)
        {
            conflicts++;
            if (choice.Equals("Mod", StringComparison.OrdinalIgnoreCase))
            {
                output.Add(key, m.ToArray());
                order.Add(key);
                added++;
                resolvedMod++;
            }
            else
                resolvedCurrent++;
        }
        else if (c.AsSpan().SequenceEqual(b))
        {
            output[key] = m.ToArray();
            changed++;
        }
        else if (c.AsSpan().SequenceEqual(m))
            already++;
        else
            ResolveValue(key, m, output, choice, ref conflicts, ref resolvedCurrent, ref resolvedMod, ref changed);
    }
    if (order.Count != output.Count || order.Any(k => !output.ContainsKey(k)) || order.Distinct().Count() != order.Count)
        throw new InvalidDataException($"{label} merge order is inconsistent.");
    return new(output, order, new Summary(added, changed, removed, already, conflicts, resolvedCurrent, resolvedMod));
}

static void ResolveValue<TKey>(TKey key, byte[] mod, Dictionary<TKey, byte[]> output, string choice, ref int conflicts, ref int resolvedCurrent, ref int resolvedMod, ref int changed) where TKey : notnull
{
    conflicts++;
    if (choice.Equals("Mod", StringComparison.OrdinalIgnoreCase))
    {
        output[key] = mod.ToArray();
        changed++;
        resolvedMod++;
    }
    else
        resolvedCurrent++;
}

static void VerifyEqual<TKey>(Dictionary<TKey, byte[]> expected, Dictionary<TKey, byte[]> actual, string label) where TKey : notnull
{
    if (expected.Count != actual.Count || expected.Any(kv => !actual.TryGetValue(kv.Key, out byte[]? value) || !kv.Value.AsSpan().SequenceEqual(value)))
        throw new InvalidDataException($"BNK readback mismatch in {label}.");
}

sealed class Bank
{
    public byte[] Header { get; private set; } = [];
    public Dictionary<uint, byte[]> Media { get; set; } = [];
    public List<uint> MediaOrder { get; set; } = [];
    public Dictionary<HircKey, byte[]> Objects { get; set; } = [];
    public List<HircKey> ObjectOrder { get; set; } = [];
    public bool MediaOffsetsAligned16 { get; private set; }

    public static Bank Read(string path)
    {
        byte[] bytes = File.ReadAllBytes(path);
        var chunks = new Dictionary<string, byte[]>(StringComparer.Ordinal);
        int position = 0;
        while (position + 8 <= bytes.Length)
        {
            string id = Encoding.ASCII.GetString(bytes, position, 4);
            int length = checked((int)BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(position + 4, 4)));
            position += 8;
            if (position + length > bytes.Length)
                throw new InvalidDataException($"Truncated BNK chunk {id} in {path}.");
            if (!chunks.TryAdd(id, bytes.AsSpan(position, length).ToArray()))
                throw new InvalidDataException($"Duplicate BNK chunk {id} in {path}.");
            position += length;
        }
        if (position != bytes.Length)
            throw new InvalidDataException($"Trailing BNK bytes in {path}.");
        foreach (string required in new[] { "BKHD", "DIDX", "DATA", "HIRC" })
            if (!chunks.ContainsKey(required))
                throw new InvalidDataException($"Missing BNK chunk {required} in {path}.");

        var bank = new Bank { Header = chunks["BKHD"] };
        byte[] didx = chunks["DIDX"];
        byte[] data = chunks["DATA"];
        if (didx.Length % 12 != 0)
            throw new InvalidDataException($"Invalid DIDX length in {path}.");
        bank.MediaOffsetsAligned16 = true;
        for (int i = 0; i < didx.Length; i += 12)
        {
            uint id = BinaryPrimitives.ReadUInt32LittleEndian(didx.AsSpan(i, 4));
            int offset = checked((int)BinaryPrimitives.ReadUInt32LittleEndian(didx.AsSpan(i + 4, 4)));
            int length = checked((int)BinaryPrimitives.ReadUInt32LittleEndian(didx.AsSpan(i + 8, 4)));
            if (offset < 0 || length < 0 || offset + length > data.Length)
                throw new InvalidDataException($"Invalid DIDX media range {id} in {path}.");
            if (offset % 16 != 0)
                bank.MediaOffsetsAligned16 = false;
            if (!bank.Media.TryAdd(id, data.AsSpan(offset, length).ToArray()))
                throw new InvalidDataException($"Duplicate media ID {id} in {path}.");
            bank.MediaOrder.Add(id);
        }

        byte[] hirc = chunks["HIRC"];
        if (hirc.Length < 4)
            throw new InvalidDataException($"Truncated HIRC in {path}.");
        int objectCount = checked((int)BinaryPrimitives.ReadUInt32LittleEndian(hirc.AsSpan(0, 4)));
        position = 4;
        for (int i = 0; i < objectCount; i++)
        {
            if (position + 9 > hirc.Length)
                throw new InvalidDataException($"Truncated HIRC object header {i} in {path}.");
            byte type = hirc[position];
            int length = checked((int)BinaryPrimitives.ReadUInt32LittleEndian(hirc.AsSpan(position + 1, 4)));
            if (length < 4 || position + 5 + length > hirc.Length)
                throw new InvalidDataException($"Invalid HIRC object length {i} in {path}.");
            uint id = BinaryPrimitives.ReadUInt32LittleEndian(hirc.AsSpan(position + 5, 4));
            var key = new HircKey(type, id);
            byte[] objectBytes = hirc.AsSpan(position, 5 + length).ToArray();
            if (!bank.Objects.TryAdd(key, objectBytes))
                throw new InvalidDataException($"Duplicate HIRC key {key} in {path}.");
            bank.ObjectOrder.Add(key);
            position += 5 + length;
        }
        if (position != hirc.Length)
            throw new InvalidDataException($"Trailing HIRC bytes in {path}.");
        return bank;
    }

    public void Write(string path)
    {
        using var didx = new MemoryStream();
        using var data = new MemoryStream();
        using var didxWriter = new BinaryWriter(didx, Encoding.UTF8, true);
        foreach (uint id in MediaOrder)
        {
            while (data.Position % 16 != 0)
                data.WriteByte(0);
            byte[] media = Media[id];
            didxWriter.Write(id);
            didxWriter.Write(checked((uint)data.Position));
            didxWriter.Write(checked((uint)media.Length));
            data.Write(media);
        }

        using var hirc = new MemoryStream();
        using (var hircWriter = new BinaryWriter(hirc, Encoding.UTF8, true))
        {
            hircWriter.Write(checked((uint)ObjectOrder.Count));
            foreach (HircKey key in ObjectOrder)
                hirc.Write(Objects[key]);
        }

        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        using var output = File.Create(path);
        WriteChunk(output, "BKHD", Header);
        WriteChunk(output, "DIDX", didx.ToArray());
        WriteChunk(output, "DATA", data.ToArray());
        WriteChunk(output, "HIRC", hirc.ToArray());
    }

    static void WriteChunk(Stream output, string id, byte[] data)
    {
        output.Write(Encoding.ASCII.GetBytes(id));
        Span<byte> length = stackalloc byte[4];
        BinaryPrimitives.WriteUInt32LittleEndian(length, checked((uint)data.Length));
        output.Write(length);
        output.Write(data);
    }
}

readonly record struct HircKey(byte Type, uint Id);
record Summary(int Added, int Changed, int Removed, int AlreadyApplied, int Conflicts, int ResolvedCurrent, int ResolvedMod);
record MergeResult<TKey>(Dictionary<TKey, byte[]> Output, List<TKey> Order, Summary Summary) where TKey : notnull;
