using SoulsFormats;

using System.Numerics;

using System.Security.Cryptography;

using System.Text;

using System.Text.Json;

try

{

    if (args.Length == 3 && args[0].Equals("author-material-sampler-variants", StringComparison.OrdinalIgnoreCase))

        return AuthorMaterialSamplerVariants.Run(args[1], args[2]);

    if (args.Length == 1 && args[0].Equals("selftest-source-attribute-subset", StringComparison.OrdinalIgnoreCase))
        return SourceAttributeSubset.SelfTest();

    if (args.Length == 3 && args[0].Equals("author-source-sfx-geometry", StringComparison.OrdinalIgnoreCase))

        return AuthorSourceSfxGeometry.Run(args[1], args[2], PreserveNativeVertexBufferIndices);

    if (args.Length == 3 && args[0].Equals("export-shader-preview", StringComparison.OrdinalIgnoreCase))

        return ExportShaderPreview.Run(args[1], args[2]);

    if (args.Length == 3 && args[0].Equals("author-unity-materials", StringComparison.OrdinalIgnoreCase))

        return AuthorUnityMaterials.Run(args[1], args[2], PreserveNativeVertexBufferIndices);

    if (args.Length == 3 && args[0].Equals("build-tpf-from-dds", StringComparison.OrdinalIgnoreCase))

        return BuildTpfFromDds.Run(args[1], args[2]);

    if (args.Length == 3 && args[0].Equals("restore-unity-vertex-attributes", StringComparison.OrdinalIgnoreCase))

        return RestoreUnityVertexAttributes.Run(args[1], args[2], PreserveNativeVertexBufferIndices);

    if (args.Length == 3 && args[0].Equals("reverse-render-winding", StringComparison.OrdinalIgnoreCase))
        return ReverseRenderWinding.Run(args[1], args[2]);
    if (args.Length == 3 && args[0].Equals("set-render-culling", StringComparison.OrdinalIgnoreCase))
        return SetRenderCulling.Run(args[1], args[2]);

    if (args.Length == 3 && args[0].Equals("export-ground-preview", StringComparison.OrdinalIgnoreCase))

        return WeaponGroundModelCommand.ExportPreview(args[1], args[2]);

    if (args.Length == 3 && args[0].Equals("build-weapon-ground-model", StringComparison.OrdinalIgnoreCase))

        return WeaponGroundModelCommand.Run(args[1], args[2]);

    if (args.Length == 3 && args[0].Equals("build-tpf-from-rgba", StringComparison.OrdinalIgnoreCase))

        return BuildTpfFromRgba.Run(args[1], args[2]);

    if (args.Length == 3 && args[0].Equals("verify-encoded-source-textures", StringComparison.OrdinalIgnoreCase))

        return VerifyEncodedSourceTextures.Run(args[1], args[2]);

    if (args.Length == 3 && args[0].Equals("repair-render-bounds", StringComparison.OrdinalIgnoreCase))

        return RepairRenderBounds.Run(args[1], args[2]);

    if (args.Length == 6 && args[0].Equals("reconcile-skeleton", StringComparison.OrdinalIgnoreCase))

        return SkeletonReconcileCommand.Run(args[1], args[2], args[3], args[4], args[5]);

    if (args.Length == 3 && args[0].Equals("rebuild-skeleton-registrations", StringComparison.OrdinalIgnoreCase))

        return RebuildSkeletonRegistrationsCommand.Run(args[1], args[2]);

    if (args.Length == 5 && args[0].Equals("audit", StringComparison.OrdinalIgnoreCase))

        return Audit(args[1], args[2], args[3], args[4]);

    if (args.Length == 6 && args[0].Equals("append-dummies", StringComparison.OrdinalIgnoreCase))

        return AppendDummies(args[1], args[2], args[3], args[4], args[5]);

    if (args.Length == 3 && args[0].Equals("material-inventory", StringComparison.OrdinalIgnoreCase))

        return MaterialInventory(args[1], args[2]);

    if (args.Length == 6 && args[0].Equals("retarget-materials", StringComparison.OrdinalIgnoreCase))

        return RetargetMaterials(args[1], args[2], args[3], args[4], args[5]);

    if (args.Length == 6 && args[0].Equals("rigid-rehouse", StringComparison.OrdinalIgnoreCase))

        return RigidRehouseCommand.Run(args[1], args[2], args[3], args[4], args[5]);

    if (args.Length == 6 && args[0].Equals("reconcile-dummies", StringComparison.OrdinalIgnoreCase))

        return DummyReconcileCommand.Run(args[1], args[2], args[3], args[4], args[5], PreserveNativeVertexBufferIndices);

    if (args.Length == 2 && args[0].Equals("convert-exact-split-streams", StringComparison.OrdinalIgnoreCase))

        return ExactSplitStreamsCommand.Run(args[1]);

    if (args.Length == 6 && args[0].Equals("convert-sfx-layout", StringComparison.OrdinalIgnoreCase))

        return SfxLayoutConvertCommand.Run(args[1], args[2], args[3], args[4], args[5]);

    Console.Error.WriteLine("Usage:");

    Console.Error.WriteLine("  FlverMergeTool author-source-sfx-geometry <plan.json> <report.json>");

    Console.Error.WriteLine("  FlverMergeTool repair-render-bounds <plan.json> <report.json>");

    Console.Error.WriteLine("  FlverMergeTool audit <base.flver> <mod.flver> <current.flver> <report.json>");

    Console.Error.WriteLine("  FlverMergeTool append-dummies <target.flver> <source.flver> <policy.json> <output.flver> <report.json>");

    Console.Error.WriteLine("  FlverMergeTool material-inventory <file-or-directory> <report.json>");

    Console.Error.WriteLine("  FlverMergeTool retarget-materials <target.flver> <source.flver> <policy.json> <output.flver> <report.json>");

    Console.Error.WriteLine("  FlverMergeTool rigid-rehouse <container.flver> <visual.flver> <policy.json> <output.flver> <report.json>");

    Console.Error.WriteLine("  FlverMergeTool reconcile-dummies <target.flver> <source.flver> <policy.json> <output.flver> <report.json>");

    Console.Error.WriteLine("  FlverMergeTool convert-sfx-layout <source.flver> <template.flver> <policy.json> <output.flver> <report.json>");

    return 2;

}

catch (Exception ex)

{

    Console.Error.WriteLine(ex);

    return 1;

}

static int MaterialInventory(string inputPath, string reportPath)

{

    string inputFull = Path.GetFullPath(inputPath);

    string[] paths = File.Exists(inputFull)

        ? [inputFull]

        : Directory.Exists(inputFull)

            ? Directory.EnumerateFiles(inputFull, "*.flver", SearchOption.AllDirectories)

                .Order(StringComparer.OrdinalIgnoreCase).ToArray()

            : throw new FileNotFoundException("FLVER input does not exist: " + inputFull);

    if (paths.Length == 0) throw new InvalidDataException("FLVER input resolved zero .flver files: " + inputFull);

    var files = paths.Select(path =>

    {

        ModelView view = Load(path, "Input");

        return new

        {

            view.Path,

            view.Sha256,

            Materials = view.Model.Materials.Select((material, index) => new

            {

                ListIndex = index,

                material.Name,

                material.MTD,

                material.GXIndex,

                MaterialIndex = material.Index,

                Textures = material.Textures.Select(texture => new { texture.ParamName, texture.Path }).ToArray()

            }).ToArray()

        };

    }).ToArray();

    string[] distinctMtds = files.SelectMany(file => file.Materials)

        .Select(material => material.MTD)

        .Where(value => !string.IsNullOrWhiteSpace(value))

        .Distinct(StringComparer.OrdinalIgnoreCase)

        .Order(StringComparer.OrdinalIgnoreCase)

        .ToArray();

    object report = new

    {

        Schema = "EldenNR.FlverMergeTool.MaterialInventory.v1",

        Input = inputFull,

        FileCount = files.Length,

        MaterialCount = files.Sum(file => file.Materials.Length),

        DistinctMtds = distinctMtds,

        Files = files

    };

    string reportFull = Path.GetFullPath(reportPath);

    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);

    File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));

    Console.WriteLine("FlverMaterialInventory|Files=" + files.Length + "|Materials=" + files.Sum(file => file.Materials.Length)

        + "|DistinctMtds=" + distinctMtds.Length + "|Report=" + reportFull);

    return 0;

}

static int RetargetMaterials(

    string targetPath,

    string sourcePath,

    string policyPath,

    string outputPath,

    string reportPath)

{

    string policyFull = Path.GetFullPath(policyPath);

    if (!File.Exists(policyFull)) throw new FileNotFoundException("Policy does not exist: " + policyFull);

    RetargetMaterialsPolicy policy = JsonSerializer.Deserialize<RetargetMaterialsPolicy>(

        File.ReadAllText(policyFull), new JsonSerializerOptions { PropertyNameCaseInsensitive = true })

        ?? throw new InvalidDataException("Policy JSON is empty.");

    if (!string.Equals(policy.Schema, "EldenNR.FlverMergeTool.RetargetMaterialsPolicy.v1", StringComparison.Ordinal))

        throw new InvalidDataException("Unsupported policy schema: " + policy.Schema);

    if (policy.Replacements.Count == 0) throw new InvalidDataException("Policy replacements list is empty.");

    if (policy.Replacements.Select(value => value.TargetIndex).Distinct().Count() != policy.Replacements.Count)

        throw new InvalidDataException("Policy contains duplicate target material indices.");

    ModelView target = Load(targetPath, "Target");

    ModelView source = Load(sourcePath, "Source");

    RequireHash(target.Sha256, policy.ExpectedTargetSha256, "Target");

    RequireHash(source.Sha256, policy.ExpectedSourceSha256, "Source");

    if (target.Model.Materials.Count != policy.ExpectedTargetMaterialCount

        || source.Model.Materials.Count != policy.ExpectedSourceMaterialCount)

        throw new InvalidDataException("Material count does not match policy.");

    bool appendNativeGx = policy.Replacements.Any(spec => spec.CopySourceGxList);

    string nonMaterialBefore = Fingerprint(NonMaterialSnapshot(target.Model, !appendNativeGx));

    string[] originalGxFingerprints = target.Model.GXLists.Select(value => Fingerprint(GXListSnapshot(value))).ToArray();

    var replacedPrivateGx = new HashSet<int>();

    int copiedSourceGxLists = 0;

    object[] materialsBefore = target.Model.Materials.Select(MaterialSnapshot).ToArray();

    var changes = new List<object>();

    foreach (RetargetMaterialSpec spec in policy.Replacements)

    {

        if (spec.TargetIndex < 0 || spec.TargetIndex >= target.Model.Materials.Count)

            throw new InvalidDataException("Target material index is out of range: " + spec.TargetIndex + ".");

        if (spec.SourceIndex < 0 || spec.SourceIndex >= source.Model.Materials.Count)

            throw new InvalidDataException("Source material index is out of range: " + spec.SourceIndex + ".");

        FLVER2.Material targetMaterial = target.Model.Materials[spec.TargetIndex];

        FLVER2.Material sourceMaterial = source.Model.Materials[spec.SourceIndex];

        if (!string.Equals(targetMaterial.Name, spec.ExpectedTargetName, StringComparison.Ordinal)

            || !string.Equals(targetMaterial.MTD, spec.ExpectedTargetMtd, StringComparison.Ordinal))

            throw new InvalidDataException("Target material identity does not match policy at index " + spec.TargetIndex + ".");

        if (!string.Equals(sourceMaterial.Name, spec.ExpectedSourceName, StringComparison.Ordinal)

            || !string.Equals(sourceMaterial.MTD, spec.ExpectedSourceMtd, StringComparison.Ordinal))

            throw new InvalidDataException("Source material identity does not match policy at index " + spec.SourceIndex + ".");

        int outputGxIndex = targetMaterial.GXIndex;

        if (spec.CopySourceGxList)

        {

            if (sourceMaterial.GXIndex < 0 || sourceMaterial.GXIndex >= source.Model.GXLists.Count)

                throw new InvalidDataException("Explicit native GX copy requires a valid pinned source list.");

            // Unreferenced GX lists are not retained by the FLVER reader. A solely

            // owned selected-material list is replaced in place; shared lists are

            // preserved and the selected material receives a private appended copy.

            bool coOwnedSameNativeGx = targetMaterial.GXIndex >= 0 && target.Model.Materials

                .Select((material, index) => new { material, index })

                .Where(entry => entry.material.GXIndex == targetMaterial.GXIndex)

                .All(entry =>

                {

                    RetargetMaterialSpec? other = policy.Replacements.SingleOrDefault(item => item.TargetIndex == entry.index);

                    if (other is null || !other.CopySourceGxList || other.SourceIndex < 0 || other.SourceIndex >= source.Model.Materials.Count)

                        return false;

                    int otherGx = source.Model.Materials[other.SourceIndex].GXIndex;

                    return otherGx >= 0 && otherGx < source.Model.GXLists.Count

                        && Fingerprint(GXListSnapshot(source.Model.GXLists[otherGx])) == Fingerprint(GXListSnapshot(source.Model.GXLists[sourceMaterial.GXIndex]));

                });

            // A shared list is owned in full only when every consumer explicitly

            // requests the exact same pinned native GX. Preserve its storage index.

            if (targetMaterial.GXIndex >= 0 && (target.Model.Materials.Count(material => material.GXIndex == targetMaterial.GXIndex) == 1 || coOwnedSameNativeGx))

            {

                outputGxIndex = targetMaterial.GXIndex;

                target.Model.GXLists[outputGxIndex] = source.Model.GXLists[sourceMaterial.GXIndex];

                replacedPrivateGx.Add(outputGxIndex);

            }

            else

            {

                outputGxIndex = target.Model.GXLists.Count;

                target.Model.GXLists.Add(source.Model.GXLists[sourceMaterial.GXIndex]);

            }

            copiedSourceGxLists++;

        }

        else if (sourceMaterial.GXIndex != -1)

        {

            if (targetMaterial.GXIndex == -1)

                throw new InvalidDataException("Source material has a GX list but target material does not.");

            string sourceGx = Fingerprint(GXListSnapshot(source.Model.GXLists[sourceMaterial.GXIndex]));

            string targetGx = Fingerprint(GXListSnapshot(target.Model.GXLists[targetMaterial.GXIndex]));

            if (!string.Equals(sourceGx, targetGx, StringComparison.Ordinal))

                throw new InvalidDataException("Source and target GX list semantics differ for target material index " + spec.TargetIndex + ".");

        }

        var textures = sourceMaterial.Textures.Select(CloneTexture).ToList();

        var textureIndices = new HashSet<int>();

        foreach (var edit in spec.TextureOverrides ?? new List<MaterialTextureOverride>())

        {

            if (edit.Index < 0 || edit.Index >= textures.Count || !textureIndices.Add(edit.Index))

                throw new InvalidDataException("Texture override index is invalid or repeated.");

            var texture = textures[edit.Index];

            if (!string.Equals(texture.ParamName, edit.ExpectedType, StringComparison.Ordinal)

                || !string.Equals(texture.Path, edit.ExpectedPath, StringComparison.Ordinal))

                throw new InvalidDataException("Texture override preimage differs.");

            texture.ParamName = edit.Type;

            texture.Path = edit.Path;

        }

        if (spec.NativeSamplerContractPath is not null)

        {

            if (spec.TextureOverrides?.Count > 0)

                throw new InvalidDataException("Native sampler replacement cannot also have texture overrides.");

            if (textures.Any(texture => !string.IsNullOrEmpty(texture.Path)))

                throw new InvalidDataException("Native sampler replacement only supports empty source overrides; texture data must not be discarded.");

            RequireHash(FileSha(spec.NativeSamplerContractPath), spec.ExpectedNativeSamplerContractSha256

                ?? throw new InvalidDataException("Native sampler contract hash is required."), "Native sampler contract");

            MATBIN contract = MATBIN.Read(spec.NativeSamplerContractPath);

            if (contract.Samplers.Count == 0 || contract.Samplers.Select(sampler => sampler.Type).Distinct(StringComparer.Ordinal).Count() != contract.Samplers.Count)

                throw new InvalidDataException("Native sampler contract is empty or ambiguous.");

            textures = contract.Samplers.Select(sampler => new FLVER2.Texture

            {

                ParamName = sampler.Type,

                Path = "",

                TilingScale = Vector2.One

            }).ToList();

        }

        var replacement = new FLVER2.Material

        {

            Name = spec.OutputName,

            MTD = spec.OutputMtd,

            GXIndex = outputGxIndex,

            Index = targetMaterial.Index,

            Textures = textures

        };

        target.Model.Materials[spec.TargetIndex] = replacement;

        changes.Add(new

        {

            spec.TargetIndex,

            spec.SourceIndex,

            Before = MaterialSnapshot(targetMaterial),

            Source = MaterialSnapshot(sourceMaterial),

            After = MaterialSnapshot(replacement)

        });

    }

    object[] expectedMaterials = target.Model.Materials.Select(MaterialSnapshot).ToArray();

    string[] expectedGxFingerprints = target.Model.GXLists.Select(value => Fingerprint(GXListSnapshot(value))).ToArray();

    for (int index = 0; index < originalGxFingerprints.Length; index++)

        if (!replacedPrivateGx.Contains(index) && expectedGxFingerprints[index] != originalGxFingerprints[index])

            throw new InvalidDataException("Unselected original GX dependency changed.");

    // SoulsFormats reconstructs GX indices in first material-reference order.

    // A selected material can append a private copy before an unselected shared

    // list's first consumer. Verify that exact consumer mapping after readback.

    int[] referencedGxOrder = target.Model.Materials.Where(value => value.GXIndex >= 0)

        .Select(value => value.GXIndex).Distinct().ToArray();

    var readbackGxIndex = referencedGxOrder.Select((value, index) => new { value, index })

        .ToDictionary(entry => entry.value, entry => entry.index);

    string[] readbackGxFingerprints = referencedGxOrder.Select(index => expectedGxFingerprints[index]).ToArray();

    object[] readbackMaterials = target.Model.Materials.Select(value => (object)new

    {

        value.Name,

        value.MTD,

        GXIndex = value.GXIndex < 0 ? value.GXIndex : readbackGxIndex[value.GXIndex],

        value.Index,

        Textures = value.Textures.Select(TextureSnapshot).ToArray()

    }).ToArray();

    string outputFull = Path.GetFullPath(outputPath);

    string reportFull = Path.GetFullPath(reportPath);

    Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);

    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);

    string temp = outputFull + ".tmp-" + Guid.NewGuid().ToString("N");

    try

    {

        target.Model.Write(temp);

        PreserveNativeVertexBufferIndices(temp, target.Model);

        ModelView readback = Load(temp, "Readback");

        if (!string.Equals(Fingerprint(NonMaterialSnapshot(readback.Model, !appendNativeGx)), nonMaterialBefore, StringComparison.Ordinal))

            throw new InvalidDataException("Readback changed a non-material FLVER domain.");

        if (!readback.Model.GXLists.Select(value => Fingerprint(GXListSnapshot(value))).SequenceEqual(readbackGxFingerprints, StringComparer.Ordinal))

            throw new InvalidDataException("Pinned GX dependency readback differs.");

        string[] expectedFingerprints = readbackMaterials.Select(Fingerprint).ToArray();

        string[] actualFingerprints = readback.Model.Materials.Select(value => Fingerprint(MaterialSnapshot(value))).ToArray();

        if (!actualFingerprints.SequenceEqual(expectedFingerprints, StringComparer.Ordinal))

            throw new InvalidDataException("Readback material semantics do not match the requested replacements.");

        File.Move(temp, outputFull, true);

        object report = new

        {

            Schema = "EldenNR.FlverMergeTool.RetargetMaterialsReport.v1",

            Target = new { target.Path, target.Sha256, Materials = materialsBefore },

            Source = new { source.Path, source.Sha256 },

            Policy = new { Path = policyFull, Sha256 = FileSha(policyFull) },

            Output = new { Path = outputFull, Sha256 = FileSha(outputFull), Materials = readbackMaterials },

            Changes = changes,

            Verification = new

            {

                ParsedReadback = true,

                AllNonMaterialDomainsPreserved = !appendNativeGx,

                GeometryAndUnselectedGxPreserved = true,

                AppendedNativeGxLists = expectedGxFingerprints.Length - originalGxFingerprints.Length,

                CopiedSourceGxLists = copiedSourceGxLists,

                ReplacedSolelyOwnedGxIndices = replacedPrivateGx.Order().ToArray(),

                RequestedMaterialSemanticsVerified = true,

                ReferencedGxListsMatched = true,

                SerializedGxConsumerMappingVerified = true

            }

        };

        File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));

        Console.WriteLine("FlverRetargetMaterials|Replaced=" + changes.Count

            + "|Output=" + outputFull + "|Report=" + reportFull);

        return 0;

    }

    finally

    {

        if (File.Exists(temp)) File.Delete(temp);

    }

}

static object NonMaterialSnapshot(FLVER2 model, bool includeGx = true) => new

{

    Header = HeaderSnapshot(model),

    Dummies = model.Dummies.Select(DummySnapshot).ToArray(),

    GXLists = includeGx ? model.GXLists.Select(GXListSnapshot).ToArray() : Array.Empty<object>(),

    Nodes = model.Nodes.Select(NodeSnapshot).ToArray(),

    Meshes = model.Meshes.Select(value => MeshSnapshot(model, value)).ToArray(),

    BufferLayouts = model.BufferLayouts.Select(LayoutSnapshot).ToArray(),

    BaseSkeleton = model.Skeletons?.BaseSkeleton.Select(SkeletonBoneSnapshot).ToArray() ?? [],

    AllSkeletons = model.Skeletons?.AllSkeletons.Select(SkeletonBoneSnapshot).ToArray() ?? []

};

static FLVER2.Texture CloneTexture(FLVER2.Texture value) => new(

    value.ParamName,

    value.Path,

    value.TilingScale,

    value.TilingTypeU,

    value.TilingTypeV,

    value.Unk14,

    value.Unk18,

    value.Unk1C);

static int Audit(string basePath, string modPath, string currentPath, string reportPath)

{

    ModelView baseline = Load(basePath, "Base");

    ModelView mod = Load(modPath, "Mod");

    ModelView current = Load(currentPath, "Current");

    object report = new

    {

        Schema = "EldenNR.FlverMergeTool.Audit.v1",

        Base = Summary(baseline),

        Mod = Summary(mod),

        Current = Summary(current),

        Domains = new

        {

            Header = ThreeWay("Header",

                [Entry(0, HeaderSnapshot(baseline.Model))],

                [Entry(0, HeaderSnapshot(mod.Model))],

                [Entry(0, HeaderSnapshot(current.Model))]),

            Dummies = ThreeWay("Dummies", baseline.Dummies, mod.Dummies, current.Dummies),

            DummiesByNodeName = ThreeWay("DummiesByNodeName", baseline.SemanticDummies, mod.SemanticDummies, current.SemanticDummies),

            Materials = ThreeWay("Materials", baseline.Materials, mod.Materials, current.Materials),

            GXLists = ThreeWay("GXLists", baseline.GXLists, mod.GXLists, current.GXLists),

            Nodes = ThreeWay("Nodes", baseline.Nodes, mod.Nodes, current.Nodes),

            NodesByRelationName = ThreeWay("NodesByRelationName", baseline.SemanticNodes, mod.SemanticNodes, current.SemanticNodes),

            Meshes = ThreeWay("Meshes", baseline.Meshes, mod.Meshes, current.Meshes),

            BufferLayouts = ThreeWay("BufferLayouts", baseline.Layouts, mod.Layouts, current.Layouts),

            BaseSkeleton = ThreeWay("BaseSkeleton", baseline.BaseSkeleton, mod.BaseSkeleton, current.BaseSkeleton),

            AllSkeletons = ThreeWay("AllSkeletons", baseline.AllSkeletons, mod.AllSkeletons, current.AllSkeletons)

        }

    };

    string fullReport = Path.GetFullPath(reportPath);

    Directory.CreateDirectory(Path.GetDirectoryName(fullReport)!);

    File.WriteAllText(fullReport, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));

    Console.WriteLine("FlverAudit|Base=" + baseline.Sha256 + "|Mod=" + mod.Sha256

        + "|Current=" + current.Sha256 + "|Report=" + fullReport);

    return 0;

}

static int AppendDummies(

    string targetPath,

    string sourcePath,

    string policyPath,

    string outputPath,

    string reportPath)

{

    string policyFull = Path.GetFullPath(policyPath);

    if (!File.Exists(policyFull)) throw new FileNotFoundException("Policy does not exist: " + policyFull);

    AppendDummiesPolicy policy = JsonSerializer.Deserialize<AppendDummiesPolicy>(

        File.ReadAllText(policyFull), new JsonSerializerOptions { PropertyNameCaseInsensitive = true })

        ?? throw new InvalidDataException("Policy JSON is empty.");

    if (!string.Equals(policy.Schema, "EldenNR.FlverMergeTool.AppendDummiesPolicy.v1", StringComparison.Ordinal))

        throw new InvalidDataException("Unsupported policy schema: " + policy.Schema);

    if (policy.Append.Count == 0) throw new InvalidDataException("Policy append list is empty.");

    ModelView target = Load(targetPath, "Target");

    ModelView source = Load(sourcePath, "Source");

    RequireHash(target.Sha256, policy.ExpectedTargetSha256, "Target");

    RequireHash(source.Sha256, policy.ExpectedSourceSha256, "Source");

    if (target.Model.Nodes.Count != policy.ExpectedTargetNodeCount

        || target.Model.Dummies.Count != policy.ExpectedTargetDummyCount

        || source.Model.Nodes.Count != policy.ExpectedSourceNodeCount

        || source.Model.Dummies.Count != policy.ExpectedSourceDummyCount)

        throw new InvalidDataException("Node or dummy count does not match policy.");

    string nonDummyBefore = Fingerprint(NonDummySnapshot(target.Model));

    string[] dummyPrefixBefore = target.Model.Dummies.Select(value => Fingerprint(DummySnapshot(value))).ToArray();

    var expectedAppendedSemantic = new List<string>();

    var appendedReport = new List<object>();

    foreach (AppendDummySpec spec in policy.Append)

    {

        FLVER.Dummy[] sourceMatches = source.Model.Dummies.Where(dummy =>

            dummy.ReferenceID == spec.ReferenceID

            && dummy.Unk30 == spec.Unk30

            && dummy.Unk34 == spec.Unk34

            && string.Equals(NodeName(source.Model, dummy.ParentBoneIndex), spec.ParentBone, StringComparison.Ordinal)

            && string.Equals(NodeName(source.Model, dummy.AttachBoneIndex), spec.AttachBone, StringComparison.Ordinal))

            .ToArray();

        if (sourceMatches.Length != 1)

            throw new InvalidDataException("Expected exactly one source dummy for ReferenceID="

                + spec.ReferenceID + ", found " + sourceMatches.Length + ".");

        if (target.Model.Dummies.Any(dummy => dummy.ReferenceID == spec.ReferenceID

            && dummy.Unk30 == spec.Unk30 && dummy.Unk34 == spec.Unk34))

            throw new InvalidDataException("Target already contains the declared dummy ReferenceID=" + spec.ReferenceID + ".");

        FLVER.Dummy sourceDummy = sourceMatches[0];

        var clone = new FLVER.Dummy(sourceDummy)

        {

            ParentBoneIndex = ResolveNode(target.Model, spec.ParentBone),

            AttachBoneIndex = ResolveNode(target.Model, spec.AttachBone)

        };

        target.Model.Dummies.Add(clone);

        string semantic = Fingerprint(DummySemanticSnapshot(source.Model, sourceDummy));

        expectedAppendedSemantic.Add(semantic);

        appendedReport.Add(new

        {

            spec.ReferenceID,

            spec.Unk30,

            spec.Unk34,

            spec.ParentBone,

            spec.AttachBone,

            TargetIndex = target.Model.Dummies.Count - 1,

            SemanticFingerprint = semantic

        });

    }

    string outputFull = Path.GetFullPath(outputPath);

    string reportFull = Path.GetFullPath(reportPath);

    Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);

    Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);

    string temp = outputFull + ".tmp-" + Guid.NewGuid().ToString("N");

    try

    {

        target.Model.Write(temp);

        PreserveNativeVertexBufferIndices(temp, target.Model);

        ModelView readback = Load(temp, "Readback");

        if (readback.Model.Dummies.Count != policy.ExpectedTargetDummyCount + policy.Append.Count)

            throw new InvalidDataException("Readback dummy count mismatch.");

        if (!string.Equals(Fingerprint(NonDummySnapshot(readback.Model)), nonDummyBefore, StringComparison.Ordinal))

            throw new InvalidDataException("Readback changed a non-dummy FLVER domain.");

        string[] readbackPrefix = readback.Model.Dummies.Take(dummyPrefixBefore.Length)

            .Select(value => Fingerprint(DummySnapshot(value))).ToArray();

        if (!readbackPrefix.SequenceEqual(dummyPrefixBefore, StringComparer.Ordinal))

            throw new InvalidDataException("Readback changed an existing target dummy.");

        string[] readbackAppended = readback.Model.Dummies.Skip(dummyPrefixBefore.Length)

            .Select(value => Fingerprint(DummySemanticSnapshot(readback.Model, value))).ToArray();

        if (!readbackAppended.SequenceEqual(expectedAppendedSemantic, StringComparer.Ordinal))

            throw new InvalidDataException("Readback appended dummy semantics mismatch.");

        File.Move(temp, outputFull, true);

        object report = new

        {

            Schema = "EldenNR.FlverMergeTool.AppendDummiesReport.v1",

            Target = new { target.Path, target.Sha256, Nodes = policy.ExpectedTargetNodeCount, Dummies = policy.ExpectedTargetDummyCount },

            Source = new { source.Path, source.Sha256, Nodes = policy.ExpectedSourceNodeCount, Dummies = policy.ExpectedSourceDummyCount },

            Policy = new { Path = policyFull, Sha256 = FileSha(policyFull) },

            Output = new

            {

                Path = outputFull,

                Sha256 = FileSha(outputFull),

                Nodes = readback.Model.Nodes.Count,

                Dummies = readback.Model.Dummies.Count

            },

            Appended = appendedReport,

            Verification = new

            {

                ParsedReadback = true,

                AllNonDummyDomainsPreserved = true,

                ExistingDummyPrefixPreserved = true,

                AppendedDummySemanticsVerified = true,

                NodeReferencesResolvedByExactName = true

            }

        };

        File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));

        Console.WriteLine("FlverAppendDummies|Added=" + policy.Append.Count

            + "|Output=" + outputFull + "|Report=" + reportFull);

        return 0;

    }

    finally

    {

        if (File.Exists(temp)) File.Delete(temp);

    }

}

static void RequireHash(string actual, string expected, string label)

{

    if (!string.Equals(actual, expected, StringComparison.OrdinalIgnoreCase))

        throw new InvalidDataException(label + " SHA-256 mismatch. Expected " + expected + ", got " + actual + ".");

}

static short ResolveNode(FLVER2 model, string name)

{

    if (string.Equals(name, "<none>", StringComparison.Ordinal)) return -1;

    int[] matches = model.Nodes.Select((node, index) => new { node.Name, index })

        .Where(value => string.Equals(value.Name, name, StringComparison.Ordinal))

        .Select(value => value.index).ToArray();

    if (matches.Length != 1)

        throw new InvalidDataException("Expected exactly one target node named '" + name + "', found " + matches.Length + ".");

    if (matches[0] > short.MaxValue) throw new InvalidDataException("Target node index exceeds Int16 range.");

    return checked((short)matches[0]);

}

// SoulsFormats serializes buffer slots as dense per-mesh indices. Nightreign

// also has valid sparse slots (for example 0,1,2,4,7). Dummy and material edits

// preserve those slots; their full protected-domain readback guards still run.

static void PreserveNativeVertexBufferIndices(string path, FLVER2 original)

    => NativeSkinVertexStreams.Preserve(path, original);

static object NonDummySnapshot(FLVER2 model) => new

{

    Header = HeaderSnapshot(model),

    Materials = model.Materials.Select(MaterialSnapshot).ToArray(),

    GXLists = model.GXLists.Select(GXListSnapshot).ToArray(),

    Nodes = model.Nodes.Select(NodeSnapshot).ToArray(),

    Meshes = model.Meshes.Select(value => MeshSnapshot(model, value)).ToArray(),

    BufferLayouts = model.BufferLayouts.Select(LayoutSnapshot).ToArray(),

    BaseSkeleton = model.Skeletons?.BaseSkeleton.Select(SkeletonBoneSnapshot).ToArray() ?? [],

    AllSkeletons = model.Skeletons?.AllSkeletons.Select(SkeletonBoneSnapshot).ToArray() ?? []

};

static ModelView Load(string path, string label)

{

    string full = Path.GetFullPath(path);

    if (!File.Exists(full)) throw new FileNotFoundException(label + " does not exist: " + full);

    FLVER2 model = FLVER2.Read(full);

    return new ModelView(

        full,

        FileSha(full),

        new FileInfo(full).Length,

        model,

        model.Dummies.Select((value, index) => Entry(index, DummySnapshot(value))).ToArray(),

        model.Dummies.Select((value, index) => Entry(index, DummySemanticSnapshot(model, value))).ToArray(),

        model.Materials.Select((value, index) => Entry(index, MaterialSnapshot(value))).ToArray(),

        model.GXLists.Select((value, index) => Entry(index, GXListSnapshot(value))).ToArray(),

        model.Nodes.Select((value, index) => Entry(index, NodeSnapshot(value))).ToArray(),

        model.Nodes.Select((value, index) => Entry(index, NodeSemanticSnapshot(model, value))).ToArray(),

        model.Meshes.Select((value, index) => Entry(index, MeshSnapshot(model, value))).ToArray(),

        model.BufferLayouts.Select((value, index) => Entry(index, LayoutSnapshot(value))).ToArray(),

        model.Skeletons?.BaseSkeleton.Select((value, index) => Entry(index, SkeletonBoneSnapshot(value))).ToArray() ?? [],

        model.Skeletons?.AllSkeletons.Select((value, index) => Entry(index, SkeletonBoneSnapshot(value))).ToArray() ?? []);

}

static object Summary(ModelView view) => new

{

    view.Path,

    view.Sha256,

    view.Length,

    Header = HeaderSnapshot(view.Model),

    Counts = new

    {

        Dummies = view.Dummies.Length,

        Materials = view.Materials.Length,

        GXLists = view.GXLists.Length,

        Nodes = view.Nodes.Length,

        Meshes = view.Meshes.Length,

        BufferLayouts = view.Layouts.Length,

        BaseSkeleton = view.BaseSkeleton.Length,

        AllSkeletons = view.AllSkeletons.Length

    },

    NodeNames = view.Model.Nodes.Select((node, index) => new { Index = index, node.Name }).ToArray(),

    DummyInventory = view.Model.Dummies.Select((dummy, index) => new

    {

        Index = index,

        dummy.ReferenceID,

        dummy.Unk30,

        dummy.Unk34,

        ParentBone = NodeName(view.Model, dummy.ParentBoneIndex),

        AttachBone = NodeName(view.Model, dummy.AttachBoneIndex),

        Position = Vector3Bits(dummy.Position),

        Forward = Vector3Bits(dummy.Forward),

        Upward = Vector3Bits(dummy.Upward),

        Color = dummy.Color.ToArgb(),

        dummy.Flag1,

        dummy.UseUpwardVector

    }).ToArray(),

    MaterialNames = view.Model.Materials.Select((material, index) => new

    {

        ListIndex = index,

        material.Name,

        material.MTD,

        material.GXIndex,

        MaterialIndex = material.Index,

        Textures = material.Textures.Select(texture => new { texture.ParamName, texture.Path }).ToArray()

    }).ToArray()

};

static DomainDiff ThreeWay(string label, EntrySnapshot[] baseline, EntrySnapshot[] mod, EntrySnapshot[] current)

{

    int max = Math.Max(baseline.Length, Math.Max(mod.Length, current.Length));

    var changes = new List<object>();

    int collisions = 0;

    for (int index = 0; index < max; index++)

    {

        EntrySnapshot? b = index < baseline.Length ? baseline[index] : null;

        EntrySnapshot? m = index < mod.Length ? mod[index] : null;

        EntrySnapshot? c = index < current.Length ? current[index] : null;

        string? bf = b?.Fingerprint;

        string? mf = m?.Fingerprint;

        string? cf = c?.Fingerprint;

        bool modChanged = !string.Equals(mf, bf, StringComparison.Ordinal);

        bool currentChanged = !string.Equals(cf, bf, StringComparison.Ordinal);

        if (!modChanged && !currentChanged) continue;

        bool collision = modChanged && currentChanged && !string.Equals(mf, cf, StringComparison.Ordinal);

        if (collision) collisions++;

        changes.Add(new

        {

            Index = index,

            BaseFingerprint = bf,

            ModFingerprint = mf,

            CurrentFingerprint = cf,

            ModChanged = modChanged,

            CurrentChanged = currentChanged,

            ModEqualsCurrent = string.Equals(mf, cf, StringComparison.Ordinal),

            Collision = collision,

            Base = b?.Snapshot,

            Mod = m?.Snapshot,

            Current = c?.Snapshot

        });

    }

    return new DomainDiff(

        label,

        baseline.Length,

        mod.Length,

        current.Length,

        changes.Count,

        collisions,

        SequenceDelta(baseline, mod),

        SequenceDelta(baseline, current),

        changes.ToArray());

}

static object SequenceDelta(EntrySnapshot[] baseline, EntrySnapshot[] side)

{

    int[,] lcs = new int[baseline.Length + 1, side.Length + 1];

    for (int i = baseline.Length - 1; i >= 0; i--)

        for (int j = side.Length - 1; j >= 0; j--)

            lcs[i, j] = string.Equals(baseline[i].Fingerprint, side[j].Fingerprint, StringComparison.Ordinal)

                ? lcs[i + 1, j + 1] + 1

                : Math.Max(lcs[i + 1, j], lcs[i, j + 1]);

    var removed = new List<object>();

    var inserted = new List<object>();

    int bi = 0;

    int si = 0;

    while (bi < baseline.Length || si < side.Length)

    {

        if (bi < baseline.Length && si < side.Length

            && string.Equals(baseline[bi].Fingerprint, side[si].Fingerprint, StringComparison.Ordinal))

        {

            bi++;

            si++;

        }

        else if (bi < baseline.Length && (si == side.Length || lcs[bi + 1, si] >= lcs[bi, si + 1]))

        {

            removed.Add(new

            {

                BaseIndex = bi,

                baseline[bi].Fingerprint,

                baseline[bi].Snapshot

            });

            bi++;

        }

        else

        {

            inserted.Add(new

            {

                SideIndex = si,

                side[si].Fingerprint,

                side[si].Snapshot

            });

            si++;

        }

    }

    return new

    {

        LongestCommonSubsequence = lcs[0, 0],

        Removed = removed.ToArray(),

        Inserted = inserted.ToArray()

    };

}

static EntrySnapshot Entry(int index, object snapshot) => new(index, Fingerprint(snapshot), snapshot);

static object HeaderSnapshot(FLVER2 model) => new

{

    model.Header.BigEndian,

    model.Header.Version,

    BoundingBoxMin = Vector3Bits(model.Header.BoundingBoxMin),

    BoundingBoxMax = Vector3Bits(model.Header.BoundingBoxMax),

    model.Header.Unicode,

    model.Header.Unk4A,

    model.Header.Unk4B,

    model.Header.Unk4C,

    model.Header.Unk5C,

    model.Header.Unk5D,

    model.Header.Unk68,

    model.Header.SpecialModifier,

    model.Header.Unk74

};

static object DummySnapshot(FLVER.Dummy value) => new

{

    Position = Vector3Bits(value.Position),

    Forward = Vector3Bits(value.Forward),

    Upward = Vector3Bits(value.Upward),

    value.ReferenceID,

    value.ParentBoneIndex,

    value.AttachBoneIndex,

    Color = value.Color.ToArgb(),

    value.Flag1,

    value.UseUpwardVector,

    value.Unk30,

    value.Unk34

};

static object DummySemanticSnapshot(FLVER2 model, FLVER.Dummy value) => new

{

    Position = Vector3Bits(value.Position),

    Forward = Vector3Bits(value.Forward),

    Upward = Vector3Bits(value.Upward),

    value.ReferenceID,

    ParentBone = NodeName(model, value.ParentBoneIndex),

    AttachBone = NodeName(model, value.AttachBoneIndex),

    Color = value.Color.ToArgb(),

    value.Flag1,

    value.UseUpwardVector,

    value.Unk30,

    value.Unk34

};

static object TextureSnapshot(FLVER2.Texture value) => new

{

    value.ParamName,

    value.Path,

    TilingScale = Vector2Bits(value.TilingScale),

    TilingTypeU = (int)value.TilingTypeU,

    TilingTypeV = (int)value.TilingTypeV,

    Unk14Bits = FloatBits(value.Unk14),

    Unk18Bits = FloatBits(value.Unk18),

    Unk1CBits = FloatBits(value.Unk1C)

};

static object MaterialSnapshot(FLVER2.Material value) => new

{

    value.Name,

    value.MTD,

    value.GXIndex,

    value.Index,

    Textures = value.Textures.Select(TextureSnapshot).ToArray()

};

static object GXListSnapshot(FLVER2.GXList value) => new

{

    value.TerminatorID,

    value.TerminatorLength,

    Items = value.Select(item => new

    {

        item.ID,

        item.Unk04,

        Length = item.Data.Length,

        Sha256 = BytesSha(item.Data)

    }).ToArray()

};

static object NodeSnapshot(FLVER.Node value) => new

{

    value.Name,

    value.ParentIndex,

    value.FirstChildIndex,

    value.NextSiblingIndex,

    value.PreviousSiblingIndex,

    Translation = Vector3Bits(value.Translation),

    Rotation = Vector3Bits(value.Rotation),

    Scale = Vector3Bits(value.Scale),

    BoundingBoxMin = Vector3Bits(value.BoundingBoxMin),

    BoundingBoxMax = Vector3Bits(value.BoundingBoxMax),

    Flags = (int)value.Flags

};

static object NodeSemanticSnapshot(FLVER2 model, FLVER.Node value) => new

{

    value.Name,

    Parent = NodeName(model, value.ParentIndex),

    FirstChild = NodeName(model, value.FirstChildIndex),

    NextSibling = NodeName(model, value.NextSiblingIndex),

    PreviousSibling = NodeName(model, value.PreviousSiblingIndex),

    Translation = Vector3Bits(value.Translation),

    Rotation = Vector3Bits(value.Rotation),

    Scale = Vector3Bits(value.Scale),

    BoundingBoxMin = Vector3Bits(value.BoundingBoxMin),

    BoundingBoxMax = Vector3Bits(value.BoundingBoxMax),

    Flags = (int)value.Flags

};

static string NodeName(FLVER2 model, int index)

{

    if (index == -1) return "<none>";

    if (index < 0 || index >= model.Nodes.Count)

        throw new InvalidDataException("Node reference is out of range: " + index + ".");

    return model.Nodes[index].Name;

}

static object MeshSnapshot(FLVER2 model, FLVER2.Mesh value) => new

{

    value.UseBoneWeights,

    value.MaterialIndex,

    value.NodeIndex,

    BoneIndices = value.BoneIndices.ToArray(),

    BoundingBox = value.BoundingBox is null ? null : new

    {

        Min = Vector3Bits(value.BoundingBox.Min),

        Max = Vector3Bits(value.BoundingBox.Max),

        Unk = Vector3Bits(value.BoundingBox.Unk)

    },

    FaceSets = value.FaceSets.Select(face => new

    {

        Flags = (uint)face.Flags,

        face.TriangleStrip,

        face.CullBackfaces,

        face.Unk06,

        IndexCount = face.Indices.Count,

        IndicesSha256 = IntsSha(face.Indices)

    }).ToArray(),

    VertexBuffers = value.VertexBuffers.Select(buffer => new

    {

        buffer.EdgeCompressed,

        buffer.BufferIndex,

        buffer.LayoutIndex,

        LayoutFingerprint = Fingerprint(LayoutSnapshot(model.BufferLayouts[buffer.LayoutIndex]))

    }).ToArray(),

    VertexCount = value.Vertices.Count,

    VerticesSha256 = VerticesSha(value.Vertices)

};

static object LayoutSnapshot(FLVER2.BufferLayout value) => new

{

    value.Size,

    Members = value.Select(member => new

    {

        member.Stream,

        member.SpecialModifier,

        Type = (int)member.Type,

        Semantic = (int)member.Semantic,

        member.Index,

        member.Size

    }).ToArray()

};

static object SkeletonBoneSnapshot(FLVER2.SkeletonSet.Bone value) => new

{

    value.ParentIndex,

    value.FirstChildIndex,

    value.NextSiblingIndex,

    value.PreviousSiblingIndex,

    value.NodeIndex

};

static string VerticesSha(IEnumerable<FLVER.Vertex> vertices)

{

    using var memory = new MemoryStream();

    using (var writer = new BinaryWriter(memory, Encoding.UTF8, true))

    {

        foreach (FLVER.Vertex vertex in vertices)

        {

            WriteVector3(writer, vertex.Position);

            for (int i = 0; i < 4; i++) writer.Write(FloatBits(vertex.BoneWeights[i]));

            for (int i = 0; i < 4; i++) writer.Write(vertex.BoneIndices[i]);

            WriteVector3(writer, vertex.Normal);

            writer.Write(vertex.NormalW);

            writer.Write(vertex.UVs.Count);

            foreach (Vector3 uv in vertex.UVs) WriteVector3(writer, uv);

            writer.Write(vertex.Tangents.Count);

            foreach (Vector4 tangent in vertex.Tangents) WriteVector4(writer, tangent);

            WriteVector4(writer, vertex.Bitangent);

            writer.Write(vertex.Colors.Count);

            foreach (FLVER.VertexColor color in vertex.Colors)

            {

                writer.Write(FloatBits(color.A));

                writer.Write(FloatBits(color.R));

                writer.Write(FloatBits(color.G));

                writer.Write(FloatBits(color.B));

            }

        }

    }

    return BytesSha(memory.ToArray());

}

static string IntsSha(IEnumerable<int> values)

{

    using var memory = new MemoryStream();

    using (var writer = new BinaryWriter(memory, Encoding.UTF8, true))

        foreach (int value in values) writer.Write(value);

    return BytesSha(memory.ToArray());

}

static void WriteVector3(BinaryWriter writer, Vector3 value)

{

    writer.Write(FloatBits(value.X));

    writer.Write(FloatBits(value.Y));

    writer.Write(FloatBits(value.Z));

}

static void WriteVector4(BinaryWriter writer, Vector4 value)

{

    writer.Write(FloatBits(value.X));

    writer.Write(FloatBits(value.Y));

    writer.Write(FloatBits(value.Z));

    writer.Write(FloatBits(value.W));

}

static int[] Vector2Bits(Vector2 value) => [FloatBits(value.X), FloatBits(value.Y)];

static int[] Vector3Bits(Vector3 value) => [FloatBits(value.X), FloatBits(value.Y), FloatBits(value.Z)];

static int FloatBits(float value) => BitConverter.SingleToInt32Bits(value);

static string Fingerprint(object value) => BytesSha(Encoding.UTF8.GetBytes(JsonSerializer.Serialize(value)));

static string BytesSha(byte[] value) => Convert.ToHexString(SHA256.HashData(value)).ToLowerInvariant();

static string FileSha(string path)

{

    using FileStream stream = File.OpenRead(path);

    return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();

}

record EntrySnapshot(int Index, string Fingerprint, object Snapshot);

record DomainDiff(

    string Label,

    int BaseCount,

    int ModCount,

    int CurrentCount,

    int ChangeEntries,

    int Collisions,

    object ModSequenceDelta,

    object CurrentSequenceDelta,

    object[] Changes);

record ModelView(

    string Path,

    string Sha256,

    long Length,

    FLVER2 Model,

    EntrySnapshot[] Dummies,

    EntrySnapshot[] SemanticDummies,

    EntrySnapshot[] Materials,

    EntrySnapshot[] GXLists,

    EntrySnapshot[] Nodes,

    EntrySnapshot[] SemanticNodes,

    EntrySnapshot[] Meshes,

    EntrySnapshot[] Layouts,

    EntrySnapshot[] BaseSkeleton,

    EntrySnapshot[] AllSkeletons);

record AppendDummiesPolicy(

    string Schema,

    string ExpectedTargetSha256,

    string ExpectedSourceSha256,

    int ExpectedTargetNodeCount,

    int ExpectedTargetDummyCount,

    int ExpectedSourceNodeCount,

    int ExpectedSourceDummyCount,

    List<AppendDummySpec> Append);

record AppendDummySpec(

    short ReferenceID,

    int Unk30,

    int Unk34,

    string ParentBone,

    string AttachBone);

record RetargetMaterialsPolicy(

    string Schema,

    string ExpectedTargetSha256,

    string ExpectedSourceSha256,

    int ExpectedTargetMaterialCount,

    int ExpectedSourceMaterialCount,

    List<RetargetMaterialSpec> Replacements);

record RetargetMaterialSpec(

    int TargetIndex,

    int SourceIndex,

    string ExpectedTargetName,

    string ExpectedTargetMtd,

    string ExpectedSourceName,

    string ExpectedSourceMtd,

    string OutputName,

    string OutputMtd,

    List<MaterialTextureOverride>? TextureOverrides = null,

    string? NativeSamplerContractPath = null,

    string? ExpectedNativeSamplerContractSha256 = null,

    bool CopySourceGxList = false);

record MaterialTextureOverride(int Index, string ExpectedType, string ExpectedPath, string Type, string Path);

