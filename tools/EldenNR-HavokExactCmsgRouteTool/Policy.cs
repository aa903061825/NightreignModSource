namespace EldenNR.HavokExactCmsgRouteTool;

internal sealed record ExactCmsgRoutePatchPolicy(
    string Schema,
    string ExpectedRegistrySha256,
    string ExpectedTargetSha256,
    List<RouteSourceSpec> Sources,
    List<RouteNodeSpec> Nodes,
    int ExpectedAddedClipObjects,
    int ExpectedAppendedAnimationNames,
    int ExpectedReadbackClipObjectDelta,
    PositiveOutOfRangeContractSpec? PositiveOutOfRangeContract = null,
    DeepClipDependencyContractSpec? DeepClipDependencyContract = null,
    Dictionary<string,int>? RetiredNegativeClipFingerprints = null);

internal sealed record PositiveOutOfRangeContractSpec(
    string Mode,
    int ExpectedExistingCount,
    int ExpectedExistingMaximumIndex,
    int ExpectedAddedCount,
    int RequiredFirstAddedIndex,
    bool PreserveAnimationTable);

internal sealed record DeepClipDependencyContractSpec(
    string Mode,
    int ExpectedDeepClipObjects,
    Dictionary<string, int> ExpectedNonClipObjectTypeDeltas);

internal sealed record RouteSourceSpec(
    string Label,
    string Path,
    string ExpectedSha256,
    string? RegistryPath = null,
    string? ExpectedRegistrySha256 = null);

internal sealed record RouteNodeSpec(
    string TargetName,
    string ExpectedTargetCoreFingerprint,
    string ExpectedTargetFullFingerprint,
    int ExpectedTargetChildCount,
    List<RouteChildSpec> OutputChildren,
    int? ExpectedTargetObjectIndex = null);

internal sealed record RouteChildSpec(
    string Provider,
    string SourceCmsgName,
    string ExpectedSourceCmsgFullFingerprint,
    int SourceChildIndex,
    string ExpectedSourceChildSemanticFingerprint,
    int? TargetAnimationInternalId,
    AnimationRemapSpec? AnimationRemap,
    int? ExpectedSourceCmsgObjectIndex = null);

internal sealed record AnimationRemapSpec(
    string ExpectedClipName,
    string ExpectedAnimationName,
    string ExpectedAnimationTableValue,
    string NewClipName,
    string NewAnimationName,
    string NewAnimationTableValue,
    string? DeclaredPhysicalAnimationPath = null);
