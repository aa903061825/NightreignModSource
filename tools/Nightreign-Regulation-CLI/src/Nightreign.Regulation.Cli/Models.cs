namespace Nightreign.Regulation.Cli;

public sealed class ToolInfo
{
    public required string Name { get; init; }
    public required string Version { get; init; }
    public required string AssemblyVersion { get; init; }
    public required string SmithboxRepository { get; init; }
    public required string SmithboxTag { get; init; }
    public required string SmithboxCommit { get; init; }
    public required string SmithboxLicense { get; init; }
    public required string ZstdNetVersion { get; init; }
    public required string ZstdCompatibilityBasis { get; init; }
}

public sealed class RegulationInspection
{
    public required ToolInfo Tool { get; init; }
    public required string Command { get; init; }
    public required string InputPath { get; init; }
    public required string FileSha256 { get; init; }
    public required long FileLength { get; init; }
    public required bool Encrypted { get; init; }
    public required string Encryption { get; init; }
    public string? IvHex { get; init; }
    public required string DecryptedPayloadSha256 { get; init; }
    public required string DecryptedPayloadMagicHex { get; init; }
    public required ContainerInfo Container { get; init; }
    public required List<MemberInfo> Members { get; init; }
    public required List<ParamInfo> Params { get; init; }
    public required List<string> ParamErrors { get; init; }
    public required string StableMemberInventorySha256 { get; init; }
}

public sealed class ContainerInfo
{
    public required string Version { get; init; }
    public required string OuterCompression { get; init; }
    public required string Format { get; init; }
    public required bool BigEndian { get; init; }
    public required bool BitBigEndian { get; init; }
    public required bool Unicode { get; init; }
    public required byte Extended { get; init; }
    public required bool Unk04 { get; init; }
    public required bool Unk05 { get; init; }
    public required int MemberCount { get; init; }
    public required List<MemberIdInversion> MemberIdInversions { get; init; }
    public DcxZstdInfo? DcxZstd { get; init; }
}

public sealed class DcxZstdInfo
{
    public required uint UncompressedSize { get; init; }
    public required uint CompressedSize { get; init; }
    public required byte DcxCompressionLevel { get; init; }
    public required string DcxHeaderHex { get; init; }
    public required string CompressedStreamSha256 { get; init; }
    public required string FrameMagicHex { get; init; }
    public required byte FrameHeaderDescriptor { get; init; }
    public required byte WindowDescriptor { get; init; }
}

public sealed class MemberIdInversion
{
    public required int PreviousIndex { get; init; }
    public required int PreviousId { get; init; }
    public required int CurrentIndex { get; init; }
    public required int CurrentId { get; init; }
}

public sealed class MemberInfo
{
    public required int Index { get; init; }
    public required int Id { get; init; }
    public required string Name { get; init; }
    public required string Flags { get; init; }
    public required string CompressionType { get; init; }
    public required int Length { get; init; }
    public required string Sha256 { get; init; }
    public required bool IsParam { get; init; }
}

public sealed class ParamInfo
{
    public required int MemberIndex { get; init; }
    public required int MemberId { get; init; }
    public required string MemberName { get; init; }
    public required string ParamName { get; init; }
    public string? ParamType { get; init; }
    public required short ParamdefDataVersion { get; init; }
    public required byte ParamdefFormatVersion { get; init; }
    public required int RowSize { get; init; }
    public required int RowCount { get; init; }
    public required string RowIdInventorySha256 { get; init; }
    public required List<ParamRowIdInversion> RowIdInversions { get; init; }
    public required bool SchemaApplied { get; init; }
    public string? SchemaFile { get; init; }
}

public sealed class ParamRowIdInversion
{
    public required int PreviousIndex { get; init; }
    public required int PreviousId { get; init; }
    public required int CurrentIndex { get; init; }
    public required int CurrentId { get; init; }
}

public sealed class ValidationExpectations
{
    public int? ExpectedMemberCount { get; init; }
    public bool RequireZeroInversions { get; init; }
    public bool RequireAllParamsParse { get; init; }
    public bool RequireSchemasApply { get; init; }
}

public sealed class ValidationReport
{
    public required ToolInfo Tool { get; init; }
    public required string Command { get; init; }
    public required RegulationInspection Input { get; init; }
    public required ValidationExpectations Expectations { get; init; }
    public required bool Passed { get; init; }
    public required List<string> Failures { get; init; }
}

public sealed class RegulationAuditResult
{
    public required ToolInfo Tool { get; init; }
    public required string Command { get; init; }
    public required string BeforePath { get; init; }
    public required string AfterPath { get; init; }
    public required string BeforeSha256 { get; init; }
    public required string AfterSha256 { get; init; }
    public required bool FileByteIdentical { get; init; }
    public required bool DecryptedPayloadByteIdentical { get; init; }
    public required string BeforeDecryptedPayloadSha256 { get; init; }
    public required string AfterDecryptedPayloadSha256 { get; init; }
    public required bool UncompressedBinderByteIdentical { get; init; }
    public required string BeforeUncompressedBinderSha256 { get; init; }
    public required string AfterUncompressedBinderSha256 { get; init; }
    public required ByteDifferenceSummary EncryptedFileByteDifference { get; init; }
    public required ByteDifferenceSummary DecryptedPayloadByteDifference { get; init; }
    public required ByteDifferenceSummary UncompressedBinderByteDifference { get; init; }
    public required bool ContainerMetadataIdentical { get; init; }
    public required int BeforeMemberCount { get; init; }
    public required int AfterMemberCount { get; init; }
    public required int BeforeMemberIdInversions { get; init; }
    public required int AfterMemberIdInversions { get; init; }
    public required int UnchangedMemberCount { get; init; }
    public required List<MemberDifference> MemberDifferences { get; init; }
    public required List<ParamDifference> ParamDifferences { get; init; }
    public required List<string> AuditErrors { get; init; }
}

public sealed class ByteDifferenceSummary
{
    public required int BeforeLength { get; init; }
    public required int AfterLength { get; init; }
    public required int LengthDelta { get; init; }
    public int? FirstDifferingOffset { get; init; }
    public required int DifferingBytePositionsInCommonLength { get; init; }
}

public sealed class MemberDifference
{
    public required int Index { get; init; }
    public int? BeforeId { get; init; }
    public int? AfterId { get; init; }
    public string? BeforeName { get; init; }
    public string? AfterName { get; init; }
    public string? BeforeFlags { get; init; }
    public string? AfterFlags { get; init; }
    public string? BeforeCompressionType { get; init; }
    public string? AfterCompressionType { get; init; }
    public string? BeforeSha256 { get; init; }
    public string? AfterSha256 { get; init; }
    public required bool MetadataChanged { get; init; }
    public required bool ContentChanged { get; init; }
}

public sealed class ParamDifference
{
    public required int MemberIndex { get; init; }
    public required string MemberName { get; init; }
    public string? ParamType { get; init; }
    public required List<RowDifference> Rows { get; init; }
}

public sealed class RowDifference
{
    public required int RowId { get; init; }
    public required int Occurrence { get; init; }
    public int? BeforeOccurrence { get; init; }
    public int? AfterOccurrence { get; init; }
    public required string Change { get; init; }
    public string? BeforeName { get; init; }
    public string? AfterName { get; init; }
    public required List<FieldDifference> Fields { get; init; }
}

public sealed class FieldDifference
{
    public required string Field { get; init; }
    public object? Before { get; init; }
    public object? After { get; init; }
}

public sealed class WriteReport
{
    public required ToolInfo Tool { get; init; }
    public required string Command { get; init; }
    public required string SmithboxSaveContract { get; init; }
    public required string InputPath { get; init; }
    public required string OutputPath { get; init; }
    public required string InputSha256 { get; init; }
    public required string OutputSha256 { get; init; }
    public required string OutputReadbackSha256 { get; init; }
    public required string FixedIvHex { get; init; }
    public required RegulationAuditResult Audit { get; init; }
    public required bool Passed { get; init; }
    public required List<string> Failures { get; init; }
}

public sealed class ApplyReport
{
    public required ToolInfo Tool { get; init; }
    public required string Command { get; init; }
    public required string SmithboxSaveContract { get; init; }
    public required string InputPath { get; init; }
    public required string OutputPath { get; init; }
    public required string ConfigPath { get; init; }
    public required string SchemaDirectory { get; init; }
    public required string InputSha256 { get; init; }
    public required string OutputSha256 { get; init; }
    public required string FixedIvHex { get; init; }
    public required List<OperationResult> Operations { get; init; }
    public required RegulationAuditResult Audit { get; init; }
    public required bool Passed { get; init; }
    public required List<string> Failures { get; init; }
}

public sealed class OperationResult
{
    public required int Index { get; init; }
    public required string Type { get; init; }
    public required string TargetMember { get; init; }
    public required string TargetParam { get; init; }
    public string? SourceRegulation { get; init; }
    public string? SourceParam { get; init; }
    public int? SourceRowId { get; init; }
    public int? SourceOccurrence { get; init; }
    public required int TargetRowId { get; init; }
    public int? TargetOccurrence { get; init; }
    public string? TargetRowName { get; init; }
    public string? Insertion { get; init; }
    public bool? AllowDuplicateTargetId { get; init; }
    public required List<string> MatchedFields { get; init; }
    public required List<string> ExpectedFields { get; init; }
    public required List<string> OverriddenFields { get; init; }
}

internal sealed class Postcondition
{
    public required bool Passed { get; init; }
    public required string Message { get; init; }
}

public sealed class ParamRowsReport
{
    public required ToolInfo Tool { get; init; }
    public required string Command { get; init; }
    public required string InputPath { get; init; }
    public required string InputSha256 { get; init; }
    public required string MemberName { get; init; }
    public required int MemberId { get; init; }
    public required string ParamName { get; init; }
    public string? ParamType { get; init; }
    public required int RowSize { get; init; }
    public required int TotalRowCount { get; init; }
    public required List<ParamRowSnapshot> Rows { get; init; }
}

public sealed class ParamRowSnapshot
{
    public required int Id { get; init; }
    public string? Name { get; init; }
    public Dictionary<string, object?>? Fields { get; init; }
}
