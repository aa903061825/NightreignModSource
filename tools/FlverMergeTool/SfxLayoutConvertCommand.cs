using SoulsFormats;
using System.Numerics;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

public static class SfxLayoutConvertCommand
{
    private static readonly HashSet<FLVER.LayoutSemantic> ProtectedGeometrySemantics =
    [
        FLVER.LayoutSemantic.Position,
        FLVER.LayoutSemantic.Normal,
        FLVER.LayoutSemantic.Tangent,
        FLVER.LayoutSemantic.UV
    ];

    public static int Run(string sourcePath, string templatePath, string policyPath, string outputPath, string reportPath)
    {
        string sourceFull = Path.GetFullPath(sourcePath);
        string templateFull = Path.GetFullPath(templatePath);
        string policyFull = Path.GetFullPath(policyPath);
        string outputFull = Path.GetFullPath(outputPath);
        string reportFull = Path.GetFullPath(reportPath);

        RequireFile(sourceFull, "Source FLVER");
        RequireFile(templateFull, "Template FLVER");
        RequireFile(policyFull, "SFX-layout policy");
        RequireDistinct(outputFull, sourceFull, "Output", "source");
        RequireDistinct(outputFull, templateFull, "Output", "template");

        SfxLayoutConvertPolicy policy = JsonSerializer.Deserialize<SfxLayoutConvertPolicy>(
            File.ReadAllText(policyFull), new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
            ?? throw new InvalidDataException("SFX-layout policy is empty.");
        if (!string.Equals(policy.Schema, "EldenNR.FlverMergeTool.SfxLayoutConvertPolicy.v1", StringComparison.Ordinal))
            throw new InvalidDataException("Unsupported SFX-layout policy schema: " + policy.Schema);
        if (policy.Meshes.Count == 0)
            throw new InvalidDataException("SFX-layout policy must map at least one mesh.");
        if (policy.Meshes.Select(spec => spec.SourceMeshIndex).Distinct().Count() != policy.Meshes.Count)
            throw new InvalidDataException("SFX-layout policy contains duplicate source mesh indices.");

        string sourceSha = FileSha(sourceFull);
        string templateSha = FileSha(templateFull);
        RequireHash(sourceSha, policy.ExpectedSourceSha256, "Source");
        RequireHash(templateSha, policy.ExpectedTemplateSha256, "Template");

        FLVER2 source = FLVER2.Read(sourceFull);
        FLVER2 template = FLVER2.Read(templateFull);
        if (source.Header.Version != policy.ExpectedSourceVersion
            || template.Header.Version != policy.ExpectedTemplateVersion
            || source.Nodes.Count != policy.ExpectedSourceNodeCount
            || source.Meshes.Count != policy.ExpectedSourceMeshCount
            || source.BufferLayouts.Count != policy.ExpectedSourceLayoutCount
            || template.Nodes.Count != policy.ExpectedTemplateNodeCount
            || template.Meshes.Count != policy.ExpectedTemplateMeshCount
            || template.BufferLayouts.Count != policy.ExpectedTemplateLayoutCount)
            throw new InvalidDataException("SFX-layout header or count gate failed.");
        if (policy.Meshes.Count != source.Meshes.Count
            || policy.Meshes.Select(spec => spec.SourceMeshIndex).Order().Where((value, index) => value != index).Any())
            throw new InvalidDataException("SFX-layout policy must map every source mesh exactly once.");
        if (source.Skeletons is null)
            throw new InvalidDataException("Source FLVER has no skeleton set to preserve.");
        if (template.Header.SpecialModifier == -32768)
            throw new InvalidDataException("SpeedTree layout templates are not supported.");

        // A second UV set is never discarded. A caller may supply an exact
        // native NR dedicated UV stream, retaining the SFX template's other streams.
        var uvLayoutProviders = new List<(string Path, string Sha256)>();
        foreach (SfxUvLayoutOverride spec in policy.UvLayoutOverrides ?? [])
        {
            string providerPath = Path.GetFullPath(spec.ProviderPath, Path.GetDirectoryName(policyFull)!);
            RequireFile(providerPath, "UV layout provider");
            string providerSha = FileSha(providerPath);
            RequireHash(providerSha, spec.ExpectedProviderSha256, "UV layout provider");
            FLVER2 provider = FLVER2.Read(providerPath);
            if (template.Header.Version != 0x20021 || provider.Header.Version != 0x20021
                || spec.TemplateLayoutIndex < 0 || spec.TemplateLayoutIndex >= template.BufferLayouts.Count
                || spec.ProviderLayoutIndex < 0 || spec.ProviderLayoutIndex >= provider.BufferLayouts.Count)
                throw new InvalidDataException("UV override requires two NR 131105 inputs and valid layout indices.");
            var oldLayout = template.BufferLayouts[spec.TemplateLayoutIndex];
            var newLayout = provider.BufferLayouts[spec.ProviderLayoutIndex];
            if (oldLayout.Count != 1 || newLayout.Count != 1
                || oldLayout[0].Semantic != FLVER.LayoutSemantic.UV
                || newLayout[0].Semantic != FLVER.LayoutSemantic.UV
                || oldLayout[0].Type != FLVER.LayoutType.Short2
                || newLayout[0].Type != FLVER.LayoutType.Short4
                || oldLayout[0].Index != newLayout[0].Index
                || oldLayout[0].SpecialModifier != newLayout[0].SpecialModifier)
                throw new InvalidDataException("UV override must be an exact dedicated Short2-to-Short4 NR UV stream.");
            template.BufferLayouts[spec.TemplateLayoutIndex] = CloneLayout(newLayout);
            uvLayoutProviders.Add((providerPath, providerSha));
        }

        var policyByMesh = policy.Meshes.ToDictionary(spec => spec.SourceMeshIndex);
        foreach (SfxVertexColorLayoutProvider spec in policy.VertexColorLayoutProviders ?? [])
        {
            string path = Path.GetFullPath(spec.ProviderPath, Path.GetDirectoryName(policyFull)!);
            RequireFile(path, "Vertex-color layout provider");
            string hash = FileSha(path);
            RequireHash(hash, spec.ExpectedProviderSha256, "Vertex-color layout provider");
            FLVER2 provider = FLVER2.Read(path);
            if (template.Header.Version != 0x20021 || provider.Header.Version != 0x20021
                || spec.TemplateMeshIndex < 0 || spec.TemplateMeshIndex >= template.Meshes.Count
                || spec.ProviderLayoutIndex < 0 || spec.ProviderLayoutIndex >= provider.BufferLayouts.Count)
                throw new InvalidDataException("Vertex-color stream requires exact NR inputs and valid indices.");
            var layout = provider.BufferLayouts[spec.ProviderLayoutIndex];
            var mesh = template.Meshes[spec.TemplateMeshIndex];
            if (layout.Count != 1 || layout[0].Semantic != FLVER.LayoutSemantic.VertexColor
                || SemanticCounts(mesh.VertexBuffers, template.BufferLayouts).GetValueOrDefault(FLVER.LayoutSemantic.VertexColor) != 0)
                throw new InvalidDataException("Vertex-color provider must supply one dedicated, previously absent native color stream.");
            if (spec.ProviderUvLayoutIndex is int uvIndex)
            {
                if (uvIndex < 0 || uvIndex >= provider.BufferLayouts.Count)
                    throw new InvalidDataException("Native color/UV provider index is invalid.");
                var uv = provider.BufferLayouts[uvIndex];
                var targets = mesh.VertexBuffers.Where(b => template.BufferLayouts[b.LayoutIndex].Count == 1
                    && template.BufferLayouts[b.LayoutIndex][0].Semantic == FLVER.LayoutSemantic.UV).ToArray();
                if (targets.Length != 1 || uv.Count != 1 || uv[0].Semantic != FLVER.LayoutSemantic.UV
                    || uv[0].Type != FLVER.LayoutType.Short4
                    || template.BufferLayouts[targets[0].LayoutIndex][0].Type != uv[0].Type
                    || !provider.Meshes.Any(m => m.VertexBuffers.Any(b => b.LayoutIndex == uvIndex)
                        && m.VertexBuffers.Any(b => b.LayoutIndex == spec.ProviderLayoutIndex)))
                    throw new InvalidDataException("Color and dual-UV streams must coexist in an actual native provider mesh.");
                targets[0].LayoutIndex = template.BufferLayouts.Count;
                template.BufferLayouts.Add(CloneLayout(uv));
            }
            mesh.VertexBuffers.Add(new FLVER2.VertexBuffer(template.BufferLayouts.Count));
            template.BufferLayouts.Add(CloneLayout(layout));
            var streams = mesh.VertexBuffers.SelectMany(b => template.BufferLayouts[b.LayoutIndex]).Select(m => m.Stream).ToArray();
            if (streams.Distinct().Count() != streams.Length)
                throw new InvalidDataException("Native color stream collides with an existing template stream.");
            uvLayoutProviders.Add((path, hash));
        }
        // A source mesh whose streams the main template has no mesh for (ER DLC 3-UV art meshes) takes the exact
        // layout of a real NR mesh that owns them; the provider's buffer layouts are appended to the template table.
        foreach (SfxMeshLayoutProvider spec in policy.MeshLayoutProviders ?? [])
        {
            string path = Path.GetFullPath(spec.ProviderPath, Path.GetDirectoryName(policyFull)!);
            RequireFile(path, "Mesh layout provider");
            string hash = FileSha(path);
            RequireHash(hash, spec.ExpectedProviderSha256, "Mesh layout provider");
            FLVER2 provider = FLVER2.Read(path);
            if (template.Header.Version != 0x20021 || provider.Header.Version != 0x20021
                || spec.ProviderMeshIndex < 0 || spec.ProviderMeshIndex >= provider.Meshes.Count)
                throw new InvalidDataException("Mesh layout provider requires NR 131105 inputs and a valid mesh index.");
            var providerMesh = provider.Meshes[spec.ProviderMeshIndex];
            if (providerMesh.VertexBuffers.Count == 0 || providerMesh.VertexBuffers.Any(buffer => buffer.EdgeCompressed))
                throw new InvalidDataException("Mesh layout provider mesh has no plain vertex buffers.");
            var appended = new FLVER2.Mesh();
            foreach (var buffer in providerMesh.VertexBuffers)
            {
                appended.VertexBuffers.Add(new FLVER2.VertexBuffer(template.BufferLayouts.Count));
                template.BufferLayouts.Add(CloneLayout(provider.BufferLayouts[buffer.LayoutIndex]));
            }
            template.Meshes.Add(appended);
            uvLayoutProviders.Add((path, hash));
        }
        // Explicit opt-in: a template with a second tangent stream gets a copy of the source's only tangent.
        foreach (SfxLayoutMeshSpec spec in policy.Meshes.Where(spec => spec.DuplicateTangent))
            foreach (var vertex in source.Meshes[spec.SourceMeshIndex].Vertices)
            {
                if (vertex.Tangents.Count != 1)
                    throw new InvalidDataException("DuplicateTangent requires exactly one source tangent.");
                vertex.Tangents.Add(vertex.Tangents[0]);
            }
        // Explicit opt-in, the inverse: a source second tangent no NR layout holds is removed (Friede scythe ).
        foreach (SfxLayoutMeshSpec spec in policy.Meshes.Where(spec => spec.DropSecondTangent))
            foreach (var vertex in source.Meshes[spec.SourceMeshIndex].Vertices)
            {
                if (vertex.Tangents.Count != 2)
                    throw new InvalidDataException("DropSecondTangent requires exactly two source tangents.");
                vertex.Tangents.RemoveAt(1);
            }
        // Explicit opt-in: every UV is quantized up front exactly as the writer stores it in the template member that
        // receives it (ER UByte4Norm art UVs moving into NR Short4), so the strict readback below still holds.
        foreach (SfxLayoutMeshSpec spec in policy.Meshes.Where(spec => spec.RequantizeUVs))
        {
            float uvFactor = template.Header.Version >= 0x2000E ? 2048 : 1024;
            var members = template.Meshes[spec.TemplateMeshIndex].VertexBuffers
                .SelectMany(buffer => template.BufferLayouts[buffer.LayoutIndex])
                .Where(member => member.Semantic == FLVER.LayoutSemantic.UV)
                .SelectMany(member => ConsumesTwoValues(member.Type) ? new[] { member.Type, member.Type } : new[] { member.Type })
                .ToArray();
            foreach (var vertex in source.Meshes[spec.SourceMeshIndex].Vertices)
            {
                if (vertex.UVs.Count != members.Length)
                    throw new InvalidDataException("RequantizeUVs requires the source UV count to equal the template's.");
                for (int k = 0; k < members.Length; k++)
                {
                    Vector3 uv = vertex.UVs[k];
                    vertex.UVs[k] = members[k] switch
                    {
                        FLVER.LayoutType.Float2 or FLVER.LayoutType.Float4 => new Vector3(uv.X, uv.Y, 0),
                        FLVER.LayoutType.UByte4Norm => new Vector3((byte)Math.Round(uv.X * 255f), (byte)Math.Round(uv.Y * 255f), 0) / 255f,
                        FLVER.LayoutType.Short2 or FLVER.LayoutType.Short4 => Quantize(uv * uvFactor, uvFactor),
                        _ => throw new InvalidDataException("RequantizeUVs does not support template UV type " + members[k] + ".")
                    };
                }
            }
        }
        // A rigid weighted ER mesh can retain its animated source rig in NR:
        // normalize its exactly-one-bone assignment into NR's unweighted indices.
        // No blended weights, local bone palettes, or inferred bindings qualify.
        var rigidWeightBindings = new Dictionary<int, int[]>();
        foreach (SfxLayoutMeshSpec spec in policy.Meshes.Where(spec => spec.RigidWeightsToNativeIndices))
        {
            var mesh = source.Meshes[spec.SourceMeshIndex];
            if (!spec.RigidBoneIndicesFromNormalW || !mesh.UseBoneWeights
                || template.Header.Version != 0x20021 || mesh.BoneIndices.Count != 0)
                throw new InvalidDataException("Rigid weighted conversion requires explicit NR rigid mode and a direct source bone namespace.");
            var indices = new int[mesh.Vertices.Count];
            for (int vi = 0; vi < mesh.Vertices.Count; vi++)
            {
                var vertex = mesh.Vertices[vi];
                int selected = -1;
                for (int wi = 0; wi < 4; wi++)
                {
                    float weight = vertex.BoneWeights[wi];
                    if (weight == 0f) continue;
                    if (weight != 1f || selected != -1)
                        throw new InvalidDataException("Rigid weighted conversion rejects blended or malformed weights.");
                    selected = vertex.BoneIndices[wi];
                }
                if (selected < 0 || selected >= source.Nodes.Count || selected > ushort.MaxValue)
                    throw new InvalidDataException("Rigid weighted vertex does not reference one valid source node.");
                indices[vi] = selected;
                vertex.NormalW = selected;
            }
            mesh.UseBoneWeights = false;
            rigidWeightBindings.Add(spec.SourceMeshIndex, indices);
        }
        // Explicit opt-in: trailing source colors past the template's count are cut before the snapshot. Only for
        // callers that retarget the mesh onto the template material, which never reads them (weaponport, :
        // ER wp_a_0306/0634 carry 2 colors, NR SFX template wp_a_0617 has 1).
        foreach (SfxLayoutMeshSpec spec in policy.Meshes.Where(spec => spec.KeepVertexColors >= 0))
        {
            if (spec.IntroduceWhiteVertexColor || spec.KeepVertexColors < 1)
                throw new InvalidDataException("KeepVertexColors requires at least one retained color and no color introduction.");
            foreach (var vertex in source.Meshes[spec.SourceMeshIndex].Vertices)
                if (vertex.Colors.Count > spec.KeepVertexColors)
                    vertex.Colors.RemoveRange(spec.KeepVertexColors, vertex.Colors.Count - spec.KeepVertexColors);
        }
        string stableBefore = Fingerprint(StableSourceSnapshot(source, policyByMesh));
        var meshReports = new List<object>();

        foreach (SfxLayoutMeshSpec spec in policy.Meshes.OrderBy(value => value.SourceMeshIndex))
        {
            if (spec.TemplateMeshIndex < 0 || spec.TemplateMeshIndex >= template.Meshes.Count)
                throw new InvalidDataException("TemplateMeshIndex is out of range: " + spec.TemplateMeshIndex + ".");
            if (spec.AllowedDroppedSemantics is null || spec.AllowedIntroducedSemantics is null)
                throw new InvalidDataException("Every mesh policy must declare both semantic allowlists.");

            FLVER2.Mesh sourceMesh = source.Meshes[spec.SourceMeshIndex];
            FLVER2.Mesh templateMesh = template.Meshes[spec.TemplateMeshIndex];
            var templateBuffers = templateMesh.VertexBuffers.ToArray();
            if (templateMesh.VertexBuffers.Count == 0)
                throw new InvalidDataException("Template mesh has no vertex buffers: " + spec.TemplateMeshIndex + ".");
            if (templateMesh.VertexBuffers.Any(buffer => buffer.EdgeCompressed))
                throw new InvalidDataException("Edge-compressed template buffers are not supported.");

            Dictionary<FLVER.LayoutSemantic, int> sourceCounts = SemanticCounts(sourceMesh.VertexBuffers, source.BufferLayouts);
            Dictionary<FLVER.LayoutSemantic, int> templateCounts = SemanticCounts(templateBuffers, template.BufferLayouts);
            HashSet<FLVER.LayoutSemantic> actualDropped = DeltaSemantics(sourceCounts, templateCounts);
            HashSet<FLVER.LayoutSemantic> actualIntroduced = DeltaSemantics(templateCounts, sourceCounts);
            HashSet<FLVER.LayoutSemantic> allowedDropped = ParseSemanticSet(spec.AllowedDroppedSemantics, "AllowedDroppedSemantics");
            HashSet<FLVER.LayoutSemantic> allowedIntroduced = ParseSemanticSet(spec.AllowedIntroducedSemantics, "AllowedIntroducedSemantics");

            foreach (FLVER.LayoutSemantic semantic in ProtectedGeometrySemantics)
            {
                int sourceCount = sourceCounts.GetValueOrDefault(semantic);
                int templateCount = templateCounts.GetValueOrDefault(semantic);
                if (semantic == FLVER.LayoutSemantic.Tangent && spec.DuplicateTangent && sourceCount == 1 && templateCount == 2)
                    continue;
                if (semantic == FLVER.LayoutSemantic.Tangent && spec.DropSecondTangent && sourceCount == 2 && templateCount == 1)
                    continue;
                if (sourceCount != templateCount)
                    throw new InvalidDataException($"Protected geometry semantic count changed for mesh {spec.SourceMeshIndex}: {semantic} {sourceCount}->{templateCount}.");
            }
            foreach (FLVER.LayoutSemantic semantic in sourceCounts.Keys.Union(templateCounts.Keys))
            {
                int sourceCount = sourceCounts.GetValueOrDefault(semantic);
                int templateCount = templateCounts.GetValueOrDefault(semantic);
                if (semantic == FLVER.LayoutSemantic.VertexColor && spec.KeepVertexColors == templateCount
                    && sourceCount > templateCount)
                    continue;
                if (semantic == FLVER.LayoutSemantic.Tangent && spec.DuplicateTangent && sourceCount == 1 && templateCount == 2)
                    continue;
                if (semantic == FLVER.LayoutSemantic.Tangent && spec.DropSecondTangent && sourceCount == 2 && templateCount == 1)
                    continue;
                if (sourceCount != 0 && templateCount != 0 && sourceCount != templateCount)
                    throw new InvalidDataException($"Partial semantic count conversion is not supported for mesh {spec.SourceMeshIndex}: {semantic} {sourceCount}->{templateCount}.");
            }
            if (!actualDropped.SetEquals(allowedDropped))
                throw new InvalidDataException("Dropped semantic allowlist mismatch for mesh " + spec.SourceMeshIndex
                    + ". Actual=" + JoinSemantics(actualDropped) + "; Policy=" + JoinSemantics(allowedDropped) + ".");
            if (!actualIntroduced.SetEquals(allowedIntroduced))
                throw new InvalidDataException("Introduced semantic allowlist mismatch for mesh " + spec.SourceMeshIndex
                    + ". Actual=" + JoinSemantics(actualIntroduced) + "; Policy=" + JoinSemantics(allowedIntroduced) + ".");

            if (spec.IntroduceWhiteVertexColor)
            {
                if (sourceCounts.GetValueOrDefault(FLVER.LayoutSemantic.VertexColor) != 0
                    || templateCounts.GetValueOrDefault(FLVER.LayoutSemantic.VertexColor) != 1
                    || !actualIntroduced.Contains(FLVER.LayoutSemantic.VertexColor)
                    || sourceMesh.Vertices.Any(vertex => vertex.Colors.Count != 0))
                    throw new InvalidDataException("White-color introduction requires an absent source color and exactly one explicitly introduced template color.");
                foreach (var vertex in sourceMesh.Vertices)
                    vertex.Colors.Add(new FLVER.VertexColor(1f, 1f, 1f, 1f));
            }
            ValidateVertexListCapacity(sourceMesh, templateCounts, spec.SourceMeshIndex);
            if (spec.RigidBoneIndicesFromNormalW)
            {
                var boneMembers = templateMesh.VertexBuffers.SelectMany(buffer => template.BufferLayouts[buffer.LayoutIndex])
                    .Where(member => member.Semantic == FLVER.LayoutSemantic.BoneIndices).ToArray();
                if (sourceMesh.UseBoneWeights || template.Header.Version != 0x20021
                    || boneMembers.Length != 1 || boneMembers[0].Type != FLVER.LayoutType.UShort2
                    || templateCounts.GetValueOrDefault(FLVER.LayoutSemantic.BoneWeights) != 0)
                    throw new InvalidDataException("Explicit NR rigid conversion requires an unweighted source and a 131105/UShort2 template.");
                foreach (var vertex in sourceMesh.Vertices)
                {
                    if (vertex.NormalW < 0 || vertex.NormalW >= source.Nodes.Count || vertex.NormalW > ushort.MaxValue)
                        throw new InvalidDataException("Rigid NormalW is not a declared model node.");
                    vertex.BoneIndices[0] = vertex.NormalW;
                    vertex.BoneIndices[1] = vertex.NormalW;
                    vertex.BoneIndices[2] = 0;
                    vertex.BoneIndices[3] = 0;
                }
            }
            FLVER2.VertexBuffer[] replacementBuffers = templateBuffers
                .Select((buffer, index) =>
                {
                    if (buffer.LayoutIndex < 0 || buffer.LayoutIndex >= template.BufferLayouts.Count)
                        throw new InvalidDataException("Template vertex-buffer layout index is out of range.");
                    return new FLVER2.VertexBuffer(buffer.LayoutIndex)
                    {
                        EdgeCompressed = false,
                        BufferIndex = index
                    };
                }).ToArray();

            meshReports.Add(new
            {
                spec.SourceMeshIndex,
                spec.TemplateMeshIndex,
                spec.RigidBoneIndicesFromNormalW,
                spec.RigidWeightsToNativeIndices,
                spec.IntroduceWhiteVertexColor,
                spec.KeepVertexColors,
                spec.DuplicateTangent,
                spec.DropSecondTangent,
                spec.RequantizeUVs,
                SourceVertexCount = sourceMesh.Vertices.Count,
                SourceBuffers = sourceMesh.VertexBuffers.Select(buffer => new { buffer.BufferIndex, buffer.LayoutIndex }).ToArray(),
                TemplateBuffers = templateMesh.VertexBuffers.Select(buffer => new { buffer.BufferIndex, buffer.LayoutIndex }).ToArray(),
                OutputBuffers = replacementBuffers.Select(buffer => new { buffer.BufferIndex, buffer.LayoutIndex }).ToArray(),
                SourceSemantics = SemanticReport(sourceCounts),
                TemplateSemantics = SemanticReport(templateCounts),
                DroppedSemantics = actualDropped.Select(value => value.ToString()).Order().ToArray(),
                IntroducedSemantics = actualIntroduced.Select(value => value.ToString()).Order().ToArray()
            });
            sourceMesh.VertexBuffers = replacementBuffers.ToList();
        }

        source.Header.Version = template.Header.Version;
        source.Header.Unk68 = template.Header.Unk68;
        source.Header.SpecialModifier = template.Header.SpecialModifier;
        source.Header.Unk74 = template.Header.Unk74;
        source.BufferLayouts = template.BufferLayouts.Select(CloneLayout).ToList();

        string expectedLayouts = Fingerprint(LayoutSnapshot(source.BufferLayouts));
        object expectedHeader = StructuralHeaderSnapshot(source.Header);
        int[][] expectedMeshLayouts = source.Meshes
            .Select(mesh => mesh.VertexBuffers.Select(buffer => buffer.LayoutIndex).ToArray()).ToArray();

        Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
        Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
        string temp = outputFull + ".tmp-" + Guid.NewGuid().ToString("N");
        try
        {
            source.Write(temp);
            FLVER2 readback = FLVER2.Read(temp);
            foreach (var spec in policy.Meshes.Where(spec => spec.IntroduceWhiteVertexColor))
                if (readback.Meshes[spec.SourceMeshIndex].Vertices.Any(vertex => vertex.Colors.Count != 1
                    || vertex.Colors[0].A != 1f || vertex.Colors[0].R != 1f
                    || vertex.Colors[0].G != 1f || vertex.Colors[0].B != 1f))
                    throw new InvalidDataException("Explicit white vertex-color readback mismatch.");
            if (!string.Equals(Fingerprint(StableSourceSnapshot(readback, policyByMesh)), stableBefore, StringComparison.Ordinal))
                throw new InvalidDataException("SFX-layout readback changed a protected source-owned semantic domain.");
            if (!string.Equals(Fingerprint(StructuralHeaderSnapshot(readback.Header)), Fingerprint(expectedHeader), StringComparison.Ordinal))
                throw new InvalidDataException("SFX-layout structural header readback mismatch.");
            if (!string.Equals(Fingerprint(LayoutSnapshot(readback.BufferLayouts)), expectedLayouts, StringComparison.Ordinal))
                throw new InvalidDataException("SFX-layout buffer-layout readback mismatch.");
            if (readback.Meshes.Count != expectedMeshLayouts.Length)
                throw new InvalidDataException("SFX-layout mesh count changed on readback.");

            for (int meshIndex = 0; meshIndex < readback.Meshes.Count; meshIndex++)
            {
                if (rigidWeightBindings.TryGetValue(meshIndex, out var sourceRigidIndices))
                {
                    var mesh = readback.Meshes[meshIndex];
                    if (mesh.UseBoneWeights || mesh.Vertices.Count != sourceRigidIndices.Length
                        || mesh.Vertices.Where((v, i) => v.NormalW != sourceRigidIndices[i]
                            || v.BoneIndices[0] != sourceRigidIndices[i]
                            || v.BoneIndices[1] != sourceRigidIndices[i]).Any())
                        throw new InvalidDataException("Original rigid source-bone assignment was not preserved.");
                }
                if (policyByMesh[meshIndex].RigidBoneIndicesFromNormalW)
                {
                    foreach (var vertex in readback.Meshes[meshIndex].Vertices)
                        if (vertex.BoneIndices[0] != vertex.NormalW || vertex.BoneIndices[1] != vertex.NormalW
                            || vertex.BoneIndices[2] != 0 || vertex.BoneIndices[3] != 0)
                            throw new InvalidDataException("Explicit NR rigid bone-index readback mismatch.");
                }
                FLVER2.VertexBuffer[] buffers = readback.Meshes[meshIndex].VertexBuffers.ToArray();
                int[] actualLayouts = buffers.Select(buffer => buffer.LayoutIndex).ToArray();
                if (!actualLayouts.SequenceEqual(expectedMeshLayouts[meshIndex]))
                    throw new InvalidDataException("SFX-layout mesh buffer sequence mismatch at mesh " + meshIndex + ".");
                if (buffers.Any(buffer => buffer.EdgeCompressed)
                    || buffers.Select(buffer => buffer.BufferIndex).Where((value, index) => value != index).Any())
                    throw new InvalidDataException("SFX-layout mesh buffer indexing mismatch at mesh " + meshIndex + ".");
            }
            if (!string.Equals(FileSha(sourceFull), sourceSha, StringComparison.OrdinalIgnoreCase)
                || !string.Equals(FileSha(templateFull), templateSha, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("A protected SFX-layout input changed during execution.");

            foreach (var provider in uvLayoutProviders)
                if (!string.Equals(FileSha(provider.Path), provider.Sha256, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("UV layout provider changed during conversion.");
            File.Move(temp, outputFull, true);
            object report = new
            {
                Schema = "EldenNR.FlverMergeTool.SfxLayoutConvertReport.v1",
                Source = new { Path = sourceFull, Sha256 = sourceSha, Summary = ModelSummary(FLVER2.Read(sourceFull)) },
                Template = new { Path = templateFull, Sha256 = templateSha, Summary = ModelSummary(template) },
                Policy = new { Path = policyFull, Sha256 = FileSha(policyFull) },
                Output = new { Path = outputFull, Sha256 = FileSha(outputFull), Summary = ModelSummary(readback) },
                UvLayoutOverrides = policy.UvLayoutOverrides,
                VertexColorLayoutProviders = policy.VertexColorLayoutProviders,
                MeshLayoutProviders = policy.MeshLayoutProviders,
                Meshes = meshReports,
                Verification = new
                {
                    ParsedReadback = true,
                    ProtectedSourceDomainsPreserved = true,
                    ProtectedGeometrySemanticsPreserved = ProtectedGeometrySemantics.Select(value => value.ToString()).Order().ToArray(),
                    StructuralHeaderMatchesTemplate = true,
                    CompleteTemplateLayoutTableInstalled = true,
                    DeclaredTemplateMeshBuffersInstalled = true,
                    EverySemanticDeltaExplicitlyAllowed = true,
                    SourceNodesAndSkeletonPreserved = true,
                    SourceMaterialsTexturesAndGxPreserved = true,
                    ProtectedInputsUnchanged = true
                }
            };
            File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
            Console.WriteLine($"FlverSfxLayoutConvert|Meshes={readback.Meshes.Count}|Output={outputFull}|Report={reportFull}");
            return 0;
        }
        catch (Exception exception)
        {
            string failedOutput = outputFull + ".failed.flver";
            if (File.Exists(temp)) File.Move(temp, failedOutput, true);
            object failure = new
            {
                Schema = "EldenNR.FlverMergeTool.SfxLayoutConvertFailure.v1",
                Error = exception.Message,
                FailedOutput = File.Exists(failedOutput) ? new { Path = failedOutput, Sha256 = FileSha(failedOutput) } : null,
                Source = new { Path = sourceFull, Sha256 = sourceSha },
                Template = new { Path = templateFull, Sha256 = templateSha },
                Policy = new { Path = policyFull, Sha256 = FileSha(policyFull) }
            };
            File.WriteAllText(reportFull + ".failure.json", JsonSerializer.Serialize(failure, new JsonSerializerOptions { WriteIndented = true }));
            throw;
        }
        finally
        {
            if (File.Exists(temp)) File.Delete(temp);
        }
    }

    private static FLVER2.BufferLayout CloneLayout(FLVER2.BufferLayout source)
    {
        var result = new FLVER2.BufferLayout();
        foreach (FLVER.LayoutMember member in source)
            result.Add(new FLVER.LayoutMember(member.Type, member.Semantic, member.Index, member.Stream, member.SpecialModifier));
        return result;
    }

    private static Dictionary<FLVER.LayoutSemantic, int> SemanticCounts(IEnumerable<FLVER2.VertexBuffer> buffers, List<FLVER2.BufferLayout> layouts)
    {
        var result = new Dictionary<FLVER.LayoutSemantic, int>();
        foreach (FLVER2.VertexBuffer buffer in buffers)
        {
            if (buffer.LayoutIndex < 0 || buffer.LayoutIndex >= layouts.Count)
                throw new InvalidDataException("Vertex-buffer layout index is out of range: " + buffer.LayoutIndex + ".");
            foreach (FLVER.LayoutMember member in layouts[buffer.LayoutIndex])
            {
                int count = member.Semantic == FLVER.LayoutSemantic.UV && ConsumesTwoValues(member.Type) ? 2 : 1;
                result[member.Semantic] = result.GetValueOrDefault(member.Semantic) + count;
            }
        }
        return result;
    }

    private static Vector3 Quantize(Vector3 scaled, float uvFactor) =>
        new Vector3((short)Math.Round(scaled.X), (short)Math.Round(scaled.Y), 0) / uvFactor;

    private static bool ConsumesTwoValues(FLVER.LayoutType type) => type is
        FLVER.LayoutType.Float4 or FLVER.LayoutType.UByte4Norm or FLVER.LayoutType.Short4 or FLVER.LayoutType.Half4;

    private static HashSet<FLVER.LayoutSemantic> DeltaSemantics(
        Dictionary<FLVER.LayoutSemantic, int> left,
        Dictionary<FLVER.LayoutSemantic, int> right) =>
        left.Keys.Union(right.Keys)
            .Where(semantic => left.GetValueOrDefault(semantic) > right.GetValueOrDefault(semantic))
            .ToHashSet();

    private static HashSet<FLVER.LayoutSemantic> ParseSemanticSet(IEnumerable<string> values, string label)
    {
        var result = new HashSet<FLVER.LayoutSemantic>();
        foreach (string value in values)
        {
            if (!Enum.TryParse(value, true, out FLVER.LayoutSemantic semantic)
                || !Enum.IsDefined(typeof(FLVER.LayoutSemantic), semantic))
                throw new InvalidDataException(label + " contains an unsupported semantic: " + value + ".");
            if (!result.Add(semantic))
                throw new InvalidDataException(label + " contains a duplicate semantic: " + value + ".");
        }
        return result;
    }

    private static void ValidateVertexListCapacity(
        FLVER2.Mesh mesh,
        Dictionary<FLVER.LayoutSemantic, int> required,
        int meshIndex)
    {
        int uvCount = required.GetValueOrDefault(FLVER.LayoutSemantic.UV);
        int tangentCount = required.GetValueOrDefault(FLVER.LayoutSemantic.Tangent);
        int colorCount = required.GetValueOrDefault(FLVER.LayoutSemantic.VertexColor);
        for (int vertexIndex = 0; vertexIndex < mesh.Vertices.Count; vertexIndex++)
        {
            FLVER.Vertex vertex = mesh.Vertices[vertexIndex];
            if (vertex.UVs.Count < uvCount || vertex.Tangents.Count < tangentCount || vertex.Colors.Count < colorCount)
                throw new InvalidDataException($"Mesh {meshIndex} vertex {vertexIndex} cannot satisfy the template's list-valued semantics.");
        }
    }

    private static object StableSourceSnapshot(FLVER2 model, Dictionary<int, SfxLayoutMeshSpec> policyByMesh) => new
    {
        Header = new
        {
            model.Header.BigEndian,
            Min = Vector3Bits(model.Header.BoundingBoxMin),
            Max = Vector3Bits(model.Header.BoundingBoxMax),
            model.Header.Unicode,
            model.Header.Unk4A,
            model.Header.Unk4B,
            model.Header.Unk4C,
            model.Header.Unk5C,
            model.Header.Unk5D
        },
        Dummies = model.Dummies.Select(DummySnapshot).ToArray(),
        Materials = model.Materials.Select(MaterialSnapshot).ToArray(),
        GXLists = model.GXLists.Select(GxSnapshot).ToArray(),
        Nodes = model.Nodes.Select(NodeSnapshot).ToArray(),
        Meshes = model.Meshes.Select((mesh, index) =>
        {
            HashSet<FLVER.LayoutSemantic> dropped = ParseSemanticSet(
                policyByMesh[index].AllowedDroppedSemantics, "AllowedDroppedSemantics");
            if (policyByMesh[index].RigidBoneIndicesFromNormalW)
                dropped.Add(FLVER.LayoutSemantic.BoneIndices);
            if (policyByMesh[index].IntroduceWhiteVertexColor)
                dropped.Add(FLVER.LayoutSemantic.VertexColor);
            return new
            {
                mesh.UseBoneWeights,
                mesh.MaterialIndex,
                mesh.NodeIndex,
                BoneIndices = mesh.BoneIndices.ToArray(),
                Bounds = mesh.BoundingBox is null ? null : new
                {
                    Min = Vector3Bits(mesh.BoundingBox.Min),
                    Max = Vector3Bits(mesh.BoundingBox.Max),
                    Unk = Vector3Bits(mesh.BoundingBox.Unk)
                },
                Faces = mesh.FaceSets.Select(face => new
                {
                    Flags = (uint)face.Flags,
                    face.TriangleStrip,
                    face.CullBackfaces,
                    face.Unk06,
                    Indices = IntsSha(face.Indices)
                }).ToArray(),
                Vertices = mesh.Vertices.Select(vertex => ProtectedVertexSnapshot(vertex, dropped)).ToArray()
            };
        }).ToArray(),
        BaseSkeleton = model.Skeletons?.BaseSkeleton.Select(BoneSnapshot).ToArray() ?? [],
        AllSkeletons = model.Skeletons?.AllSkeletons.Select(BoneSnapshot).ToArray() ?? []
    };

    private static object ProtectedVertexSnapshot(FLVER.Vertex vertex, HashSet<FLVER.LayoutSemantic> dropped) => new
    {
        Position = Vector3Bits(vertex.Position),
        BoneWeights = dropped.Contains(FLVER.LayoutSemantic.BoneWeights)
            ? null : Enumerable.Range(0, 4).Select(index => FloatBits(vertex.BoneWeights[index])).ToArray(),
        BoneIndices = dropped.Contains(FLVER.LayoutSemantic.BoneIndices)
            ? null : Enumerable.Range(0, 4).Select(index => vertex.BoneIndices[index]).ToArray(),
        Normal = Vector3Bits(vertex.Normal),
        vertex.NormalW,
        UVs = vertex.UVs.Select(Vector3Bits).ToArray(),
        Tangents = vertex.Tangents.Select(Vector4Bits).ToArray(),
        Bitangent = dropped.Contains(FLVER.LayoutSemantic.Bitangent) ? null : Vector4Bits(vertex.Bitangent),
        Colors = dropped.Contains(FLVER.LayoutSemantic.VertexColor)
            ? null : vertex.Colors.Select(color => new[] { FloatBits(color.A), FloatBits(color.R), FloatBits(color.G), FloatBits(color.B) }).ToArray()
    };

    private static object StructuralHeaderSnapshot(FLVER2.FLVERHeader header) => new
    {
        header.Version,
        header.Unk68,
        header.SpecialModifier,
        header.Unk74
    };

    private static object LayoutSnapshot(IEnumerable<FLVER2.BufferLayout> layouts) => layouts.Select(layout => new
    {
        layout.Size,
        Members = layout.Select(member => new
        {
            member.Stream,
            member.SpecialModifier,
            Type = (int)member.Type,
            Semantic = (int)member.Semantic,
            member.Index,
            member.Size
        }).ToArray()
    }).ToArray();

    private static object ModelSummary(FLVER2 model) => new
    {
        Header = StructuralHeaderSnapshot(model.Header),
        Counts = new
        {
            Dummies = model.Dummies.Count,
            Materials = model.Materials.Count,
            GXLists = model.GXLists.Count,
            Nodes = model.Nodes.Count,
            Meshes = model.Meshes.Count,
            BufferLayouts = model.BufferLayouts.Count,
            BaseSkeleton = model.Skeletons?.BaseSkeleton.Count ?? 0,
            AllSkeletons = model.Skeletons?.AllSkeletons.Count ?? 0
        },
        Meshes = model.Meshes.Select((mesh, index) => new
        {
            Index = index,
            Vertices = mesh.Vertices.Count,
            Buffers = mesh.VertexBuffers.Select(buffer => new { buffer.BufferIndex, buffer.LayoutIndex, buffer.EdgeCompressed }).ToArray()
        }).ToArray()
    };

    private static object SemanticReport(Dictionary<FLVER.LayoutSemantic, int> values) => values
        .OrderBy(pair => pair.Key.ToString()).Select(pair => new { Semantic = pair.Key.ToString(), pair.Value }).ToArray();
    private static string JoinSemantics(IEnumerable<FLVER.LayoutSemantic> values) =>
        string.Join(",", values.Select(value => value.ToString()).Order());

    private static object DummySnapshot(FLVER.Dummy value) => new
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

    private static object MaterialSnapshot(FLVER2.Material value) => new
    {
        value.Name,
        value.MTD,
        value.GXIndex,
        value.Index,
        Textures = value.Textures.Select(texture => new
        {
            texture.ParamName,
            texture.Path,
            TilingScale = Vector2Bits(texture.TilingScale),
            TilingTypeU = (int)texture.TilingTypeU,
            TilingTypeV = (int)texture.TilingTypeV,
            Unk14 = FloatBits(texture.Unk14),
            Unk18 = FloatBits(texture.Unk18),
            Unk1C = FloatBits(texture.Unk1C)
        }).ToArray()
    };

    private static object GxSnapshot(FLVER2.GXList value) => new
    {
        value.TerminatorID,
        value.TerminatorLength,
        Items = value.Select(item => new { item.ID, item.Unk04, Data = BytesSha(item.Data) }).ToArray()
    };

    private static object NodeSnapshot(FLVER.Node value) => new
    {
        value.Name,
        value.ParentIndex,
        value.FirstChildIndex,
        value.NextSiblingIndex,
        value.PreviousSiblingIndex,
        Translation = Vector3Bits(value.Translation),
        Rotation = Vector3Bits(value.Rotation),
        Scale = Vector3Bits(value.Scale),
        Min = Vector3Bits(value.BoundingBoxMin),
        Max = Vector3Bits(value.BoundingBoxMax),
        Flags = (int)value.Flags
    };

    private static object BoneSnapshot(FLVER2.SkeletonSet.Bone value) => new
    {
        value.ParentIndex,
        value.FirstChildIndex,
        value.NextSiblingIndex,
        value.PreviousSiblingIndex,
        value.NodeIndex
    };

    private static void RequireFile(string path, string label)
    {
        if (!File.Exists(path)) throw new FileNotFoundException(label + " does not exist: " + path, path);
    }

    private static void RequireDistinct(string left, string right, string leftLabel, string rightLabel)
    {
        if (string.Equals(left, right, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"{leftLabel} path must differ from the {rightLabel} input.");
    }

    private static void RequireHash(string actual, string expected, string label)
    {
        if (!string.Equals(actual, expected, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"{label} SHA-256 mismatch. Expected {expected}, got {actual}.");
    }

    private static int FloatBits(float value) => BitConverter.SingleToInt32Bits(value);
    private static int[] Vector2Bits(Vector2 value) => [FloatBits(value.X), FloatBits(value.Y)];
    private static int[] Vector3Bits(Vector3 value) => [FloatBits(value.X), FloatBits(value.Y), FloatBits(value.Z)];
    private static int[] Vector4Bits(Vector4 value) => [FloatBits(value.X), FloatBits(value.Y), FloatBits(value.Z), FloatBits(value.W)];
    private static string Fingerprint(object value) => BytesSha(Encoding.UTF8.GetBytes(JsonSerializer.Serialize(value)));
    private static string BytesSha(byte[] value) => Convert.ToHexString(SHA256.HashData(value));
    private static string IntsSha(IEnumerable<int> values)
    {
        using var stream = new MemoryStream();
        using (var writer = new BinaryWriter(stream, Encoding.UTF8, true))
            foreach (int value in values) writer.Write(value);
        return BytesSha(stream.ToArray());
    }
    private static string FileSha(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream));
    }
}

public sealed record SfxLayoutConvertPolicy(
    string Schema,
    string ExpectedSourceSha256,
    string ExpectedTemplateSha256,
    int ExpectedSourceVersion,
    int ExpectedTemplateVersion,
    int ExpectedSourceNodeCount,
    int ExpectedSourceMeshCount,
    int ExpectedSourceLayoutCount,
    int ExpectedTemplateNodeCount,
    int ExpectedTemplateMeshCount,
    int ExpectedTemplateLayoutCount,
    List<SfxLayoutMeshSpec> Meshes,
    List<SfxUvLayoutOverride>? UvLayoutOverrides = null,
    List<SfxVertexColorLayoutProvider>? VertexColorLayoutProviders = null,
    List<SfxMeshLayoutProvider>? MeshLayoutProviders = null);

// A whole native NR mesh layout appended as template mesh ExpectedTemplateMeshCount + k (k = list position).
public sealed record SfxMeshLayoutProvider(
    string ProviderPath,
    string ExpectedProviderSha256,
    int ProviderMeshIndex);

public sealed record SfxVertexColorLayoutProvider(
    string ProviderPath,
    string ExpectedProviderSha256,
    int ProviderLayoutIndex,
    int TemplateMeshIndex,
    int? ProviderUvLayoutIndex = null);

public sealed record SfxUvLayoutOverride(
    string ProviderPath,
    string ExpectedProviderSha256,
    int ProviderLayoutIndex,
    int TemplateLayoutIndex);

public sealed record SfxLayoutMeshSpec(
    int SourceMeshIndex,
    int TemplateMeshIndex,
    List<string> AllowedDroppedSemantics,
    List<string> AllowedIntroducedSemantics,
    bool RigidBoneIndicesFromNormalW = false,
    bool IntroduceWhiteVertexColor = false,
    bool RigidWeightsToNativeIndices = false,
    int KeepVertexColors = -1,
    bool DuplicateTangent = false,
    bool RequantizeUVs = false,
    bool DropSecondTangent = false);
