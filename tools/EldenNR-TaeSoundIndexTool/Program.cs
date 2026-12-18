using SoulsFormats;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

internal static class Program
{
    private static readonly HashSet<int> SoundEventTypes = [128, 129, 132, 133, 134];

    private static int Usage()
    {
        Console.Error.WriteLine("Usage: EldenNR-TaeSoundIndexTool binder <input.anibnd.dcx> <TAE.Template.NR.xml> <report.json>");
        return 2;
    }

    private static string Sha256File(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    private static string Sha256Bytes(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();

    private static string ShortName(BinderFile file) => Path.GetFileName((file.Name ?? string.Empty)
        .Replace('\\', Path.DirectorySeparatorChar).Replace('/', Path.DirectorySeparatorChar));

    private static void ApplyTemplate(TAE tae, TAE.Template template)
    {
        bool previous = TAE.ValidateEventBank;
        try
        {
            TAE.ValidateEventBank = false;
            tae.ApplyTemplate(template, strict: false);
        }
        finally { TAE.ValidateEventBank = previous; }
    }

    private static object? Parameter(TAE.Event evt, string name)
    {
        if (evt.Parameters is null || !evt.Parameters.Template.ContainsKey(name)) return null;
        try { return evt.Parameters[name]; }
        catch { return null; }
    }

    private static string EventFingerprint(TAE tae, TAE.Animation animation, TAE.Event evt)
    {
        using var stream = new MemoryStream();
        using var writer = new BinaryWriter(stream, Encoding.UTF8, leaveOpen: true);
        writer.Write(evt.Type);
        writer.Write(evt.Unk04);
        writer.Write(BitConverter.SingleToInt32Bits(evt.StartTime));
        writer.Write(BitConverter.SingleToInt32Bits(evt.EndTime));
        int groupIndex = evt.Group is null ? -1 : animation.EventGroups.FindIndex(group => ReferenceEquals(group, evt.Group));
        writer.Write(groupIndex);
        byte[] parameters = evt.GetParameterBytes(tae.BigEndian);
        writer.Write(parameters.Length);
        writer.Write(parameters);
        writer.Flush();
        return Sha256Bytes(stream.ToArray());
    }

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length != 4 || !args[0].Equals("binder", StringComparison.OrdinalIgnoreCase)) return Usage();
            string input = Path.GetFullPath(args[1]);
            string templatePath = Path.GetFullPath(args[2]);
            string reportPath = Path.GetFullPath(args[3]);
            TAE.Template template = TAE.Template.ReadXMLFile(templatePath);
            BND4 binder = BND4.Read(input);
            var taes = new List<object>();
            var failures = new List<object>();
            int totalSoundEvents = 0;
            foreach (BinderFile file in binder.Files.Where(file => ShortName(file).EndsWith(".tae", StringComparison.OrdinalIgnoreCase)))
            {
                string member = ShortName(file);
                try
                {
                    TAE tae = TAE.Read(file.Bytes);
                    ApplyTemplate(tae, template);
                    var animations = new List<object>();
                    var occurrences = new Dictionary<long, int>();
                    foreach (TAE.Animation animation in tae.Animations)
                    {
                        int occurrence = occurrences.TryGetValue(animation.ID, out int count) ? count : 0;
                        occurrences[animation.ID] = occurrence + 1;
                        var events = animation.Events.Select((evt, index) => new { evt, index })
                            .Where(item => SoundEventTypes.Contains(item.evt.Type))
                            .Select(item =>
                            {
                                TAE.Event evt = item.evt;
                                int groupIndex = evt.Group is null ? -1 : animation.EventGroups.FindIndex(group => ReferenceEquals(group, evt.Group));
                                byte[] parameters = evt.GetParameterBytes(tae.BigEndian);
                                return (object)new
                                {
                                    Index = item.index,
                                    evt.Type,
                                    TypeName = evt.Parameters?.Template.Name,
                                    evt.StartTime,
                                    evt.EndTime,
                                    StartTimeBits = BitConverter.SingleToInt32Bits(evt.StartTime),
                                    EndTimeBits = BitConverter.SingleToInt32Bits(evt.EndTime),
                                    evt.Unk04,
                                    GroupIndex = groupIndex,
                                    SoundType = Parameter(evt, "SoundType"),
                                    SoundID = Parameter(evt, "SoundID"),
                                    DummyPolyID = Parameter(evt, "DummyPolyID"),
                                    SlotID = Parameter(evt, "SlotID"),
                                    PlaybackBehaviorType = Parameter(evt, "PlaybackBehaviorType"),
                                    SoundIDOffsetType = Parameter(evt, "SoundIDOffsetType"),
                                    ParameterHex = Convert.ToHexString(parameters).ToLowerInvariant(),
                                    Fingerprint = EventFingerprint(tae, animation, evt)
                                };
                            }).ToArray();
                        if (events.Length == 0) continue;
                        totalSoundEvents += events.Length;
                        animations.Add(new
                        {
                            AnimationID = animation.ID,
                            AnimationOccurrence = occurrence,
                            animation.AnimFileName,
                            SoundEventCount = events.Length,
                            Events = events
                        });
                    }
                    taes.Add(new
                    {
                        Member = member,
                        BinderFileID = file.ID,
                        tae.ID,
                        tae.EventBank,
                        TotalAnimations = tae.Animations.Count,
                        AnimationsWithSound = animations.Count,
                        SoundEvents = animations.Sum(item => (int)item.GetType().GetProperty("SoundEventCount")!.GetValue(item)!),
                        Animations = animations
                    });
                }
                catch (Exception ex) { failures.Add(new { Member = member, file.ID, Error = ex.ToString() }); }
            }
            var report = new
            {
                Schema = "EldenNR.TaeSoundIndexTool.Binder.v1",
                Input = new { Path = input, Sha256 = Sha256File(input), Length = new FileInfo(input).Length, Members = binder.Files.Count },
                Template = new { Path = templatePath, Sha256 = Sha256File(templatePath) },
                SoundEventTypes = SoundEventTypes.Order().ToArray(),
                TaeCount = taes.Count,
                FailureCount = failures.Count,
                TotalSoundEvents = totalSoundEvents,
                Taes = taes,
                Failures = failures,
                StaticStatus = failures.Count == 0 ? "STATIC_PASS" : "STATIC_PARTIAL"
            };
            Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
            File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
            Console.WriteLine($"TaeSoundIndex|TAE={taes.Count}|SoundEvents={totalSoundEvents}|Failures={failures.Count}|Report={reportPath}");
            return failures.Count == 0 ? 0 : 1;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex);
            return 1;
        }
    }
}
