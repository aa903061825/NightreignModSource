using SoulsFormats;
using System.Security.Cryptography;
using System.Text.Json;

internal static class Program
{
    private static readonly int[] TurnEventTypes = [224, 704, 705, 706];

    private static int Usage()
    {
        Console.Error.WriteLine("Usage:");
        Console.Error.WriteLine("  EldenNR-TaeTurnTool scan-binder <c0000.anibnd.dcx> <TAE.Template.NR.xml> <report.json>");
        Console.Error.WriteLine("  EldenNR-TaeTurnTool scan-tae <input.tae> <TAE.Template.NR.xml> <report.json>");
        return 2;
    }

    private static string Sha256File(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    private static void ApplyTemplate(TAE tae, TAE.Template template)
    {
        bool previous = TAE.ValidateEventBank;
        try
        {
            TAE.ValidateEventBank = false;
            tae.ApplyTemplate(template, strict: false);
        }
        finally
        {
            TAE.ValidateEventBank = previous;
        }
    }

    private static string ShortName(BinderFile file) => Path.GetFileName(file.Name ?? string.Empty);

    private static object EventRecord(TAE tae, TAE.Animation animation, int eventIndex, TAE.Event evt)
    {
        int groupIndex = evt.Group is null ? -1 : animation.EventGroups.FindIndex(group => ReferenceEquals(group, evt.Group));
        Dictionary<string, object?> values = new(StringComparer.Ordinal);
        if (evt.Parameters is not null)
        {
            foreach (var pair in evt.Parameters.Template)
            {
                string name = pair.Key;
                try { values[name] = evt.Parameters[name]; }
                catch { }
            }
        }
        return new
        {
            animation.ID,
            animation.AnimFileName,
            EventIndex = eventIndex,
            evt.Type,
            TypeName = evt.Parameters?.Template.Name,
            evt.StartTime,
            evt.EndTime,
            evt.Unk04,
            GroupIndex = groupIndex,
            GroupType = evt.Group?.GroupType,
            Parameters = values,
            ParameterHex = Convert.ToHexString(evt.GetParameterBytes(tae.BigEndian))
        };
    }

    private static object ScanTae(string label, TAE tae)
    {
        List<object> turnEvents = [];
        List<object> turnDisableFlags = [];
        foreach (TAE.Animation animation in tae.Animations)
        {
            for (int i = 0; i < animation.Events.Count; i++)
            {
                TAE.Event evt = animation.Events[i];
                if (TurnEventTypes.Contains(evt.Type))
                    turnEvents.Add(EventRecord(tae, animation, i, evt));
                if (evt.Type == 0 && evt.Parameters is not null)
                {
                    try
                    {
                        if (Convert.ToInt32(evt.Parameters["FlagType"]) == 7)
                            turnDisableFlags.Add(EventRecord(tae, animation, i, evt));
                    }
                    catch { }
                }
            }
        }
        return new
        {
            Label = label,
            tae.ID,
            tae.EventBank,
            tae.BigEndian,
            Format = tae.Format.ToString(),
            Animations = tae.Animations.Count,
            TurnEvents = turnEvents,
            TurnDisableFlags = turnDisableFlags
        };
    }

    private static int ScanTaeFile(string[] args)
    {
        if (args.Length != 4) return Usage();
        string input = Path.GetFullPath(args[1]);
        string templatePath = Path.GetFullPath(args[2]);
        string reportPath = Path.GetFullPath(args[3]);
        TAE.Template template = TAE.Template.ReadXMLFile(templatePath);
        TAE tae = TAE.Read(input);
        ApplyTemplate(tae, template);
        var report = new
        {
            Schema = "EldenNR.TaeTurnTool.ScanTae.v1",
            Input = new { Path = input, Sha256 = Sha256File(input), Length = new FileInfo(input).Length },
            Template = new { Path = templatePath, Sha256 = Sha256File(templatePath) },
            Result = ScanTae(Path.GetFileName(input), tae),
            StaticStatus = "STATIC_PASS"
        };
        Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"ScanTae|TAE={tae.ID}|TurnEvents={((dynamic)report.Result).TurnEvents.Count}|Report={reportPath}");
        return 0;
    }

    private static int ScanBinder(string[] args)
    {
        if (args.Length != 4) return Usage();
        string input = Path.GetFullPath(args[1]);
        string templatePath = Path.GetFullPath(args[2]);
        string reportPath = Path.GetFullPath(args[3]);
        TAE.Template template = TAE.Template.ReadXMLFile(templatePath);
        BND4 binder = BND4.Read(input);
        List<object> results = [];
        List<object> failures = [];
        foreach (BinderFile file in binder.Files.Where(file => ShortName(file).EndsWith(".tae", StringComparison.OrdinalIgnoreCase)))
        {
            try
            {
                TAE tae = TAE.Read(file.Bytes);
                ApplyTemplate(tae, template);
                var result = ScanTae(ShortName(file), tae);
                Type resultType = result.GetType();
                int turnCount = ((System.Collections.ICollection)(resultType.GetProperty("TurnEvents")!.GetValue(result)!)).Count;
                int flagCount = ((System.Collections.ICollection)(resultType.GetProperty("TurnDisableFlags")!.GetValue(result)!)).Count;
                if (turnCount > 0 || flagCount > 0)
                    results.Add(result);
            }
            catch (Exception ex)
            {
                failures.Add(new { Member = ShortName(file), file.ID, Error = ex.GetType().Name + ": " + ex.Message });
            }
        }
        var report = new
        {
            Schema = "EldenNR.TaeTurnTool.ScanBinder.v1",
            Input = new { Path = input, Sha256 = Sha256File(input), Length = new FileInfo(input).Length, Members = binder.Files.Count },
            Template = new { Path = templatePath, Sha256 = Sha256File(templatePath) },
            MatchingTaeCount = results.Count,
            Results = results,
            FailureCount = failures.Count,
            Failures = failures,
            StaticStatus = failures.Count == 0 ? "STATIC_PASS" : "STATIC_PARTIAL"
        };
        Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"ScanBinder|Members={binder.Files.Count}|MatchingTAE={results.Count}|Failures={failures.Count}|Report={reportPath}");
        return failures.Count == 0 ? 0 : 1;
    }

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length == 0) return Usage();
            return args[0].ToLowerInvariant() switch
            {
                "scan-binder" => ScanBinder(args),
                "scan-tae" => ScanTaeFile(args),
                _ => Usage()
            };
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex);
            return 1;
        }
    }
}

