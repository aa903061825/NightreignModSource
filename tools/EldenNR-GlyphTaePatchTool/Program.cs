using SoulsFormats;
using System.Security.Cryptography;
using System.Text.Json;

internal static class Program
{
    private static readonly long[] RequiredAnimationIds = [45000, 45010, 45100, 45110];
    private static readonly long[] ReleaseAnimationIds = [45010, 45110];
    private const float TrackingStart = 0.43333334f;
    private const float TrackingEnd = 0.9f;
    private const float TrackingSpeed = 60.0f;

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

    private sealed record GroupSemantic(
        long AnimationId,
        int GroupIndex,
        int GroupType,
        string GroupData);

    private static int Usage()
    {
        Console.Error.WriteLine("Usage: EldenNR-GlyphTaePatchTool patch <a446.tae> <a464-reference.tae> <TAE.Template.NR.xml> <output.tae> <report.json>");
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

    private static bool Nearly(float left, float right) => MathF.Abs(left - right) <= 0.00001f;

    private static string GroupData(TAE.EventGroup? group)
    {
        if (group is null) return "<none>";
        TAE.EventGroup.EventGroupDataStruct data = group.GroupData;
        return string.Join('|',
            (long)data.DataType,
            (int)data.CutsceneEntityType,
            data.CutsceneEntityIDPart1,
            data.CutsceneEntityIDPart2,
            data.Area,
            data.Block);
    }

    private static EventSemantic[] SnapshotEvents(TAE tae)
    {
        List<EventSemantic> result = [];
        foreach (TAE.Animation animation in tae.Animations)
        {
            for (int index = 0; index < animation.Events.Count; index++)
            {
                TAE.Event evt = animation.Events[index];
                int groupIndex = evt.Group is null
                    ? -1
                    : animation.EventGroups.FindIndex(group => ReferenceEquals(group, evt.Group));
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

    private static GroupSemantic[] SnapshotGroups(TAE tae)
    {
        List<GroupSemantic> result = [];
        foreach (TAE.Animation animation in tae.Animations)
        {
            for (int index = 0; index < animation.EventGroups.Count; index++)
            {
                TAE.EventGroup group = animation.EventGroups[index];
                result.Add(new GroupSemantic(animation.ID, index, group.GroupType, GroupData(group)));
            }
        }
        return result.ToArray();
    }

    private static string EventFingerprint(EventSemantic evt) => JsonSerializer.Serialize(new
    {
        evt.AnimationId,
        evt.AnimFileName,
        evt.Type,
        evt.StartBits,
        evt.EndBits,
        evt.Unk04,
        evt.ParameterHex,
        evt.GroupType,
        evt.GroupData
    });

    private static string GroupFingerprint(GroupSemantic group) => JsonSerializer.Serialize(new
    {
        group.AnimationId,
        group.GroupType,
        group.GroupData
    });

    private static Dictionary<string, int> Multiset(IEnumerable<string> values)
    {
        Dictionary<string, int> result = new(StringComparer.Ordinal);
        foreach (string value in values)
            result[value] = result.GetValueOrDefault(value) + 1;
        return result;
    }

    private static string[] MultisetDifference(Dictionary<string, int> left, Dictionary<string, int> right)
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

    private static bool IsFlag7(TAE.Event evt)
    {
        if (evt.Type != 0 || evt.Parameters is null) return false;
        try { return Convert.ToInt32(evt.Parameters["FlagType"]) == 7; }
        catch { return false; }
    }

    private static bool IsReferenceTurn(TAE.Event evt)
    {
        if (evt.Type != 224 || evt.Parameters is null) return false;
        try
        {
            return Nearly(evt.StartTime, TrackingStart)
                && Nearly(evt.EndTime, TrackingEnd)
                && Nearly(Convert.ToSingle(evt.Parameters["TurnSpeed"]), TrackingSpeed)
                && Convert.ToBoolean(evt.Parameters["IsLockOnCheck"])
                && Convert.ToByte(evt.Parameters["NewUnkArg"]) == 0;
        }
        catch { return false; }
    }

    private static void ValidateIdentity(TAE tae, long expectedId)
    {
        if (tae.ID != expectedId)
            throw new InvalidDataException($"TAE ID mismatch: expected {expectedId}, actual {tae.ID}.");
        if (expectedId == 2446 && tae.EventBank != 37)
            throw new InvalidDataException($"a446 EventBank must remain 37; actual {tae.EventBank}.");
        long[] ids = tae.Animations.Select(animation => animation.ID).Order().ToArray();
        if (!ids.SequenceEqual(RequiredAnimationIds))
            throw new InvalidDataException($"Animation IDs mismatch: {string.Join(',', ids)}.");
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
        ValidateIdentity(source, 2446);
        if (reference.ID != 2464)
            throw new InvalidDataException($"Reference must be a464 / ID 2464; actual {reference.ID}.");

        EventSemantic[] beforeEvents = SnapshotEvents(source);
        GroupSemantic[] beforeGroups = SnapshotGroups(source);
        List<object> edits = [];
        List<string> expectedRemovedEventFingerprints = [];
        List<string> expectedAddedEventFingerprints = [];
        List<string> expectedAddedGroupFingerprints = [];

        foreach (long animationId in ReleaseAnimationIds)
        {
            TAE.Animation animation = source.Animations.Single(item => item.ID == animationId);
            TAE.Animation referenceAnimation = reference.Animations.Single(item => item.ID == animationId);

            TAE.Event[] flags = animation.Events
                .Where(evt => IsFlag7(evt) && Nearly(evt.StartTime, TrackingStart) && evt.EndTime > TrackingEnd)
                .ToArray();
            if (flags.Length != 1)
                throw new InvalidDataException($"Animation {animationId} must have exactly one flag-7 turn lock beginning at {TrackingStart}; found {flags.Length}.");
            if (animation.Events.Any(evt => evt.Type == 224))
                throw new InvalidDataException($"Animation {animationId} already contains SetTurnSpeed events; refusing non-minimal patch.");

            TAE.Event[] referenceTurns = referenceAnimation.Events.Where(IsReferenceTurn).ToArray();
            if (referenceTurns.Length != 1)
                throw new InvalidDataException($"Reference animation {animationId} must contain exactly one native 60-degree lock-turn event; found {referenceTurns.Length}.");
            TAE.Event referenceTurn = referenceTurns[0];
            if (referenceTurn.Group is null)
                throw new InvalidDataException($"Reference turn event {animationId} has no event group.");

            TAE.Event flag = flags[0];
            int flagIndex = animation.Events.FindIndex(evt => ReferenceEquals(evt, flag));
            EventSemantic oldFlag = SnapshotEvents(source).Single(item => item.AnimationId == animationId && item.EventIndex == flagIndex);
            expectedRemovedEventFingerprints.Add(EventFingerprint(oldFlag));

            flag.StartTime = TrackingEnd;
            TAE.EventGroup group = referenceTurn.Group.GetClone();
            animation.EventGroups.Add(group);
            TAE.Event turn = new(
                referenceTurn.StartTime,
                referenceTurn.EndTime,
                referenceTurn.Type,
                referenceTurn.Unk04,
                referenceTurn.GetParameterBytes(reference.BigEndian).ToArray(),
                source.BigEndian)
            {
                Group = group
            };
            animation.Events.Insert(flagIndex, turn);

            EventSemantic[] current = SnapshotEvents(source);
            EventSemantic newTurn = current.Single(item => item.AnimationId == animationId && item.EventIndex == flagIndex);
            EventSemantic newFlag = current.Single(item => item.AnimationId == animationId && item.EventIndex == flagIndex + 1);
            expectedAddedEventFingerprints.Add(EventFingerprint(newTurn));
            expectedAddedEventFingerprints.Add(EventFingerprint(newFlag));
            GroupSemantic newGroup = SnapshotGroups(source).Single(item => item.AnimationId == animationId && item.GroupIndex == animation.EventGroups.Count - 1);
            expectedAddedGroupFingerprints.Add(GroupFingerprint(newGroup));

            edits.Add(new
            {
                AnimationId = animationId,
                Flag7 = new
                {
                    OldStart = BitConverter.Int32BitsToSingle(oldFlag.StartBits),
                    NewStart = flag.StartTime,
                    End = flag.EndTime,
                    ParameterHex = oldFlag.ParameterHex
                },
                Tracking = new
                {
                    turn.StartTime,
                    turn.EndTime,
                    TurnSpeed = Convert.ToSingle(referenceTurn.Parameters!["TurnSpeed"]),
                    IsLockOnCheck = Convert.ToBoolean(referenceTurn.Parameters!["IsLockOnCheck"]),
                    NewUnkArg = Convert.ToByte(referenceTurn.Parameters!["NewUnkArg"]),
                    ParameterHex = newTurn.ParameterHex,
                    NativeReference = "a464.tae"
                }
            });
        }

        EventSemantic[] expectedEvents = SnapshotEvents(source);
        GroupSemantic[] expectedGroups = SnapshotGroups(source);
        Dictionary<string, int> beforeEventSet = Multiset(beforeEvents.Select(EventFingerprint));
        Dictionary<string, int> afterEventSet = Multiset(expectedEvents.Select(EventFingerprint));
        string[] removedEvents = MultisetDifference(beforeEventSet, afterEventSet);
        string[] addedEvents = MultisetDifference(afterEventSet, beforeEventSet);
        if (!removedEvents.SequenceEqual(expectedRemovedEventFingerprints.Order(StringComparer.Ordinal), StringComparer.Ordinal))
            throw new InvalidDataException("Unexpected removed event semantics.");
        if (!addedEvents.SequenceEqual(expectedAddedEventFingerprints.Order(StringComparer.Ordinal), StringComparer.Ordinal))
            throw new InvalidDataException("Unexpected added event semantics.");

        Dictionary<string, int> beforeGroupSet = Multiset(beforeGroups.Select(GroupFingerprint));
        Dictionary<string, int> afterGroupSet = Multiset(expectedGroups.Select(GroupFingerprint));
        string[] removedGroups = MultisetDifference(beforeGroupSet, afterGroupSet);
        string[] addedGroups = MultisetDifference(afterGroupSet, beforeGroupSet);
        if (removedGroups.Length != 0 || !addedGroups.SequenceEqual(expectedAddedGroupFingerprints.Order(StringComparer.Ordinal), StringComparer.Ordinal))
            throw new InvalidDataException("Unexpected event-group delta.");

        Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
        source.Write(outputPath);
        TAE readback = TAE.Read(outputPath);
        ApplyTemplate(readback, template);
        ValidateIdentity(readback, 2446);

        string expectedSemantic = JsonSerializer.Serialize(new { Events = expectedEvents, Groups = expectedGroups });
        string readbackSemantic = JsonSerializer.Serialize(new { Events = SnapshotEvents(readback), Groups = SnapshotGroups(readback) });
        if (!string.Equals(expectedSemantic, readbackSemantic, StringComparison.Ordinal))
            throw new InvalidDataException("Readback TAE semantics differ from the in-memory tuned result.");

        foreach (long animationId in ReleaseAnimationIds)
        {
            TAE.Animation animation = readback.Animations.Single(item => item.ID == animationId);
            TAE.Event[] turns = animation.Events.Where(IsReferenceTurn).ToArray();
            TAE.Event[] flags = animation.Events.Where(evt => IsFlag7(evt) && Nearly(evt.StartTime, TrackingEnd)).ToArray();
            if (turns.Length != 1 || flags.Length != 1)
                throw new InvalidDataException($"Readback tracking contract failed for animation {animationId}.");
        }

        var report = new
        {
            Schema = "EldenNR.GlyphTaePatchTool.LockTracking.v1",
            Source = new { Path = sourcePath, Sha256 = Sha256File(sourcePath), Length = new FileInfo(sourcePath).Length },
            Reference = new { Path = referencePath, Sha256 = Sha256File(referencePath), Length = new FileInfo(referencePath).Length, Policy = "Native a464 lock-on turn window" },
            Template = new { Path = templatePath, Sha256 = Sha256File(templatePath) },
            Output = new { Path = outputPath, Sha256 = Sha256File(outputPath), Length = new FileInfo(outputPath).Length },
            Policy = new
            {
                Preserve = new[] { "TAE ID 2446", "EventBank 37", "ERR MagicLaunch/MagicFire action names", "all cast events", "all non-target event bytes and timing", "all existing event groups" },
                Change = new[] { "Open the existing flag-7 no-turn window from 0.43333334 to 0.9 seconds", "Add native SetTurnSpeed event 224 from 0.43333334 to 0.9 seconds", "TurnSpeed=60", "IsLockOnCheck=true" },
                Behavior = "Slowly follows a locked target only during the release window; no target means no forced turn."
            },
            Edits = edits,
            Delta = new
            {
                RemovedEventCount = removedEvents.Length,
                AddedEventCount = addedEvents.Length,
                RemovedGroupCount = removedGroups.Length,
                AddedGroupCount = addedGroups.Length,
                RemovedEvents = removedEvents,
                AddedEvents = addedEvents,
                AddedGroups = addedGroups
            },
            Readback = new
            {
                Parsed = true,
                ExactSemanticReadback = true,
                IdentityPreserved = true,
                EventBankPreserved = true,
                BothHandsVerified = true
            },
            StaticStatus = "STATIC_PASS"
        };
        Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"PatchGlyphTAE|TAE={readback.ID}|TurnSpeed={TrackingSpeed}|Window={TrackingStart}-{TrackingEnd}|OutputSHA256={report.Output.Sha256}|Report={reportPath}");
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
