using SoulsFormats;
using System.Security.Cryptography;
using System.Text.Json;

internal static class Program
{
    private static readonly Dictionary<TAE.Event, byte[]> RawParameters = new();
    private static int Usage()
    {
        Console.Error.WriteLine("Usage:");
        Console.Error.WriteLine("  EldenNR-TaeEventDumpTool binder <input.anibnd.dcx> <TAE.Template.NR.xml> <report.json> [animation-id ...]");
        Console.Error.WriteLine("  EldenNR-TaeEventDumpTool tae <input.tae> <TAE.Template.NR.xml> <report.json> [animation-id ...]");
        Console.Error.WriteLine("  EldenNR-TaeEventDumpTool binderrefs <input.anibnd.dcx> <report.json> [referenced-group ...]");
        return 2;
    }

    private static string Sha256File(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    private static void ApplyTemplate(TAE tae, TAE.Template template)
    {
        // Templates may normalize payload width. Preserve the original storage
        // separately so callers can hash-lock exact source-bound write plans.
        foreach (var animation in tae.Animations)
            foreach (var evt in animation.Events)
                RawParameters[evt] = evt.GetParameterBytes(tae.BigEndian).ToArray();
        bool previous = TAE.ValidateEventBank;
        try
        {
            TAE.ValidateEventBank = false;
            tae.ApplyTemplate(template, strict: false);
        }
        finally { TAE.ValidateEventBank = previous; }
    }

    private static string ShortName(BinderFile file) => Path.GetFileName((file.Name ?? string.Empty).Replace('\\', Path.DirectorySeparatorChar).Replace('/', Path.DirectorySeparatorChar));

    private static Dictionary<string, object?> Parameters(TAE.Event evt)
    {
        Dictionary<string, object?> result = new(StringComparer.Ordinal);
        if (evt.Parameters is null) return result;
        foreach (var pair in evt.Parameters.Template)
        {
            try { result[pair.Key] = evt.Parameters[pair.Key]; }
            catch (Exception ex) { result[pair.Key] = "<read-error:" + ex.GetType().Name + ">"; }
        }
        return result;
    }

    private static object DumpTae(string memberName, TAE tae, HashSet<long>? animationFilter)
    {
        var animations = new List<object>();
        foreach (TAE.Animation animation in tae.Animations)
        {
            if (animationFilter is not null && !animationFilter.Contains(animation.ID)) continue;
            var events = animation.Events.Select((evt, index) =>
            {
                int groupIndex = evt.Group is null ? -1 : animation.EventGroups.FindIndex(group => ReferenceEquals(group, evt.Group));
                return (object)new
                {
                    Index = index,
                    evt.Type,
                    TypeName = evt.Parameters?.Template.Name,
                    evt.StartTime,
                    evt.EndTime,
                    Duration = evt.EndTime - evt.StartTime,
                    evt.Unk04,
                    GroupIndex = groupIndex,
                    GroupType = evt.Group?.GroupType,
                    Parameters = Parameters(evt),
                    ParameterHex = Convert.ToHexString(evt.GetParameterBytes(tae.BigEndian)),
                    RawParameterHex = Convert.ToHexString(RawParameters[evt]),
                    RawParameterSha256 = Convert.ToHexString(SHA256.HashData(RawParameters[evt])).ToLowerInvariant()
                };
            }).ToArray();
            var groups = animation.EventGroups.Select((group, index) => new
            {
                Index = index,
                group.GroupType,
                DataType = (long)group.GroupData.DataType,
                CutsceneEntityType = (int)group.GroupData.CutsceneEntityType,
                group.GroupData.CutsceneEntityIDPart1,
                group.GroupData.CutsceneEntityIDPart2,
                group.GroupData.Area,
                group.GroupData.Block
            }).ToArray();
            animations.Add(new
            {
                animation.ID,
                animation.AnimFileName,
                MiniHeader = animation.MiniHeader?.GetType().Name,
                PhysicalImport = animation.MiniHeader is TAE.Animation.AnimMiniHeader.Standard standard
                    ? new { standard.ImportsHKX, standard.ImportHKXSourceAnimID,
                        standard.IsLoopByDefault, standard.AllowDelayLoad } : null,
                ImportedAnimation = animation.MiniHeader is TAE.Animation.AnimMiniHeader.ImportOtherAnim imported
                    ? (long?)imported.ImportFromAnimID : null,
                EventCount = events.Length,
                GroupCount = groups.Length,
                Events = events,
                EventGroups = groups
            });
        }
        return new
        {
            Member = memberName,
            tae.ID,
            tae.EventBank,
            tae.BigEndian,
            Format = tae.Format.ToString(),
            TotalAnimations = tae.Animations.Count,
            DumpedAnimations = animations.Count,
            Animations = animations
        };
    }

    private static HashSet<long>? ParseFilter(string[] args, int start)
    {
        if (args.Length <= start) return null;
        HashSet<long> result = [];
        for (int i = start; i < args.Length; i++)
            if (!long.TryParse(args[i], out long value)) throw new ArgumentException("Invalid animation ID: " + args[i]);
            else result.Add(value);
        return result;
    }

    private static int DumpBinder(string[] args)
    {
        if (args.Length < 4) return Usage();
        string input = Path.GetFullPath(args[1]);
        string templatePath = Path.GetFullPath(args[2]);
        string reportPath = Path.GetFullPath(args[3]);
        HashSet<long>? filter = ParseFilter(args, 4);
        TAE.Template template = TAE.Template.ReadXMLFile(templatePath);
        BND4 binder = BND4.Read(input);
        List<object> taes = [];
        List<object> failures = [];
        foreach (BinderFile file in binder.Files.Where(file => ShortName(file).EndsWith(".tae", StringComparison.OrdinalIgnoreCase)))
        {
            try
            {
                TAE tae = TAE.Read(file.Bytes);
                ApplyTemplate(tae, template);
                taes.Add(DumpTae(ShortName(file), tae, filter));
            }
            catch (Exception ex) { failures.Add(new { Member = ShortName(file), file.ID, Error = ex.ToString() }); }
        }
        var report = new
        {
            Schema = "EldenNR.TaeEventDumpTool.Binder.v1",
            Input = new { Path = input, Sha256 = Sha256File(input), Length = new FileInfo(input).Length, Members = binder.Files.Count },
            Template = new { Path = templatePath, Sha256 = Sha256File(templatePath) },
            AnimationFilter = filter?.Order().ToArray(),
            TaeCount = taes.Count,
            FailureCount = failures.Count,
            Taes = taes,
            Failures = failures,
            StaticStatus = failures.Count == 0 ? "STATIC_PASS" : "STATIC_PARTIAL"
        };
        Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true, NumberHandling = System.Text.Json.Serialization.JsonNumberHandling.AllowNamedFloatingPointLiterals }));
        Console.WriteLine($"DumpBinder|TAE={taes.Count}|Failures={failures.Count}|Report={reportPath}");
        return failures.Count == 0 ? 0 : 1;
    }

    private static int DumpTaeFile(string[] args)
    {
        if (args.Length < 4) return Usage();
        string input = Path.GetFullPath(args[1]);
        string templatePath = Path.GetFullPath(args[2]);
        string reportPath = Path.GetFullPath(args[3]);
        HashSet<long>? filter = ParseFilter(args, 4);
        TAE.Template template = TAE.Template.ReadXMLFile(templatePath);
        TAE tae = TAE.Read(input);
        ApplyTemplate(tae, template);
        var report = new
        {
            Schema = "EldenNR.TaeEventDumpTool.Tae.v1",
            Input = new { Path = input, Sha256 = Sha256File(input), Length = new FileInfo(input).Length },
            Template = new { Path = templatePath, Sha256 = Sha256File(templatePath) },
            AnimationFilter = filter?.Order().ToArray(),
            Tae = DumpTae(Path.GetFileName(input), tae, filter),
            StaticStatus = "STATIC_PASS"
        };
        Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true, NumberHandling = System.Text.Json.Serialization.JsonNumberHandling.AllowNamedFloatingPointLiterals }));
        Console.WriteLine($"DumpTae|TAE={tae.ID}|Report={reportPath}");
        return 0;
    }

    private static int DumpBinderReferences(string[] args)
    {
        if (args.Length < 3) return Usage();
        string input = Path.GetFullPath(args[1]);
        string output = Path.GetFullPath(args[2]);
        HashSet<long>? groups = ParseFilter(args, 3);
        if (groups?.Any(value => value < 0) == true)
            throw new ArgumentException("Referenced groups must be nonnegative.");
        string beforeHash = Sha256File(input);
        BND4 binder = BND4.Read(input);
        List<object> aliases = [], physicalImports = [], failures = [];
        int taeCount = 0, animationCount = 0;
        foreach (BinderFile file in binder.Files.Where(file => ShortName(file).EndsWith(".tae", StringComparison.OrdinalIgnoreCase)))
        {
            try
            {
                // Do not apply a template or decode events: this reads the
                // serialized miniheader route, independent of event schemas.
                TAE tae = TAE.Read(file.Bytes);
                taeCount++;
                animationCount += tae.Animations.Count;
                string memberHash = Convert.ToHexString(SHA256.HashData(file.Bytes)).ToLowerInvariant();
                foreach (TAE.Animation animation in tae.Animations)
                {
                    if (animation.MiniHeader is TAE.Animation.AnimMiniHeader.ImportOtherAnim alias
                        && alias.ImportFromAnimID >= 1000000
                        && (groups is null || groups.Contains(alias.ImportFromAnimID / 1000000)))
                        aliases.Add(new { Member = ShortName(file), MemberId = file.ID, MemberSha256 = memberHash,
                            TaeId = tae.ID, AnimationId = animation.ID, ImportedAnimation = alias.ImportFromAnimID });
                    if (animation.MiniHeader is TAE.Animation.AnimMiniHeader.Standard standard
                        && standard.ImportsHKX && standard.ImportHKXSourceAnimID >= 1000000
                        && (groups is null || groups.Contains(standard.ImportHKXSourceAnimID / 1000000)))
                        physicalImports.Add(new { Member = ShortName(file), MemberId = file.ID, MemberSha256 = memberHash,
                            TaeId = tae.ID, AnimationId = animation.ID, PhysicalAnimation = standard.ImportHKXSourceAnimID });
                }
            }
            catch (Exception ex) { failures.Add(new { Member = ShortName(file), file.ID, Error = ex.ToString() }); }
        }
        if (Sha256File(input) != beforeHash)
            throw new InvalidDataException("Binder input changed during reference inspection.");
        var report = new { Schema = "EldenNR.TaeEventDumpTool.BinderReferences.v1",
            Input = new { Path = input, Sha256 = beforeHash, Members = binder.Files.Count },
            ReferencedGroupFilter = groups?.Order().ToArray(), TaeCount = taeCount, AnimationCount = animationCount,
            EventAliases = aliases, PhysicalImports = physicalImports, FailureCount = failures.Count, Failures = failures,
            StaticStatus = failures.Count == 0 ? "STATIC_PASS" : "STATIC_PARTIAL" };
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);
        File.WriteAllText(output, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"DumpBinderReferences|TAE={taeCount}|Aliases={aliases.Count}|PhysicalImports={physicalImports.Count}|Failures={failures.Count}|Report={output}");
        return failures.Count == 0 ? 0 : 1;
    }

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length == 0) return Usage();
            return args[0].ToLowerInvariant() switch
            {
                "binder" => DumpBinder(args),
                "tae" => DumpTaeFile(args),
                "binderrefs" => DumpBinderReferences(args),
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
