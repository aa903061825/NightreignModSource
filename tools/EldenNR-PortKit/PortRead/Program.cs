// PortRead: read-only batch reader for EldenNR-PortKit.
// One-shot:  PortRead <request.json> <output.json>
// Serve:     PortRead --serve   (stdin lines: {"request":{...},"out":"path"}; stdout: "OK <path>" | "ERR <message>")
// Regulations, parsed PARAMs, defs and binders are cached for the life of the process, so a
// closure walk decrypts each regulation once. Output is compact JSON (internalName -> value).
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;
using SoulsFormats;
using SoulsFormats.Cryptography;

var reader = new PortReader();
if (args.Length == 1 && args[0] == "--serve")
{
    string? line;
    while ((line = Console.In.ReadLine()) != null)
    {
        if (string.IsNullOrWhiteSpace(line)) continue;
        try
        {
            var envelope = JsonDocument.Parse(line).RootElement;
            var outPath = envelope.GetProperty("out").GetString()!;
            reader.Handle(envelope.GetProperty("request"), outPath);
            Console.Out.WriteLine("OK " + Path.GetFullPath(outPath));
        }
        catch (Exception e)
        {
            Console.Out.WriteLine("ERR " + e.GetType().Name + ": " + e.Message.Replace('\n', ' ').Replace('\r', ' '));
        }
        Console.Out.Flush();
    }
    return 0;
}
if (args.Length != 2)
{
    Console.Error.WriteLine("Usage: PortRead <request.json> <output.json> | PortRead --serve");
    return 2;
}
reader.Handle(JsonDocument.Parse(File.ReadAllText(args[0])).RootElement, args[1]);
Console.WriteLine($"PASS|PortRead|Report={Path.GetFullPath(args[1])}");
return 0;

sealed class LoadedRegulation
{
    public required string Path;
    public required string Game;
    public required string Sha256;
    public required string Version;
    public required Dictionary<string, BinderFile> Files;
    public readonly Dictionary<string, PARAM> Parsed = new(StringComparer.OrdinalIgnoreCase);
}

sealed class PortReader
{
    readonly Dictionary<string, LoadedRegulation> regulations = new(StringComparer.OrdinalIgnoreCase);
    readonly Dictionary<string, List<PARAMDEF>> defsCache = new(StringComparer.OrdinalIgnoreCase);
    readonly Dictionary<string, BND4> binders = new(StringComparer.OrdinalIgnoreCase);

    static string ShortName(BinderFile file) => System.IO.Path.GetFileName(
        (file.Name ?? "").Replace('\\', System.IO.Path.DirectorySeparatorChar).Replace('/', System.IO.Path.DirectorySeparatorChar));

    static string StampKey(string path) => path + "|" + File.GetLastWriteTimeUtc(path).Ticks + "|" + new FileInfo(path).Length;

    static void ApplyDef(PARAM param, List<PARAMDEF> defs)
    {
        if (param.ApplyRegulationVersionedParamdefCarefully(defs, ulong.MaxValue)) return;
        if (param.ApplyParamdefCarefully(defs)) return;
        foreach (var def in defs)
        {
            if (param.ParamType == def.ParamType &&
                (param.DetectedSize == -1 || param.DetectedSize == def.GetRowSize(ulong.MaxValue)))
            {
                if (def.VersionAware) param.ApplyRegulationVersionedParamdef(def, ulong.MaxValue);
                else param.ApplyParamdef(def);
                return;
            }
        }
        if (param.ApplyRegulationVersionedParamdefSomewhatCarefully(defs, ulong.MaxValue)) return;
        if (param.ApplyParamdefSomewhatCarefully(defs)) return;
        throw new InvalidOperationException($"No compatible PARAMDEF for {param.ParamType}");
    }

    static void WriteValue(Utf8JsonWriter w, object? value)
    {
        switch (value)
        {
            case null: w.WriteNullValue(); break;
            case bool b: w.WriteNumberValue(b ? 1 : 0); break;
            case sbyte v: w.WriteNumberValue(v); break;
            case byte v: w.WriteNumberValue(v); break;
            case short v: w.WriteNumberValue(v); break;
            case ushort v: w.WriteNumberValue(v); break;
            case int v: w.WriteNumberValue(v); break;
            case uint v: w.WriteNumberValue(v); break;
            case long v: w.WriteNumberValue(v); break;
            case float f:
                if (float.IsFinite(f)) w.WriteNumberValue(f); else w.WriteStringValue(f.ToString());
                break;
            case double d:
                if (double.IsFinite(d)) w.WriteNumberValue(d); else w.WriteStringValue(d.ToString());
                break;
            case byte[] bytes: w.WriteStringValue(Convert.ToBase64String(bytes)); break;
            default: w.WriteStringValue(value.ToString()); break;
        }
    }

    List<PARAMDEF> Defs(string dir)
    {
        if (!defsCache.TryGetValue(dir, out var defs))
        {
            defs = Directory.GetFiles(dir, "*.xml", SearchOption.AllDirectories)
                .Select(path => PARAMDEF.XmlDeserialize(path, true, false)).ToList();
            defsCache[dir] = defs;
        }
        return defs;
    }

    LoadedRegulation Regulation(string game, string path)
    {
        path = System.IO.Path.GetFullPath(path);
        var key = game + "|" + StampKey(path);
        if (regulations.TryGetValue(key, out var loaded)) return loaded;
        var regKey = game switch
        {
            "er" => RegulationDecryptor.RegulationKey.EldenRing,
            "nr" => RegulationDecryptor.RegulationKey.EldenRingNightreign,
            _ => throw new ArgumentException("game must be er or nr")
        };
        var bnd = RegulationDecryptor.DecryptBndWithKey(path, regKey);
        loaded = new LoadedRegulation
        {
            Path = path,
            Game = game,
            Sha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant(),
            Version = bnd.Version,
            Files = bnd.Files
                .Where(f => ShortName(f).EndsWith(".param", StringComparison.OrdinalIgnoreCase))
                .ToDictionary(f => System.IO.Path.GetFileNameWithoutExtension(ShortName(f)), f => f, StringComparer.OrdinalIgnoreCase)
        };
        regulations[key] = loaded;
        return loaded;
    }

    BND4 Binder(string path)
    {
        var key = StampKey(path);
        if (!binders.TryGetValue(key, out var bnd))
        {
            bnd = BND4.Read(path);
            binders[key] = bnd;
        }
        return bnd;
    }

    public void Handle(JsonElement request, string outputPath)
    {
        outputPath = System.IO.Path.GetFullPath(outputPath);
        Directory.CreateDirectory(System.IO.Path.GetDirectoryName(outputPath)!);
        var tempPath = outputPath + ".tmp";
        try
        {
            var options = new JsonWriterOptions { Indented = false, Encoder = System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping };
            using (var stream = File.Create(tempPath))
            using (var w = new Utf8JsonWriter(stream, options))
            {
                w.WriteStartObject();
                w.WriteString("schema", "EldenNR.PortRead.v1");
                if (request.TryGetProperty("regulation", out var regElement))
                    WriteParams(w, request, regElement.GetString()!);
                WriteEventState(w, request);
                WriteFmg(w, request);
                WriteBinderMembers(w, request);
                w.WriteEndObject();
            }
            File.Move(tempPath, outputPath, true);
        }
        finally
        {
            if (File.Exists(tempPath)) File.Delete(tempPath);
        }
    }

    void WriteEventState(Utf8JsonWriter w, JsonElement request)
    {
        if (!request.TryGetProperty("eventState", out var q)) return;
        string path = q.GetProperty("path").GetString()!;
        if (q.TryGetProperty("oodlePath", out var oodle))
            System.Runtime.InteropServices.NativeLibrary.Load(oodle.GetString()!);
        int marker = q.GetProperty("markerId").GetInt32();
        long eventId = q.GetProperty("eventId").GetInt64();
        var evd = EMEVD.Read(path);
        w.WriteStartObject("eventState");
        w.WriteString("sha256", Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant());
        w.WriteStartArray("events");
        foreach (var ev in evd.Events.Where(e => e.ID == eventId))
        {
            w.WriteStartObject(); w.WriteNumber("id", ev.ID);
            w.WriteString("rest", ev.RestBehavior.ToString());
            w.WriteStartArray("instructions");
            foreach (var ins in ev.Instructions)
            {
                w.WriteStartObject(); w.WriteNumber("bank",ins.Bank); w.WriteNumber("id",ins.ID);
                w.WriteString("args",Convert.ToBase64String(ins.ArgData));
                w.WritePropertyName("layer"); JsonSerializer.Serialize(w,ins.Layer);
                w.WriteEndObject();
            }
            w.WriteEndArray(); w.WritePropertyName("parameters");JsonSerializer.Serialize(w,ev.Parameters);
            w.WriteEndObject();
        }
        w.WriteEndArray();w.WriteStartArray("writers");
        foreach(var ev in evd.Events) for(int i=0;i<ev.Instructions.Count;i++)
        {
            var ins=ev.Instructions[i];
            if(ins.Bank==2004 && (ins.ID==8 || ins.ID==21) && ins.ArgData.Length>=8 && BitConverter.ToInt32(ins.ArgData,4)==marker)
            {
                w.WriteStartObject();w.WriteNumber("eventId",ev.ID);w.WriteNumber("instruction",i);
                w.WriteNumber("opcode",ins.ID);w.WriteEndObject();
            }
        }
        w.WriteEndArray();w.WriteStartArray("initializers");
        foreach(var ev in evd.Events) for(int i=0;i<ev.Instructions.Count;i++)
        {
            var ins=ev.Instructions[i];
            if(ins.Bank==2000 && ins.ID==0 && ins.ArgData.Length>=8 && BitConverter.ToUInt32(ins.ArgData,4)==eventId)
            {
                w.WriteStartObject();w.WriteNumber("eventId",ev.ID);w.WriteNumber("instruction",i);
                w.WriteString("args",Convert.ToBase64String(ins.ArgData));w.WriteEndObject();
            }
        }
        w.WriteEndArray();w.WriteEndObject();
    }

    void WriteParams(Utf8JsonWriter w, JsonElement request, string regulationPath)
    {
        var game = request.GetProperty("game").GetString()!.ToLowerInvariant();
        var reg = Regulation(game, regulationPath);
        var defs = Defs(request.GetProperty("defs").GetString()!);

        w.WriteString("game", game);
        w.WriteString("regulation", reg.Path);
        w.WriteString("regulationSha256", reg.Sha256);
        w.WriteString("regulationVersion", reg.Version);
        w.WriteStartArray("paramNames");
        foreach (var name in reg.Files.Keys.OrderBy(n => n, StringComparer.Ordinal)) w.WriteStringValue(name);
        w.WriteEndArray();

        var skipPadding = !request.TryGetProperty("keepPadding", out var kp) || !kp.GetBoolean();
        w.WriteStartObject("params");
        if (request.TryGetProperty("params", out var paramRequests))
        {
            foreach (var pr in paramRequests.EnumerateArray())
            {
                var name = pr.GetProperty("param").GetString()!;
                w.WriteStartObject(name);
                if (!reg.Files.TryGetValue(name, out var file))
                {
                    w.WriteString("error", "PARAM_NOT_IN_REGULATION");
                    w.WriteEndObject();
                    continue;
                }
                if (!reg.Parsed.TryGetValue(name, out var param))
                {
                    param = PARAM.Read(file.Bytes);
                    ApplyDef(param, defs);
                    reg.Parsed[name] = param;
                }
                w.WriteString("paramType", param.ParamType);
                HashSet<string>? fields = null;
                if (pr.TryGetProperty("fields", out var fe) && fe.ValueKind == JsonValueKind.Array)
                    fields = fe.EnumerateArray().Select(x => x.GetString()!).ToHashSet(StringComparer.Ordinal);

                var idsElement = pr.GetProperty("ids");
                IEnumerable<PARAM.Row> rows;
                var missing = new List<long>();
                if (idsElement.ValueKind == JsonValueKind.String && idsElement.GetString() == "*")
                {
                    rows = param.Rows;
                }
                else
                {
                    var wanted = idsElement.EnumerateArray().Select(x => x.GetInt64()).ToHashSet();
                    var found = param.Rows.Where(r => wanted.Contains(r.ID)).ToList();
                    var foundIds = found.Select(r => (long)r.ID).ToHashSet();
                    missing = wanted.Where(id => !foundIds.Contains(id)).OrderBy(x => x).ToList();
                    rows = found;
                }

                if (fields is not null && param.Rows.Count > 0)
                {
                    var available = param.Rows[0].Cells.Select(c => c.Def.InternalName).ToHashSet(StringComparer.Ordinal);
                    var unknown = fields.Where(f => !available.Contains(f)).OrderBy(f => f).ToArray();
                    if (unknown.Length > 0)
                    {
                        w.WriteStartArray("unknownFields");
                        foreach (var u in unknown) w.WriteStringValue(u);
                        w.WriteEndArray();
                    }
                }

                w.WriteStartArray("rows");
                var occurrence = new Dictionary<long, int>();
                foreach (var row in rows)
                {
                    occurrence.TryGetValue(row.ID, out var occ);
                    occurrence[row.ID] = occ + 1;
                    w.WriteStartObject();
                    w.WriteNumber("id", row.ID);
                    w.WriteNumber("occ", occ);
                    if (pr.TryGetProperty("includeRowHash", out var rh) && rh.GetBoolean())
                    {
                        // Hash the physical row, not the selected display fields. This
                        // also detects changes to unknown/padding fields in marker gates.
                        var offsetField = typeof(PARAM.Row).GetField("DataOffset",
                            System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)
                            ?? throw new InvalidOperationException("PARAM row offset unavailable");
                        long offset = Convert.ToInt64(offsetField.GetValue(row));
                        int size = checked((int)param.DetectedSize);
                        if (size <= 0 || offset < 0 || offset > file.Bytes.LongLength - size)
                            throw new InvalidOperationException("Unresolved physical PARAM row bounds");
                        w.WriteString("rowDataSha256", Convert.ToHexString(SHA256.HashData(
                            file.Bytes.AsSpan(checked((int)offset), size))).ToLowerInvariant());
                    }
                    if (!string.IsNullOrEmpty(row.Name)) w.WriteString("name", row.Name);
                    w.WriteStartObject("cells");
                    foreach (var cell in row.Cells)
                    {
                        var n = cell.Def.InternalName;
                        if (fields is not null && !fields.Contains(n)) continue;
                        if (fields is null && skipPadding &&
                            (cell.Def.DisplayType == PARAMDEF.DefType.dummy8 || n.StartsWith("pad", StringComparison.Ordinal))) continue;
                        w.WritePropertyName(n);
                        WriteValue(w, cell.Value);
                    }
                    w.WriteEndObject();
                    w.WriteEndObject();
                }
                w.WriteEndArray();
                w.WriteStartArray("missing");
                foreach (var m in missing) w.WriteNumberValue(m);
                w.WriteEndArray();
                w.WriteEndObject();
                w.Flush();
            }
        }
        w.WriteEndObject();
    }

    // FMG text: [{ "bnd": path, "fmg": "WeaponName", "ids": [..] | "*" }]
    void WriteFmg(Utf8JsonWriter w, JsonElement request)
    {
        w.WriteStartArray("fmg");
        if (request.TryGetProperty("fmg", out var fmgRequests))
        {
            foreach (var fr in fmgRequests.EnumerateArray())
            {
                var bndPath = System.IO.Path.GetFullPath(fr.GetProperty("bnd").GetString()!);
                var fmgName = fr.GetProperty("fmg").GetString()!;
                w.WriteStartObject();
                w.WriteString("bnd", bndPath);
                w.WriteString("fmg", fmgName);
                if (!File.Exists(bndPath)) { w.WriteString("error", "BND_NOT_FOUND"); w.WriteEndObject(); continue; }
                var bnd = Binder(bndPath);
                var member = bnd.Files.FirstOrDefault(f => System.IO.Path.GetFileNameWithoutExtension(ShortName(f)).Equals(fmgName, StringComparison.OrdinalIgnoreCase));
                if (member is null) { w.WriteString("error", "FMG_NOT_IN_BND"); w.WriteEndObject(); continue; }
                var fmg = FMG.Read(member.Bytes);
                if (fr.TryGetProperty("raw", out var rawEl) && rawEl.GetBoolean())
                {
                    w.WriteNumber("memberId", member.ID);
                    w.WriteString("memberName", member.Name);
                    w.WriteString("version", fmg.Version.ToString());
                    w.WriteBoolean("unicode", fmg.Unicode);
                    w.WriteBoolean("bigEndian", fmg.BigEndian);
                    w.WriteStartArray("rawEntries");
                    var occurrences = new Dictionary<int, int>();
                    foreach (var entry in fmg.Entries)
                    {
                        occurrences.TryGetValue(entry.ID, out var occurrence);
                        occurrences[entry.ID] = occurrence + 1;
                        w.WriteStartObject();
                        w.WriteNumber("id", entry.ID);
                        w.WriteNumber("occ", occurrence);
                        w.WriteString("text", entry.Text);
                        w.WriteEndObject();
                    }
                    w.WriteEndArray();
                }
                var byId = new Dictionary<int, string?>();
                foreach (var e in fmg.Entries) byId[e.ID] = e.Text;
                var idsElement = fr.GetProperty("ids");
                w.WriteStartObject("entries");
                var missing = new List<long>();
                if (idsElement.ValueKind == JsonValueKind.String)
                {
                    foreach (var kv in byId.Where(kv => !string.IsNullOrEmpty(kv.Value))) w.WriteString(kv.Key.ToString(), kv.Value);
                }
                else
                {
                    foreach (var idEl in idsElement.EnumerateArray())
                    {
                        var id = idEl.GetInt32();
                        if (byId.TryGetValue(id, out var text) && !string.IsNullOrEmpty(text)) w.WriteString(id.ToString(), text);
                        else missing.Add(id);
                    }
                }
                w.WriteEndObject();
                w.WriteStartArray("missing");
                foreach (var m in missing) w.WriteNumberValue(m);
                w.WriteEndArray();
                w.WriteEndObject();
            }
        }
        w.WriteEndArray();
    }

    // Binder member names: [{ "bnd": path, "pattern": regex }]
    void WriteBinderMembers(Utf8JsonWriter w, JsonElement request)
    {
        w.WriteStartArray("binderMembers");
        if (request.TryGetProperty("binderMembers", out var binderRequests))
        {
            foreach (var br in binderRequests.EnumerateArray())
            {
                var bndPath = System.IO.Path.GetFullPath(br.GetProperty("bnd").GetString()!);
                var pattern = br.TryGetProperty("pattern", out var pe) ? new Regex(pe.GetString()!, RegexOptions.IgnoreCase) : null;
                w.WriteStartObject();
                w.WriteString("bnd", bndPath);
                if (!File.Exists(bndPath)) { w.WriteString("error", "BND_NOT_FOUND"); w.WriteEndObject(); continue; }
                var bnd = Binder(bndPath);
                w.WriteStartArray("names");
                foreach (var f in bnd.Files)
                {
                    var n = ShortName(f);
                    if (pattern is null || pattern.IsMatch(n)) w.WriteStringValue(n);
                }
                w.WriteEndArray();
                w.WriteEndObject();
            }
        }
        w.WriteEndArray();
    }
}
