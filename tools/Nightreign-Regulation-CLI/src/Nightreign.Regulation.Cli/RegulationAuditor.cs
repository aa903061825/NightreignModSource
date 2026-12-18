using Andre.Formats;
using SoulsFormats;

namespace Nightreign.Regulation.Cli;

internal static class RegulationAuditor
{
    public static RegulationAuditResult Compare(RegulationDocument before, RegulationDocument after, string? schemaDir, string? paramNameFilter = null)
    {
        ContainerInfo beforeContainer = before.GetContainerInfo();
        ContainerInfo afterContainer = after.GetContainerInfo();
        bool containerMetadataIdentical = ContainerMetadataEqual(before, after);
        List<MemberDifference> memberDifferences = [];
        List<ParamDifference> paramDifferences = [];
        List<string> errors = [];
        int unchanged = 0;
        int count = Math.Max(before.Binder.Files.Count, after.Binder.Files.Count);
        SchemaCatalog? schemas = schemaDir is null ? null : SchemaCatalog.Load(schemaDir);

        void CompareMember(int index, BinderFile? left, BinderFile? right)
        {
            string? leftHash = left is null ? null : Hashing.BytesSha256(left.Bytes.Span);
            string? rightHash = right is null ? null : Hashing.BytesSha256(right.Bytes.Span);
            bool metadataChanged = !MemberMetadataEqual(left, right);
            bool contentChanged = !string.Equals(leftHash, rightHash, StringComparison.Ordinal);

            if (!metadataChanged && !contentChanged)
            {
                unchanged++;
                return;
            }

            memberDifferences.Add(new MemberDifference
            {
                Index = index,
                BeforeId = left?.ID,
                AfterId = right?.ID,
                BeforeName = left?.Name,
                AfterName = right?.Name,
                BeforeFlags = left is null ? null : $"0x{(byte)left.Flags:X2} ({left.Flags})",
                AfterFlags = right is null ? null : $"0x{(byte)right.Flags:X2} ({right.Flags})",
                BeforeCompressionType = left?.CompressionType.ToString(),
                AfterCompressionType = right?.CompressionType.ToString(),
                BeforeSha256 = leftHash,
                AfterSha256 = rightHash,
                MetadataChanged = metadataChanged,
                ContentChanged = contentChanged
            });

            bool bothParams = left is not null && right is not null &&
                (left.Name ?? string.Empty).EndsWith(".param", StringComparison.OrdinalIgnoreCase) &&
                (right.Name ?? string.Empty).EndsWith(".param", StringComparison.OrdinalIgnoreCase);
            if (!bothParams || !contentChanged || schemas is null)
                return;

            try
            {
                paramDifferences.Add(CompareParam(index, left!, right!, before.Binder.Version, after.Binder.Version, schemas));
            }
            catch (Exception ex)
            {
                errors.Add($"PARAM audit member[{index}] {left!.Name}: {ex.GetType().Name}: {ex.Message}");
            }
        }

        if (paramNameFilter is null)
        {
            for (int i = 0; i < count; i++)
            {
                BinderFile? left = i < before.Binder.Files.Count ? before.Binder.Files[i] : null;
                BinderFile? right = i < after.Binder.Files.Count ? after.Binder.Files[i] : null;
                CompareMember(i, left, right);
            }
        }
        else
        {
            BinderFile left = before.GetParamMember(paramNameFilter);
            BinderFile right = after.GetParamMember(paramNameFilter);
            int leftIndex = before.IndexOf(left);
            int rightIndex = after.IndexOf(right);
            if (leftIndex != rightIndex)
                errors.Add($"Selected PARAM '{paramNameFilter}' moved from member index {leftIndex} to {rightIndex}.");
            CompareMember(rightIndex, left, right);
        }

        return new RegulationAuditResult
        {
            Tool = VersionInfo.Current,
            Command = paramNameFilter is null ? "audit" : $"audit --param {paramNameFilter}",
            BeforePath = before.PathValue,
            AfterPath = after.PathValue,
            BeforeSha256 = before.FileSha256,
            AfterSha256 = after.FileSha256,
            FileByteIdentical = before.RawBytes.AsSpan().SequenceEqual(after.RawBytes),
            DecryptedPayloadByteIdentical = before.DecryptedBytes.AsSpan().SequenceEqual(after.DecryptedBytes),
            BeforeDecryptedPayloadSha256 = Hashing.BytesSha256(before.DecryptedBytes),
            AfterDecryptedPayloadSha256 = Hashing.BytesSha256(after.DecryptedBytes),
            UncompressedBinderByteIdentical = before.UncompressedBinderBytes.AsSpan().SequenceEqual(after.UncompressedBinderBytes),
            BeforeUncompressedBinderSha256 = Hashing.BytesSha256(before.UncompressedBinderBytes),
            AfterUncompressedBinderSha256 = Hashing.BytesSha256(after.UncompressedBinderBytes),
            EncryptedFileByteDifference = SummarizeBytes(before.RawBytes, after.RawBytes),
            DecryptedPayloadByteDifference = SummarizeBytes(before.DecryptedBytes, after.DecryptedBytes),
            UncompressedBinderByteDifference = SummarizeBytes(before.UncompressedBinderBytes, after.UncompressedBinderBytes),
            ContainerMetadataIdentical = containerMetadataIdentical,
            BeforeMemberCount = beforeContainer.MemberCount,
            AfterMemberCount = afterContainer.MemberCount,
            BeforeMemberIdInversions = beforeContainer.MemberIdInversions.Count,
            AfterMemberIdInversions = afterContainer.MemberIdInversions.Count,
            UnchangedMemberCount = unchanged,
            MemberDifferences = memberDifferences,
            ParamDifferences = paramDifferences,
            AuditErrors = errors
        };
    }

    public static List<string> RequireNoOp(RegulationAuditResult audit)
    {
        List<string> failures = [];
        if (!audit.ContainerMetadataIdentical)
            failures.Add("container metadata changed");
        if (audit.BeforeMemberCount != audit.AfterMemberCount)
            failures.Add("member count changed");
        if (audit.MemberDifferences.Count != 0)
            failures.Add($"{audit.MemberDifferences.Count} member(s) changed during no-op");
        if (audit.BeforeMemberIdInversions != audit.AfterMemberIdInversions)
            failures.Add("member ID inversion count changed");
        failures.AddRange(audit.AuditErrors);
        return failures;
    }

    public static List<string> RequireOnlyExpectedMembersChanged(RegulationAuditResult audit, HashSet<string> expectedMemberNames)
    {
        List<string> failures = [];
        if (!audit.ContainerMetadataIdentical)
            failures.Add("container metadata changed");
        if (audit.BeforeMemberCount != audit.AfterMemberCount)
            failures.Add("member count changed");
        if (audit.BeforeMemberIdInversions != audit.AfterMemberIdInversions)
            failures.Add("member ID inversion count changed");
        if (audit.MemberDifferences.Any(difference => difference.MetadataChanged))
            failures.Add("one or more member metadata records changed");

        HashSet<string> actual = audit.MemberDifferences
            .Where(difference => difference.ContentChanged)
            .Select(difference => difference.AfterName ?? difference.BeforeName ?? string.Empty)
            .ToHashSet(StringComparer.OrdinalIgnoreCase);
        string[] missing = expectedMemberNames.Where(name => !actual.Contains(name)).ToArray();
        string[] unexpected = actual.Where(name => !expectedMemberNames.Contains(name)).ToArray();
        if (missing.Length != 0)
            failures.Add($"expected changed member(s) did not change: {string.Join(", ", missing)}");
        if (unexpected.Length != 0)
            failures.Add($"unexpected changed member(s): {string.Join(", ", unexpected)}");
        failures.AddRange(audit.AuditErrors);
        return failures;
    }

    private static bool ContainerMetadataEqual(RegulationDocument before, RegulationDocument after)
        => before.Binder.Version == after.Binder.Version &&
           before.Binder.Compression == after.Binder.Compression &&
           before.Binder.Format == after.Binder.Format &&
           before.Binder.BigEndian == after.Binder.BigEndian &&
           before.Binder.BitBigEndian == after.Binder.BitBigEndian &&
           before.Binder.Unicode == after.Binder.Unicode &&
           before.Binder.Extended == after.Binder.Extended &&
           before.Binder.Unk04 == after.Binder.Unk04 &&
           before.Binder.Unk05 == after.Binder.Unk05;

    private static bool MemberMetadataEqual(BinderFile? before, BinderFile? after)
        => before is not null && after is not null &&
           before.ID == after.ID &&
           string.Equals(before.Name, after.Name, StringComparison.Ordinal) &&
           before.Flags == after.Flags &&
           before.CompressionType == after.CompressionType;

    private static ParamDifference CompareParam(
        int memberIndex,
        BinderFile beforeMember,
        BinderFile afterMember,
        string beforeVersionText,
        string afterVersionText,
        SchemaCatalog schemas)
    {
        if (!ulong.TryParse(beforeVersionText, out ulong beforeVersion) || !ulong.TryParse(afterVersionText, out ulong afterVersion))
            throw new ValidationException("Binder version is not an unsigned integer.");

        string beforeParamName = RegulationDocument.MemberBaseName(beforeMember.Name ?? string.Empty);
        string afterParamName = RegulationDocument.MemberBaseName(afterMember.Name ?? string.Empty);
        Param before = ParamReadCompatibility.Read(beforeMember.Bytes, schemas, beforeVersion, beforeParamName);
        Param after = ParamReadCompatibility.Read(afterMember.Bytes, schemas, afterVersion, afterParamName);
        if (!string.Equals(before.ParamType, after.ParamType, StringComparison.Ordinal))
            throw new ValidationException($"ParamType changed from {before.ParamType} to {after.ParamType}.");
        if (before.AppliedParamdef is null)
            before.ApplyParamdef(schemas.Get(before.ParamType), beforeVersion, beforeParamName);
        if (after.AppliedParamdef is null)
            after.ApplyParamdef(schemas.Get(after.ParamType), afterVersion, afterParamName);

        List<RowDifference> rowDifferences = [];
        int[] ids = before.Rows.Select(row => row.ID)
            .Union(after.Rows.Select(row => row.ID))
            .OrderBy(id => id)
            .ToArray();
        foreach (int id in ids)
        {
            List<Param.Row> beforeGroup = before.Rows.Where(row => row.ID == id).ToList();
            List<Param.Row> afterGroup = after.Rows.Where(row => row.ID == id).ToList();
            List<(int Before, int After)> unchanged = FindUnchangedRowMatches(beforeGroup, afterGroup);
            HashSet<int> matchedBefore = unchanged.Select(match => match.Before).ToHashSet();
            HashSet<int> matchedAfter = unchanged.Select(match => match.After).ToHashSet();
            List<int> unmatchedBefore = Enumerable.Range(0, beforeGroup.Count).Where(index => !matchedBefore.Contains(index)).ToList();
            List<int> unmatchedAfter = Enumerable.Range(0, afterGroup.Count).Where(index => !matchedAfter.Contains(index)).ToList();

            int modifiedCount = Math.Min(unmatchedBefore.Count, unmatchedAfter.Count);
            for (int index = 0; index < modifiedCount; index++)
            {
                int beforeOccurrence = unmatchedBefore[index];
                int afterOccurrence = unmatchedAfter[index];
                rowDifferences.Add(CreateRowDifference(
                    id, beforeGroup[beforeOccurrence], afterGroup[afterOccurrence],
                    beforeOccurrence, afterOccurrence, "modified"));
            }
            foreach (int beforeOccurrence in unmatchedBefore.Skip(modifiedCount))
            {
                rowDifferences.Add(CreateRowDifference(
                    id, beforeGroup[beforeOccurrence], null,
                    beforeOccurrence, null, "removed"));
            }
            foreach (int afterOccurrence in unmatchedAfter.Skip(modifiedCount))
            {
                rowDifferences.Add(CreateRowDifference(
                    id, null, afterGroup[afterOccurrence],
                    null, afterOccurrence, "added"));
            }
        }

        rowDifferences = rowDifferences
            .OrderBy(row => row.RowId)
            .ThenBy(row => row.BeforeOccurrence ?? row.AfterOccurrence ?? row.Occurrence)
            .ThenBy(row => row.Change, StringComparer.Ordinal)
            .ToList();

        return new ParamDifference
        {
            MemberIndex = memberIndex,
            MemberName = afterMember.Name ?? beforeMember.Name ?? string.Empty,
            ParamType = after.ParamType,
            Rows = rowDifferences
        };
    }

    private static List<(int Before, int After)> FindUnchangedRowMatches(
        IReadOnlyList<Param.Row> before,
        IReadOnlyList<Param.Row> after)
    {
        int[,] lengths = new int[before.Count + 1, after.Count + 1];
        for (int left = before.Count - 1; left >= 0; left--)
        {
            for (int right = after.Count - 1; right >= 0; right--)
            {
                lengths[left, right] = RowsEqual(before[left], after[right])
                    ? 1 + lengths[left + 1, right + 1]
                    : Math.Max(lengths[left + 1, right], lengths[left, right + 1]);
            }
        }

        List<(int Before, int After)> matches = [];
        int beforeIndex = 0;
        int afterIndex = 0;
        while (beforeIndex < before.Count && afterIndex < after.Count)
        {
            if (RowsEqual(before[beforeIndex], after[afterIndex]))
            {
                matches.Add((beforeIndex, afterIndex));
                beforeIndex++;
                afterIndex++;
            }
            else if (lengths[beforeIndex + 1, afterIndex] >= lengths[beforeIndex, afterIndex + 1])
            {
                beforeIndex++;
            }
            else
            {
                afterIndex++;
            }
        }
        return matches;
    }

    private static bool RowsEqual(Param.Row before, Param.Row after)
        => before.DataEquals(after) && string.Equals(before.Name, after.Name, StringComparison.Ordinal);

    private static RowDifference CreateRowDifference(
        int id,
        Param.Row? before,
        Param.Row? after,
        int? beforeOccurrence,
        int? afterOccurrence,
        string change)
    {
        List<FieldDifference> fields = [];
        IReadOnlyList<Param.Column> columns = (before?.Columns ?? after!.Columns).ToList();
        foreach (Param.Column column in columns)
        {
            object? beforeValue = before is null ? null : NormalizeValue(column.GetValue(before));
            object? afterValue = after is null ? null : NormalizeValue(column.GetValue(after));
            if (before is not null && after is not null && ValuesEqual(beforeValue, afterValue))
                continue;
            fields.Add(new FieldDifference
            {
                Field = column.Def.InternalName,
                Before = beforeValue,
                After = afterValue
            });
        }

        return new RowDifference
        {
            RowId = id,
            Occurrence = beforeOccurrence ?? afterOccurrence ?? 0,
            BeforeOccurrence = beforeOccurrence,
            AfterOccurrence = afterOccurrence,
            Change = change,
            BeforeName = before?.Name,
            AfterName = after?.Name,
            Fields = fields
        };
    }

    private static object NormalizeValue(object value)
    {
        if (value is not byte[] bytes)
            return value;
        return new
        {
            length = bytes.Length,
            sha256 = Hashing.BytesSha256(bytes),
            hex = bytes.Length <= 32 ? Convert.ToHexString(bytes).ToLowerInvariant() : null
        };
    }

    private static bool ValuesEqual(object? left, object? right)
    {
        if (ReferenceEquals(left, right))
            return true;
        if (left is null || right is null)
            return false;
        return System.Text.Json.JsonSerializer.Serialize(left, JsonOutput.Options) ==
               System.Text.Json.JsonSerializer.Serialize(right, JsonOutput.Options);
    }

    private static ByteDifferenceSummary SummarizeBytes(ReadOnlySpan<byte> before, ReadOnlySpan<byte> after)
    {
        int common = Math.Min(before.Length, after.Length);
        int differing = 0;
        int? first = null;
        for (int i = 0; i < common; i++)
        {
            if (before[i] == after[i])
                continue;
            first ??= i;
            differing++;
        }
        if (first is null && before.Length != after.Length)
            first = common;
        return new ByteDifferenceSummary
        {
            BeforeLength = before.Length,
            AfterLength = after.Length,
            LengthDelta = after.Length - before.Length,
            FirstDifferingOffset = first,
            DifferingBytePositionsInCommonLength = differing
        };
    }
}
