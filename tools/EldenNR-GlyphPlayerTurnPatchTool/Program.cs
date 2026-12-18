using SoulsFormats;
using System.Security.Cryptography;
using System.Text.Json;

internal static class Program
{
    private static readonly long[] RequiredAnimationIds = [45000, 45010, 45100, 45110];
    private static readonly long[] FireAnimationIds = [45010, 45110];
    private const float SourceStart = 0.43333334f;
    private const float TargetStart = 0.0f;
    private const float TargetEnd = 0.9f;
    private const float SourceTurnSpeed = 60.0f;
    private const float TargetTurnSpeed = 70.0f;

    private sealed record EventSemantic(
        long AnimationId,
        string? AnimFileName,
        int EventIndex,
        int Type,
        int StartBits,
        int EndBits,
        int Unk04,
        string ParameterHex,
        int GroupIndex,
        int? GroupType,
        string GroupData);

    private static int Usage()
    {
        Console.Error.WriteLine("Usage: EldenNR-GlyphPlayerTurnPatchTool patch <source-a453.tae> <reference-a451.tae> <TAE.Template.NR.xml> <output.tae> <report.json>");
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
        finally { TAE.ValidateEventBank = previous; }
    }

    private static bool Nearly(float left, float right) => MathF.Abs(left - right) <= 0.00001f;

    private static string GroupData(TAE.EventGroup? group)
    {
        if (group is null) return "<none>";
        TAE.EventGroup.EventGroupDataStruct data = group.GroupData;
        return string.Join('|', (long)data.DataType, (int)data.CutsceneEntityType,
            data.CutsceneEntityIDPart1, data.CutsceneEntityIDPart2, data.Area, data.Block);
    }

    private static EventSemantic[] Snapshot(TAE tae)
    {
        List<EventSemantic> result = [];
        foreach (TAE.Animation animation in tae.Animations)
        {
            for (int index = 0; index < animation.Events.Count; index++)
            {
                TAE.Event evt = animation.Events[index];
                int groupIndex = evt.Group is null ? -1 : animation.EventGroups.FindIndex(group => ReferenceEquals(group, evt.Group));
                result.Add(new EventSemantic(
                    animation.ID,
                    animation.AnimFileName,
                    index,
                    evt.Type,
                    BitConverter.SingleToInt32Bits(evt.StartTime),
                    BitConverter.SingleToInt32Bits(evt.EndTime),
                    evt.Unk04,
                    Convert.ToHexString(evt.GetParameterBytes(tae.BigEndian)),
                    groupIndex,
                    evt.Group?.GroupType,
                    GroupData(evt.Group)));
            }
        }
        return result.ToArray();
    }

    private static string Fingerprint(EventSemantic evt) => JsonSerializer.Serialize(new
    {
        evt.AnimationId,
        evt.AnimFileName,
        evt.Type,
        evt.StartBits,
        evt.EndBits,
        evt.Unk04,
        evt.ParameterHex,
        evt.GroupIndex,
        evt.GroupType,
        evt.GroupData
    });

    private static Dictionary<string, int> Multiset(IEnumerable<string> values)
    {
        Dictionary<string, int> result = new(StringComparer.Ordinal);
        foreach (string value in values) result[value] = result.GetValueOrDefault(value) + 1;
        return result;
    }

    private static string[] Difference(Dictionary<string, int> left, Dictionary<string, int> right)
    {
        List<string> result = [];
        foreach (KeyValuePair<string, int> pair in left)
        {
            int count = pair.Value - right.GetValueOrDefault(pair.Key);
            for (int i = 0; i < count; i++) result.Add(pair.Key);
        }
        result.Sort(StringComparer.Ordinal);
        return result.ToArray();
    }

    private static bool TryTurn(TAE.Event evt, out float speed, out bool lockCheck, out byte unknown)
    {
        speed = 0;
        lockCheck = false;
        unknown = 0;
        if (evt.Type != 224 || evt.Parameters is null) return false;
        try
        {
            speed = Convert.ToSingle(evt.Parameters["TurnSpeed"]);
            lockCheck = Convert.ToBoolean(evt.Parameters["IsLockOnCheck"]);
            unknown = Convert.ToByte(evt.Parameters["NewUnkArg"]);
            return true;
        }
        catch { return false; }
    }

    private static bool IsSourceTurn(TAE.Event evt)
    {
        if (!TryTurn(evt, out float speed, out bool lockCheck, out byte unknown)) return false;
        return Nearly(evt.StartTime, SourceStart)
            && Nearly(evt.EndTime, TargetEnd)
            && Nearly(speed, SourceTurnSpeed)
            && lockCheck
            && unknown == 0;
    }

    private static bool IsReferenceTurn(TAE.Event evt)
    {
        if (!TryTurn(evt, out float speed, out bool lockCheck, out byte unknown)) return false;
        return Nearly(speed, TargetTurnSpeed) && !lockCheck && unknown == 255;
    }

    private static bool IsTargetTurn(TAE.Event evt)
    {
        if (!TryTurn(evt, out float speed, out bool lockCheck, out byte unknown)) return false;
        return Nearly(evt.StartTime, TargetStart)
            && Nearly(evt.EndTime, TargetEnd)
            && Nearly(speed, TargetTurnSpeed)
            && !lockCheck
            && unknown == 255;
    }

    private static bool IsFlag7(TAE.Event evt)
    {
        if (evt.Type != 0 || evt.Parameters is null) return false;
        try { return Convert.ToInt32(evt.Parameters["FlagType"]) == 7; }
        catch { return false; }
    }

    private static void ValidateSource(TAE tae)
    {
        if (tae.ID != 2453) throw new InvalidDataException($"Expected a453 TAE ID 2453; actual {tae.ID}.");
        if (tae.EventBank != 37) throw new InvalidDataException($"Expected EventBank 37; actual {tae.EventBank}.");
        long[] ids = tae.Animations.Select(animation => animation.ID).Order().ToArray();
        if (!ids.SequenceEqual(RequiredAnimationIds))
            throw new InvalidDataException("Unexpected animation IDs: " + string.Join(',', ids));
        Dictionary<long, string> names = new()
        {
            [45000] = "MagicLaunchRight",
            [45010] = "MagicFireRight",
            [45100] = "MagicLaunchLeft",
            [45110] = "MagicFireLeft"
        };
        foreach (KeyValuePair<long, string> pair in names)
        {
            TAE.Animation animation = tae.Animations.Single(item => item.ID == pair.Key);
            if (!string.Equals(animation.AnimFileName, pair.Value, StringComparison.Ordinal))
                throw new InvalidDataException($"Animation {pair.Key} name mismatch: {animation.AnimFileName}.");
        }
    }

    private static int Patch(string[] args)
    {
        if (args.Length != 6) return Usage();
        string sourcePath = Path.GetFullPath(args[1]);
        string referencePath = Path.GetFullPath(args[2]);
        string templatePath = Path.GetFullPath(args[3]);
        string outputPath = Path.GetFullPath(args[4]);
        string reportPath = Path.GetFullPath(args[5]);

        TAE.Template template = TAE.Template.ReadXMLFile(templatePath);
        TAE source = TAE.Read(sourcePath);
        TAE reference = TAE.Read(referencePath);
        ApplyTemplate(source, template);
        ApplyTemplate(reference, template);
        ValidateSource(source);
        if (reference.ID != 2451) throw new InvalidDataException($"Reference must be a451 / ID 2451; actual {reference.ID}.");

        EventSemantic[] before = Snapshot(source);
        var edits = new List<object>();

        foreach (long animationId in FireAnimationIds)
        {
            TAE.Animation animation = source.Animations.Single(item => item.ID == animationId);
            TAE.Event[] sourceTurns = animation.Events.Where(IsSourceTurn).ToArray();
            if (sourceTurns.Length != 1)
                throw new InvalidDataException($"Animation {animationId} must contain exactly one V5 60/lock-check turn event; found {sourceTurns.Length}.");
            TAE.Event[] allTurns = animation.Events.Where(evt => evt.Type == 224).ToArray();
            if (allTurns.Length != 1)
                throw new InvalidDataException($"Animation {animationId} has {allTurns.Length} turn events; expected one.");
            TAE.Event[] flag7 = animation.Events.Where(IsFlag7).ToArray();
            if (flag7.Length != 1 || !Nearly(flag7[0].StartTime, TargetEnd))
                throw new InvalidDataException($"Animation {animationId} does not have the accepted V5 flag-7 window beginning at {TargetEnd}.");

            TAE.Animation referenceAnimation = reference.Animations.Single(item => item.ID == animationId);
            TAE.Event[] candidates = referenceAnimation.Events.Where(IsReferenceTurn).ToArray();
            if (candidates.Length != 1)
                throw new InvalidDataException($"Reference animation {animationId} must contain exactly one native 70/false/255 turn event; found {candidates.Length}.");
            TAE.Event donor = candidates[0];
            TAE.Event old = sourceTurns[0];
            int index = animation.Events.FindIndex(evt => ReferenceEquals(evt, old));
            TAE.Event replacement = new(
                TargetStart,
                TargetEnd,
                donor.Type,
                donor.Unk04,
                donor.GetParameterBytes(reference.BigEndian).ToArray(),
                source.BigEndian)
            {
                Group = old.Group
            };
            animation.Events[index] = replacement;
            edits.Add(new
            {
                AnimationId = animationId,
                Index = index,
                Before = new
                {
                    old.StartTime,
                    old.EndTime,
                    TurnSpeed = SourceTurnSpeed,
                    IsLockOnCheck = true,
                    NewUnkArg = 0,
                    ParameterHex = Convert.ToHexString(old.GetParameterBytes(source.BigEndian))
                },
                After = new
                {
                    replacement.StartTime,
                    replacement.EndTime,
                    TurnSpeed = TargetTurnSpeed,
                    IsLockOnCheck = false,
                    NewUnkArg = 255,
                    ParameterHex = Convert.ToHexString(replacement.GetParameterBytes(source.BigEndian))
                },
                NativePlayerDonor = new
                {
                    TAE = "a451.tae",
                    AnimationId = animationId,
                    donor.StartTime,
                    donor.EndTime,
                    ParameterHex = Convert.ToHexString(donor.GetParameterBytes(reference.BigEndian))
                }
            });
        }

        EventSemantic[] expected = Snapshot(source);
        Dictionary<string, int> beforeSet = Multiset(before.Select(Fingerprint));
        Dictionary<string, int> afterSet = Multiset(expected.Select(Fingerprint));
        string[] removed = Difference(beforeSet, afterSet);
        string[] added = Difference(afterSet, beforeSet);
        if (removed.Length != 2 || added.Length != 2)
            throw new InvalidDataException($"Expected exactly two replaced event semantics; removed={removed.Length}, added={added.Length}.");

        Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
        source.Write(outputPath);
        TAE readback = TAE.Read(outputPath);
        ApplyTemplate(readback, template);
        ValidateSource(readback);
        string expectedJson = JsonSerializer.Serialize(Snapshot(source));
        string readbackJson = JsonSerializer.Serialize(Snapshot(readback));
        if (!string.Equals(expectedJson, readbackJson, StringComparison.Ordinal))
            throw new InvalidDataException("Readback event semantics differ from the tuned in-memory TAE.");
        foreach (long animationId in FireAnimationIds)
        {
            TAE.Animation animation = readback.Animations.Single(item => item.ID == animationId);
            if (animation.Events.Count(IsTargetTurn) != 1)
                throw new InvalidDataException($"Readback target turn contract failed for animation {animationId}.");
            TAE.Event[] flags = animation.Events.Where(IsFlag7).ToArray();
            if (flags.Length != 1 || !Nearly(flags[0].StartTime, TargetEnd))
                throw new InvalidDataException($"Readback flag-7 contract failed for animation {animationId}.");
        }

        var report = new
        {
            Schema = "EldenNR.GlyphPlayerTurnPatchTool.v1",
            Source = new { Path = sourcePath, Sha256 = Sha256File(sourcePath), Length = new FileInfo(sourcePath).Length },
            NativePlayerReference = new
            {
                Path = referencePath,
                Sha256 = Sha256File(referencePath),
                Length = new FileInfo(referencePath).Length,
                TAE = "a451",
                Policy = "Use a native player-magic SetTurnSpeed contract that continuously turns at 70 with IsLockOnCheck=false and NewUnkArg=255."
            },
            Template = new { Path = templatePath, Sha256 = Sha256File(templatePath) },
            Output = new { Path = outputPath, Sha256 = Sha256File(outputPath), Length = new FileInfo(outputPath).Length },
            LibraEvidence = new
            {
                Character = "c7560 / Libra",
                SuppressionActions = new[] { 3002, 3011, 3025 },
                BulletBehaviorRange = "223-230",
                RootBehavior = 226,
                RootBullet = 7560160,
                NativeEffectIds = new[] { 675596, 675597, 675598 },
                Observation = "All three Libra suppression variants turn before the BulletBehavior 223-230 emission. Libra uses NPC-target mode (IsLockOnCheck=false, NewUnkArg=255)."
            },
            Policy = new
            {
                Start = TargetStart,
                End = TargetEnd,
                TurnSpeed = TargetTurnSpeed,
                IsLockOnCheck = false,
                NewUnkArg = 255,
                Rationale = "Replace the ineffective a464-style 60/true/0 event with a native player-magic 70/false/255 contract while preserving V5 action, route, bullets, behavior graph and HKS."
            },
            Edits = edits,
            Delta = new { RemovedEventSemantics = removed, AddedEventSemantics = added },
            Readback = new
            {
                Parsed = true,
                ExactSemanticReadback = true,
                TAEId = readback.ID,
                EventBank = readback.EventBank,
                BothHands = true,
                Flag7StartsAt = TargetEnd
            },
            StaticStatus = "STATIC_PASS"
        };
        Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"PatchGlyphPlayerTurn|TAE={readback.ID}|Speed={TargetTurnSpeed}|Window={TargetStart}-{TargetEnd}|Mode=false/255|SHA256={report.Output.Sha256}|Report={reportPath}");
        return 0;
    }

    public static int Main(string[] args)
    {
        try
        {
            if (args.Length == 0) return Usage();
            return args[0].ToLowerInvariant() switch
            {
                "patch" => Patch(args),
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
