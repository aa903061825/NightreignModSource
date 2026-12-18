using HKLib.hk2018;

namespace EldenNR.HavokExactCmsgRouteTool;

internal sealed record GraphView(
    string Path,
    string Sha256,
    IReadOnlyList<IHavokObject> Objects,
    IHavokObject Root,
    hkbBehaviorGraph Graph,
    hkbBehaviorGraphStringData Strings);

internal sealed record PlannedNode(
    RouteNodeSpec Spec,
    CustomManualSelectorGenerator Node,
    IReadOnlyList<hkbGenerator?> Children,
    string[] ExpectedChildFingerprints,
    object[] ChildReports);
