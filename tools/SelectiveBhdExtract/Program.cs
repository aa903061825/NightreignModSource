using Org.BouncyCastle.Crypto;
using Org.BouncyCastle.Crypto.Engines;
using Org.BouncyCastle.OpenSsl;
using SoulsFormats;
using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text.Json;

if (args.Length >= 1 && args[0].Equals("find-wwise-events", StringComparison.OrdinalIgnoreCase))
{
    if (args.Length < 8) throw new ArgumentException("find-wwise-events <bhd> <bdt> <pem> <path-list> <output-dir> <report> <event-short-id>...");
    return FindWwiseEvents(args[1], args[2], args[3], args[4], args[5], args[6], args.Skip(7).Select(uint.Parse));
}

if (args.Length >= 1 && args[0].Equals("list-present-paths", StringComparison.OrdinalIgnoreCase))
{
    if (args.Length != 5)
    {
        Console.Error.WriteLine("Usage: SelectiveBhdExtract list-present-paths <bhd> <pem> <archive-path-list.txt> <path-prefix>");
        return 2;
    }

    string listBhdPath = Path.GetFullPath(args[1]);
    string listPemPath = Path.GetFullPath(args[2]);
    string listPathListPath = Path.GetFullPath(args[3]);
    string listPrefix = Normalize(args[4]);
    byte[] listBhdBytes = File.ReadAllBytes(listBhdPath);
    if (!listBhdBytes.AsSpan(0, 4).SequenceEqual("BHD5"u8))
        listBhdBytes = DecryptHeader(listBhdBytes, File.ReadAllText(listPemPath));
    Dictionary<ulong, HeaderFile> listFiles = ReadEldenRingHeader(listBhdBytes);
    string[] presentPaths = File.ReadLines(listPathListPath)
        .Select(Normalize)
        .Where(path => path.StartsWith(listPrefix, StringComparison.OrdinalIgnoreCase))
        .Distinct(StringComparer.OrdinalIgnoreCase)
        .Where(path => listFiles.ContainsKey(HashPath(path)))
        .Order(StringComparer.OrdinalIgnoreCase)
        .ToArray();
    foreach (string path in presentPaths) Console.WriteLine(path);
    Console.Error.WriteLine($"Present={presentPaths.Length}|Prefix={listPrefix}|ArchiveEntries={listFiles.Count}");
    return 0;
}

if (args.Length >= 1 && args[0].Equals("find-binder-members", StringComparison.OrdinalIgnoreCase))
{
    if (args.Length < 7)
    {
        Console.Error.WriteLine("Usage: SelectiveBhdExtract find-binder-members <bhd> <bdt> <pem> <archive-path-list.txt> <report.json> <short-name> [short-name ...]");
        return 2;
    }
    return FindBinderMembers(args[1], args[2], args[3], args[4], args[5], args.Skip(6));
}

if (args.Length < 5)
{
    Console.Error.WriteLine("Usage: SelectiveBhdExtract <bhd> <bdt> <pem> <output-dir> <game-path>...");
    return 2;
}

string bhdPath = Path.GetFullPath(args[0]);
string bdtPath = Path.GetFullPath(args[1]);
string pemPath = Path.GetFullPath(args[2]);
string outputDir = Path.GetFullPath(args[3]);
string[] requestedPaths = args.Skip(4).Select(Normalize).ToArray();

byte[] bhdBytes = File.ReadAllBytes(bhdPath);
if (!bhdBytes.AsSpan(0, 4).SequenceEqual("BHD5"u8))
    bhdBytes = DecryptHeader(bhdBytes, File.ReadAllText(pemPath));

Dictionary<ulong, HeaderFile> files = ReadEldenRingHeader(bhdBytes);
Directory.CreateDirectory(outputDir);
using FileStream bdt = File.OpenRead(bdtPath);

foreach (string gamePath in requestedPaths)
{
    ulong hash = HashPath(gamePath);
    if (!files.TryGetValue(hash, out HeaderFile? file))
    {
        // SELECTIVE_SKIP_MISSING=1: list many candidate paths against one archive, report the ones it lacks
        if (Environment.GetEnvironmentVariable("SELECTIVE_SKIP_MISSING") == "1") { Console.WriteLine($"MISSING\t{gamePath}"); continue; }
        throw new FileNotFoundException($"Path hash not found in header: {gamePath} ({hash:x16})");
    }

    byte[] buffer = new byte[file.DataLength];
    bdt.Position = file.DataOffset;
    bdt.ReadExactly(buffer);
    if (file.Encryption is not null)
        DecryptFile(file.Encryption, buffer);

    int finalLength = file.UnpaddedDataLength != 0 ? file.UnpaddedDataLength : file.DataLength;
    string outputPath = Path.Combine(outputDir, gamePath.TrimStart('/').Replace('/', Path.DirectorySeparatorChar));
    Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
    File.WriteAllBytes(outputPath, buffer[..finalLength]);
    Console.WriteLine($"{gamePath}\t{finalLength}\t{outputPath}");
}

return 0;

static int FindWwiseEvents(string bhdValue, string bdtValue, string pemValue,
    string listValue, string outputValue, string reportValue, IEnumerable<uint> eventIds)
{
    string bhdPath=Path.GetFullPath(bhdValue), bdtPath=Path.GetFullPath(bdtValue);
    string pemPath=Path.GetFullPath(pemValue), listPath=Path.GetFullPath(listValue);
    string output=Path.GetFullPath(outputValue), reportPath=Path.GetFullPath(reportValue);
    var requested=eventIds.ToHashSet(); if(requested.Count==0)throw new ArgumentException("Empty event selector");
    var remaining=requested.ToHashSet(); var matches=new List<object>();var failures=new List<object>();
    byte[] header=File.ReadAllBytes(bhdPath);
    if(!header.AsSpan(0,4).SequenceEqual("BHD5"u8))header=DecryptHeader(header,File.ReadAllText(pemPath));
    var files=ReadEldenRingHeader(header);long totalBytes=0;int parsed=0,present=0;
    var paths=File.ReadLines(listPath).Select(x=>x.Trim()).Where(x=>x.EndsWith(".bnk",StringComparison.OrdinalIgnoreCase))
        .Select(Normalize).Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
    using var stream=File.OpenRead(bdtPath);
    foreach(var path in paths)
    {
        if(!files.TryGetValue(HashPath(path),out var record))continue;present++;
        var bytes=new byte[record.DataLength];stream.Position=record.DataOffset;stream.ReadExactly(bytes);
        if(record.Encryption is not null)DecryptFile(record.Encryption,bytes);
        int length=record.UnpaddedDataLength!=0?record.UnpaddedDataLength:record.DataLength;totalBytes+=length;
        var found=new HashSet<uint>();
        try
        {
            int at=0;bool hasHeader=false,hasHirc=false;
            while(at<length)
            {
                if(at+8>length)throw new InvalidDataException("Truncated BNK chunk");
                uint size=BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(at+4,4));
                if(size>int.MaxValue||at+8L+size>length)throw new InvalidDataException("BNK chunk size outside bank");
                if(bytes.AsSpan(at,4).SequenceEqual("BKHD"u8))hasHeader=true;
                if(bytes.AsSpan(at,4).SequenceEqual("HIRC"u8))
                {
                    hasHirc=true;int pos=at+8,limit=pos+(int)size;
                    if(pos+4>limit)throw new InvalidDataException("Missing HIRC count");
                    uint count=BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(pos,4));pos+=4;
                    for(uint i=0;i<count;i++)
                    {
                        if(pos+9>limit)throw new InvalidDataException("Truncated HIRC object");
                        byte type=bytes[pos];uint n=BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(pos+1,4));
                        if(n<4||pos+5L+n>limit)throw new InvalidDataException("Invalid HIRC object length");
                        uint id=BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(pos+5,4));
                        if(type==4&&requested.Contains(id))found.Add(id);pos+=checked((int)n+5);
                    }
                    if(pos!=limit)throw new InvalidDataException("HIRC object count does not cover chunk");
                }
                at+=checked(8+(int)size);
            }
            if(!hasHeader)throw new InvalidDataException("Not a BKHD soundbank");
            if(!hasHirc)continue;parsed++;
        }
        catch(InvalidDataException error){failures.Add(new{GamePath=path,Error=error.Message});continue;}
        if(found.Count==0)continue;
        string destination=Path.GetFullPath(Path.Combine(output,path.TrimStart('/').Replace('/',Path.DirectorySeparatorChar)));
        if(!destination.StartsWith(output.TrimEnd(Path.DirectorySeparatorChar)+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase))throw new InvalidDataException("Unsafe archive path");
        var payload=bytes[..length];Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
        if(File.Exists(destination)&&!File.ReadAllBytes(destination).AsSpan().SequenceEqual(payload))throw new InvalidDataException("Existing output has different bytes");
        File.WriteAllBytes(destination,payload);
        if(!File.ReadAllBytes(destination).AsSpan().SequenceEqual(payload))throw new InvalidDataException("Extracted bank readback differs");
        matches.Add(new{GamePath=path,Path=destination,EventIds=found.Order().ToArray(),Sha256=Convert.ToHexString(SHA256.HashData(payload)),Bytes=length});
        remaining.ExceptWith(found);if(remaining.Count==0)break;
    }
    var report=new{Schema="EldenNR.SelectiveBhdExtract.WwiseEventLocator.v1",BhdPath=bhdPath,
        BhdSha256=Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(bhdPath))),BdtPath=bdtPath,BdtBytes=new FileInfo(bdtPath).Length,
        PathList=listPath,PathListSha256=Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(listPath))),
        Requested=requested.Order().ToArray(),Matches=matches,Missing=remaining.Order().ToArray(),
        Scan=new{CandidatePaths=paths.Length,PresentBanks=present,ParsedHircBanks=parsed,BytesRead=totalBytes,StoppedWhenAllFound=remaining.Count==0},ParseFailures=failures};
    Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);File.WriteAllText(reportPath,JsonSerializer.Serialize(report,new JsonSerializerOptions{WriteIndented=true}));
    Console.WriteLine($"WwiseEventLocator|Matches={matches.Count}|Missing={remaining.Count}|Parsed={parsed}|Errors={failures.Count}");
    return failures.Count==0?0:4;
}

static int FindBinderMembers(
    string bhdValue,
    string bdtValue,
    string pemValue,
    string archivePathListValue,
    string reportValue,
    IEnumerable<string> requestedValues)
{
    string bhdPath = Path.GetFullPath(bhdValue);
    string bdtPath = Path.GetFullPath(bdtValue);
    string pemPath = Path.GetFullPath(pemValue);
    string archivePathListPath = Path.GetFullPath(archivePathListValue);
    string reportPath = Path.GetFullPath(reportValue);
    string[] requested = requestedValues.Distinct(StringComparer.OrdinalIgnoreCase).Order(StringComparer.OrdinalIgnoreCase).ToArray();
    if (requested.Length == 0) throw new InvalidDataException("At least one binder short name is required.");

    byte[] bhdBytes = File.ReadAllBytes(bhdPath);
    if (!bhdBytes.AsSpan(0, 4).SequenceEqual("BHD5"u8))
        bhdBytes = DecryptHeader(bhdBytes, File.ReadAllText(pemPath));
    Dictionary<ulong, HeaderFile> files = ReadEldenRingHeader(bhdBytes);
    string[] archivePaths = File.ReadLines(archivePathListPath)
        .Select(line => line.Trim())
        .Where(line => line.StartsWith("/sfx/", StringComparison.OrdinalIgnoreCase)
            && line.EndsWith(".ffxbnd.dcx", StringComparison.OrdinalIgnoreCase))
        .Select(Normalize)
        .Distinct(StringComparer.OrdinalIgnoreCase)
        .ToArray();

    var remaining = requested.ToHashSet(StringComparer.OrdinalIgnoreCase);
    var matches = new List<object>();
    var parseFailures = new List<object>();
    int archivePathsPresent = 0;
    int bindersParsed = 0;
    long bytesRead = 0;
    using FileStream bdt = File.OpenRead(bdtPath);
    foreach (string gamePath in archivePaths)
    {
        ulong hash = HashPath(gamePath);
        if (!files.TryGetValue(hash, out HeaderFile? file)) continue;
        archivePathsPresent++;
        byte[] buffer = new byte[file.DataLength];
        bdt.Position = file.DataOffset;
        bdt.ReadExactly(buffer);
        if (file.Encryption is not null) DecryptFile(file.Encryption, buffer);
        int finalLength = file.UnpaddedDataLength != 0 ? file.UnpaddedDataLength : file.DataLength;
        byte[] payload = buffer[..finalLength];
        bytesRead += payload.Length;

        BND4 binder;
        try
        {
            binder = ReadBnd4Bytes(payload);
            bindersParsed++;
        }
        catch (Exception exception) when (exception is InvalidDataException || exception is NotSupportedException)
        {
            parseFailures.Add(new { GamePath = gamePath, Error = exception.Message });
            continue;
        }

        foreach (BinderFile member in binder.Files)
        {
            string shortName = Path.GetFileName((member.Name ?? string.Empty).Replace('\\', Path.DirectorySeparatorChar).Replace('/', Path.DirectorySeparatorChar));
            if (!remaining.Contains(shortName)) continue;
            matches.Add(new
            {
                GamePath = gamePath,
                BinderLength = payload.Length,
                BinderSha256 = Convert.ToHexString(SHA256.HashData(payload)),
                member.ID,
                Name = shortName,
                FullName = member.Name,
                Length = member.Bytes.Length,
                Sha256 = Convert.ToHexString(SHA256.HashData(member.Bytes)),
                Flags = (int)member.Flags,
                Compression = member.CompressionInfo?.Type.ToString()
            });
            remaining.Remove(shortName);
        }
        if (remaining.Count == 0) break;
    }

    var report = new
    {
        Schema = "EldenNR.SelectiveBhdExtract.BinderMemberLocator.v1",
        Archive = new
        {
            BhdPath = bhdPath,
            BhdSha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(bhdPath))),
            BdtPath = bdtPath,
            BdtLength = new FileInfo(bdtPath).Length,
            PemPath = pemPath,
            PemSha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(pemPath)))
        },
        ArchivePathList = new { Path = archivePathListPath, Sha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(archivePathListPath))) },
        Requested = requested,
        Matches = matches,
        Missing = remaining.Order(StringComparer.OrdinalIgnoreCase).ToArray(),
        Scan = new { CandidatePaths = archivePaths.Length, ArchivePathsPresent = archivePathsPresent, BindersParsed = bindersParsed, BytesRead = bytesRead, StoppedWhenAllFound = remaining.Count == 0 },
        ParseFailures = parseFailures
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"FindBinderMembers|Requested={requested.Length}|Matches={matches.Count}|Missing={remaining.Count}|Parsed={bindersParsed}|BytesRead={bytesRead}");
    Console.WriteLine($"Report|{reportPath}");
    return remaining.Count == 0 ? 0 : 4;
}

static BND4 ReadBnd4Bytes(byte[] bytes)
{
    try
    {
        return BND4.Read(bytes);
    }
    catch (InvalidDataException)
    {
        byte[] decompressed = DCX.Decompress(bytes, out DCX.CompressionInfo compression);
        try
        {
            BND4 direct = BND4.Read(decompressed);
            direct.Compression = compression;
            return direct;
        }
        catch (InvalidDataException)
        {
            if (decompressed.Length < 0x40 ||
                decompressed[0] != (byte)'B' || decompressed[1] != (byte)'N' ||
                decompressed[2] != (byte)'D' || decompressed[3] != (byte)'4' ||
                decompressed[0x32] != 4)
                throw;
            byte[] normalizedHeader = decompressed.ToArray();
            normalizedHeader[0x32] = 0;
            Array.Clear(normalizedHeader, 0x38, 8);
            BND4 normalized = BND4.Read(normalizedHeader);
            normalized.Compression = compression;
            return normalized;
        }
    }
}

static Dictionary<ulong, HeaderFile> ReadEldenRingHeader(byte[] bytes)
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

static byte[] DecryptHeader(byte[] input, string pem)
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

static void DecryptFile(FileEncryption encryption, byte[] buffer)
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

static string Normalize(string path)
{
    path = path.ToLowerInvariant().Replace('\\', '/').Trim();
    return path.StartsWith('/') ? path : '/' + path;
}

static ulong HashPath(string path)
{
    const ulong prime = 133;
    return path.Aggregate(0ul, (value, character) => value * prime + character);
}

sealed record HeaderFile(int DataLength, int UnpaddedDataLength, long DataOffset, FileEncryption? Encryption);
sealed record FileEncryption(byte[] Key, List<FileRange> Ranges);
readonly record struct FileRange(long Start, long End);

sealed class EndianReader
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
