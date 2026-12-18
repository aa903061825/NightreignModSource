using System.Buffers.Binary;
using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Xml.Linq;
using SoulsFormats;

/// <summary>Read-only, source-pinned TAE export. Never applies a template to or rewrites a TAE.</summary>
internal static class RuntimeJsonExport
{
    private static readonly JsonSerializerOptions Options = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase, IncludeFields = true,
        NumberHandling = JsonNumberHandling.AllowNamedFloatingPointLiterals
    };
    private static string Hash(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
    private static string HashFile(string path) { using var s = File.OpenRead(path); return Convert.ToHexString(SHA256.HashData(s)).ToLowerInvariant(); }
    private static string Basename(string name) => name.Replace('\\', '/').Split('/').Last();

    public static int Run(string[] args)
    {
        try
        {
            if (args.Length < 3) throw new ArgumentException("Usage: TaeEventDump --json <file.tae|anibnd.dcx> <new-output.json> [--template <NR-template.xml>] [--member <member.tae>]");
            string input = Path.GetFullPath(args[1]), output = Path.GetFullPath(args[2]);
            if (input.Equals(output, StringComparison.OrdinalIgnoreCase) || File.Exists(output)) throw new IOException("Output must be a new file distinct from the input.");
            string? templatePath = null, wantedMember = null;
            for (int i = 3; i < args.Length; i += 2)
            {
                if (i + 1 >= args.Length) throw new ArgumentException("Missing option value.");
                if (args[i] == "--template") templatePath = Path.GetFullPath(args[i + 1]);
                else if (args[i] == "--member") wantedMember = args[i + 1];
                else throw new ArgumentException($"Unknown option: {args[i]}");
            }
            var templates = templatePath == null ? new Dictionary<int, XElement>() : XDocument.Load(templatePath).Root!.Elements("action").ToDictionary(e => (int)e.Attribute("id")!);
            string sourceHash = HashFile(input);
            var documents = new List<object>();
            var verification = new List<(string Member, long Id, List<byte[]> Bytes)>();
            void Export(string memberName, int? memberId, byte[] bytes)
            {
                string member = Basename(memberName);
                if (wantedMember != null && !member.Equals(wantedMember, StringComparison.OrdinalIgnoreCase)) return;
                TAE tae = TAE.Read(bytes);
                int? playerGroup = member.StartsWith('a') && int.TryParse(member.AsSpan(1, member.Length - 5), out int g) ? g : null;
                var animations = new List<object>();
                foreach (var animation in tae.Animations)
                {
                    var raw = animation.Events.Select(e => e.GetParameterBytes(tae.BigEndian)).ToList();
                    verification.Add((member, animation.ID, raw));
                    object? miniHeader = animation.MiniHeader switch
                    {
                        TAE.Animation.AnimMiniHeader.Standard s => new { type = "Standard", s.IsNullHeader, s.IsLoopByDefault, s.ImportsHKX, s.AllowDelayLoad, s.ImportHKXSourceAnimID },
                        TAE.Animation.AnimMiniHeader.ImportOtherAnim i => new { type = "ImportOtherAnim", i.IsNullHeader, i.ImportFromAnimID, i.Unknown },
                        null => null,
                        _ => new { type = animation.MiniHeader.Type.ToString(), animation.MiniHeader.IsNullHeader }
                    };
                    var events = animation.Events.Select((e, n) =>
                    {
                        templates.TryGetValue(e.Type, out var template);
                        var decoded = Decode(raw[n], template, tae.BigEndian);
                        return new { index = n, type = e.Type, name = (string?)template?.Attribute("name") ?? $"Type{e.Type}", start = e.StartTime, end = e.EndTime,
                            startBits = BitConverter.SingleToInt32Bits(e.StartTime), endBits = BitConverter.SingleToInt32Bits(e.EndTime),
                            infinite = e.EndTime >= TAE.Event.EldenRingInfiniteLengthEventPlaceholder, unk04 = e.Unk04,
                            groupIndex = e.Group == null ? -1 : animation.EventGroups.IndexOf(e.Group),
                            rawHex = Convert.ToHexString(raw[n]), rawSha256 = Hash(raw[n]), rawLength = raw[n].Length, decoded };
                    }).ToArray();
                    animations.Add(new { id = animation.ID, globalId = playerGroup.HasValue ? (long?)playerGroup.Value * 1000000 + animation.ID : null,
                        animation.AnimFileName, miniHeader, groups = animation.EventGroups.Select((v, n) => new { index = n, v.GroupType, v.GroupData }), events });
                }
                documents.Add(new { member, originalMemberName = memberName, memberId, sha256 = Hash(bytes), bytes = bytes.Length, playerGroup,
                    id = tae.ID, format = tae.Format.ToString(), tae.EventBank, tae.BigEndian, animations });
            }
            if (input.EndsWith(".tae", StringComparison.OrdinalIgnoreCase)) Export(Path.GetFileName(input), null, File.ReadAllBytes(input));
            else foreach (var f in BND4.Read(input).Files.Where(f => f.Name.EndsWith(".tae", StringComparison.OrdinalIgnoreCase))) Export(f.Name, f.ID, f.Bytes);
            if (documents.Count == 0) throw new InvalidDataException("No exact TAE member matched.");
            if (HashFile(input) != sourceHash) throw new IOException("Input changed during export.");
            var result = new { schema = "EldenNR.TaeEventArchive.v1", source = new { path = input, sha256 = sourceHash },
                template = templatePath == null ? null : new { path = templatePath, sha256 = HashFile(templatePath), interpretation = "Reference field labels, not proof of game execution semantics" },
                documents, sourceReadOnly = true, originalEventOrderPreserved = true, parameterBytesReencoded = false };
            Directory.CreateDirectory(Path.GetDirectoryName(output)!);
            string temporary = output + ".tmp-" + Guid.NewGuid().ToString("N");
            try
            {
                File.WriteAllText(temporary, JsonSerializer.Serialize(result, Options), new UTF8Encoding(false));
                using var reread = JsonDocument.Parse(File.ReadAllText(temporary));
                int ai = 0, count = 0;
                foreach (var d in reread.RootElement.GetProperty("documents").EnumerateArray())
                    foreach (var a in d.GetProperty("animations").EnumerateArray())
                    {
                        var expected = verification[ai++];
                        if (a.GetProperty("id").GetInt64() != expected.Id || d.GetProperty("member").GetString() != expected.Member) throw new InvalidDataException("Animation identity readback mismatch.");
                        var events = a.GetProperty("events");
                        if (events.GetArrayLength() != expected.Bytes.Count) throw new InvalidDataException("Event count readback mismatch.");
                        int n = 0;
                        foreach (var e in events.EnumerateArray())
                        {
                            if (!Convert.FromHexString(e.GetProperty("rawHex").GetString()!).SequenceEqual(expected.Bytes[n++])) throw new InvalidDataException("Raw event bytes readback mismatch.");
                            count++;
                        }
                    }
                if (ai != verification.Count || HashFile(input) != sourceHash) throw new InvalidDataException("Source identity/readback mismatch.");
                File.Move(temporary, output, false);
                Console.WriteLine(JsonSerializer.Serialize(new { verified = true, output, documents = documents.Count, animations = ai, events = count, sourceSha256 = sourceHash, outputSha256 = HashFile(output) }));
            }
            finally { if (File.Exists(temporary)) File.Delete(temporary); }
            return 0;
        }
        catch (Exception e) { Console.Error.WriteLine($"TAE JSON export rejected: {e.Message}"); return 2; }
    }

    private static object Decode(byte[] raw, XElement? template, bool bigEndian)
    {
        var fields = new List<object>();
        var warnings = new List<string>();
        if (template == null) return new { status = "unknown-type", fields, warnings, consumedBytes = 0 };
        int offset = 0;
        foreach (var f in template.Elements())
        {
            string type = f.Name.LocalName;
            int size = type switch { "b" or "s8" or "u8" => 1, "s16" or "u16" => 2, "s32" or "u32" or "f32" => 4, "s64" or "u64" or "f32grad" => 8, _ => -1 };
            if (size < 0 || offset + size > raw.Length) { warnings.Add($"Unsupported/truncated field {type} at {offset}"); break; }
            var span = raw.AsSpan(offset, size);
            int I32(ReadOnlySpan<byte> b) => bigEndian ? BinaryPrimitives.ReadInt32BigEndian(b) : BinaryPrimitives.ReadInt32LittleEndian(b);
            object FloatValue(float v) => float.IsFinite(v) ? v : v.ToString(CultureInfo.InvariantCulture);
            object value = type switch
            {
                "b" => span[0] != 0, "s8" => (sbyte)span[0], "u8" => span[0],
                "s16" => bigEndian ? BinaryPrimitives.ReadInt16BigEndian(span) : BinaryPrimitives.ReadInt16LittleEndian(span),
                "u16" => bigEndian ? BinaryPrimitives.ReadUInt16BigEndian(span) : BinaryPrimitives.ReadUInt16LittleEndian(span),
                "s32" => I32(span), "u32" => bigEndian ? BinaryPrimitives.ReadUInt32BigEndian(span) : BinaryPrimitives.ReadUInt32LittleEndian(span),
                "s64" => (bigEndian ? BinaryPrimitives.ReadInt64BigEndian(span) : BinaryPrimitives.ReadInt64LittleEndian(span)).ToString(CultureInfo.InvariantCulture),
                "u64" => (bigEndian ? BinaryPrimitives.ReadUInt64BigEndian(span) : BinaryPrimitives.ReadUInt64LittleEndian(span)).ToString(CultureInfo.InvariantCulture),
                "f32" => FloatValue(BitConverter.Int32BitsToSingle(I32(span))),
                "f32grad" => new object[] { FloatValue(BitConverter.Int32BitsToSingle(I32(span))), FloatValue(BitConverter.Int32BitsToSingle(I32(span[4..]))) },
                _ => throw new InvalidDataException(type)
            };
            string scalar = Convert.ToString(value, CultureInfo.InvariantCulture) ?? "";
            string? expected = (string?)f.Attribute("assert");
            bool assertMatches = expected == null || (double.TryParse(expected, NumberStyles.Float, CultureInfo.InvariantCulture, out var a) && double.TryParse(scalar, NumberStyles.Float, CultureInfo.InvariantCulture, out var b) && a == b);
            if (!assertMatches) warnings.Add($"Template assertion mismatch at {offset}: expected {expected}, actual {scalar}");
            if (type == "b" && span[0] > 1) warnings.Add($"Non-canonical boolean at {offset}: {span[0]}");
            fields.Add(new { name = (string?)f.Attribute("name") ?? $"_{offset:X2}", type, offset, size, value,
                enumName = (string?)f.Elements("entry").FirstOrDefault(e => (string?)e.Attribute("value") == scalar)?.Attribute("name"), expected, assertMatches });
            offset += size;
        }
        if (offset < raw.Length && raw.AsSpan(offset).IndexOfAnyExcept((byte)0) >= 0) warnings.Add($"Nonzero unparsed tail ({raw.Length - offset} bytes)");
        return new { status = warnings.Count == 0 ? "decoded" : "layout-mismatch", fields, warnings, consumedBytes = offset };
    }
}
