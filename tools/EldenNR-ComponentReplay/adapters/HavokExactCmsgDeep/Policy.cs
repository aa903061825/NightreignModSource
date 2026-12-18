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
    bool AllowDeepBindings = false,
    bool AllowDeepTriggers = false,
    int? ExpectedSourceCmsgObjectIndex = null);

internal sealed record AnimationRemapSpec(
    string ExpectedClipName,
    string ExpectedAnimationName,
    string ExpectedAnimationTableValue,
    string NewClipName,
    string NewAnimationName,
    string NewAnimationTableValue,
    string? DeclaredPhysicalAnimationPath = null,
    string? ExpectedPhysicalAnimationSha256 = null);
