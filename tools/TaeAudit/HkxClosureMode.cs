using SoulsFormats;
using System.Globalization;
using System.Security.Cryptography;
using System.Text.Json;

internal static class HkxClosureMode
{
    public static int Run(string[] args)
    {
        if (args.Length != 5)
        {
            Console.Error.WriteLine("TaeAudit --hkx-closure-json requires <selection.json>, <source-memberlist.json>, <official-memberlist.json>, and <out.json>.");
            return 2;
        }

        string selectionPath = Path.GetFullPath(args[1]);
        string sourceMemberListPath = Path.GetFullPath(args[2]);
        string officialMemberListPath = Path.GetFullPath(args[3]);
        string outputPath = Path.GetFullPath(args[4]);

        using JsonDocument selectionDocument = JsonDocument.Parse(File.ReadAllText(selectionPath));
        using JsonDocument sourceMemberListDocument = JsonDocument.Parse(File.ReadAllText(sourceMemberListPath));
        using JsonDocument officialMemberListDocument = JsonDocument.Parse(File.ReadAllText(officialMemberListPath));

        HashSet<string> sourceMemberNames = ReadMemberNames(sourceMemberListDocument.RootElement, sourceMemberListPath);
        HashSet<string> officialMemberNames = ReadMemberNames(officialMemberListDocument.RootElement, officialMemberListPath);
        string[] officialMembersMissingFromSource = officialMemberNames
            .Where(name => !sourceMemberNames.Contains(name))
            .Order(StringComparer.OrdinalIgnoreCase)
            .ToArray();
        if (officialMembersMissingFromSource.Length != 0)
        {
            throw new InvalidDataException(
                $"The source member list is missing {officialMembersMissingFromSource.Length} official members; " +
                "it cannot be used as the authoritative superset.");
        }

        var dependencyOccurrences = new List<object>();
        var externalOrMainBinder = new List<object>();
        var missingSelectedOrLocalTargets = new List<object>();
        var selfImportCycles = new List<object>();
        var memberSummaries = new List<object>();
        var allDependencies = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var officialDependencies = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var sourceOnlyDependencies = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        int selectedPairCount = 0;
        int traversedAnimationRows = 0;

        foreach (JsonElement memberConfig in selectionDocument.RootElement.GetProperty("Members").EnumerateArray())
        {
            string memberName = memberConfig.GetProperty("Member").GetString()
                ?? throw new InvalidDataException("Selection member name cannot be null.");
            string taePath = Path.GetFullPath(memberConfig.GetProperty("MergedTae").GetString()
                ?? throw new InvalidDataException($"MergedTae cannot be null for {memberName}."));
            byte[] taeBytes = File.ReadAllBytes(taePath);
            string taeSha256 = Convert.ToHexString(SHA256.HashData(taeBytes));
            if (memberConfig.TryGetProperty("MergedTaeSha256", out JsonElement expectedHashElement)
                && expectedHashElement.ValueKind == JsonValueKind.String)
            {
                string expectedHash = expectedHashElement.GetString() ?? string.Empty;
                if (!taeSha256.Equals(expectedHash, StringComparison.OrdinalIgnoreCase))
                {
                    throw new InvalidDataException(
                        $"Merged TAE hash mismatch for {memberName}: expected {expectedHash}, got {taeSha256}.");
                }
            }

            TAE tae = TAE.Read(taeBytes);
            Dictionary<long, TAE.Animation[]> animationsById = tae.Animations
                .GroupBy(animation => Convert.ToInt64(animation.ID, CultureInfo.InvariantCulture))
                .ToDictionary(group => group.Key, group => group.ToArray());
            long[] selectedIds = memberConfig.GetProperty("AnimationIds")
                .EnumerateArray()
                .Select(item => item.GetInt64())
                .ToArray();
            selectedPairCount += selectedIds.Length;
            HashSet<long> selectedIdSet = selectedIds.ToHashSet();
            var queue = new Queue<long>(selectedIds);
            var visited = new HashSet<long>();
            var memberDependencies = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            int memberTraversedRows = 0;
            int memberExternalRows = 0;
            int memberMissingTargets = 0;
            int memberCycles = 0;

            void AddDependency(
                long animationId,
                string candidate,
                string via,
                string miniType,
                bool? importsHkx,
                long? sourceAnimationId)
            {
                bool official = officialMemberNames.Contains(candidate);
                allDependencies.Add(candidate);
                memberDependencies.Add(candidate);
                if (official) officialDependencies.Add(candidate);
                else sourceOnlyDependencies.Add(candidate);
                dependencyOccurrences.Add(new
                {
                    Member = memberName,
                    AnimationId = animationId,
                    Selected = selectedIdSet.Contains(animationId),
                    Candidate = candidate,
                    Source = "SOTE-DLC01",
                    Official = official,
                    SourceOnly = !official,
                    Via = via,
                    MiniType = miniType,
                    ImportsHKX = importsHkx,
                    ImportHKXSourceAnimID = sourceAnimationId
                });
            }

            while (queue.Count != 0)
            {
                long animationId = queue.Dequeue();
                if (!visited.Add(animationId)) continue;
                if (!animationsById.TryGetValue(animationId, out TAE.Animation[]? animations))
                {
                    memberMissingTargets++;
                    missingSelectedOrLocalTargets.Add(new
                    {
                        Member = memberName,
                        AnimationId = animationId,
                        Selected = selectedIdSet.Contains(animationId),
                        Tae = taePath,
                        TaeSha256 = taeSha256
                    });
                    continue;
                }

                foreach (TAE.Animation animation in animations)
                {
                    traversedAnimationRows++;
                    memberTraversedRows++;
                    switch (animation.MiniHeader)
                    {
                        case TAE.Animation.AnimMiniHeader.ImportOtherAnim import:
                        {
                            long targetAnimationId = Convert.ToInt64(import.ImportFromAnimID, CultureInfo.InvariantCulture);
                            if (targetAnimationId == animationId)
                            {
                                memberCycles++;
                                selfImportCycles.Add(new
                                {
                                    Member = memberName,
                                    AnimationId = animationId,
                                    TargetAnimationId = targetAnimationId,
                                    Tae = taePath,
                                    TaeSha256 = taeSha256
                                });
                                break;
                            }

                            if (animationsById.ContainsKey(targetAnimationId))
                            {
                                queue.Enqueue(targetAnimationId);
                                break;
                            }

                            string? candidate = FullAnimationIdToHkxName(targetAnimationId);
                            if (candidate is not null && sourceMemberNames.Contains(candidate))
                            {
                                AddDependency(
                                    animationId,
                                    candidate,
                                    "ImportOtherAnimFullId",
                                    "ImportOtherAnim",
                                    null,
                                    targetAnimationId);
                            }
                            else
                            {
                                memberExternalRows++;
                                externalOrMainBinder.Add(new
                                {
                                    Member = memberName,
                                    AnimationId = animationId,
                                    Selected = selectedIdSet.Contains(animationId),
                                    MiniType = "ImportOtherAnim",
                                    animation.AnimFileName,
                                    ImportsHKX = (bool?)null,
                                    ImportHKXSourceAnimID = (long?)targetAnimationId,
                                    Candidates = candidate is null ? Array.Empty<string>() : new[] { candidate },
                                    Reason = "ImportOtherAnim target is not local and no exact SOTE DLC01 member matched."
                                });
                            }
                            break;
                        }
                        case TAE.Animation.AnimMiniHeader.Standard standard:
                        {
                            var candidates = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
                            string? fileNameCandidate = NormalizeHkxName(animation.AnimFileName);
                            if (fileNameCandidate is not null) candidates[fileNameCandidate] = "AnimFileName";

                            long sourceAnimationId = Convert.ToInt64(
                                standard.ImportHKXSourceAnimID,
                                CultureInfo.InvariantCulture);
                            if (standard.ImportsHKX && sourceAnimationId >= 0)
                            {
                                string? sourceIdCandidate = FullAnimationIdToHkxName(sourceAnimationId);
                                if (sourceIdCandidate is not null && !candidates.ContainsKey(sourceIdCandidate))
                                    candidates[sourceIdCandidate] = "ImportHKXSourceAnimID";
                            }

                            bool matched = false;
                            foreach (KeyValuePair<string, string> candidate in candidates)
                            {
                                if (!sourceMemberNames.Contains(candidate.Key)) continue;
                                matched = true;
                                AddDependency(
                                    animationId,
                                    candidate.Key,
                                    candidate.Value,
                                    "Standard",
                                    standard.ImportsHKX,
                                    sourceAnimationId >= 0 ? sourceAnimationId : null);
                            }

                            if (!matched)
                            {
                                memberExternalRows++;
                                externalOrMainBinder.Add(new
                                {
                                    Member = memberName,
                                    AnimationId = animationId,
                                    Selected = selectedIdSet.Contains(animationId),
                                    MiniType = "Standard",
                                    animation.AnimFileName,
                                    ImportsHKX = (bool?)standard.ImportsHKX,
                                    ImportHKXSourceAnimID = sourceAnimationId >= 0 ? (long?)sourceAnimationId : null,
                                    Candidates = candidates.Keys.Order(StringComparer.OrdinalIgnoreCase).ToArray(),
                                    Reason = "No exact SOTE DLC01 member matched; animation remains native, main-binder, or externally owned."
                                });
                            }
                            break;
                        }
                        default:
                        {
                            memberExternalRows++;
                            externalOrMainBinder.Add(new
                            {
                                Member = memberName,
                                AnimationId = animationId,
                                Selected = selectedIdSet.Contains(animationId),
                                MiniType = animation.MiniHeader?.Type.ToString() ?? "None",
                                animation.AnimFileName,
                                ImportsHKX = (bool?)null,
                                ImportHKXSourceAnimID = (long?)null,
                                Candidates = Array.Empty<string>(),
                                Reason = "Animation mini-header does not directly identify a DLC01 HKX dependency."
                            });
                            break;
                        }
                    }
                }
            }

            memberSummaries.Add(new
            {
                Member = memberName,
                Tae = taePath,
                TaeSha256 = taeSha256,
                SelectedAnimations = selectedIds.Length,
                TraversedAnimationRows = memberTraversedRows,
                UniqueDlc01Dependencies = memberDependencies.Count,
                ExternalOrMainBinderRows = memberExternalRows,
                MissingSelectedOrLocalTargets = memberMissingTargets,
                SelfImportCycles = memberCycles,
                Dependencies = memberDependencies.Order(StringComparer.OrdinalIgnoreCase).ToArray()
            });
        }

        string status = missingSelectedOrLocalTargets.Count == 0 && selfImportCycles.Count == 0
            ? "PASS"
            : "REVIEW";
        var counts = new
        {
            SelectedPairs = selectedPairCount,
            TraversedAnimationRows = traversedAnimationRows,
            DependencyOccurrences = dependencyOccurrences.Count,
            UniqueDlc01Dependencies = allDependencies.Count,
            OfficialDependencies = officialDependencies.Count,
            SourceOnlyDependencies = sourceOnlyDependencies.Count,
            ExternalOrMainBinderRows = externalOrMainBinder.Count,
            MissingSelectedOrLocalTargets = missingSelectedOrLocalTargets.Count,
            SelfImportCycles = selfImportCycles.Count
        };
        var report = new
        {
            Schema = "EldenNR.TaeAudit.HkxClosure.v1",
            GeneratedAt = DateTimeOffset.Now,
            Status = status,
            Policy = "Start from every selected final animation, recursively follow local ImportOtherAnim references, normalize HKT/KHT names and full animation IDs, and retain only exact members present in the authoritative source DLC01 binder. Official members remain inherited from the exact official subset.",
            Inputs = new
            {
                Selection = new { Path = selectionPath, Sha256 = Sha256File(selectionPath) },
                SourceMemberList = new
                {
                    Path = sourceMemberListPath,
                    Sha256 = Sha256File(sourceMemberListPath),
                    Members = sourceMemberNames.Count
                },
                OfficialMemberList = new
                {
                    Path = officialMemberListPath,
                    Sha256 = Sha256File(officialMemberListPath),
                    Members = officialMemberNames.Count
                }
            },
            Counts = counts,
            SourceOnlyRequiredMembers = sourceOnlyDependencies.Order(StringComparer.OrdinalIgnoreCase).ToArray(),
            OfficialRequiredMembers = officialDependencies.Order(StringComparer.OrdinalIgnoreCase).ToArray(),
            AllRequiredMembers = allDependencies.Order(StringComparer.OrdinalIgnoreCase).ToArray(),
            DependencyOccurrences = dependencyOccurrences,
            ExternalOrMainBinder = externalOrMainBinder,
            MissingSelectedOrLocalTargets = missingSelectedOrLocalTargets,
            SelfImportCycles = selfImportCycles,
            Members = memberSummaries
        };

        Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
        File.WriteAllText(outputPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine(
            $"TaeAuditHkxClosure|Status={status}|Selected={selectedPairCount}|Dependencies={allDependencies.Count}|" +
            $"SourceOnly={sourceOnlyDependencies.Count}|External={externalOrMainBinder.Count}|" +
            $"Missing={missingSelectedOrLocalTargets.Count}|Cycles={selfImportCycles.Count}|Report={outputPath}");
        return status == "PASS" ? 0 : 4;
    }

    private static HashSet<string> ReadMemberNames(JsonElement root, string path)
    {
        if (!root.TryGetProperty("Members", out JsonElement members) || members.ValueKind != JsonValueKind.Array)
            throw new InvalidDataException($"Binder member-list report has no Members array: {path}");
        return members.EnumerateArray()
            .Select(member => member.GetProperty("Name").GetString() ?? string.Empty)
            .Where(name => name.Length != 0)
            .ToHashSet(StringComparer.OrdinalIgnoreCase);
    }

    private static string? NormalizeHkxName(string? value)
    {
        if (string.IsNullOrWhiteSpace(value)) return null;
        string shortName = Path.GetFileName(
            value.Replace('\\', Path.DirectorySeparatorChar).Replace('/', Path.DirectorySeparatorChar));
        string extension = Path.GetExtension(shortName);
        if (!extension.Equals(".hkt", StringComparison.OrdinalIgnoreCase)
            && !extension.Equals(".kht", StringComparison.OrdinalIgnoreCase)
            && !extension.Equals(".hkx", StringComparison.OrdinalIgnoreCase))
            return null;
        return Path.GetFileNameWithoutExtension(shortName) + ".hkx";
    }

    private static string? FullAnimationIdToHkxName(long value)
    {
        if (value < 0) return null;
        long owner = value / 1_000_000L;
        long animation = value % 1_000_000L;
        return $"a{owner:D3}_{animation:D6}.hkx";
    }

    private static string Sha256File(string path) =>
        Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path)));
}
