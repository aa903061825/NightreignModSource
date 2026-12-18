namespace EldenNR.HavokExactCmsgRouteTool;

internal sealed record ExactCmsgRoutePatchPolicy(
    string Schema,
    string ExpectedRegistrySha256,
    string ExpectedTargetSha256,
    List<RouteSourceSpec> Sources,
    List<RouteNodeSpec> Nodes,
    int ExpectedAddedClipObjects,
    int ExpectedAppendedAnimationNames,
    int ExpectedReadbackClipObjectDelta);

internal sealed record RouteSourceSpec(
    string Label,
    string Path,
    string ExpectedSha256);

internal sealed record RouteNodeSpec(
    string TargetName,
    string ExpectedTargetCoreFingerprint,
    string ExpectedTargetFullFingerprint,
    int ExpectedTargetChildCount,
    List<RouteChildSpec> OutputChildren);

internal sealed record RouteChildSpec(
    string Provider,
    string SourceCmsgName,
    string ExpectedSourceCmsgFullFingerprint,
    int SourceChildIndex,
    string ExpectedSourceChildSemanticFingerprint,
    int? TargetAnimationInternalId,
    AnimationRemapSpec? AnimationRemap);

internal sealed record AnimationRemapSpec(
    string ExpectedClipName,
    string ExpectedAnimationName,
    string ExpectedAnimationTableValue,
    string NewClipName,
    string NewAnimationName,
    string NewAnimationTableValue);

internal sealed record ExactCmsgCorePatchPolicy(
    string Schema,
    string ExpectedRegistrySha256,
    string ExpectedTargetSha256,
    List<CoreNodePatchSpec> Nodes);

internal sealed record CoreNodePatchSpec(
    string TargetName,
    string ExpectedTargetCoreFingerprint,
    string ExpectedTargetFullFingerprint,
    int ExpectedTargetChildCount,
    int? AnimeEndEventType,
    int? CheckAnimEndSlotNo,
    bool? IsBasePoseAnim,
    int? AnimationId = null);
