using System.Security.Cryptography;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using BCnEncoder.Decoder;
using BCnEncoder.Encoder;
using BCnEncoder.Shared;
using SoulsFormats;

if (args.Length < 1)
{
    Usage();
    return 2;
}

try
{
    return args[0].ToLowerInvariant() switch
    {
        "threewayaudit" when args.Length == 5 => Run(args[1], args[2], args[3], null, args[4], "Current"),
        "threewaymerge" when args.Length == 7 => Run(args[1], args[2], args[3], args[4], args[5], args[6]),
        "importadded" when args.Length == 6 => ImportAdded(args[1], args[2], args[3], args[4], args[5]),
        "overlaymerge" when args.Length == 6 => Run(null, args[1], args[2], args[3], args[4], args[5]),
        "extract" when args.Length == 3 => Extract(args[1], args[2]),
        "projectddsrects" when args.Length == 6 => ProjectDdsRects(args[1], args[2], args[3], args[4], args[5]),
        "relocateddsrects" when args.Length == 6 => RelocateDdsRects(args[1], args[2], args[3], args[4], args[5]),
        "renametexture" when args.Length == 6 => RenameTexture(args[1], args[2], args[3], args[4], args[5]),
        "normalize-pc-format" when args.Length == 5 => PcFormatCommand.Run(args[1], args[2], args[3], args[4]),
        "downscale-binder" when args.Length is 6 or 7 => DownscaleCommand.Run(args[1], args[2], args[3], args[4], args[5], args.Length == 7 ? args[6] : null, null),
        "downscale-binder" when args.Length is 8 or 9 && args[^2] == "--only" =>
            DownscaleCommand.Run(args[1], args[2], args[3], args[4], args[5], args.Length == 9 ? args[6] : null, args[^1]),
        _ => BadUsage()
    };
}
catch (Exception ex)
{
    Console.Error.WriteLine(ex);
    return 1;
}

static int BadUsage()
{
    Usage();
    return 2;
}

static void Usage()
{
    Console.Error.WriteLine("TpfMergeTool threewayaudit <base> <mod> <current> <report>");
    Console.Error.WriteLine("TpfMergeTool threewaymerge <base> <mod> <current> <out> <report> <Current|Mod>");
    Console.Error.WriteLine("TpfMergeTool importadded <base> <mod> <current> <out> <report>");
    Console.Error.WriteLine("TpfMergeTool overlaymerge <mod> <current> <out> <report> <Current|Mod>");
    Console.Error.WriteLine("TpfMergeTool extract <input.tpf.dcx> <output-directory>");
    Console.Error.WriteLine("TpfMergeTool projectddsrects <source.tpf> <current.tpf> <manifest.json> <out.tpf> <report.json>");
    Console.Error.WriteLine("TpfMergeTool relocateddsrects <source.tpf> <current.tpf> <manifest.json> <out.tpf> <report.json>");
    Console.Error.WriteLine("TpfMergeTool renametexture <input.tpf> <output.tpf> <old-name> <new-name> <report.json>");
    Console.Error.WriteLine("TpfMergeTool normalize-pc-format <input.tpf> <policy.json> <output.tpf> <report.json>");
    Console.Error.WriteLine("TpfMergeTool downscale-binder <input.bnd[.dcx]> <output.bnd[.dcx]> <maxEdge> <cacheDir> <report.json> [previewDir] [--only <texture-names.txt>]");
}

static int ImportAdded(string basePath, string modPath, string currentPath, string outputPath, string reportPath)
{
    TPF baseline = TPF.Read(basePath);
    TPF mod = TPF.Read(modPath);
    TPF current = TPF.Read(currentPath);
    var baseMap = Index(baseline, basePath);
    var modMap = Index(mod, modPath);
    var currentBefore = Index(current, currentPath);
    var addedNames = modMap.Keys.Except(baseMap.Keys, StringComparer.Ordinal).Order(StringComparer.Ordinal).ToArray();
    var imported = new List<Change>();
    var alreadyPresent = new List<string>();
    var conflicts = new List<Conflict>();

    foreach (string name in addedNames)
    {
        TPF.Texture sourceTexture = modMap[name];
        if (!currentBefore.TryGetValue(name, out TPF.Texture? targetTexture))
        {
            ApplyAdd(current, sourceTexture, imported);
            continue;
        }

        if (Equal(targetTexture, sourceTexture))
            alreadyPresent.Add(name);
        else
            conflicts.Add(new("AddedTextureCollision", name, SemanticSha(targetTexture), SemanticSha(sourceTexture), "Block"));
    }

    if (conflicts.Count > 0)
    {
        WriteImportAddedReport(reportPath, basePath, modPath, currentPath, null, addedNames, imported,
            alreadyPresent, conflicts, currentBefore.Count, null);
        throw new InvalidDataException($"Import-added blocked by {conflicts.Count} target texture collision(s). See {reportPath}.");
    }

    Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
    current.Write(outputPath);
    TPF reopened = TPF.Read(outputPath);
    var reopenedMap = Index(reopened, outputPath);

    if (reopened.Textures.Count != currentBefore.Count + imported.Count)
        throw new InvalidDataException("Import-added TPF texture count readback failed.");
    foreach (var pair in currentBefore)
        if (!reopenedMap.TryGetValue(pair.Key, out TPF.Texture? texture) || !Equal(pair.Value, texture))
            throw new InvalidDataException($"Import-added changed protected target texture '{pair.Key}'.");
    foreach (string name in addedNames)
        if (!reopenedMap.TryGetValue(name, out TPF.Texture? texture) || !Equal(modMap[name], texture))
            throw new InvalidDataException($"Import-added texture '{name}' failed semantic readback.");

    var verification = new ImportAddedVerification(reopened.Textures.Count, true, true, FileSha(outputPath));
    WriteImportAddedReport(reportPath, basePath, modPath, currentPath, outputPath, addedNames, imported,
        alreadyPresent, conflicts, currentBefore.Count, verification);
    Console.WriteLine($"ImportAdded|Discovered={addedNames.Length}|Imported={imported.Count}|AlreadyPresent={alreadyPresent.Count}|Conflicts=0|ProtectedTargetReadback=True");
    Console.WriteLine($"Report|{reportPath}");
    Console.WriteLine($"Wrote|{outputPath}");
    return 0;
}

static void WriteImportAddedReport(
    string reportPath,
    string basePath,
    string modPath,
    string currentPath,
    string? outputPath,
    string[] addedNames,
    List<Change> imported,
    List<string> alreadyPresent,
    List<Conflict> conflicts,
    int protectedTargetTextureCount,
    ImportAddedVerification? verification)
{
    var report = new
    {
        Schema = "EldenNR.TpfMergeTool.ImportAdded.v1",
        Mode = "ImportAdded",
        Base = new { Path = Path.GetFullPath(basePath), Sha256 = FileSha(basePath) },
        Mod = new { Path = Path.GetFullPath(modPath), Sha256 = FileSha(modPath) },
        Current = new { Path = Path.GetFullPath(currentPath), Sha256 = FileSha(currentPath) },
        Output = outputPath is null ? null : new { Path = Path.GetFullPath(outputPath), Sha256 = FileSha(outputPath) },
        DiscoveredAddedTextureNames = addedNames,
        Imported = imported,
        AlreadyPresent = alreadyPresent,
        Conflicts = conflicts,
        ProtectedTargetTextureCount = protectedTargetTextureCount,
        Verification = verification
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
}

static int RenameTexture(string inputPath, string outputPath, string oldName, string newName, string reportPath)
{
    if (string.IsNullOrWhiteSpace(oldName) || string.IsNullOrWhiteSpace(newName))
        throw new ArgumentException("Texture names must not be empty.");

    TPF input = TPF.Read(inputPath);
    _ = Index(input, inputPath);
    TPF.Texture texture = input.Textures.SingleOrDefault(t => t.Name == oldName)
        ?? throw new InvalidDataException($"Texture '{oldName}' is missing from {inputPath}.");
    if (input.Textures.Any(t => t.Name == newName))
        throw new InvalidDataException($"Texture '{newName}' already exists in {inputPath}.");

    string inputSha = FileSha(inputPath);
    string beforeSemanticSha = SemanticSha(texture);
    texture.Name = newName;
    string afterSemanticSha = SemanticSha(texture);

    Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
    input.Write(outputPath);
    TPF reopened = TPF.Read(outputPath);
    _ = Index(reopened, outputPath);
    TPF.Texture reopenedTexture = reopened.Textures.SingleOrDefault(t => t.Name == newName)
        ?? throw new InvalidDataException($"Renamed texture '{newName}' failed readback from {outputPath}.");
    if (SemanticSha(reopenedTexture) != afterSemanticSha || reopened.Textures.Count != input.Textures.Count)
        throw new InvalidDataException("Renamed TPF semantic readback failed.");

    var report = new
    {
        Schema = "EldenNR.TpfMergeTool.RenameTexture.v1",
        Input = new { Path = Path.GetFullPath(inputPath), Sha256 = inputSha },
        Output = new { Path = Path.GetFullPath(outputPath), Sha256 = FileSha(outputPath) },
        OldName = oldName,
        NewName = newName,
        BeforeSemanticSha256 = beforeSemanticSha,
        AfterSemanticSha256 = afterSemanticSha,
        TextureCount = reopened.Textures.Count,
        SemanticReadback = true
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"RenameTexture|{oldName}->{newName}|Textures={reopened.Textures.Count}|Readback=True");
    Console.WriteLine($"Report|{reportPath}");
    Console.WriteLine($"Wrote|{outputPath}");
    return 0;
}

static int Extract(string inputPath, string outputDirectory)
{
    TPF input = TPF.Read(inputPath);
    _ = Index(input, inputPath);
    Directory.CreateDirectory(outputDirectory);
    var manifest = new List<object>();
    foreach (TPF.Texture texture in input.Textures)
    {
        string fileName = texture.Name + ".dds";
        string outputPath = Path.Combine(outputDirectory, fileName);
        File.WriteAllBytes(outputPath, texture.Bytes);
        manifest.Add(new
        {
            texture.Name,
            texture.Format,
            Type = (int)texture.Type,
            texture.Mipmaps,
            texture.Flags1,
            Length = texture.Bytes.Length,
            Sha256 = Convert.ToHexString(SHA256.HashData(texture.Bytes))
        });
    }
    File.WriteAllText(Path.Combine(outputDirectory, "manifest.json"), JsonSerializer.Serialize(manifest, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"Extracted|Textures={input.Textures.Count}|Directory={outputDirectory}");
    return 0;
}

static int ProjectDdsRects(string sourcePath, string currentPath, string manifestPath, string outputPath, string reportPath)
{
    string sourceSha = FileSha(sourcePath);
    string currentSha = FileSha(currentPath);
    using JsonDocument manifestDocument = JsonDocument.Parse(File.ReadAllText(manifestPath));
    JsonElement root = manifestDocument.RootElement;
    if (root.GetProperty("Schema").GetString() != "EldenNR.TpfMergeTool.DdsRectProjection.v1")
        throw new InvalidDataException("Unsupported DDS rectangle projection manifest schema.");
    string expectedSourceSha = root.GetProperty("ExpectedSourceSha256").GetString()
        ?? throw new InvalidDataException("ExpectedSourceSha256 is required.");
    string expectedCurrentSha = root.GetProperty("ExpectedCurrentSha256").GetString()
        ?? throw new InvalidDataException("ExpectedCurrentSha256 is required.");
    if (!sourceSha.Equals(expectedSourceSha, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException($"Source TPF hash mismatch. Expected {expectedSourceSha}, got {sourceSha}.");
    if (!currentSha.Equals(expectedCurrentSha, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException($"Current TPF hash mismatch. Expected {expectedCurrentSha}, got {currentSha}.");

    string textureName = root.GetProperty("TextureName").GetString()
        ?? throw new InvalidDataException("TextureName is required.");
    RectSpec[] rectangles = root.GetProperty("Rectangles").EnumerateArray()
        .Select(element => new RectSpec(
            element.GetProperty("Name").GetString() ?? throw new InvalidDataException("Rectangle Name is required."),
            element.GetProperty("X").GetInt32(),
            element.GetProperty("Y").GetInt32(),
            element.GetProperty("Width").GetInt32(),
            element.GetProperty("Height").GetInt32()))
        .ToArray();
    if (rectangles.Length == 0)
        throw new InvalidDataException("At least one rectangle is required.");
    if (rectangles.Select(rectangle => rectangle.Name).Distinct(StringComparer.Ordinal).Count() != rectangles.Length)
        throw new InvalidDataException("Rectangle names must be unique.");

    TPF source = TPF.Read(sourcePath);
    TPF current = TPF.Read(currentPath);
    Dictionary<string, TPF.Texture> sourceMap = Index(source, sourcePath);
    Dictionary<string, TPF.Texture> currentMap = Index(current, currentPath);
    if (!sourceMap.TryGetValue(textureName, out TPF.Texture? sourceTexture))
        throw new InvalidDataException($"Source texture '{textureName}' is missing.");
    if (!currentMap.TryGetValue(textureName, out TPF.Texture? currentTexture))
        throw new InvalidDataException($"Current texture '{textureName}' is missing.");
    DdsInfo sourceDds = ReadDdsInfo(sourceTexture.Bytes, "source");
    DdsInfo currentDds = ReadDdsInfo(currentTexture.Bytes, "current");
    if (sourceDds.Width != currentDds.Width || sourceDds.Height != currentDds.Height ||
        sourceDds.BlockSize != currentDds.BlockSize || sourceDds.Format != currentDds.Format)
        throw new InvalidDataException(
            $"Source/current DDS geometry mismatch: source={sourceDds.Width}x{sourceDds.Height}/{sourceDds.Format}/block{sourceDds.BlockSize}/mips{sourceDds.Levels.Count}; " +
            $"current={currentDds.Width}x{currentDds.Height}/{currentDds.Format}/block{currentDds.BlockSize}/mips{currentDds.Levels.Count}.");

    var sourceMipPayloads = new List<byte[]>(currentDds.Levels.Count);
    int directlyProvidedMipCount = Math.Min(sourceDds.Levels.Count, currentDds.Levels.Count);
    for (int level = 0; level < directlyProvidedMipCount; level++)
    {
        DdsMip sourceMip = sourceDds.Levels[level];
        DdsMip currentMip = currentDds.Levels[level];
        if (sourceMip.Width != currentMip.Width || sourceMip.Height != currentMip.Height ||
            sourceMip.BlocksWide != currentMip.BlocksWide || sourceMip.BlocksHigh != currentMip.BlocksHigh)
            throw new InvalidDataException($"Source/current DDS mip {level} geometry does not match.");
        sourceMipPayloads.Add(sourceTexture.Bytes.AsSpan(sourceMip.Offset, sourceMip.Length).ToArray());
    }

    string sourceMipStrategy = "SourceProvided";
    int generatedMipCount = 0;
    if (sourceMipPayloads.Count < currentDds.Levels.Count)
    {
        CompressionFormat compressionFormat = ToEncoderFormat(sourceDds.Format);
        DdsMip topMip = sourceDds.Levels[0];
        byte[] topLevelBlocks = sourceTexture.Bytes.AsSpan(topMip.Offset, topMip.Length).ToArray();
        ColorRgba32[] decoded = new BcDecoder().DecodeRaw(topLevelBlocks, sourceDds.Width, sourceDds.Height, compressionFormat);
        byte[] rgbaBytes = MemoryMarshal.AsBytes(decoded.AsSpan()).ToArray();
        var encoder = new BcEncoder(compressionFormat);
        encoder.OutputOptions.GenerateMipMaps = true;
        encoder.OutputOptions.MaxMipMapLevel = currentDds.Levels.Count;
        encoder.OutputOptions.Quality = CompressionQuality.Balanced;
        encoder.Options.IsParallel = true;
        byte[][] generated = encoder.EncodeToRawBytes(rgbaBytes, sourceDds.Width, sourceDds.Height, PixelFormat.Rgba32);
        if (generated.Length < currentDds.Levels.Count)
            throw new InvalidDataException($"Mip synthesis produced {generated.Length} level(s); {currentDds.Levels.Count} are required.");
        for (int level = sourceMipPayloads.Count; level < currentDds.Levels.Count; level++)
        {
            if (generated[level].Length != currentDds.Levels[level].Length)
                throw new InvalidDataException(
                    $"Synthesized DDS mip {level} length mismatch: got {generated[level].Length}, expected {currentDds.Levels[level].Length}.");
            sourceMipPayloads.Add(generated[level]);
            generatedMipCount++;
        }
        sourceMipStrategy = "SourceProvidedThenSynthesizedFromTopLevel";
    }

    foreach (RectSpec rectangle in rectangles)
    {
        if (rectangle.X < 0 || rectangle.Y < 0 || rectangle.Width <= 0 || rectangle.Height <= 0 ||
            rectangle.X + rectangle.Width > currentDds.Width || rectangle.Y + rectangle.Height > currentDds.Height)
            throw new InvalidDataException($"Rectangle '{rectangle.Name}' is outside the top-level DDS bounds.");
        if ((rectangle.X | rectangle.Y | rectangle.Width | rectangle.Height) % 4 != 0)
            throw new InvalidDataException($"Rectangle '{rectangle.Name}' must be aligned to 4x4 DDS compression blocks.");
    }

    var touched = new HashSet<DdsBlock>();
    foreach (RectSpec rectangle in rectangles)
    {
        for (int level = 0; level < currentDds.Levels.Count; level++)
        {
            DdsMip mip = currentDds.Levels[level];
            long scale = 1L << level;
            int startX = (int)(rectangle.X / scale);
            int startY = (int)(rectangle.Y / scale);
            int endX = (int)((rectangle.X + (long)rectangle.Width + scale - 1) / scale);
            int endY = (int)((rectangle.Y + (long)rectangle.Height + scale - 1) / scale);
            int startBlockX = startX / 4;
            int startBlockY = startY / 4;
            int endBlockX = Math.Min(mip.BlocksWide, (endX + 3) / 4);
            int endBlockY = Math.Min(mip.BlocksHigh, (endY + 3) / 4);
            for (int blockY = startBlockY; blockY < endBlockY; blockY++)
                for (int blockX = startBlockX; blockX < endBlockX; blockX++)
                    touched.Add(new(level, blockX, blockY));
        }
    }

    byte[] projectedBytes = (byte[])currentTexture.Bytes.Clone();
    foreach (DdsBlock block in touched)
    {
        DdsMip currentMip = currentDds.Levels[block.Level];
        int sourceOffset = checked((block.Y * currentMip.BlocksWide + block.X) * sourceDds.BlockSize);
        int currentOffset = checked(currentMip.Offset + (block.Y * currentMip.BlocksWide + block.X) * currentDds.BlockSize);
        sourceMipPayloads[block.Level].AsSpan(sourceOffset, sourceDds.BlockSize)
            .CopyTo(projectedBytes.AsSpan(currentOffset, currentDds.BlockSize));
    }

    string beforeTextureSha = SemanticSha(currentTexture);
    var protectedTextures = current.Textures
        .Where(texture => texture.Name != textureName)
        .ToDictionary(texture => texture.Name, SemanticSha, StringComparer.Ordinal);
    currentTexture.Bytes = projectedBytes;
    string afterTextureSha = SemanticSha(currentTexture);

    Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
    current.Write(outputPath);
    TPF reopened = TPF.Read(outputPath);
    Dictionary<string, TPF.Texture> reopenedMap = Index(reopened, outputPath);
    if (!reopenedMap.TryGetValue(textureName, out TPF.Texture? reopenedTexture) ||
        !reopenedTexture.Bytes.SequenceEqual(projectedBytes) || SemanticSha(reopenedTexture) != afterTextureSha)
        throw new InvalidDataException("Projected DDS texture failed exact readback.");
    foreach (var pair in protectedTextures)
        if (!reopenedMap.TryGetValue(pair.Key, out TPF.Texture? texture) || SemanticSha(texture) != pair.Value)
            throw new InvalidDataException($"Projection changed protected texture '{pair.Key}'.");

    var perMip = touched.GroupBy(block => block.Level).OrderBy(group => group.Key)
        .Select(group => new
        {
            Level = group.Key,
            currentDds.Levels[group.Key].Width,
            currentDds.Levels[group.Key].Height,
            Blocks = group.Count()
        }).ToArray();
    var report = new
    {
        Schema = "EldenNR.TpfMergeTool.DdsRectProjection.v1",
        Source = new { Path = Path.GetFullPath(sourcePath), Sha256 = sourceSha, TextureSemanticSha256 = SemanticSha(sourceTexture) },
        Current = new { Path = Path.GetFullPath(currentPath), Sha256 = currentSha, TextureSemanticSha256 = beforeTextureSha },
        Manifest = new { Path = Path.GetFullPath(manifestPath), Sha256 = FileSha(manifestPath) },
        Output = new { Path = Path.GetFullPath(outputPath), Sha256 = FileSha(outputPath), TextureSemanticSha256 = afterTextureSha },
        TextureName = textureName,
        TpfMetadata = new
        {
            Source = new { sourceTexture.Format, Type = (int)sourceTexture.Type, sourceTexture.Mipmaps, sourceTexture.Flags1 },
            CurrentPreserved = new { currentTexture.Format, Type = (int)currentTexture.Type, currentTexture.Mipmaps, currentTexture.Flags1 }
        },
        Dds = new { currentDds.Format, currentDds.Width, currentDds.Height, MipCount = currentDds.Levels.Count, currentDds.BlockSize },
        SourceMipHandling = new
        {
            Strategy = sourceMipStrategy,
            SourceProvidedMipCount = directlyProvidedMipCount,
            GeneratedMipCount = generatedMipCount,
            GeneratedFrom = generatedMipCount == 0 ? null : "Decoded source top level",
            Encoder = generatedMipCount == 0 ? null : "BCnEncoder.Net 2.3.0",
            Quality = generatedMipCount == 0 ? null : nameof(CompressionQuality.Balanced),
            SourceTopLevelBlocksPreserved = true
        },
        Rectangles = rectangles,
        RectangleCount = rectangles.Length,
        TouchedBlocks = touched.Count,
        PerMip = perMip,
        Verification = new
        {
            ExactTargetTextureReadback = true,
            ProtectedTextureCount = protectedTextures.Count,
            ProtectedTexturesUnchanged = true,
            OutputTextureCount = reopened.Textures.Count
        }
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"ProjectDdsRects|Texture={textureName}|Rects={rectangles.Length}|Blocks={touched.Count}|Mips={currentDds.Levels.Count}|Readback=True");
    Console.WriteLine($"Report|{reportPath}");
    Console.WriteLine($"Wrote|{outputPath}");
    return 0;
}

static int RelocateDdsRects(string sourcePath, string currentPath, string manifestPath, string outputPath, string reportPath)
{
    string sourceSha = FileSha(sourcePath);
    string currentSha = FileSha(currentPath);
    using JsonDocument manifestDocument = JsonDocument.Parse(File.ReadAllText(manifestPath));
    JsonElement root = manifestDocument.RootElement;
    if (root.GetProperty("Schema").GetString() != "EldenNR.TpfMergeTool.DdsRectRelocation.v1")
        throw new InvalidDataException("Unsupported DDS rectangle relocation manifest schema.");
    string expectedSourceSha = root.GetProperty("ExpectedSourceSha256").GetString()
        ?? throw new InvalidDataException("ExpectedSourceSha256 is required.");
    string expectedCurrentSha = root.GetProperty("ExpectedCurrentSha256").GetString()
        ?? throw new InvalidDataException("ExpectedCurrentSha256 is required.");
    if (!sourceSha.Equals(expectedSourceSha, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException($"Source TPF hash mismatch. Expected {expectedSourceSha}, got {sourceSha}.");
    if (!currentSha.Equals(expectedCurrentSha, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException($"Current TPF hash mismatch. Expected {expectedCurrentSha}, got {currentSha}.");

    string textureName = root.GetProperty("TextureName").GetString()
        ?? throw new InvalidDataException("TextureName is required.");
    RelocatedRectSpec[] rectangles = root.GetProperty("Rectangles").EnumerateArray()
        .Select(element => new RelocatedRectSpec(
            element.GetProperty("Name").GetString() ?? throw new InvalidDataException("Rectangle Name is required."),
            element.GetProperty("SourceX").GetInt32(),
            element.GetProperty("SourceY").GetInt32(),
            element.GetProperty("TargetX").GetInt32(),
            element.GetProperty("TargetY").GetInt32(),
            element.GetProperty("Width").GetInt32(),
            element.GetProperty("Height").GetInt32()))
        .ToArray();
    if (rectangles.Length == 0)
        throw new InvalidDataException("At least one rectangle is required.");
    if (rectangles.Select(rectangle => rectangle.Name).Distinct(StringComparer.Ordinal).Count() != rectangles.Length)
        throw new InvalidDataException("Rectangle names must be unique.");

    TPF source = TPF.Read(sourcePath);
    TPF current = TPF.Read(currentPath);
    Dictionary<string, TPF.Texture> sourceMap = Index(source, sourcePath);
    Dictionary<string, TPF.Texture> currentMap = Index(current, currentPath);
    if (!sourceMap.TryGetValue(textureName, out TPF.Texture? sourceTexture))
        throw new InvalidDataException($"Source texture '{textureName}' is missing.");
    if (!currentMap.TryGetValue(textureName, out TPF.Texture? currentTexture))
        throw new InvalidDataException($"Current texture '{textureName}' is missing.");
    DdsInfo sourceDds = ReadDdsInfo(sourceTexture.Bytes, "source");
    DdsInfo currentDds = ReadDdsInfo(currentTexture.Bytes, "current");
    if (sourceDds.BlockSize != currentDds.BlockSize || sourceDds.Format != currentDds.Format)
        throw new InvalidDataException(
            $"Source/current DDS geometry mismatch: source={sourceDds.Width}x{sourceDds.Height}/{sourceDds.Format}/block{sourceDds.BlockSize}/mips{sourceDds.Levels.Count}; " +
            $"current={currentDds.Width}x{currentDds.Height}/{currentDds.Format}/block{currentDds.BlockSize}/mips{currentDds.Levels.Count}.");

    foreach (RelocatedRectSpec rectangle in rectangles)
    {
        if (rectangle.SourceX < 0 || rectangle.SourceY < 0 || rectangle.TargetX < 0 || rectangle.TargetY < 0 ||
            rectangle.Width <= 0 || rectangle.Height <= 0 ||
            rectangle.SourceX + rectangle.Width > sourceDds.Width || rectangle.SourceY + rectangle.Height > sourceDds.Height ||
            rectangle.TargetX + rectangle.Width > currentDds.Width || rectangle.TargetY + rectangle.Height > currentDds.Height)
            throw new InvalidDataException($"Rectangle '{rectangle.Name}' is outside the top-level DDS bounds.");
        if ((rectangle.SourceX | rectangle.SourceY | rectangle.TargetX | rectangle.TargetY | rectangle.Width | rectangle.Height) % 4 != 0)
            throw new InvalidDataException($"Rectangle '{rectangle.Name}' must be aligned to 4x4 DDS compression blocks.");
    }
    for (int i = 0; i < rectangles.Length; i++)
        for (int j = i + 1; j < rectangles.Length; j++)
            if (RectanglesOverlap(rectangles[i].TargetX, rectangles[i].TargetY, rectangles[i].Width, rectangles[i].Height,
                    rectangles[j].TargetX, rectangles[j].TargetY, rectangles[j].Width, rectangles[j].Height))
                throw new InvalidDataException($"Target rectangles '{rectangles[i].Name}' and '{rectangles[j].Name}' overlap.");

    var sourceMipPayloads = new List<byte[]>(currentDds.Levels.Count);
    int directlyProvidedMipCount = Math.Min(sourceDds.Levels.Count, currentDds.Levels.Count);
    for (int level = 0; level < directlyProvidedMipCount; level++)
    {
        DdsMip sourceMip = sourceDds.Levels[level];
        sourceMipPayloads.Add(sourceTexture.Bytes.AsSpan(sourceMip.Offset, sourceMip.Length).ToArray());
    }

    string sourceMipStrategy = "SourceProvided";
    int generatedMipCount = 0;
    byte[][]? generatedRawMips = null;
    CompressionFormat compressionFormat = ToEncoderFormat(sourceDds.Format);
    if (sourceMipPayloads.Count < currentDds.Levels.Count)
    {
        DdsMip topMip = sourceDds.Levels[0];
        byte[] topLevelBlocks = sourceTexture.Bytes.AsSpan(topMip.Offset, topMip.Length).ToArray();
        ColorRgba32[] decoded = new BcDecoder().DecodeRaw(topLevelBlocks, sourceDds.Width, sourceDds.Height, compressionFormat);
        byte[] rgbaBytes = MemoryMarshal.AsBytes(decoded.AsSpan()).ToArray();
        // Use the same library mip mapper without compressing the entire source
        // atlas. Only the selected target blocks are compressed below.
        var encoder = new BcEncoder(CompressionFormat.Rgba);
        encoder.OutputOptions.GenerateMipMaps = true;
        encoder.OutputOptions.MaxMipMapLevel = currentDds.Levels.Count;
        encoder.OutputOptions.Quality = CompressionQuality.Balanced;
        encoder.Options.IsParallel = true;
        byte[][] generated = encoder.EncodeToRawBytes(rgbaBytes, sourceDds.Width, sourceDds.Height, PixelFormat.Rgba32);
        generatedRawMips = generated;
        if (generated.Length < currentDds.Levels.Count)
            throw new InvalidDataException($"Mip synthesis produced {generated.Length} level(s); {currentDds.Levels.Count} are required.");
        for (int level = sourceMipPayloads.Count; level < currentDds.Levels.Count; level++)
        {
            int sourceMipWidth = Math.Max(1, sourceDds.Width >> level);
            int sourceMipHeight = Math.Max(1, sourceDds.Height >> level);
            int expectedLength = checked(sourceMipWidth * sourceMipHeight * 4);
            if (generated[level].Length != expectedLength)
                throw new InvalidDataException(
                    $"Synthesized source DDS mip {level} length mismatch: got {generated[level].Length}, expected {expectedLength}.");
            generatedMipCount++;
        }
        sourceMipStrategy = "SourceProvidedThenRawMipSynthesisFromTopLevel";
    }

    byte[] projectedBytes = (byte[])currentTexture.Bytes.Clone();
    var touched = new HashSet<DdsBlock>();
    var perMipDetails = new List<object>();
    var decoder = new BcDecoder();
    for (int level = 0; level < currentDds.Levels.Count; level++)
    {
        DdsMip mip = currentDds.Levels[level];
        int sourceWidth = Math.Max(1, sourceDds.Width >> level);
        int sourceHeight = Math.Max(1, sourceDds.Height >> level);
        int sourceBlocksWide = (sourceWidth + 3) / 4;
        long blockAlignment = 4L << level;
        bool canCopyBlocks = level < sourceMipPayloads.Count && rectangles.All(r =>
            r.SourceX % blockAlignment == 0 && r.SourceY % blockAlignment == 0 &&
            r.TargetX % blockAlignment == 0 && r.TargetY % blockAlignment == 0 &&
            r.Width % blockAlignment == 0 && r.Height % blockAlignment == 0);
        if (canCopyBlocks)
        {
            long blockScale = 1L << level;
            var copied = new HashSet<DdsBlock>();
            foreach (RelocatedRectSpec rectangle in rectangles)
            {
                int sourceBlockX = (int)(rectangle.SourceX / blockScale / 4);
                int sourceBlockY = (int)(rectangle.SourceY / blockScale / 4);
                int targetBlockX = (int)(rectangle.TargetX / blockScale / 4);
                int targetBlockY = (int)(rectangle.TargetY / blockScale / 4);
                int blocksWide = (int)(rectangle.Width / blockScale / 4);
                int blocksHigh = (int)(rectangle.Height / blockScale / 4);
                for (int y = 0; y < blocksHigh; y++)
                    for (int x = 0; x < blocksWide; x++)
                    {
                        int sourceOffset = ((sourceBlockY + y) * sourceBlocksWide + sourceBlockX + x) * currentDds.BlockSize;
                        int outputOffset = mip.Offset + ((targetBlockY + y) * mip.BlocksWide + targetBlockX + x) * currentDds.BlockSize;
                        sourceMipPayloads[level].AsSpan(sourceOffset, currentDds.BlockSize)
                            .CopyTo(projectedBytes.AsSpan(outputOffset, currentDds.BlockSize));
                        var block = new DdsBlock(level, targetBlockX + x, targetBlockY + y);
                        copied.Add(block);
                        touched.Add(block);
                    }
            }
            perMipDetails.Add(new { Level = level, mip.Width, mip.Height, ModifiedBlocks = copied.Count, Transfer = "ExactCompressedBlocks" });
            continue;
        }
        ColorRgba32[] sourcePixels = level < sourceMipPayloads.Count
            ? decoder.DecodeRaw(sourceMipPayloads[level], sourceWidth, sourceHeight, compressionFormat)
            : MemoryMarshal.Cast<byte, ColorRgba32>(generatedRawMips![level]).ToArray();
        byte[] currentMipPayload = currentTexture.Bytes.AsSpan(mip.Offset, mip.Length).ToArray();
        ColorRgba32[] targetPixels = decoder.DecodeRaw(currentMipPayload, mip.Width, mip.Height, compressionFormat);
        var levelTouched = new HashSet<DdsBlock>();
        long scale = 1L << level;

        foreach (RelocatedRectSpec rectangle in rectangles)
        {
            PixelBounds sourceBounds = ScaleBounds(rectangle.SourceX, rectangle.SourceY, rectangle.Width, rectangle.Height, scale, sourceWidth, sourceHeight);
            PixelBounds targetBounds = ScaleBounds(rectangle.TargetX, rectangle.TargetY, rectangle.Width, rectangle.Height, scale, mip.Width, mip.Height);
            for (int targetY = targetBounds.Top; targetY < targetBounds.Bottom; targetY++)
            {
                int relativeY = targetY - targetBounds.Top;
                int sourceY = sourceBounds.Top + Math.Min(sourceBounds.Height - 1,
                    (int)((long)relativeY * sourceBounds.Height / targetBounds.Height));
                for (int targetX = targetBounds.Left; targetX < targetBounds.Right; targetX++)
                {
                    int relativeX = targetX - targetBounds.Left;
                    int sourceX = sourceBounds.Left + Math.Min(sourceBounds.Width - 1,
                        (int)((long)relativeX * sourceBounds.Width / targetBounds.Width));
                    targetPixels[targetY * mip.Width + targetX] = sourcePixels[sourceY * sourceWidth + sourceX];
                    levelTouched.Add(new(level, targetX / 4, targetY / 4));
                }
            }
        }

        int minBlockX = levelTouched.Min(block => block.X);
        int maxBlockX = levelTouched.Max(block => block.X);
        int minBlockY = levelTouched.Min(block => block.Y);
        int maxBlockY = levelTouched.Max(block => block.Y);
        int regionBlocksWide = maxBlockX - minBlockX + 1;
        int regionBlocksHigh = maxBlockY - minBlockY + 1;
        int regionWidth = regionBlocksWide * 4;
        int regionHeight = regionBlocksHigh * 4;
        var regionPixels = new ColorRgba32[checked(regionWidth * regionHeight)];
        for (int y = 0; y < regionHeight; y++)
        {
            int imageY = Math.Min(mip.Height - 1, minBlockY * 4 + y);
            for (int x = 0; x < regionWidth; x++)
            {
                int imageX = Math.Min(mip.Width - 1, minBlockX * 4 + x);
                regionPixels[y * regionWidth + x] = targetPixels[imageY * mip.Width + imageX];
            }
        }

        var encoder = new BcEncoder(compressionFormat);
        encoder.OutputOptions.GenerateMipMaps = false;
        encoder.OutputOptions.Quality = CompressionQuality.Balanced;
        encoder.Options.IsParallel = true;
        byte[] regionRgba = MemoryMarshal.AsBytes(regionPixels.AsSpan()).ToArray();
        byte[][] encoded = encoder.EncodeToRawBytes(regionRgba, regionWidth, regionHeight, PixelFormat.Rgba32);
        if (encoded.Length == 0 || encoded[0].Length != checked(regionBlocksWide * regionBlocksHigh * currentDds.BlockSize))
            throw new InvalidDataException($"Encoded DDS mip {level} region has an unexpected length.");

        foreach (DdsBlock block in levelTouched)
        {
            int regionBlockX = block.X - minBlockX;
            int regionBlockY = block.Y - minBlockY;
            int encodedOffset = checked((regionBlockY * regionBlocksWide + regionBlockX) * currentDds.BlockSize);
            int outputOffset = checked(mip.Offset + (block.Y * mip.BlocksWide + block.X) * currentDds.BlockSize);
            encoded[0].AsSpan(encodedOffset, currentDds.BlockSize)
                .CopyTo(projectedBytes.AsSpan(outputOffset, currentDds.BlockSize));
            touched.Add(block);
        }

        perMipDetails.Add(new
        {
            Level = level,
            mip.Width,
            mip.Height,
            ModifiedBlocks = levelTouched.Count,
            EncodedRegion = new { MinBlockX = minBlockX, MinBlockY = minBlockY, BlocksWide = regionBlocksWide, BlocksHigh = regionBlocksHigh }
        });
    }

    for (int level = 0; level < currentDds.Levels.Count; level++)
    {
        DdsMip mip = currentDds.Levels[level];
        for (int blockY = 0; blockY < mip.BlocksHigh; blockY++)
            for (int blockX = 0; blockX < mip.BlocksWide; blockX++)
            {
                var block = new DdsBlock(level, blockX, blockY);
                if (touched.Contains(block))
                    continue;
                int offset = checked(mip.Offset + (blockY * mip.BlocksWide + blockX) * currentDds.BlockSize);
                if (!projectedBytes.AsSpan(offset, currentDds.BlockSize)
                        .SequenceEqual(currentTexture.Bytes.AsSpan(offset, currentDds.BlockSize)))
                    throw new InvalidDataException($"Relocation changed untouched mip {level} block ({blockX},{blockY}).");
            }
    }

    string beforeTextureSha = SemanticSha(currentTexture);
    var protectedTextures = current.Textures
        .Where(texture => texture.Name != textureName)
        .ToDictionary(texture => texture.Name, SemanticSha, StringComparer.Ordinal);
    currentTexture.Bytes = projectedBytes;
    string afterTextureSha = SemanticSha(currentTexture);

    Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
    current.Write(outputPath);
    TPF reopened = TPF.Read(outputPath);
    Dictionary<string, TPF.Texture> reopenedMap = Index(reopened, outputPath);
    if (!reopenedMap.TryGetValue(textureName, out TPF.Texture? reopenedTexture) ||
        !reopenedTexture.Bytes.SequenceEqual(projectedBytes) || SemanticSha(reopenedTexture) != afterTextureSha)
        throw new InvalidDataException("Relocated DDS texture failed exact readback.");
    foreach (var pair in protectedTextures)
        if (!reopenedMap.TryGetValue(pair.Key, out TPF.Texture? texture) || SemanticSha(texture) != pair.Value)
            throw new InvalidDataException($"Relocation changed protected texture '{pair.Key}'.");

    var report = new
    {
        Schema = "EldenNR.TpfMergeTool.DdsRectRelocation.v1",
        Source = new { Path = Path.GetFullPath(sourcePath), Sha256 = sourceSha, TextureSemanticSha256 = SemanticSha(sourceTexture) },
        Current = new { Path = Path.GetFullPath(currentPath), Sha256 = currentSha, TextureSemanticSha256 = beforeTextureSha },
        Manifest = new { Path = Path.GetFullPath(manifestPath), Sha256 = FileSha(manifestPath) },
        Output = new { Path = Path.GetFullPath(outputPath), Sha256 = FileSha(outputPath), TextureSemanticSha256 = afterTextureSha },
        TextureName = textureName,
        TpfMetadata = new
        {
            Source = new { sourceTexture.Format, Type = (int)sourceTexture.Type, sourceTexture.Mipmaps, sourceTexture.Flags1 },
            CurrentPreserved = new { currentTexture.Format, Type = (int)currentTexture.Type, currentTexture.Mipmaps, currentTexture.Flags1 }
        },
        Dds = new { currentDds.Format, currentDds.Width, currentDds.Height, MipCount = currentDds.Levels.Count, currentDds.BlockSize },
        SourceMipHandling = new
        {
            Strategy = sourceMipStrategy,
            SourceProvidedMipCount = directlyProvidedMipCount,
            GeneratedMipCount = generatedMipCount
        },
        Rectangles = rectangles,
        RectangleCount = rectangles.Length,
        TouchedBlocks = touched.Count,
        PerMip = perMipDetails,
        Recompression = new
        {
            Scope = "Target blocks intersecting relocated rectangles only",
            Encoder = "BCnEncoder.Net 2.3.0",
            Quality = nameof(CompressionQuality.Balanced),
            Sampling = "Nearest source-mip pixel mapped to target-mip bounds"
        },
        Verification = new
        {
            ExactTargetTextureReadback = true,
            UntouchedTargetBlocksUnchanged = true,
            ProtectedTextureCount = protectedTextures.Count,
            ProtectedTexturesUnchanged = true,
            OutputTextureCount = reopened.Textures.Count
        }
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"RelocateDdsRects|Texture={textureName}|Rects={rectangles.Length}|Blocks={touched.Count}|Mips={currentDds.Levels.Count}|Readback=True");
    Console.WriteLine($"Report|{reportPath}");
    Console.WriteLine($"Wrote|{outputPath}");
    return 0;
}

static PixelBounds ScaleBounds(int x, int y, int width, int height, long scale, int mipWidth, int mipHeight)
{
    int left = Math.Clamp((int)(x / scale), 0, mipWidth - 1);
    int top = Math.Clamp((int)(y / scale), 0, mipHeight - 1);
    int right = Math.Clamp((int)((x + (long)width + scale - 1) / scale), left + 1, mipWidth);
    int bottom = Math.Clamp((int)((y + (long)height + scale - 1) / scale), top + 1, mipHeight);
    return new(left, top, right, bottom);
}

static bool RectanglesOverlap(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh) =>
    ax < bx + bw && ax + aw > bx && ay < by + bh && ay + ah > by;

static int Run(string? basePath, string modPath, string currentPath, string? outputPath, string reportPath, string choice)
{
    if (!choice.Equals("Current", StringComparison.OrdinalIgnoreCase) &&
        !choice.Equals("Mod", StringComparison.OrdinalIgnoreCase) &&
        !choice.Equals("Block", StringComparison.OrdinalIgnoreCase))
        throw new ArgumentException("Conflict choice must be Current, Mod, or Block.");

    TPF? baseline = basePath is null ? null : TPF.Read(basePath);
    TPF mod = TPF.Read(modPath);
    TPF current = TPF.Read(currentPath);
    var baseMap = baseline is null ? new Dictionary<string, TPF.Texture>(StringComparer.Ordinal) : Index(baseline, basePath!);
    var modMap = Index(mod, modPath);
    _ = Index(current, currentPath);

    var changes = new List<Change>();
    var conflicts = new List<Conflict>();
    var blockMerges = new List<BlockMergeResult>();
    var names = baseline is null
        ? modMap.Keys.Order(StringComparer.Ordinal)
        : baseMap.Keys.Union(modMap.Keys, StringComparer.Ordinal).Order(StringComparer.Ordinal);

    foreach (string name in names)
    {
        baseMap.TryGetValue(name, out TPF.Texture? b);
        modMap.TryGetValue(name, out TPF.Texture? m);
        int currentIndex = current.Textures.FindIndex(t => t.Name == name);
        TPF.Texture? c = currentIndex >= 0 ? current.Textures[currentIndex] : null;

        if (baseline is null || b is null)
        {
            if (m is null)
                continue;
            if (c is null)
                ApplyAdd(current, m, changes);
            else if (!Equal(c, m))
                Resolve("AddedTextureCollision", name, c, m, current, currentIndex, choice, conflicts, changes);
            continue;
        }

        if (m is null)
        {
            if (c is null)
                continue;
            if (Equal(c, b))
                ApplyRemove(current, currentIndex, c, changes);
            else
                ResolveRemoval(name, c, current, currentIndex, choice, conflicts, changes);
            continue;
        }

        if (Equal(b, m))
            continue;
        if (c is null)
        {
            conflicts.Add(new("ChangedTextureMissingInCurrent", name, null, SemanticSha(m), choice));
            if (choice.Equals("Mod", StringComparison.OrdinalIgnoreCase))
                ApplyAdd(current, m, changes);
        }
        else if (Equal(c, b))
            ApplyReplace(current, currentIndex, c, m, changes);
        else if (!Equal(c, m))
        {
            if (choice.Equals("Block", StringComparison.OrdinalIgnoreCase))
            {
                BlockMergeResult blockResult = MergeDdsBlocks(name, b, m, c);
                blockMerges.Add(blockResult);
                conflicts.Add(new("ChangedTextureCollision", name, SemanticSha(c), SemanticSha(m), choice));
                if (blockResult.Supported && blockResult.AppliedBlocks > 0)
                {
                    string before = SemanticSha(c);
                    c.Bytes = blockResult.Bytes!;
                    changes.Add(new("Changed", name, before, SemanticSha(c)));
                }
            }
            else
            {
                Resolve("ChangedTextureCollision", name, c, m, current, currentIndex, choice, conflicts, changes);
            }
        }
    }

    var report = new Report(
        "eldennr-tpf-merge-v1",
        outputPath is null ? "Audit" : "Merge",
        basePath,
        modPath,
        currentPath,
        outputPath,
        choice,
        new Totals(changes.Count(x => x.Kind == "Added"), changes.Count(x => x.Kind == "Changed"), changes.Count(x => x.Kind == "Removed"), conflicts.Count),
        changes,
        conflicts,
        blockMerges,
        null);

    if (outputPath is not null)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
        current.Write(outputPath);
        TPF reopened = TPF.Read(outputPath);
        _ = Index(reopened, outputPath);
        var expected = Index(current, "in-memory output");
        var actual = Index(reopened, outputPath);
        if (expected.Count != actual.Count || expected.Any(kv => !actual.TryGetValue(kv.Key, out var tex) || !Equal(kv.Value, tex)))
            throw new InvalidDataException("TPF readback did not match the in-memory merge result.");
        report = report with { Verification = new Verification(reopened.Textures.Count, true, FileSha(outputPath)) };
    }

    Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"TPF|Mode={report.Mode}|Added={report.Totals.Added}|Changed={report.Totals.Changed}|Removed={report.Totals.Removed}|Conflicts={report.Totals.Conflicts}");
    Console.WriteLine($"Report|{reportPath}");
    if (outputPath is not null)
        Console.WriteLine($"Wrote|{outputPath}");
    return 0;
}

static Dictionary<string, TPF.Texture> Index(TPF tpf, string path)
{
    var result = new Dictionary<string, TPF.Texture>(StringComparer.Ordinal);
    foreach (TPF.Texture texture in tpf.Textures)
        if (!result.TryAdd(texture.Name, texture))
            throw new InvalidDataException($"Duplicate texture name '{texture.Name}' in {path}.");
    return result;
}

static void Resolve(string kind, string name, TPF.Texture currentTexture, TPF.Texture modTexture, TPF output, int index, string choice, List<Conflict> conflicts, List<Change> changes)
{
    conflicts.Add(new(kind, name, SemanticSha(currentTexture), SemanticSha(modTexture), choice));
    if (choice.Equals("Mod", StringComparison.OrdinalIgnoreCase))
        ApplyReplace(output, index, currentTexture, modTexture, changes);
}

static void ResolveRemoval(string name, TPF.Texture currentTexture, TPF output, int index, string choice, List<Conflict> conflicts, List<Change> changes)
{
    conflicts.Add(new("RemovedTextureCollision", name, SemanticSha(currentTexture), null, choice));
    if (choice.Equals("Mod", StringComparison.OrdinalIgnoreCase))
        ApplyRemove(output, index, currentTexture, changes);
}

static BlockMergeResult MergeDdsBlocks(string name, TPF.Texture baseline, TPF.Texture mod, TPF.Texture current)
{
    byte[] b = baseline.Bytes;
    byte[] m = mod.Bytes;
    byte[] c = current.Bytes;
    if (b.Length < 128 || m.Length < 128 || c.Length < 128 ||
        Encoding.ASCII.GetString(b, 0, 4) != "DDS " ||
        Encoding.ASCII.GetString(m, 0, 4) != "DDS " ||
        Encoding.ASCII.GetString(c, 0, 4) != "DDS ")
        return new(name, false, 0, 0, 0, 0, "DDS length or magic mismatch", null);

    bool dx10 = Encoding.ASCII.GetString(b, 84, 4) == "DX10" &&
                Encoding.ASCII.GetString(m, 84, 4) == "DX10" &&
                Encoding.ASCII.GetString(c, 84, 4) == "DX10";
    int dataOffset = dx10 ? 148 : 128;
    if (b.Length < dataOffset)
        return new(name, false, 0, 0, 0, 0, "DDS header is truncated", null);

    int blockSize;
    if (dx10)
    {
        int format = BitConverter.ToInt32(b, 128);
        if (format != BitConverter.ToInt32(m, 128) || format != BitConverter.ToInt32(c, 128))
            return new(name, false, 0, 0, 0, 0, "DXGI format mismatch", null);
        blockSize = format is 71 or 72 or 80 or 81 ? 8 : 16;
    }
    else
    {
        string fourCc = Encoding.ASCII.GetString(b, 84, 4);
        if (fourCc != Encoding.ASCII.GetString(m, 84, 4) || fourCc != Encoding.ASCII.GetString(c, 84, 4))
            return new(name, false, 0, 0, 0, 0, "DDS FourCC mismatch", null);
        blockSize = fourCc is "DXT1" or "ATI1" or "BC4U" or "BC4S" ? 8 : 16;
    }

    int width = BitConverter.ToInt32(b, 16);
    int height = BitConverter.ToInt32(b, 12);
    if (width != BitConverter.ToInt32(m, 16) || width != BitConverter.ToInt32(c, 16) ||
        height != BitConverter.ToInt32(m, 12) || height != BitConverter.ToInt32(c, 12) ||
        width <= 0 || height <= 0)
        return new(name, false, 0, 0, 0, 0, "DDS dimensions mismatch", null);

    int topLevelLength = checked(((width + 3) / 4) * ((height + 3) / 4) * blockSize);
    int dataEnd = checked(dataOffset + topLevelLength);
    if (b.Length < dataEnd || m.Length < dataEnd || c.Length < dataEnd)
        return new(name, false, 0, 0, 0, 0, "DDS top-level data is truncated", null);

    byte[] output = (byte[])c.Clone();
    int applied = 0;
    int already = 0;
    int conflicts = 0;
    int unchanged = 0;
    for (int offset = dataOffset; offset < dataEnd; offset += blockSize)
    {
        int length = Math.Min(blockSize, dataEnd - offset);
        ReadOnlySpan<byte> bs = b.AsSpan(offset, length);
        ReadOnlySpan<byte> ms = m.AsSpan(offset, length);
        ReadOnlySpan<byte> cs = c.AsSpan(offset, length);
        if (ms.SequenceEqual(bs))
            unchanged++;
        else if (cs.SequenceEqual(bs))
        {
            ms.CopyTo(output.AsSpan(offset, length));
            applied++;
        }
        else if (cs.SequenceEqual(ms))
            already++;
        else
            conflicts++;
    }
    return new(name, true, blockSize, applied, already, conflicts, null, output);
}

static DdsInfo ReadDdsInfo(byte[] bytes, string label)
{
    if (bytes.Length < 128 || Encoding.ASCII.GetString(bytes, 0, 4) != "DDS ")
        throw new InvalidDataException($"{label} texture is not a complete DDS file.");
    int width = BitConverter.ToInt32(bytes, 16);
    int height = BitConverter.ToInt32(bytes, 12);
    int mipCount = Math.Max(1, BitConverter.ToInt32(bytes, 28));
    if (width <= 0 || height <= 0)
        throw new InvalidDataException($"{label} DDS dimensions are invalid.");

    bool dx10 = Encoding.ASCII.GetString(bytes, 84, 4) == "DX10";
    int dataOffset = dx10 ? 148 : 128;
    if (bytes.Length < dataOffset)
        throw new InvalidDataException($"{label} DDS header is truncated.");

    int blockSize;
    string format;
    if (dx10)
    {
        int dxgiFormat = BitConverter.ToInt32(bytes, 128);
        int arraySize = BitConverter.ToInt32(bytes, 140);
        if (arraySize != 1)
            throw new NotSupportedException($"{label} DDS array size {arraySize} is not supported.");
        blockSize = dxgiFormat switch
        {
            71 or 72 or 80 or 81 => 8,
            74 or 75 or 77 or 78 or 83 or 84 or 95 or 96 or 98 or 99 => 16,
            _ => throw new NotSupportedException($"{label} DDS DXGI format {dxgiFormat} is not a supported BC format.")
        };
        format = $"DXGI:{dxgiFormat}";
    }
    else
    {
        string fourCc = Encoding.ASCII.GetString(bytes, 84, 4);
        blockSize = fourCc switch
        {
            "DXT1" or "ATI1" or "BC4U" or "BC4S" => 8,
            "DXT3" or "DXT5" or "ATI2" or "BC5U" or "BC5S" => 16,
            _ => throw new NotSupportedException($"{label} DDS FourCC '{fourCc}' is not a supported BC format.")
        };
        format = fourCc;
    }

    var levels = new List<DdsMip>(mipCount);
    int offset = dataOffset;
    for (int level = 0; level < mipCount; level++)
    {
        int mipWidth = Math.Max(1, width >> level);
        int mipHeight = Math.Max(1, height >> level);
        int blocksWide = (mipWidth + 3) / 4;
        int blocksHigh = (mipHeight + 3) / 4;
        int length = checked(blocksWide * blocksHigh * blockSize);
        if (offset + length > bytes.Length)
            throw new InvalidDataException($"{label} DDS mip {level} is truncated.");
        levels.Add(new(level, offset, mipWidth, mipHeight, blocksWide, blocksHigh, length));
        offset = checked(offset + length);
    }
    return new(width, height, format, blockSize, levels);
}

static CompressionFormat ToEncoderFormat(string ddsFormat) => ddsFormat switch
{
    "DXGI:71" or "DXGI:72" or "DXT1" => CompressionFormat.Bc1,
    "DXGI:74" or "DXGI:75" or "DXT3" => CompressionFormat.Bc2,
    "DXGI:77" or "DXGI:78" or "DXT5" => CompressionFormat.Bc3,
    "DXGI:80" or "ATI1" or "BC4U" => CompressionFormat.Bc4,
    "DXGI:83" or "ATI2" or "BC5U" => CompressionFormat.Bc5,
    "DXGI:95" => CompressionFormat.Bc6U,
    "DXGI:96" => CompressionFormat.Bc6S,
    "DXGI:98" or "DXGI:99" => CompressionFormat.Bc7,
    _ => throw new NotSupportedException($"DDS format {ddsFormat} cannot be synthesized safely by this tool.")
};

static void ApplyAdd(TPF output, TPF.Texture texture, List<Change> changes)
{
    output.Textures.Add(texture);
    changes.Add(new("Added", texture.Name, null, SemanticSha(texture)));
}

static void ApplyReplace(TPF output, int index, TPF.Texture before, TPF.Texture after, List<Change> changes)
{
    output.Textures[index] = after;
    changes.Add(new("Changed", after.Name, SemanticSha(before), SemanticSha(after)));
}

static void ApplyRemove(TPF output, int index, TPF.Texture before, List<Change> changes)
{
    output.Textures.RemoveAt(index);
    changes.Add(new("Removed", before.Name, SemanticSha(before), null));
}

static bool Equal(TPF.Texture a, TPF.Texture b) => SemanticSha(a) == SemanticSha(b);

static string SemanticSha(TPF.Texture texture)
{
    using var hash = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
    hash.AppendData(Encoding.UTF8.GetBytes($"{texture.Name}\0{texture.Format}\0{(int)texture.Type}\0{texture.Mipmaps}\0{texture.Flags1}\0"));
    hash.AppendData(texture.Bytes);
    return Convert.ToHexString(hash.GetHashAndReset());
}

static string FileSha(string path) => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path)));

record Change(string Kind, string Name, string? BeforeSha256, string? AfterSha256);
record Conflict(string Kind, string Name, string? CurrentSha256, string? ModSha256, string Choice);
record Totals(int Added, int Changed, int Removed, int Conflicts);
record BlockMergeResult(string Name, bool Supported, int BlockSize, int AppliedBlocks, int AlreadyAppliedBlocks, int ConflictBlocks, string? Reason, [property: System.Text.Json.Serialization.JsonIgnore] byte[]? Bytes);
record Verification(int TextureCount, bool SemanticReadback, string Sha256);
record ImportAddedVerification(int TextureCount, bool SemanticReadback, bool ProtectedTargetTexturesUnchanged, string Sha256);
record Report(string Schema, string Mode, string? Base, string Mod, string Current, string? Output, string ConflictChoice, Totals Totals, List<Change> Changes, List<Conflict> Conflicts, List<BlockMergeResult> BlockMerges, Verification? Verification);
record RectSpec(string Name, int X, int Y, int Width, int Height);
record RelocatedRectSpec(string Name, int SourceX, int SourceY, int TargetX, int TargetY, int Width, int Height);
record PixelBounds(int Left, int Top, int Right, int Bottom)
{
    public int Width => Right - Left;
    public int Height => Bottom - Top;
}
record DdsInfo(int Width, int Height, string Format, int BlockSize, List<DdsMip> Levels);
record DdsMip(int Level, int Offset, int Width, int Height, int BlocksWide, int BlocksHigh, int Length);
readonly record struct DdsBlock(int Level, int X, int Y);
