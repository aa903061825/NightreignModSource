using SoulsFormats;
using System.Buffers.Binary;
using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace FlverGxmdPatchTool;

internal static class Program
{
    private static readonly JsonSerializerOptions JsonOptions = new()
    {
        WriteIndented = true,
        NumberHandling = JsonNumberHandling.AllowNamedFloatingPointLiterals
    };

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length == 0)
            {
                PrintUsage();
                return 2;
            }

            string command = args[0].ToLowerInvariant();
            Dictionary<string, string?> options = ParseOptions(args.Skip(1).ToArray());
            return command switch
            {
                "inspect" => Inspect(options),
                "patch-f32" => PatchFloat32(options),
                _ => throw new UsageException($"Unknown command '{args[0]}'.")
            };
        }
        catch (UsageException ex)
        {
            Console.Error.WriteLine($"usage error: {ex.Message}");
            PrintUsage();
            return 2;
        }
        catch (ValidationException ex)
        {
            Console.Error.WriteLine($"validation failed: {ex.Message}");
            return 3;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex.ToString());
            return 1;
        }
    }

    private static int Inspect(Dictionary<string, string?> options)
    {
        string inputPath = FullPath(Required(options, "input"));
        string reportPath = FullPath(Required(options, "report"));
        bool force = Flag(options, "force");
        RequireInputFile(inputPath);
        PrepareOutputPath(reportPath, force);

        byte[] raw = File.ReadAllBytes(inputPath);
        string inputSha = Sha256(raw);
        if (options.TryGetValue("expected-input-sha256", out string? expectedSha) && !string.IsNullOrWhiteSpace(expectedSha))
            RequireHash(inputSha, expectedSha, "Input");

        FLVER2 model = FLVER2.Read(raw);
        var items = new List<object>();
        for (int gxListIndex = 0; gxListIndex < model.GXLists.Count; gxListIndex++)
        {
            FLVER2.GXList gxList = model.GXLists[gxListIndex];
            var materials = model.Materials
                .Select((material, index) => new { material, index })
                .Where(entry => entry.material.GXIndex == gxListIndex)
                .Select(entry => new
                {
                    Index = entry.index,
                    entry.material.Name,
                    MatDef = entry.material.MTD,
                    MaterialIndex = entry.material.Index
                })
                .ToArray();

            for (int gxItemIndex = 0; gxItemIndex < gxList.Count; gxItemIndex++)
            {
                FLVER2.GXItem item = gxList[gxItemIndex];
                byte[] data = item.Data.ToArray();
                byte[] serializedItem = BuildSerializedItem(item.ID, item.Unk04, data);
                int[] rawOccurrences = FindOccurrences(raw, serializedItem).ToArray();
                items.Add(new
                {
                    GXListIndex = gxListIndex,
                    GXItemIndex = gxItemIndex,
                    item.ID,
                    item.Unk04,
                    DataLength = data.Length,
                    DataHex = Convert.ToHexString(data).ToLowerInvariant(),
                    Decoded = DecodeGxmd(item.ID, data),
                    SerializedItemHex = Convert.ToHexString(serializedItem).ToLowerInvariant(),
                    RawOccurrences = rawOccurrences,
                    Materials = materials
                });
            }
        }

        var report = new
        {
            Schema = "EldenNR.FlverGxmdPatchTool.InspectReport.v1",
            Tool = "FlverGxmdPatchTool",
            Command = "inspect",
            Input = new
            {
                Path = inputPath,
                Length = raw.LongLength,
                Sha256 = inputSha
            },
            FLVER = new
            {
                Version = (int)model.Header.Version,
                GXListCount = model.GXLists.Count,
                MaterialCount = model.Materials.Count,
                NodeCount = model.Nodes.Count,
                MeshCount = model.Meshes.Count,
                DummyCount = model.Dummies.Count
            },
            Items = items
        };

        WriteJson(reportPath, report);
        Console.WriteLine($"Inspect|GXItems={items.Count}|Input={inputPath}|Report={reportPath}");
        return 0;
    }

    private static int PatchFloat32(Dictionary<string, string?> options)
    {
        string inputPath = FullPath(Required(options, "input"));
        string outputPath = FullPath(Required(options, "output"));
        string reportPath = FullPath(Required(options, "report"));
        string expectedInputSha = Required(options, "expected-input-sha256");
        int gxListIndex = IntOption(options, "gx-list-index");
        int gxItemIndex = IntOption(options, "gx-item-index");
        string expectedItemId = Required(options, "expected-item-id");
        int expectedUnk04 = IntOption(options, "expected-unk04");
        byte[] expectedData = HexOption(options, "expected-data-hex");
        int dataOffset = IntOption(options, "data-offset");
        float expectedValue = FloatOption(options, "expected-f32");
        float newValue = FloatOption(options, "new-f32");
        bool force = Flag(options, "force");

        RequireInputFile(inputPath);
        if (PathEquals(inputPath, outputPath))
            throw new ValidationException("Input and output paths must differ.");
        PrepareOutputPath(outputPath, force);
        PrepareOutputPath(reportPath, force);
        if (dataOffset < 0 || dataOffset + sizeof(float) > expectedData.Length)
            throw new ValidationException($"Data offset {dataOffset} is outside expected data length {expectedData.Length}.");
        if (BitConverter.SingleToInt32Bits(expectedValue) == BitConverter.SingleToInt32Bits(newValue))
            throw new ValidationException("New float value is bit-identical to the expected value; patch would be a no-op.");

        byte[] inputBytes = File.ReadAllBytes(inputPath);
        string inputSha = Sha256(inputBytes);
        RequireHash(inputSha, expectedInputSha, "Input");

        FLVER2 inputModel = FLVER2.Read(inputBytes);
        FLVER2.GXItem inputItem = GetItem(inputModel, gxListIndex, gxItemIndex);
        ValidateItem(inputItem, expectedItemId, expectedUnk04, expectedData);
        int actualExpectedBits = BinaryPrimitives.ReadInt32LittleEndian(inputItem.Data.AsSpan(dataOffset, sizeof(float)));
        int requestedExpectedBits = BitConverter.SingleToInt32Bits(expectedValue);
        if (actualExpectedBits != requestedExpectedBits)
        {
            float actual = BitConverter.Int32BitsToSingle(actualExpectedBits);
            throw new ValidationException($"GX item float mismatch at data offset {dataOffset}: expected {expectedValue:R} (0x{requestedExpectedBits:X8}), actual {actual:R} (0x{actualExpectedBits:X8}).");
        }

        byte[] serializedInputItem = BuildSerializedItem(inputItem.ID, inputItem.Unk04, inputItem.Data);
        int[] itemOccurrences = FindOccurrences(inputBytes, serializedInputItem).ToArray();
        if (itemOccurrences.Length != 1)
            throw new ValidationException($"Serialized target GX item occurrence count is {itemOccurrences.Length}; expected exactly one.");

        int itemOffset = itemOccurrences[0];
        int rawValueOffset = checked(itemOffset + 12 + dataOffset);
        int rawExpectedBits = BinaryPrimitives.ReadInt32LittleEndian(inputBytes.AsSpan(rawValueOffset, sizeof(float)));
        if (rawExpectedBits != requestedExpectedBits)
            throw new ValidationException("Raw FLVER bytes at the parser-confirmed GX item offset do not match the expected float bits.");

        byte[] outputBytes = inputBytes.ToArray();
        int newBits = BitConverter.SingleToInt32Bits(newValue);
        BinaryPrimitives.WriteInt32LittleEndian(outputBytes.AsSpan(rawValueOffset, sizeof(float)), newBits);
        List<int> diffPositions = ByteDiffPositions(inputBytes, outputBytes);
        if (diffPositions.Count == 0)
            throw new ValidationException("Patch produced no byte differences.");
        if (diffPositions.Any(position => position < rawValueOffset || position >= rawValueOffset + sizeof(float)))
            throw new ValidationException("Patch changed bytes outside the selected float32 field.");

        string tempPath = outputPath + ".writing-" + Guid.NewGuid().ToString("N");
        Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
        try
        {
            File.WriteAllBytes(tempPath, outputBytes);
            FLVER2 readback = FLVER2.Read(tempPath);
            FLVER2.GXItem readbackItem = GetItem(readback, gxListIndex, gxItemIndex);
            byte[] expectedOutputData = expectedData.ToArray();
            BinaryPrimitives.WriteInt32LittleEndian(expectedOutputData.AsSpan(dataOffset, sizeof(float)), newBits);
            ValidateItem(readbackItem, expectedItemId, expectedUnk04, expectedOutputData);

            int readbackBits = BinaryPrimitives.ReadInt32LittleEndian(readbackItem.Data.AsSpan(dataOffset, sizeof(float)));
            if (readbackBits != newBits)
                throw new ValidationException("Readback GX item does not contain the requested new float value.");
            RequireStructuralCountsEqual(inputModel, readback);

            byte[] serializedOutputItem = BuildSerializedItem(readbackItem.ID, readbackItem.Unk04, readbackItem.Data);
            int[] outputOccurrences = FindOccurrences(outputBytes, serializedOutputItem).ToArray();
            if (outputOccurrences.Length != 1 || outputOccurrences[0] != itemOffset)
                throw new ValidationException("Patched GX item was not found exactly once at the original raw offset during readback verification.");

            File.Move(tempPath, outputPath, true);
        }
        finally
        {
            if (File.Exists(tempPath))
                File.Delete(tempPath);
        }

        byte[] committed = File.ReadAllBytes(outputPath);
        string outputSha = Sha256(committed);
        if (!committed.AsSpan().SequenceEqual(outputBytes))
            throw new ValidationException("Committed output bytes differ from the verified temporary output.");

        var report = new
        {
            Schema = "EldenNR.FlverGxmdPatchTool.PatchReport.v1",
            Tool = "FlverGxmdPatchTool",
            Command = "patch-f32",
            Input = new
            {
                Path = inputPath,
                Length = inputBytes.LongLength,
                Sha256 = inputSha
            },
            Output = new
            {
                Path = outputPath,
                Length = committed.LongLength,
                Sha256 = outputSha
            },
            Target = new
            {
                GXListIndex = gxListIndex,
                GXItemIndex = gxItemIndex,
                ID = inputItem.ID,
                inputItem.Unk04,
                DataLength = inputItem.Data.Length,
                DataOffset = dataOffset,
                RawItemOffset = itemOffset,
                RawValueOffset = rawValueOffset,
                ExpectedDataHex = Convert.ToHexString(expectedData).ToLowerInvariant(),
                ExpectedFloat = expectedValue,
                ExpectedFloatBits = $"0x{requestedExpectedBits:X8}",
                NewFloat = newValue,
                NewFloatBits = $"0x{newBits:X8}"
            },
            Verification = new
            {
                ParsedInput = true,
                ExpectedInputSha256Matched = true,
                TargetGXItemMatched = true,
                SerializedTargetOccurrenceCount = itemOccurrences.Length,
                OutputParsed = true,
                StructuralCountsPreserved = true,
                TargetFloatReadbackMatched = true,
                FileLengthPreserved = inputBytes.LongLength == committed.LongLength,
                ChangedByteCount = diffPositions.Count,
                ChangedBytePositions = diffPositions,
                OnlySelectedFloatBytesChanged = true
            }
        };

        WriteJson(reportPath, report);
        Console.WriteLine($"PatchF32|GXList={gxListIndex}|GXItem={gxItemIndex}|Offset={dataOffset}|ChangedBytes={diffPositions.Count}|Output={outputPath}|Report={reportPath}");
        return 0;
    }

    private static object DecodeGxmd(string id, byte[] data)
    {
        if (!string.Equals(id, "GXMD", StringComparison.Ordinal) || data.Length < 16)
            return new { Recognized = false };
        return new
        {
            Recognized = true,
            EntryCount = BinaryPrimitives.ReadInt32LittleEndian(data.AsSpan(0, 4)),
            ParameterId = BinaryPrimitives.ReadInt32LittleEndian(data.AsSpan(4, 4)),
            ValueCountOrType = BinaryPrimitives.ReadInt32LittleEndian(data.AsSpan(8, 4)),
            FirstFloat = BitConverter.Int32BitsToSingle(BinaryPrimitives.ReadInt32LittleEndian(data.AsSpan(12, 4))),
            FirstFloatBits = $"0x{BinaryPrimitives.ReadInt32LittleEndian(data.AsSpan(12, 4)):X8}"
        };
    }

    private static FLVER2.GXItem GetItem(FLVER2 model, int gxListIndex, int gxItemIndex)
    {
        if (gxListIndex < 0 || gxListIndex >= model.GXLists.Count)
            throw new ValidationException($"GX list index {gxListIndex} is outside 0..{model.GXLists.Count - 1}.");
        FLVER2.GXList list = model.GXLists[gxListIndex];
        if (gxItemIndex < 0 || gxItemIndex >= list.Count)
            throw new ValidationException($"GX item index {gxItemIndex} is outside 0..{list.Count - 1} for GX list {gxListIndex}.");
        return list[gxItemIndex];
    }

    private static void ValidateItem(FLVER2.GXItem item, string expectedId, int expectedUnk04, byte[] expectedData)
    {
        if (!string.Equals(item.ID, expectedId, StringComparison.Ordinal))
            throw new ValidationException($"GX item ID mismatch: expected '{expectedId}', actual '{item.ID}'.");
        if (item.Unk04 != expectedUnk04)
            throw new ValidationException($"GX item Unk04 mismatch: expected {expectedUnk04}, actual {item.Unk04}.");
        if (!item.Data.AsSpan().SequenceEqual(expectedData))
            throw new ValidationException($"GX item data mismatch: expected {Convert.ToHexString(expectedData)}, actual {Convert.ToHexString(item.Data)}.");
    }

    private static byte[] BuildSerializedItem(string id, int unk04, IReadOnlyCollection<byte> dataCollection)
    {
        byte[] idBytes = Encoding.ASCII.GetBytes(id);
        if (idBytes.Length != 4)
            throw new ValidationException($"GX item ID '{id}' does not encode to exactly four ASCII bytes.");
        byte[] data = dataCollection.ToArray();
        byte[] result = new byte[12 + data.Length];
        idBytes.CopyTo(result, 0);
        BinaryPrimitives.WriteInt32LittleEndian(result.AsSpan(4, 4), unk04);
        BinaryPrimitives.WriteInt32LittleEndian(result.AsSpan(8, 4), result.Length);
        data.CopyTo(result, 12);
        return result;
    }

    private static IEnumerable<int> FindOccurrences(byte[] haystack, byte[] needle)
    {
        if (needle.Length == 0)
            yield break;
        for (int offset = 0; offset <= haystack.Length - needle.Length; offset++)
        {
            if (haystack[offset] != needle[0])
                continue;
            if (haystack.AsSpan(offset, needle.Length).SequenceEqual(needle))
                yield return offset;
        }
    }

    private static List<int> ByteDiffPositions(byte[] left, byte[] right)
    {
        if (left.Length != right.Length)
            throw new ValidationException($"Byte lengths differ: {left.Length} vs {right.Length}.");
        var result = new List<int>();
        for (int i = 0; i < left.Length; i++)
            if (left[i] != right[i])
                result.Add(i);
        return result;
    }

    private static void RequireStructuralCountsEqual(FLVER2 before, FLVER2 after)
    {
        if ((int)before.Header.Version != (int)after.Header.Version
            || before.GXLists.Count != after.GXLists.Count
            || before.Materials.Count != after.Materials.Count
            || before.Nodes.Count != after.Nodes.Count
            || before.Meshes.Count != after.Meshes.Count
            || before.Dummies.Count != after.Dummies.Count
            || before.BufferLayouts.Count != after.BufferLayouts.Count)
            throw new ValidationException("FLVER structural counts changed during readback.");
    }

    private static Dictionary<string, string?> ParseOptions(string[] args)
    {
        var result = new Dictionary<string, string?>(StringComparer.OrdinalIgnoreCase);
        for (int i = 0; i < args.Length; i++)
        {
            string token = args[i];
            if (!token.StartsWith("--", StringComparison.Ordinal))
                throw new UsageException($"Expected an option beginning with '--', got '{token}'.");
            string key = token[2..];
            if (string.IsNullOrWhiteSpace(key))
                throw new UsageException("Empty option name.");
            if (result.ContainsKey(key))
                throw new UsageException($"Duplicate option '--{key}'.");
            if (i + 1 < args.Length && !args[i + 1].StartsWith("--", StringComparison.Ordinal))
                result[key] = args[++i];
            else
                result[key] = null;
        }
        return result;
    }

    private static string Required(Dictionary<string, string?> options, string key)
    {
        if (!options.TryGetValue(key, out string? value) || string.IsNullOrWhiteSpace(value))
            throw new UsageException($"Missing required option '--{key} <value>'.");
        return value;
    }

    private static bool Flag(Dictionary<string, string?> options, string key)
        => options.TryGetValue(key, out string? value) && value is null;

    private static int IntOption(Dictionary<string, string?> options, string key)
    {
        string value = Required(options, key);
        if (!int.TryParse(value, NumberStyles.Integer, CultureInfo.InvariantCulture, out int result))
            throw new UsageException($"Option '--{key}' is not a valid Int32: '{value}'.");
        return result;
    }

    private static float FloatOption(Dictionary<string, string?> options, string key)
    {
        string value = Required(options, key);
        if (!float.TryParse(value, NumberStyles.Float, CultureInfo.InvariantCulture, out float result))
            throw new UsageException($"Option '--{key}' is not a valid Single: '{value}'.");
        return result;
    }

    private static byte[] HexOption(Dictionary<string, string?> options, string key)
    {
        string value = Required(options, key)
            .Replace(" ", string.Empty, StringComparison.Ordinal)
            .Replace("-", string.Empty, StringComparison.Ordinal);
        try
        {
            return Convert.FromHexString(value);
        }
        catch (FormatException ex)
        {
            throw new UsageException($"Option '--{key}' is not valid hexadecimal: {ex.Message}");
        }
    }

    private static string FullPath(string path) => Path.GetFullPath(path);

    private static void RequireInputFile(string path)
    {
        if (!File.Exists(path))
            throw new ValidationException($"Input file does not exist: {path}");
    }

    private static void PrepareOutputPath(string path, bool force)
    {
        if (File.Exists(path) && !force)
            throw new ValidationException($"Output already exists; pass --force to replace it: {path}");
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
    }

    private static bool PathEquals(string left, string right)
        => string.Equals(Path.GetFullPath(left), Path.GetFullPath(right), StringComparison.OrdinalIgnoreCase);

    private static string Sha256(byte[] bytes)
        => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();

    private static void RequireHash(string actual, string expected, string label)
    {
        if (!string.Equals(actual, expected.Trim(), StringComparison.OrdinalIgnoreCase))
            throw new ValidationException($"{label} SHA-256 mismatch: expected {expected}, actual {actual}.");
    }

    private static void WriteJson(string path, object value)
        => File.WriteAllText(path, JsonSerializer.Serialize(value, JsonOptions), new UTF8Encoding(false));

    private static void PrintUsage()
    {
        Console.Error.WriteLine("FlverGxmdPatchTool inspect --input <file.flver> --report <report.json> [--expected-input-sha256 <sha256>] [--force]");
        Console.Error.WriteLine("FlverGxmdPatchTool patch-f32 --input <file.flver> --output <file.flver> --report <report.json> --expected-input-sha256 <sha256> --gx-list-index <n> --gx-item-index <n> --expected-item-id <GXMD> --expected-unk04 <n> --expected-data-hex <hex> --data-offset <n> --expected-f32 <value> --new-f32 <value> [--force]");
    }

    private sealed class UsageException(string message) : Exception(message);
    private sealed class ValidationException(string message) : Exception(message);
}
