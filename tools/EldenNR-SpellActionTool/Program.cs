using SoulsFormats;
using System.Security.Cryptography;
using System.Text.Json;

internal static class Program
{
    private static readonly long[] RequiredAnimationIds = [45000, 45010, 45100, 45110];

    private static readonly Dictionary<long, string> RequiredAnimationNames = new()
    {
        [45000] = "MagicLaunchRight",
        [45010] = "MagicFireRight",
        [45100] = "MagicLaunchLeft",
        [45110] = "MagicFireLeft",
    };

    private sealed record EventSnapshot(
        long AnimationId,
        int EventIndex,
        int Type,
        float StartTime,
        float EndTime,
        string ParameterBytes);

    private sealed record AnimationSnapshot(
        long AnimationId,
        string? AnimFileName,
        int EventCount,
        int EventGroupCount,
        EventSnapshot[] Events);

    private static int Usage()
    {
        Console.Error.WriteLine("Usage:");
        Console.Error.WriteLine("  EldenNR-SpellActionTool audit-err-player-magic <input.tae> <TAE.Template.NR.xml> <report.json>");
        Console.Error.WriteLine("  EldenNR-SpellActionTool tune-err-player-magic <input.tae> <TAE.Template.NR.xml> <output.tae> <report.json>");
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

    private static AnimationSnapshot[] Snapshot(TAE tae)
    {
        return tae.Animations
            .OrderBy(animation => animation.ID)
            .Select(animation => new AnimationSnapshot(
                animation.ID,
                animation.AnimFileName,
                animation.Events.Count,
                animation.EventGroups.Count,
                animation.Events.Select((evt, index) => new EventSnapshot(
                    animation.ID,
                    index,
                    evt.Type,
                    evt.StartTime,
                    evt.EndTime,
                    Convert.ToHexString(evt.GetParameterBytes(tae.BigEndian)))).ToArray()))
            .ToArray();
    }

    private static object ValidateContract(TAE tae)
    {
        List<string> failures = [];

        if (tae.EventBank != 37)
            failures.Add($"EventBank must remain 37; actual={tae.EventBank}.");

        long[] actualIds = tae.Animations.Select(animation => animation.ID).Order().ToArray();
        if (!actualIds.SequenceEqual(RequiredAnimationIds))
            failures.Add($"Animation IDs must be exactly {string.Join(',', RequiredAnimationIds)}; actual={string.Join(',', actualIds)}.");

        foreach ((long id, string expectedName) in RequiredAnimationNames)
        {
            TAE.Animation? animation = tae.Animations.SingleOrDefault(item => item.ID == id);
            if (animation is null)
            {
                failures.Add($"Missing animation {id}.");
                continue;
            }

            if (!string.Equals(animation.AnimFileName, expectedName, StringComparison.Ordinal))
                failures.Add($"Animation {id} motion name must be {expectedName}; actual={animation.AnimFileName ?? "<null>"}.");
        }

        foreach (long releaseId in new long[] { 45010, 45110 })
        {
            TAE.Animation? release = tae.Animations.SingleOrDefault(item => item.ID == releaseId);
            int commits = release?.Events.Count(evt => evt.Type == 64) ?? 0;
            if (commits == 0)
                failures.Add($"Release animation {releaseId} contains no CastHighlightedMagic (event 64) commit.");
        }

        int staleSoundIds = tae.Animations.SelectMany(animation => animation.Events)
            .Count(evt => evt.Type == 129 && evt.Parameters is not null
                && Convert.ToInt32(evt.Parameters["SoundType"]) == 5
                && new[] { 525400, 525402 }.Contains(Convert.ToInt32(evt.Parameters["SoundID"])));

        int nativeChargeSounds = tae.Animations.SelectMany(animation => animation.Events)
            .Count(evt => evt.Type == 129 && evt.Parameters is not null
                && Convert.ToInt32(evt.Parameters["SoundType"]) == 5
                && Convert.ToInt32(evt.Parameters["SoundID"]) == 523000);

        int nativeReleaseSounds = tae.Animations.SelectMany(animation => animation.Events)
            .Count(evt => evt.Type == 129 && evt.Parameters is not null
                && Convert.ToInt32(evt.Parameters["SoundType"]) == 5
                && Convert.ToInt32(evt.Parameters["SoundID"]) == 523004);

        return new
        {
            Passed = failures.Count == 0,
            Failures = failures,
            tae.ID,
            tae.EventBank,
            Format = tae.Format.ToString(),
            tae.BigEndian,
            AnimationIds = actualIds,
            MotionNames = tae.Animations.OrderBy(item => item.ID)
                .Select(item => new { item.ID, item.AnimFileName }).ToArray(),
            EventCounts = tae.Animations.OrderBy(item => item.ID)
                .Select(item => new { item.ID, Events = item.Events.Count, EventGroups = item.EventGroups.Count }).ToArray(),
            StaleSoundIds = staleSoundIds,
            NativeChargeSounds = nativeChargeSounds,
            NativeReleaseSounds = nativeReleaseSounds,
        };
    }

    private static int Audit(string[] args)
    {
        if (args.Length != 4)
            return Usage();

        string inputPath = Path.GetFullPath(args[1]);
        string templatePath = Path.GetFullPath(args[2]);
        string reportPath = Path.GetFullPath(args[3]);

        TAE tae = TAE.Read(inputPath);
        TAE.Template template = TAE.Template.ReadXMLFile(templatePath);
        ApplyTemplate(tae, template);
        object contract = ValidateContract(tae);

        bool passed = (bool)(contract.GetType().GetProperty("Passed")?.GetValue(contract) ?? false);
        var report = new
        {
            Schema = "EldenNR.SpellActionTool.ErrPlayerMagicAudit.v1",
            Source = new { Path = inputPath, Sha256 = Sha256File(inputPath), Length = new FileInfo(inputPath).Length },
            Template = new { Path = templatePath, Sha256 = Sha256File(templatePath) },
            Contract = contract,
            Animations = Snapshot(tae),
            StaticStatus = passed ? "STATIC_PASS" : "STATIC_FAIL",
        };

        Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"Audit|TAE={tae.ID}|EventBank={tae.EventBank}|Status={report.StaticStatus}|Report={reportPath}");
        return passed ? 0 : 1;
    }

    private static int Tune(string[] args)
    {
        if (args.Length != 5)
            return Usage();

        string inputPath = Path.GetFullPath(args[1]);
        string templatePath = Path.GetFullPath(args[2]);
        string outputPath = Path.GetFullPath(args[3]);
        string reportPath = Path.GetFullPath(args[4]);

        TAE tae = TAE.Read(inputPath);
        TAE.Template template = TAE.Template.ReadXMLFile(templatePath);
        ApplyTemplate(tae, template);

        long sourceEventBank = tae.EventBank;
        long sourceId = tae.ID;
        AnimationSnapshot[] before = Snapshot(tae);
        List<object> changes = [];
        int chargeEdits = 0;
        int releaseEdits = 0;

        foreach (TAE.Animation animation in tae.Animations)
        {
            for (int index = 0; index < animation.Events.Count; index++)
            {
                TAE.Event evt = animation.Events[index];
                if (evt.Type != 129 || evt.Parameters is null)
                    continue;
                if (Convert.ToInt32(evt.Parameters["SoundType"]) != 5)
                    continue;

                int beforeId = Convert.ToInt32(evt.Parameters["SoundID"]);
                int? afterId = beforeId switch
                {
                    525400 => 523000,
                    525402 => 523004,
                    _ => null,
                };
                if (afterId is null)
                    continue;

                evt.Parameters["SoundID"] = afterId.Value;
                if (beforeId == 525400) chargeEdits++;
                if (beforeId == 525402) releaseEdits++;
                changes.Add(new
                {
                    animation.ID,
                    EventIndex = index,
                    EventType = evt.Type,
                    SoundType = 5,
                    BeforeSoundId = beforeId,
                    AfterSoundId = afterId.Value,
                    evt.StartTime,
                    evt.EndTime,
                });
            }
        }

        if (sourceEventBank != 37)
            throw new InvalidDataException($"Refusing to tune TAE {sourceId}: source EventBank is {sourceEventBank}, expected 37.");
        if (chargeEdits != 2 || releaseEdits != 2)
            throw new InvalidDataException($"Unexpected sound substitution counts for TAE {sourceId}: charge={chargeEdits}, release={releaseEdits}; expected 2/2.");

        AnimationSnapshot[] expectedAfter = Snapshot(tae);
        Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
        tae.Write(outputPath);

        TAE verify = TAE.Read(outputPath);
        ApplyTemplate(verify, template);
        AnimationSnapshot[] actualAfter = Snapshot(verify);
        object contract = ValidateContract(verify);
        bool contractPassed = (bool)(contract.GetType().GetProperty("Passed")?.GetValue(contract) ?? false);

        string expectedJson = JsonSerializer.Serialize(expectedAfter);
        string actualJson = JsonSerializer.Serialize(actualAfter);
        bool exactSemanticReadback = string.Equals(expectedJson, actualJson, StringComparison.Ordinal);
        if (!exactSemanticReadback)
            throw new InvalidDataException($"TAE {sourceId} semantic readback differs from the in-memory tuned result.");
        if (verify.ID != sourceId || verify.EventBank != sourceEventBank)
            throw new InvalidDataException($"TAE identity/bank changed during write: ID {sourceId}->{verify.ID}, bank {sourceEventBank}->{verify.EventBank}.");
        if (!contractPassed)
            throw new InvalidDataException($"TAE {sourceId} output contract failed.");

        var report = new
        {
            Schema = "EldenNR.SpellActionTool.ErrPlayerMagicTune.v1",
            Source = new { Path = inputPath, Sha256 = Sha256File(inputPath), Length = new FileInfo(inputPath).Length },
            Template = new { Path = templatePath, Sha256 = Sha256File(templatePath) },
            Output = new { Path = outputPath, Sha256 = Sha256File(outputPath), Length = new FileInfo(outputPath).Length },
            Policy = new
            {
                Preserve = new[] { "TAE ID", "EventBank 37", "MagicLaunch/MagicFire motion names", "all event timing", "all non-target event bytes", "all event groups" },
                Change = new[] { "SoundType 5 / SoundID 525400 -> 523000", "SoundType 5 / SoundID 525402 -> 523004" },
                Basis = "Exact substitutions proven by the gameplay-successful ERR Mark of the Beast (Magic 7400) Nightreign port.",
            },
            Counts = new { ChargeSoundEdits = chargeEdits, ReleaseSoundEdits = releaseEdits, TotalChanges = changes.Count },
            Changes = changes,
            Before = before,
            After = actualAfter,
            Contract = contract,
            Readback = new { ExactSemanticReadback = exactSemanticReadback, IdentityPreserved = verify.ID == sourceId, EventBankPreserved = verify.EventBank == sourceEventBank },
            StaticStatus = "STATIC_PASS",
        };

        Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"Tune|TAE={sourceId}|EventBank={sourceEventBank}|Charge={chargeEdits}|Release={releaseEdits}|SHA256={report.Output.Sha256}|Report={reportPath}");
        return 0;
    }

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length == 0)
                return Usage();

            return args[0].ToLowerInvariant() switch
            {
                "audit-err-player-magic" => Audit(args),
                "tune-err-player-magic" => Tune(args),
                _ => Usage(),
            };
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine(ex);
            return 1;
        }
    }
}
