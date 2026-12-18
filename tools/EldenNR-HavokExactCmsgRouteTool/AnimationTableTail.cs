using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Text.Json;

namespace EldenNR.HavokExactCmsgRouteTool;

internal sealed record AnimationTableTailPolicy(
    string Schema,
    string ExpectedRegistrySha256,
    string ExpectedTargetSha256,
    string SourceBasePath,
    string ExpectedSourceBaseSha256,
    string AcceptedPath,
    string ExpectedAcceptedSha256,
    int ExpectedBeforeCount,
    int ExpectedAfterCount,
    int ExpectedTailCount,
    List<string> OperationRefs,
    bool AllowNamedRelocation = false);

internal static partial class Program
{
    // This is an indexed string-table operation. Graphs supply the locked table
    // prefix/tail only; no source node, clip, reference, or index is transplanted.
    private static int AppendAnimationTail(string registryPath, string targetPath,
        string policyPath, string outputPath, string reportPath)
    {
        string registryFull = FullFile(registryPath, "Registry");
        string targetFull = FullFile(targetPath, "Target");
        string policyFull = FullFile(policyPath, "Policy");
        string outputFull = Path.GetFullPath(outputPath);
        string reportFull = Path.GetFullPath(reportPath);
        if (string.Equals(targetFull, outputFull, StringComparison.OrdinalIgnoreCase)
            || File.Exists(outputFull) || File.Exists(reportFull))
            throw new IOException("Output/report must be unused and output must differ from target.");
        AnimationTableTailPolicy policy = JsonSerializer.Deserialize<AnimationTableTailPolicy>(
            File.ReadAllText(policyFull), new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
            ?? throw new InvalidDataException("Empty animation-tail policy.");
        if (policy.Schema != "EldenNR.HavokAnimationTail.Policy.v1"
            || policy.OperationRefs is null || policy.OperationRefs.Count == 0
            || policy.ExpectedBeforeCount < 0 || policy.ExpectedTailCount <= 0
            || checked(policy.ExpectedBeforeCount + policy.ExpectedTailCount) != policy.ExpectedAfterCount)
            throw new InvalidDataException("Invalid animation-tail policy or operation coverage.");
        RequireHash(Sha256File(registryFull), policy.ExpectedRegistrySha256, "Registry");
        RequireHash(Sha256File(targetFull), policy.ExpectedTargetSha256, "Target");
        HavokTypeRegistry registry = HavokTypeRegistry.Load(registryFull);
        GraphView before = LoadGraph(registry, policy.SourceBasePath, "Source Base");
        GraphView accepted = LoadGraph(registry, policy.AcceptedPath, "Accepted");
        RequireHash(before.Sha256, policy.ExpectedSourceBaseSha256, "Source Base");
        RequireHash(accepted.Sha256, policy.ExpectedAcceptedSha256, "Accepted");
        string?[] prefix = before.Strings.m_animationNames.ToArray();
        string?[] donorNames = accepted.Strings.m_animationNames.ToArray();
        if (prefix.Length != policy.ExpectedBeforeCount || donorNames.Length != policy.ExpectedAfterCount
            || !donorNames.Take(prefix.Length).SequenceEqual(prefix, StringComparer.Ordinal))
            throw new InvalidDataException("Accepted animation table is not the exact locked Source Base prefix plus tail.");
        GraphView target = LoadGraph(registry, targetFull, "Target");
        string?[] namesBefore = target.Strings.m_animationNames.ToArray();
        if (namesBefore.Length < prefix.Length)
            throw new InvalidDataException("Target is shorter than the locked Source Base animation-table prefix.");
        int existingOwnedEnd = policy.AllowNamedRelocation ? prefix.Length : Math.Min(namesBefore.Length, donorNames.Length);
        for (int index = 0; index < existingOwnedEnd; index++)
            if (!string.Equals(namesBefore[index], donorNames[index], StringComparison.Ordinal))
                throw new InvalidDataException("ANIMATION_TABLE_SLOT_CONFLICT at " + index
                    + ": expected " + JsonSerializer.Serialize(donorNames[index])
                    + ", got " + JsonSerializer.Serialize(namesBefore[index]) + ".");
        string?[] tail = donorNames.Skip(prefix.Length).ToArray();
        if (tail.Any(value => value is null) || donorNames.Length > short.MaxValue)
            throw new InvalidDataException("Declared tail contains null or exceeds Int16 table capacity.");
        string?[] additions = donorNames.Skip(namesBefore.Length).ToArray();
        if (policy.AllowNamedRelocation)
        {
            // Named composition preserves every existing target index. Never
            // resolve an existing dangling index or select an ambiguous name.
            if (tail.Distinct(StringComparer.Ordinal).Count() != tail.Length
                || target.Objects.OfType<hkbClipGenerator>().Any(c => c.m_animationInternalId >= namesBefore.Length)
                || tail.Any(value => namesBefore.Count(n => string.Equals(n, value, StringComparison.Ordinal)) > 1))
                throw new InvalidDataException("Named animation-tail relocation requires unique names and valid existing clip indices.");
            additions = tail.Where(value => !namesBefore.Contains(value, StringComparer.Ordinal)).ToArray();
        }
        int appendCount = additions.Length;
        if (namesBefore.Length + appendCount > short.MaxValue)
            throw new InvalidDataException("Relocated animation tail exceeds Int16 table capacity.");
        string[] nonAnimationTables = new[] {
            Fingerprint(target.Strings.m_eventNames), Fingerprint(target.Strings.m_attributeNames),
            Fingerprint(target.Strings.m_variableNames), Fingerprint(target.Strings.m_characterPropertyNames) };
        Dictionary<string, int> sentinels = FingerprintMultiset(
            target.Objects.OfType<hkbClipGenerator>().Where(c => c.m_animationInternalId < 0),
            c => new { c.m_animationInternalId, Semantic = ClipSemanticSnapshot(target, c) });
        Dictionary<string, int> rawClipIds = FingerprintMultiset(
            target.Objects.OfType<hkbClipGenerator>(), c => new { c.m_name, c.m_animationName, c.m_animationInternalId });
        Dictionary<string, int> types = TypeCounts(target.Objects);
        Dictionary<string, int> states = FingerprintMultiset(target.Objects.OfType<hkbStateMachine>(), StateMachineSnapshot);
        target.Strings.m_animationNames.AddRange(additions);
        string?[] expectedNames = target.Strings.m_animationNames.ToArray();
        // Snapshot after the declared table change: resolved positive references
        // may now have values, but every physical clip field/reference is kept.
        Dictionary<string, int> clipsExpected = FingerprintMultiset(target.Objects.OfType<hkbClipGenerator>(),
            c => new { c.m_animationInternalId, Semantic = ClipSemanticSnapshot(target, c) });
        Dictionary<string, int> cmsgExpected = FingerprintMultiset(target.Objects.OfType<CustomManualSelectorGenerator>(),
            node => CmsgSemanticSnapshot(target, node));
        Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
        Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
        string tempOutput = outputFull + ".tmp-" + Guid.NewGuid().ToString("N");
        try
        {
            GraphView readback;
            if (appendCount != 0)
            {
                using (FileStream stream = File.Create(tempOutput)) new HavokBinarySerializer(registry).Write(target.Root, stream);
                readback = LoadGraph(registry, tempOutput, "Readback");
            }
            else readback = target;
            string[] tablesAfter = new[] {
                Fingerprint(readback.Strings.m_eventNames), Fingerprint(readback.Strings.m_attributeNames),
                Fingerprint(readback.Strings.m_variableNames), Fingerprint(readback.Strings.m_characterPropertyNames) };
            if (!SameStrings(expectedNames, readback.Strings.m_animationNames)
                || !readback.Strings.m_animationNames.Take(namesBefore.Length).SequenceEqual(namesBefore, StringComparer.Ordinal)
                || !nonAnimationTables.SequenceEqual(tablesAfter, StringComparer.Ordinal)
                || !SameDictionary(types, TypeCounts(readback.Objects))
                || !SameDictionary(states, FingerprintMultiset(readback.Objects.OfType<hkbStateMachine>(), StateMachineSnapshot))
                || !SameDictionary(rawClipIds, FingerprintMultiset(readback.Objects.OfType<hkbClipGenerator>(),
                    c => new { c.m_name, c.m_animationName, c.m_animationInternalId }))
                || !SameDictionary(clipsExpected, FingerprintMultiset(readback.Objects.OfType<hkbClipGenerator>(),
                    c => new { c.m_animationInternalId, Semantic = ClipSemanticSnapshot(readback, c) }))
                || !SameDictionary(cmsgExpected, FingerprintMultiset(readback.Objects.OfType<CustomManualSelectorGenerator>(),
                    n => CmsgSemanticSnapshot(readback, n)))
                || !SameDictionary(sentinels, FingerprintMultiset(readback.Objects.OfType<hkbClipGenerator>().Where(c => c.m_animationInternalId < 0),
                    c => new { c.m_animationInternalId, Semantic = ClipSemanticSnapshot(readback, c) })))
                throw new InvalidDataException("Animation-tail serialization changed undeclared graph semantics or failed exact table/index readback.");
            RequireHash(Sha256File(targetFull), policy.ExpectedTargetSha256, "Target after operation");
            RequireHash(Sha256File(before.Path), policy.ExpectedSourceBaseSha256, "Source Base after operation");
            RequireHash(Sha256File(accepted.Path), policy.ExpectedAcceptedSha256, "Accepted after operation");
            string resultPath = appendCount == 0 ? targetFull : outputFull;
            string resultHash = readback.Sha256;
            var report = new {
                Schema = "EldenNR.HavokAnimationTail.Report.v1", Status = appendCount == 0 ? "ALREADY_PRESENT" : "APPLIED",
                Registry = new { Path = registryFull, Sha256 = policy.ExpectedRegistrySha256 },
                SourceBase = new { before.Path, before.Sha256 }, Accepted = new { accepted.Path, accepted.Sha256 },
                Target = new { Path = targetFull, Sha256 = policy.ExpectedTargetSha256, AnimationNames = namesBefore.Length },
                Output = new { Path = resultPath, Sha256 = resultHash, AnimationNames = readback.Strings.m_animationNames.Count },
                policy.OperationRefs, policy.AllowNamedRelocation, DeclaredStartIndex = prefix.Length, DeclaredTailCount = tail.Length,
                DeclaredTailFingerprint = Fingerprint(tail), AppendedCount = appendCount,
                ReusedCount = tail.Length - appendCount, Writes = appendCount == 0 ? 0 : 1,
                NegativeSentinelClips = sentinels.Values.Sum(),
                Verification = new { InputsUnchanged = true, SourceBasePrefixExact = true, AcceptedTailExact = true,
                    ExistingTargetPrefixAndSuffixPreserved = true, AllClipRawAnimationIndicesPreserved = true,
                    AllClipSemanticsPreservedExceptDeclaredTableResolution = true, CmsgRoutesPreserved = true,
                    NegativeSentinelMultisetPreserved = true, NonAnimationTablesPreserved = true,
                    StateMachinesPreserved = true, ObjectTypeCountsPreserved = true, ReadbackParsed = true },
                StaticStatus = "STATIC_PASS"
            };
            if (appendCount != 0) File.Move(tempOutput, outputFull);
            File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
            Console.WriteLine("HavokAnimationTail|Appended=" + appendCount + "|Reused=" + (tail.Length - appendCount) + "|Report=" + reportFull);
            return 0;
        }
        finally { if (File.Exists(tempOutput)) File.Delete(tempOutput); }
    }
}
