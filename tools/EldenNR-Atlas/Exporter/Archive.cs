using Org.BouncyCastle.Crypto;
using Org.BouncyCastle.Crypto.Engines;
using Org.BouncyCastle.OpenSsl;
using SoulsFormats;
using System.Buffers.Binary;
using System.Security.Cryptography;
// Adapted from Tools/SelectiveBhdExtract, archive reading only.
static class Archive {
public static Dictionary<ulong, HeaderFile> ReadEldenRingHeader(byte[] bytes)
{
    var reader = new EndianReader(bytes);
    if (reader.ReadAscii(4) != "BHD5")
        throw new InvalidDataException("Decrypted header does not start with BHD5.");

    bool littleEndian = reader.ReadSByte() != 0;
    reader.LittleEndian = littleEndian;
    reader.Skip(3);
    reader.AssertInt32(1);
    reader.ReadInt32();
    int headerPosition = reader.Position;
    bool is64Bit = false;
    if (bytes.Length > 0x28)
    {
        reader.Position = 0x14;
        int test0 = reader.ReadInt32();
        reader.ReadInt32();
        int test1 = reader.ReadInt32();
        is64Bit = test0 == 0 && test1 == 0;
        reader.Position = headerPosition;
    }

    long bucketCountValue = is64Bit ? reader.ReadInt64() : reader.ReadInt32();
    long bucketsOffsetValue = is64Bit ? reader.ReadInt64() : reader.ReadInt32();
    int bucketCount = checked((int)bucketCountValue);
    int bucketsOffset = checked((int)bucketsOffsetValue);
    int saltLength = reader.ReadInt32();
    reader.Skip(saltLength);

    var files = new Dictionary<ulong, HeaderFile>();
    reader.Position = bucketsOffset;
    for (int bucketIndex = 0; bucketIndex < bucketCount; bucketIndex++)
    {
        int fileCount = reader.ReadInt32();
        if (is64Bit) reader.AssertInt32(1);
        long filesOffsetValue = is64Bit ? reader.ReadInt64() : reader.ReadInt32();
        int filesOffset = checked((int)filesOffsetValue);
        int returnPosition = reader.Position;
        reader.Position = filesOffset;

        for (int fileIndex = 0; fileIndex < fileCount; fileIndex++)
        {
            ulong pathHash = reader.ReadUInt64();
            int dataLength = reader.ReadInt32();
            int unpaddedDataLength = reader.ReadInt32();
            long dataOffset = reader.ReadInt64();
            reader.ReadInt64();
            long encryptionOffset = reader.ReadInt64();
            int nextFilePosition = reader.Position;

            FileEncryption? encryption = null;
            if (encryptionOffset != 0)
            {
                reader.Position = checked((int)encryptionOffset);
                byte[] key = reader.ReadBytes(16);
                int rangeCount = reader.ReadInt32();
                var ranges = new List<FileRange>(rangeCount);
                for (int rangeIndex = 0; rangeIndex < rangeCount; rangeIndex++)
                    ranges.Add(new(reader.ReadInt64(), reader.ReadInt64()));
                encryption = new(key, ranges);
            }

            files[pathHash] = new(dataLength, unpaddedDataLength, dataOffset, encryption);
            reader.Position = nextFilePosition;
        }

        reader.Position = returnPosition;
    }

    return files;
}

public static byte[] DecryptHeader(byte[] input, string pem)
{
    using var stringReader = new StringReader(pem);
    using var pemReader = new PemReader(stringReader);
    var parameters = (AsymmetricKeyParameter)pemReader.ReadObject();
    var engine = new RsaEngine();
    engine.Init(false, parameters);

    int inputBlockSize = engine.GetInputBlockSize();
    int outputBlockSize = engine.GetOutputBlockSize();
    if (input.Length % inputBlockSize != 0)
        throw new InvalidDataException($"Encrypted header length is not a multiple of RSA block size {inputBlockSize}.");

    int blocks = input.Length / inputBlockSize;
    byte[] output = new byte[outputBlockSize * blocks];
    for (int blockIndex = 0; blockIndex < blocks; blockIndex++)
    {
        int inputOffset = blockIndex * inputBlockSize;
        if (input.AsSpan(inputOffset, inputBlockSize).IndexOfAnyExcept((byte)0) < 0)
            continue;

        byte[] outputBlock = engine.ProcessBlock(input, inputOffset, inputBlockSize);
        int outputOffset = blockIndex * outputBlockSize + outputBlockSize - outputBlock.Length;
        Buffer.BlockCopy(outputBlock, 0, output, outputOffset, outputBlock.Length);
    }
    return output;
}

public static void DecryptFile(FileEncryption encryption, byte[] buffer)
{
    using Aes aes = Aes.Create();
    aes.Mode = CipherMode.ECB;
    aes.Padding = PaddingMode.None;
    aes.Key = encryption.Key;

    foreach (FileRange range in encryption.Ranges.Where(range =>
                 range.Start != -1 && range.End != -1 && range.Start != range.End))
    {
        int start = checked((int)range.Start);
        int count = checked((int)(range.End - range.Start));
        aes.DecryptEcb(buffer.AsSpan(start, count), buffer.AsSpan(start, count), PaddingMode.None);
    }
}

public static string Normalize(string path)
{
    path = path.ToLowerInvariant().Replace('\\', '/').Trim();
    return path.StartsWith('/') ? path : '/' + path;
}

public static ulong HashPath(string path)
{
    const ulong prime = 133;
    return path.Aggregate(0ul, (value, character) => value * prime + character);
}

public sealed record HeaderFile(int DataLength, int UnpaddedDataLength, long DataOffset, FileEncryption? Encryption);
public sealed record FileEncryption(byte[] Key, List<FileRange> Ranges);
public readonly record struct FileRange(long Start, long End);

public sealed class EndianReader
{
    private readonly byte[] _bytes;
    public bool LittleEndian { get; set; } = true;
    public int Position { get; set; }

    public EndianReader(byte[] bytes) => _bytes = bytes;

    public void Skip(int count) => Position = checked(Position + count);
    public sbyte ReadSByte() => unchecked((sbyte)_bytes[Position++]);
    public byte[] ReadBytes(int count)
    {
        byte[] value = _bytes.AsSpan(Position, count).ToArray();
        Position += count;
        return value;
    }
    public string ReadAscii(int count) => System.Text.Encoding.ASCII.GetString(ReadBytes(count));
    public int ReadInt32()
    {
        ReadOnlySpan<byte> span = _bytes.AsSpan(Position, 4);
        int value = LittleEndian
            ? BinaryPrimitives.ReadInt32LittleEndian(span)
            : BinaryPrimitives.ReadInt32BigEndian(span);
        Position += 4;
        return value;
    }
    public long ReadInt64()
    {
        ReadOnlySpan<byte> span = _bytes.AsSpan(Position, 8);
        long value = LittleEndian
            ? BinaryPrimitives.ReadInt64LittleEndian(span)
            : BinaryPrimitives.ReadInt64BigEndian(span);
        Position += 8;
        return value;
    }
    public ulong ReadUInt64()
    {
        ReadOnlySpan<byte> span = _bytes.AsSpan(Position, 8);
        ulong value = LittleEndian
            ? BinaryPrimitives.ReadUInt64LittleEndian(span)
            : BinaryPrimitives.ReadUInt64BigEndian(span);
        Position += 8;
        return value;
    }
    public void AssertInt32(int expected)
    {
        int actual = ReadInt32();
        if (actual != expected)
            throw new InvalidDataException($"Expected Int32 {expected}, got {actual} at 0x{Position - 4:X}.");
    }
}
}
