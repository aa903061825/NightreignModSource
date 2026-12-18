using SoulsFormats;
using System.Security.Cryptography;
using System.Text.Json;

if (args.Length == 0)
{
    Console.Error.WriteLine("Usage:");
    Console.Error.WriteLine("  TaeAudit <file.tae> [file.tae ...]");
    Console.Error.WriteLine("  TaeAudit --summary-json <out.json> <file.tae> [file.tae ...]");
    Console.Error.WriteLine("  TaeAudit --event-params-json <template.xml> <out.json> <event-type-csv|all> <file.tae> [file.tae ...]");
    Console.Error.WriteLine("  TaeAudit --hkx-closure-json <selection.json> <source-memberlist.json> <official-memberlist.json> <out.json>");
    return 2;
}

if (args[0].Equals("--hkx-closure-json", StringComparison.OrdinalIgnoreCase))
{
    return HkxClosureMode.Run(args);
}

if (args[0].Equals("--event-params-json", StringComparison.OrdinalIgnoreCase))
{
    if (args.Length < 5)
    {
        Console.Error.WriteLine("TaeAudit --event-params-json requires <template.xml>, <out.json>, <event-type-csv|all>, and at least one TAE.");
        return 2;
    }

    string templatePath = Path.GetFullPath(args[1]);
    string outputPath = Path.GetFullPath(args[2]);
    string eventTypeSelection = args[3];
    HashSet<int>? selectedTypes = eventTypeSelection.Equals("all", StringComparison.OrdinalIgnoreCase)
        ? null
        : eventTypeSelection.Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries)
            .Select(value => int.Parse(value, System.Globalization.CultureInfo.InvariantCulture))
            .ToHashSet();
    TAE.Template template = TAE.Template.ReadXMLFile(templatePath);
    // Cross-game/modded player TAEs often retain a non-template event-bank ID.
    // Resolve matching event types from any bank while preserving the original ID in the report.
    TAE.ValidateEventBank = false;
    var referencedFfxIds = new SortedSet<long>();
    var files = new List<object>();

    foreach (string input in args.Skip(4))
    {
        string path = Path.GetFullPath(input);
        byte[] bytes = File.ReadAllBytes(path);
        TAE tae = TAE.Read(bytes);
        tae.ApplyTemplate(template, strict: false);
        var animations = tae.Animations.Select(animation => new
        {
            animation.ID,
            animation.AnimFileName,
            Events = animation.Events
                .Select((taeEvent, index) => new { Event = taeEvent, Index = index })
                .Where(item => selectedTypes == null || selectedTypes.Contains(item.Event.Type))
                .Select(item =>
                {
                    var values = item.Event.Parameters?.Values
                        .OrderBy(pair => pair.Key, StringComparer.Ordinal)
                        .ToDictionary(pair => pair.Key, pair => pair.Value, StringComparer.Ordinal)
                        ?? new Dictionary<string, object>(StringComparer.Ordinal);
                    foreach (var pair in values.Where(pair => pair.Key.Contains("FFX", StringComparison.OrdinalIgnoreCase)))
                    {
                        try
                        {
                            long value = Convert.ToInt64(pair.Value, System.Globalization.CultureInfo.InvariantCulture);
                            if (value >= 0) referencedFfxIds.Add(value);
                        }
                        catch (Exception) when (pair.Value is not null)
                        {
                            // Non-numeric FFX metadata is retained in Parameters but is not an ID.
                        }
                    }
                    return new
                    {
                        item.Index,
                        item.Event.Type,
                        item.Event.TypeName,
                        item.Event.Unk04,
                        item.Event.StartTime,
                        item.Event.EndTime,
                        ParameterBytes = Convert.ToHexString(item.Event.GetParameterBytes(tae.BigEndian)),
                        Parameters = values
                    };
                }).ToArray()
        }).Where(animation => animation.Events.Length > 0).ToArray();

        files.Add(new
        {
            Path = path,
            Sha256 = Convert.ToHexString(SHA256.HashData(bytes)),
            tae.ID,
            Format = tae.Format.ToString(),
            tae.EventBank,
            Animations = animations
        });
    }

    Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
    File.WriteAllText(outputPath, JsonSerializer.Serialize(new
    {
        Schema = "EldenNR.TaeAudit.EventParameters.v1",
        Template = new { Path = templatePath, Sha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(templatePath))) },
        EventTypeSelection = selectedTypes == null ? "all" : string.Join(',', selectedTypes.Order()),
        ReferencedFfxIds = referencedFfxIds,
        Files = files
    }, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"TaeAuditEventParameters|Files={files.Count}|ReferencedFfxIds={referencedFfxIds.Count}|Report={outputPath}");
    return 0;
}

if (args[0].Equals("--summary-json", StringComparison.OrdinalIgnoreCase))
{
    if (args.Length < 3)
    {
        Console.Error.WriteLine("TaeAudit --summary-json requires <out.json> and at least one TAE.");
        return 2;
    }
    string outputPath = Path.GetFullPath(args[1]);
    object[] files = args.Skip(2).Select(input =>
    {
        string path = Path.GetFullPath(input);
        byte[] bytes = File.ReadAllBytes(path);
        TAE tae = TAE.Read(bytes);
        return (object)new
        {
            Path = path,
            Sha256 = Convert.ToHexString(SHA256.HashData(bytes)),
            tae.ID,
            Format = tae.Format.ToString(),
            tae.EventBank,
            Animations = tae.Animations.Select(animation => new
            {
                animation.ID,
                animation.AnimFileName,
                MiniHeader = animation.MiniHeader switch
                {
                    TAE.Animation.AnimMiniHeader.Standard standard => (object)new
                    {
                        Type = standard.Type.ToString(),
                        standard.IsLoopByDefault,
                        standard.ImportsHKX,
                        standard.AllowDelayLoad,
                        standard.ImportHKXSourceAnimID
                    },
                    TAE.Animation.AnimMiniHeader.ImportOtherAnim import => new
                    {
                        Type = import.Type.ToString(),
                        import.ImportFromAnimID,
                        import.Unknown
                    },
                    null => new { Type = "None" },
                    _ => new { Type = animation.MiniHeader.Type.ToString() }
                },
                EventTypes = animation.Events.Select(e => e.Type).Distinct().Order().ToArray()
            }).ToArray()
        };
    }).ToArray();
    Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
    File.WriteAllText(outputPath, JsonSerializer.Serialize(new
    {
        Schema = "EldenNR.TaeAudit.Summary.v1",
        Files = files
    }, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"TaeAuditSummary|Files={files.Length}|Report={outputPath}");
    return 0;
}

foreach (string input in args)
{
    string path = Path.GetFullPath(input);
    TAE tae = TAE.Read(path);
    var result = new
    {
        Path = path,
        tae.ID,
        Format = tae.Format.ToString(),
        tae.EventBank,
        Animations = tae.Animations.Select(animation => new
        {
            animation.ID,
            animation.AnimFileName,
            MiniHeader = animation.MiniHeader?.Type.ToString(),
            Events = animation.Events.Select(e => new
            {
                e.Type,
                e.Unk04,
                e.StartTime,
                e.EndTime,
                ParameterBytes = Convert.ToHexString(e.GetParameterBytes(false))
            })
        })
    };

    Console.WriteLine(JsonSerializer.Serialize(result, new JsonSerializerOptions { WriteIndented = true }));
}

return 0;
