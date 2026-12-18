using Andre.Formats;
using SoulsFormats;
using SoulsFormats.Util;
using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text;

namespace Nightreign.Regulation.Cli;

internal sealed class RegulationDocument : IDisposable
{
    public static readonly byte[] ZeroIv = new byte[16];

    public string PathValue { get; }
    public byte[] RawBytes { get; }
    public byte[] DecryptedBytes { get; }
    public byte[] UncompressedBinderBytes { get; }
    public string FileSha256 { get; }
    public bool Encrypted { get; }
    public string? IvHex { get; }
    public BND4 Binder { get; }

    private RegulationDocument(
        string path,
        byte[] rawBytes,
        byte[] decryptedBytes,
        byte[] uncompressedBinderBytes,
        bool encrypted,
        string? ivHex,
        BND4 binder)
    {
        PathValue = System.IO.Path.GetFullPath(path);
        RawBytes = rawBytes;
        DecryptedBytes = decryptedBytes;
        UncompressedBinderBytes = uncompressedBinderBytes;
        FileSha256 = Hashing.BytesSha256(rawBytes);
        Encrypted = encrypted;
        IvHex = ivHex;
        Binder = binder;
    }

    public static RegulationDocument Load(string path)
    {
        byte[] raw = File.ReadAllBytes(path);
        bool plain = raw.Length >= 4 && raw.AsSpan(0, 4).SequenceEqual("BND4"u8);
        bool encrypted = !plain;
        if (encrypted && raw.Length < 32)
            throw new InvalidDataException("Encrypted regulation is too short to contain IV and ciphertext.");

        byte[] decrypted = encrypted
            ? SFUtil.DecryptByteArray(Keys.NR_REGULATION_KEY, raw)
            : raw.ToArray();
        BND4 binder = SFUtil.DecryptNightreignRegulation(raw);
        DCX.Type detectedCompression = DCX.Type.None;
        byte[] uncompressedBinder = binder.Compression == DCX.Type.None
            ? decrypted.ToArray()
            : DCX.Decompress(decrypted, out detectedCompression);
        if (binder.Compression != DCX.Type.None && detectedCompression != binder.Compression)
            throw new InvalidDataException($"DCX detection mismatch: BND4 reader={binder.Compression}, direct decompressor={detectedCompression}.");
        if (uncompressedBinder.Length < 4 || !uncompressedBinder.AsSpan(0, 4).SequenceEqual("BND4"u8))
            throw new InvalidDataException("Nightreign regulation payload did not decompress to BND4.");
        string? iv = encrypted ? Convert.ToHexString(raw.AsSpan(0, 16)).ToLowerInvariant() : null;
        return new RegulationDocument(path, raw, decrypted, uncompressedBinder, encrypted, iv, binder);
    }

    public byte[] WriteLikeSmithbox(int? zstdLevel = null)
    {
        if (zstdLevel is null)
            return SFUtil.EncryptNightreignRegulation(Binder, ZeroIv);
        if (zstdLevel is < 1 or > 22)
            throw new UsageException("--zstd-level must be between 1 and 22.");
        if (Binder.Compression != DCX.Type.DCX_ZSTD)
            throw new ValidationException("Explicit Zstd encoding requires an existing DCX_ZSTD input.");

        // Reuse the parsed input's DCX header and SFUtil's pinned compressor.
        // The upstream DCX writer exposes a level internally but hardcodes 15
        // at its public entry. Keep all uncompressed BND4 bytes unchanged.
        const int headerLength = 0x4c;
        if (DecryptedBytes.Length < headerLength ||
            !DecryptedBytes.AsSpan(0, 4).SequenceEqual("DCX\0"u8) ||
            BinaryPrimitives.ReadInt32BigEndian(DecryptedBytes.AsSpan(0x14, 4)) != headerLength ||
            !DecryptedBytes.AsSpan(0x24, 4).SequenceEqual("DCP\0"u8) ||
            !DecryptedBytes.AsSpan(0x28, 4).SequenceEqual("ZSTD"u8))
            throw new ValidationException("Unsupported DCX_ZSTD header layout.");
        byte[] compressed = SFUtil.WriteZstd(UncompressedBinderBytes, zstdLevel.Value);
        int unpaddedLength = checked(headerLength + compressed.Length);
        byte[] dcx = new byte[checked((unpaddedLength + 15) & ~15)];
        DecryptedBytes.AsSpan(0, headerLength).CopyTo(dcx);
        BinaryPrimitives.WriteInt32BigEndian(dcx.AsSpan(0x1c, 4), UncompressedBinderBytes.Length);
        BinaryPrimitives.WriteInt32BigEndian(dcx.AsSpan(0x20, 4), compressed.Length);
        dcx[0x30] = checked((byte)zstdLevel.Value);
        compressed.CopyTo(dcx, headerLength);

        using Aes cryptor = Aes.Create();
        cryptor.Mode = CipherMode.CBC;
        cryptor.KeySize = 256;
        cryptor.BlockSize = 128;
        cryptor.Key = Keys.NR_REGULATION_KEY;
        byte[] ciphertext = cryptor.EncryptCbc(dcx, ZeroIv, PaddingMode.PKCS7);
        byte[] result = new byte[checked(ZeroIv.Length + ciphertext.Length)];
        ciphertext.CopyTo(result, ZeroIv.Length);
        return result;
    }

    public RegulationInspection Inspect(string? schemaDir, bool validateSchemas)
    {
        SchemaCatalog? schemas = schemaDir is null ? null : SchemaCatalog.Load(schemaDir);
        List<MemberInfo> members = [];
        List<ParamInfo> parameters = [];
        List<string> errors = [];
        ulong.TryParse(Binder.Version, out ulong regulationVersion);

        for (int i = 0; i < Binder.Files.Count; i++)
        {
            BinderFile file = Binder.Files[i];
            string name = file.Name ?? string.Empty;
            byte[] bytes = file.Bytes.ToArray();
            bool isParam = name.EndsWith(".param", StringComparison.OrdinalIgnoreCase);
            members.Add(ToMemberInfo(file, i, bytes, isParam));

            if (!isParam)
                continue;

            try
            {
                string paramName = MemberBaseName(name);
                Param param = ParamReadCompatibility.Read(bytes, schemas, regulationVersion, paramName);
                bool schemaApplied = false;
                string? schemaFile = null;
                if (schemas is not null)
                {
                    PARAMDEF def = schemas.Get(param.ParamType);
                    if (param.AppliedParamdef is null)
                        param.ApplyParamdef(def, regulationVersion, paramName);
                    schemaApplied = true;
                    schemaFile = schemas.GetPath(param.ParamType);
                }
                else if (validateSchemas)
                {
                    throw new InvalidOperationException("Schema validation requested without a schema directory.");
                }

                parameters.Add(new ParamInfo
                {
                    MemberIndex = i,
                    MemberId = file.ID,
                    MemberName = name,
                    ParamName = paramName,
                    ParamType = param.ParamType,
                    ParamdefDataVersion = param.ParamdefDataVersion,
                    ParamdefFormatVersion = param.ParamdefFormatVersion,
                    RowSize = param.RowSize,
                    RowCount = param.Rows.Count,
                    RowIdInventorySha256 = Hashing.TextSha256(string.Join("\n", param.Rows.Select((row, index) => $"{index}\0{row.ID}\0{row.Name}"))),
                    RowIdInversions = FindRowIdInversions(param.Rows),
                    SchemaApplied = schemaApplied,
                    SchemaFile = schemaFile
                });
            }
            catch (Exception ex)
            {
                errors.Add($"member[{i}] id={file.ID} name={name}: {ex.GetType().Name}: {ex.Message}");
            }
        }

        string stableInventory = string.Join("\n", members.Select(member =>
            $"{member.Index}\0{member.Id}\0{member.Name}\0{member.Flags}\0{member.CompressionType}\0{member.Length}\0{member.Sha256}"));

        return new RegulationInspection
        {
            Tool = VersionInfo.Current,
            Command = "inspect",
            InputPath = PathValue,
            FileSha256 = FileSha256,
            FileLength = RawBytes.LongLength,
            Encrypted = Encrypted,
            Encryption = Encrypted ? "AES-256-CBC; PKCS7; 16-byte IV prefix" : "none (plain BND4 accepted by Smithbox read path)",
            IvHex = IvHex,
            DecryptedPayloadSha256 = Hashing.BytesSha256(DecryptedBytes),
            DecryptedPayloadMagicHex = Convert.ToHexString(DecryptedBytes.AsSpan(0, Math.Min(4, DecryptedBytes.Length))).ToLowerInvariant(),
            Container = GetContainerInfo(),
            Members = members,
            Params = parameters,
            ParamErrors = errors,
            StableMemberInventorySha256 = Hashing.TextSha256(stableInventory)
        };
    }

    public ContainerInfo GetContainerInfo()
        => new()
        {
            Version = Binder.Version,
            OuterCompression = Binder.Compression.ToString(),
            Format = Binder.Format.ToString(),
            BigEndian = Binder.BigEndian,
            BitBigEndian = Binder.BitBigEndian,
            Unicode = Binder.Unicode,
            Extended = Binder.Extended,
            Unk04 = Binder.Unk04,
            Unk05 = Binder.Unk05,
            MemberCount = Binder.Files.Count,
            MemberIdInversions = FindIdInversions(Binder.Files),
            DcxZstd = GetDcxZstdInfo()
        };

    private DcxZstdInfo? GetDcxZstdInfo()
    {
        if (Binder.Compression != DCX.Type.DCX_ZSTD)
            return null;
        if (DecryptedBytes.Length < 0x52 || !DecryptedBytes.AsSpan(0, 4).SequenceEqual("DCX\0"u8))
            throw new InvalidDataException("DCX_ZSTD payload is too short or missing the DCX magic.");

        uint uncompressedSize = BinaryPrimitives.ReadUInt32BigEndian(DecryptedBytes.AsSpan(0x1C, 4));
        uint compressedSize = BinaryPrimitives.ReadUInt32BigEndian(DecryptedBytes.AsSpan(0x20, 4));
        if (compressedSize > int.MaxValue || 0x4C + (int)compressedSize > DecryptedBytes.Length)
            throw new InvalidDataException($"DCX_ZSTD compressed size {compressedSize} exceeds the decrypted payload.");
        ReadOnlySpan<byte> compressed = DecryptedBytes.AsSpan(0x4C, (int)compressedSize);

        return new DcxZstdInfo
        {
            UncompressedSize = uncompressedSize,
            CompressedSize = compressedSize,
            DcxCompressionLevel = DecryptedBytes[0x30],
            DcxHeaderHex = Convert.ToHexString(DecryptedBytes.AsSpan(0, 0x4C)).ToLowerInvariant(),
            CompressedStreamSha256 = Hashing.BytesSha256(compressed),
            FrameMagicHex = Convert.ToHexString(compressed[..4]).ToLowerInvariant(),
            FrameHeaderDescriptor = compressed[4],
            WindowDescriptor = compressed[5]
        };
    }

    public BinderFile GetParamMember(string paramName)
    {
        BinderFile[] matches = Binder.Files.Where(file =>
            (file.Name ?? string.Empty).EndsWith(".param", StringComparison.OrdinalIgnoreCase) &&
            string.Equals(MemberBaseName(file.Name ?? string.Empty), paramName, StringComparison.OrdinalIgnoreCase)).ToArray();
        if (matches.Length != 1)
            throw new ValidationException($"Expected exactly one PARAM member named '{paramName}', found {matches.Length}.");
        return matches[0];
    }

    public int IndexOf(BinderFile member) => Binder.Files.IndexOf(member);

    public static string MemberBaseName(string name)
        => System.IO.Path.GetFileNameWithoutExtension(name.Replace('\\', System.IO.Path.DirectorySeparatorChar).Replace('/', System.IO.Path.DirectorySeparatorChar));

    public static MemberInfo ToMemberInfo(BinderFile file, int index, byte[]? bytes = null, bool? isParam = null)
    {
        bytes ??= file.Bytes.ToArray();
        string name = file.Name ?? string.Empty;
        return new MemberInfo
        {
            Index = index,
            Id = file.ID,
            Name = name,
            Flags = $"0x{(byte)file.Flags:X2} ({file.Flags})",
            CompressionType = file.CompressionType.ToString(),
            Length = bytes.Length,
            Sha256 = Hashing.BytesSha256(bytes),
            IsParam = isParam ?? name.EndsWith(".param", StringComparison.OrdinalIgnoreCase)
        };
    }

    public static List<MemberIdInversion> FindIdInversions(IReadOnlyList<BinderFile> files)
    {
        List<MemberIdInversion> inversions = [];
        for (int i = 1; i < files.Count; i++)
        {
            if (files[i].ID < files[i - 1].ID)
            {
                inversions.Add(new MemberIdInversion
                {
                    PreviousIndex = i - 1,
                    PreviousId = files[i - 1].ID,
                    CurrentIndex = i,
                    CurrentId = files[i].ID
                });
            }
        }
        return inversions;
    }

    private static List<ParamRowIdInversion> FindRowIdInversions(IReadOnlyList<Param.Row> rows)
    {
        List<ParamRowIdInversion> inversions = [];
        for (int index = 1; index < rows.Count; index++)
        {
            if (rows[index].ID >= rows[index - 1].ID)
                continue;
            inversions.Add(new ParamRowIdInversion
            {
                PreviousIndex = index - 1,
                PreviousId = rows[index - 1].ID,
                CurrentIndex = index,
                CurrentId = rows[index].ID
            });
        }
        return inversions;
    }

    public void Dispose() => Binder.Dispose();
}

internal static class Hashing
{
    public static string FileSha256(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    public static string BytesSha256(ReadOnlySpan<byte> bytes)
        => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();

    public static string TextSha256(string value)
        => BytesSha256(Encoding.UTF8.GetBytes(value));
}
