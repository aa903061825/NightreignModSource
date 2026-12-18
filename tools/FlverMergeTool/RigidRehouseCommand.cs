using SoulsFormats;
using System.Numerics;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

public static class RigidRehouseCommand
{
    public static int Run(string containerPath, string visualPath, string policyPath, string outputPath, string reportPath)
    {
        string containerFull = Path.GetFullPath(containerPath);
        string visualFull = Path.GetFullPath(visualPath);
        string policyFull = Path.GetFullPath(policyPath);
        string outputFull = Path.GetFullPath(outputPath);
        string reportFull = Path.GetFullPath(reportPath);

        RequireFile(containerFull, "Container FLVER");
        RequireFile(visualFull, "Visual FLVER");
        RequireFile(policyFull, "Rigid-rehouse policy");

        RigidRehousePolicy policy = JsonSerializer.Deserialize<RigidRehousePolicy>(
            File.ReadAllText(policyFull), new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
            ?? throw new InvalidDataException("Rigid-rehouse policy is empty.");
        if (!string.Equals(policy.Schema, "EldenNR.FlverMergeTool.RigidRehousePolicy.v1", StringComparison.Ordinal))
            throw new InvalidDataException("Unsupported rigid-rehouse policy schema: " + policy.Schema);
        if (policy.Meshes.Count == 0)
            throw new InvalidDataException("Rigid-rehouse policy must map at least one mesh.");
        if (policy.Meshes.Select(value => value.MeshIndex).Distinct().Count() != policy.Meshes.Count)
            throw new InvalidDataException("Rigid-rehouse policy contains duplicate mesh indices.");
        if (policy.NodeRenames.Select(value => value.From).Distinct(StringComparer.Ordinal).Count() != policy.NodeRenames.Count)
            throw new InvalidDataException("Rigid-rehouse policy contains duplicate node-rename sources.");

        string containerSha = FileSha(containerFull);
        string visualSha = FileSha(visualFull);
        RequireHash(containerSha, policy.ExpectedContainerSha256, "Container");
        RequireHash(visualSha, policy.ExpectedVisualSha256, "Visual");

        FLVER2 container = FLVER2.Read(containerFull);
        FLVER2 visual = FLVER2.Read(visualFull);
        if (container.Nodes.Count != policy.ExpectedContainerNodeCount
            || container.Dummies.Count != policy.ExpectedContainerDummyCount
            || visual.Nodes.Count != policy.ExpectedVisualNodeCount
            || visual.Meshes.Count != policy.ExpectedVisualMeshCount)
            throw new InvalidDataException("Rigid-rehouse count gate failed.");
        if (policy.Meshes.Count != visual.Meshes.Count
            || policy.Meshes.Select(value => value.MeshIndex).Order().Where((value, index) => value != index).Any())
            throw new InvalidDataException("Rigid-rehouse policy must map every visual mesh exactly once.");

        object containerBefore = ContainerSummary(container);
        object visualBefore = VisualSummary(visual);
        Dictionary<string, string> geometryBefore = DomainFingerprints(GeometrySnapshot(visual));
        var changes = new List<object>();
        var defaultTargetBindings = new Dictionary<int, int>();
        var vertexTargetBindings = new Dictionary<int, int[]>();

        foreach (RigidMeshSpec spec in policy.Meshes.OrderBy(value => value.MeshIndex))
        {
            FLVER2.Mesh mesh = visual.Meshes[spec.MeshIndex];
            string sourceNode = NodeName(visual, mesh.NodeIndex);
            if (!string.Equals(sourceNode, spec.ExpectedSourceNode, StringComparison.Ordinal))
                throw new InvalidDataException($"Mesh {spec.MeshIndex} source node mismatch: expected '{spec.ExpectedSourceNode}', got '{sourceNode}'.");
            if (spec.BoneMappings.Count == 0)
                throw new InvalidDataException("Mesh " + spec.MeshIndex + " has no source-bone mappings.");
            if (spec.BoneMappings.Select(value => value.SourceVisualNode).Distinct(StringComparer.Ordinal).Count() != spec.BoneMappings.Count)
                throw new InvalidDataException("Mesh " + spec.MeshIndex + " contains duplicate source-bone mappings.");

            int defaultTargetNode = ResolveNode(container, spec.DefaultTargetContainerNode);
            var sourceToTarget = spec.BoneMappings.ToDictionary(
                mapping => ResolveNode(visual, mapping.SourceVisualNode),
                mapping => ResolveNode(container, mapping.TargetContainerNode));
            int[] vertexTargets = new int[mesh.Vertices.Count];
            var overrides = new Dictionary<int, int>();
            foreach (var fix in spec.InvalidRigidBindings ?? new List<InvalidRigidBindingSpec>())
            {
                if (mesh.UseBoneWeights || fix.ExpectedNormalW < visual.Nodes.Count || fix.ExpectedNormalW < 0
                    || fix.VertexIndices.Count == 0 || fix.VertexIndices.Distinct().Count() != fix.VertexIndices.Count)
                    throw new InvalidDataException("Invalid rigid-binding override declaration.");
                int[] actual = Enumerable.Range(0, mesh.Vertices.Count)
                    .Where(i => mesh.Vertices[i].NormalW == fix.ExpectedNormalW).ToArray();
                if (!actual.SequenceEqual(fix.VertexIndices.Order()))
                    throw new InvalidDataException("Rigid-binding override vertex set mismatch.");
                int mapped = ResolveNode(container, fix.TargetContainerNode);
                foreach (int i in actual)
                    if (!overrides.TryAdd(i, mapped))
                        throw new InvalidDataException("Duplicate rigid-binding override.");
            }
            // Explicit repair only: one positive non-unit weight on one bone.
            // Blended and missing weights remain unsupported by rigid-rehouse.
            foreach (var fix in spec.NonUnitRigidWeights ?? new List<NonUnitRigidWeightSpec>())
            {
                float weight = BitConverter.Int32BitsToSingle(fix.ExpectedWeightBits);
                if (!mesh.UseBoneWeights || !(weight > 0f && weight < 1f)
                    || fix.ExpectedSourceBone < 0 || fix.ExpectedSourceBone >= visual.Nodes.Count
                    || fix.VertexIndices.Count == 0
                    || fix.VertexIndices.Distinct().Count() != fix.VertexIndices.Count)
                    throw new InvalidDataException("Invalid non-unit rigid weight declaration.");
                int[] actual = Enumerable.Range(0, mesh.Vertices.Count).Where(i =>
                {
                    var v = mesh.Vertices[i];
                    var active = Enumerable.Range(0, 4).Where(k => v.BoneWeights[k] != 0f).ToArray();
                    return active.Length == 1 && v.BoneIndices[active[0]] == fix.ExpectedSourceBone
                        && BitConverter.SingleToInt32Bits(v.BoneWeights[active[0]]) == fix.ExpectedWeightBits;
                }).ToArray();
                if (!actual.SequenceEqual(fix.VertexIndices.Order()))
                    throw new InvalidDataException("Non-unit rigid weight vertex set mismatch.");
                int mapped = ResolveNode(container, fix.TargetContainerNode);
                if (!sourceToTarget.TryGetValue(fix.ExpectedSourceBone, out int declared) || mapped != declared)
                    throw new InvalidDataException("Non-unit rigid repair differs from declared bone mapping.");
                foreach (int i in actual)
                    if (!overrides.TryAdd(i, mapped))
                        throw new InvalidDataException("Overlapping rigid-binding repair.");
            }
            for (int vertexIndex = 0; vertexIndex < mesh.Vertices.Count; vertexIndex++)
            {
                FLVER.Vertex vertex = mesh.Vertices[vertexIndex];
                if (overrides.TryGetValue(vertexIndex, out int overrideTarget))
                {
                    vertexTargets[vertexIndex] = overrideTarget;
                    continue;
                }
                int sourceBone;
                if (mesh.UseBoneWeights)
                {
                    int[] active = Enumerable.Range(0, 4)
                        .Where(index => Math.Abs(vertex.BoneWeights[index]) > 0.00001f)
                        .ToArray();
                    if (active.Length != 1 || Math.Abs(vertex.BoneWeights[active[0]] - 1f) > 0.00001f)
                        throw new InvalidDataException($"Mesh {spec.MeshIndex} vertex {vertexIndex} is not rigidly weighted to exactly one source bone.");
                    sourceBone = vertex.BoneIndices[active[0]];
                }
                else
                {
                    sourceBone = vertex.NormalW >= 0 ? vertex.NormalW : mesh.NodeIndex;
                }
                if (!sourceToTarget.TryGetValue(sourceBone, out int targetNode))
                    throw new InvalidDataException($"Mesh {spec.MeshIndex} vertex {vertexIndex} uses unmapped source bone {sourceBone} ({NodeName(visual, sourceBone)}).");
                vertexTargets[vertexIndex] = targetNode;
            }

            defaultTargetBindings.Add(spec.MeshIndex, defaultTargetNode);
            vertexTargetBindings.Add(spec.MeshIndex, vertexTargets);
            changes.Add(new
            {
                spec.MeshIndex,
                InvalidRigidBindings = spec.InvalidRigidBindings,
                NonUnitRigidWeights = spec.NonUnitRigidWeights,
                Before = new
                {
                    mesh.UseBoneWeights,
                    mesh.NodeIndex,
                    SourceNode = sourceNode,
                    BoneIndices = mesh.BoneIndices.ToArray(),
                    Vertices = mesh.Vertices.Count,
                    SourceBoneUsage = mesh.Vertices
                        .SelectMany(vertex => Enumerable.Range(0, 4)
                            .Where(index => Math.Abs(vertex.BoneWeights[index]) > 0.00001f)
                            .Select(index => vertex.BoneIndices[index]))
                        .GroupBy(index => index)
                        .Select(group => new { Index = group.Key, Node = NodeName(visual, group.Key), Vertices = group.Count() })
                        .OrderBy(value => value.Index)
                        .ToArray()
                },
                After = new
                {
                    UseBoneWeights = false,
                    NodeIndex = defaultTargetNode,
                    DefaultTargetNode = spec.DefaultTargetContainerNode,
                    BoneIndices = Array.Empty<int>(),
                    VertexTargetUsage = vertexTargets
                        .GroupBy(index => index)
                        .Select(group => new { Index = group.Key, Node = NodeName(container, group.Key), Vertices = group.Count() })
                        .OrderBy(value => value.Index)
                        .ToArray()
                }
            });
        }

        // Geometry, materials, GX lists, layouts, face sets and bounds stay from the
        // visual source. Only the attachment container and vertex binding semantics
        // are changed to a proven normal-equipment weapon structure.
        visual.Dummies = container.Dummies;
        visual.Nodes = container.Nodes;
        visual.Skeletons = container.Skeletons;
        // The target file format belongs to the equipment container, not source geometry.
        // ER 0x2001A must not be emitted with an NR-only skeleton contract.
        visual.Header.Version = container.Header.Version;

        foreach (RigidMeshSpec spec in policy.Meshes)
        {
            FLVER2.Mesh mesh = visual.Meshes[spec.MeshIndex];
            int defaultTargetNode = defaultTargetBindings[spec.MeshIndex];
            int[] vertexTargets = vertexTargetBindings[spec.MeshIndex];
            mesh.UseBoneWeights = false;
            mesh.NodeIndex = defaultTargetNode;
            mesh.BoneIndices.Clear();
            for (int vertexIndex = 0; vertexIndex < mesh.Vertices.Count; vertexIndex++)
            {
                FLVER.Vertex vertex = mesh.Vertices[vertexIndex];
                for (int index = 0; index < 4; index++)
                {
                    vertex.BoneWeights[index] = index == 0 ? 1f : 0f;
                    vertex.BoneIndices[index] = 0;
                }
                vertex.NormalW = vertexTargets[vertexIndex];
            }
        }

        foreach (NodeRenameSpec rename in policy.NodeRenames)
        {
            FLVER.Node[] matches = visual.Nodes.Where(node => string.Equals(node.Name, rename.From, StringComparison.Ordinal)).ToArray();
            if (matches.Length != 1)
                throw new InvalidDataException($"Expected exactly one output node named '{rename.From}', found {matches.Length}.");
            matches[0].Name = rename.To;
        }

        Dictionary<string, string> expectedGeometry = DomainFingerprints(GeometrySnapshot(visual));
        string expectedContainer = Fingerprint(ContainerSnapshot(visual));
        Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
        Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
        string temp = outputFull + ".tmp-" + Guid.NewGuid().ToString("N");
        try
        {
            visual.Write(temp);
            FLVER2 readback = FLVER2.Read(temp);
            if (readback.Header.Version != container.Header.Version)
                throw new InvalidDataException("Output FLVER version does not match target equipment format.");
            Dictionary<string, string> readbackGeometry = DomainFingerprints(GeometrySnapshot(readback));
            string[] geometryMismatches = expectedGeometry.Keys
                .Where(key => !string.Equals(expectedGeometry[key], readbackGeometry[key], StringComparison.Ordinal))
                .Order().ToArray();
            if (geometryMismatches.Length != 0)
                throw new InvalidDataException("Readback changed protected geometry/material domains: " + string.Join(", ", geometryMismatches) + ".");
            if (!string.Equals(Fingerprint(ContainerSnapshot(readback)), expectedContainer, StringComparison.Ordinal))
                throw new InvalidDataException("Readback changed the planned normal-equipment container domain.");

            foreach ((int meshIndex, int defaultTargetNode) in defaultTargetBindings)
            {
                FLVER2.Mesh mesh = readback.Meshes[meshIndex];
                int[] expectedVertexTargets = vertexTargetBindings[meshIndex];
                if (mesh.UseBoneWeights || mesh.NodeIndex != defaultTargetNode || mesh.BoneIndices.Count != 0)
                    throw new InvalidDataException("Rigid mesh binding readback mismatch for mesh " + meshIndex + ".");
                for (int vertexIndex = 0; vertexIndex < mesh.Vertices.Count; vertexIndex++)
                    if (mesh.Vertices[vertexIndex].NormalW != expectedVertexTargets[vertexIndex])
                        throw new InvalidDataException($"Rigid vertex node readback mismatch for mesh {meshIndex}, vertex {vertexIndex}.");
                if (mesh.Vertices.Any(vertex => vertex.BoneIndices[0] != 0 || vertex.BoneIndices[1] != 0
                    || vertex.BoneIndices[2] != 0 || vertex.BoneIndices[3] != 0))
                    throw new InvalidDataException("Vertex bone-index neutralization failed for mesh " + meshIndex + ".");
            }

            File.Move(temp, outputFull, true);
            object report = new
            {
                Schema = "EldenNR.FlverMergeTool.RigidRehouseReport.v1",
                Container = new { Path = containerFull, Sha256 = containerSha, Summary = containerBefore },
                Visual = new
                {
                    Path = visualFull,
                    Sha256 = visualSha,
                    Summary = visualBefore,
                    ProtectedGeometryFingerprintBefore = geometryBefore
                },
                Policy = new { Path = policyFull, Sha256 = FileSha(policyFull) },
                Output = new { Path = outputFull, Sha256 = FileSha(outputFull), Summary = OutputSummary(readback) },
                BindingChanges = changes,
                Verification = new
                {
                    ParsedReadback = true,
                    GeometryMaterialsFaceSetsLayoutsPreserved = true,
                    NormalEquipmentNodesDummiesSkeletonInstalled = true,
                    TargetFileVersionVerified = readback.Header.Version == container.Header.Version,
                    EveryMeshRigidlyBound = true,
                    EveryVertexRigidNodeVerified = true,
                    PolicyMappedEveryMesh = true
                }
            };
            File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
            Console.WriteLine($"FlverRigidRehouse|Meshes={readback.Meshes.Count}|Output={outputFull}|Report={reportFull}");
            return 0;
        }
        catch (Exception exception)
        {
            string failedOutput = outputFull + ".failed.flver";
            if (File.Exists(temp)) File.Move(temp, failedOutput, true);
            object failure = new
            {
                Schema = "EldenNR.FlverMergeTool.RigidRehouseFailure.v1",
                Error = exception.Message,
                FailedOutput = File.Exists(failedOutput)
                    ? new { Path = failedOutput, Sha256 = FileSha(failedOutput) }
                    : null,
                Container = new { Path = containerFull, Sha256 = containerSha },
                Visual = new { Path = visualFull, Sha256 = visualSha },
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

    private static object ContainerSummary(FLVER2 model) => new
    {
        Counts = new
        {
            Dummies = model.Dummies.Count,
            Nodes = model.Nodes.Count,
            BaseSkeleton = model.Skeletons?.BaseSkeleton.Count ?? 0,
            AllSkeletons = model.Skeletons?.AllSkeletons.Count ?? 0
        },
        Nodes = model.Nodes.Select((node, index) => new { Index = index, node.Name }).ToArray()
    };

    private static object VisualSummary(FLVER2 model) => new
    {
        Counts = new
        {
            Materials = model.Materials.Count,
            GXLists = model.GXLists.Count,
            Nodes = model.Nodes.Count,
            Meshes = model.Meshes.Count,
            BufferLayouts = model.BufferLayouts.Count
        },
        Nodes = model.Nodes.Select((node, index) => new { Index = index, node.Name }).ToArray(),
        Meshes = model.Meshes.Select((mesh, index) => new
        {
            Index = index,
            mesh.UseBoneWeights,
            mesh.MaterialIndex,
            mesh.NodeIndex,
            Node = NodeName(model, mesh.NodeIndex),
            BoneIndices = mesh.BoneIndices.ToArray(),
            Vertices = mesh.Vertices.Count,
            DistinctNormalW = mesh.Vertices.Select(vertex => vertex.NormalW).Distinct().Order().ToArray()
        }).ToArray()
    };

    private static object OutputSummary(FLVER2 model) => new
    {
        Header = new
        {
            model.Header.Version,
            BoundingBoxMin = Vector3Bits(model.Header.BoundingBoxMin),
            BoundingBoxMax = Vector3Bits(model.Header.BoundingBoxMax)
        },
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
        Nodes = model.Nodes.Select((node, index) => new { Index = index, node.Name }).ToArray(),
        Meshes = model.Meshes.Select((mesh, index) => new
        {
            Index = index,
            mesh.UseBoneWeights,
            mesh.MaterialIndex,
            mesh.NodeIndex,
            Node = NodeName(model, mesh.NodeIndex),
            BoneIndices = mesh.BoneIndices.ToArray(),
            Vertices = mesh.Vertices.Count,
            DistinctNormalW = mesh.Vertices.Select(vertex => vertex.NormalW).Distinct().Order().ToArray()
        }).ToArray()
    };

    private static object ContainerSnapshot(FLVER2 model) => new
    {
        Dummies = model.Dummies.Select(DummySnapshot).ToArray(),
        Nodes = model.Nodes.Select(NodeSnapshot).ToArray(),
        BaseSkeleton = model.Skeletons?.BaseSkeleton.Select(BoneSnapshot).ToArray() ?? [],
        AllSkeletons = model.Skeletons?.AllSkeletons.Select(BoneSnapshot).ToArray() ?? [],
        Bindings = model.Meshes.Select(mesh => new
        {
            mesh.UseBoneWeights,
            mesh.NodeIndex,
            BoneIndices = mesh.BoneIndices.ToArray(),
            VertexBindings = mesh.Vertices.Select(vertex => new
            {
                vertex.NormalW
            }).ToArray()
        }).ToArray()
    };

    private static object GeometrySnapshot(FLVER2 model) => new
    {
        Header = new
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
        },
        Materials = model.Materials.Select(MaterialSnapshot).ToArray(),
        GXLists = model.GXLists.Select(GxSnapshot).ToArray(),
        BufferLayouts = model.BufferLayouts.Select(LayoutSnapshot).ToArray(),
        Meshes = model.Meshes.Select(mesh => new
        {
            mesh.MaterialIndex,
            BoundingBox = mesh.BoundingBox is null ? null : new
            {
                Min = Vector3Bits(mesh.BoundingBox.Min),
                Max = Vector3Bits(mesh.BoundingBox.Max),
                Unk = Vector3Bits(mesh.BoundingBox.Unk)
            },
            FaceSets = mesh.FaceSets.Select(face => new
            {
                Flags = (uint)face.Flags,
                face.TriangleStrip,
                face.CullBackfaces,
                face.Unk06,
                Indices = IntsSha(face.Indices)
            }).ToArray(),
            VertexBuffers = mesh.VertexBuffers.Select(buffer => new
            {
                buffer.EdgeCompressed,
                buffer.LayoutIndex
            }).ToArray(),
            Vertices = mesh.Vertices.Select(vertex => new
            {
                Position = Vector3Bits(vertex.Position),
                Normal = Vector3Bits(vertex.Normal),
                UVs = vertex.UVs.Select(Vector3Bits).ToArray(),
                Tangents = vertex.Tangents.Select(Vector4Bits).ToArray(),
                Bitangent = Vector4Bits(vertex.Bitangent),
                Colors = vertex.Colors.Select(color => new[]
                {
                    FloatBits(color.A), FloatBits(color.R), FloatBits(color.G), FloatBits(color.B)
                }).ToArray()
            }).ToArray()
        }).ToArray()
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

    private static object LayoutSnapshot(FLVER2.BufferLayout value) => new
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
        BoundingBoxMin = Vector3Bits(value.BoundingBoxMin),
        BoundingBoxMax = Vector3Bits(value.BoundingBoxMax),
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

    private static int ResolveNode(FLVER2 model, string name)
    {
        int[] matches = model.Nodes.Select((node, index) => new { node.Name, index })
            .Where(value => string.Equals(value.Name, name, StringComparison.Ordinal))
            .Select(value => value.index).ToArray();
        if (matches.Length != 1)
            throw new InvalidDataException($"Expected exactly one container node named '{name}', found {matches.Length}.");
        return matches[0];
    }

    private static string NodeName(FLVER2 model, int index)
    {
        if (index == -1) return "<none>";
        if (index < 0 || index >= model.Nodes.Count)
            throw new InvalidDataException("Node reference is out of range: " + index + ".");
        return model.Nodes[index].Name;
    }

    private static void RequireFile(string path, string label)
    {
        if (!File.Exists(path)) throw new FileNotFoundException(label + " does not exist: " + path, path);
    }

    private static void RequireHash(string actual, string expected, string label)
    {
        if (!string.Equals(actual, expected, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"{label} SHA-256 mismatch. Expected {expected}, got {actual}.");
    }

    private static int[] Vector2Bits(Vector2 value) => [FloatBits(value.X), FloatBits(value.Y)];
    private static int[] Vector3Bits(Vector3 value) => [FloatBits(value.X), FloatBits(value.Y), FloatBits(value.Z)];
    private static int[] Vector4Bits(Vector4 value) => [FloatBits(value.X), FloatBits(value.Y), FloatBits(value.Z), FloatBits(value.W)];
    private static int FloatBits(float value) => BitConverter.SingleToInt32Bits(value);
    private static Dictionary<string, string> DomainFingerprints(object value) => value.GetType().GetProperties()
        .ToDictionary(property => property.Name, property => Fingerprint(property.GetValue(value)!));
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

public sealed record RigidRehousePolicy(
    string Schema,
    string ExpectedContainerSha256,
    string ExpectedVisualSha256,
    int ExpectedContainerNodeCount,
    int ExpectedContainerDummyCount,
    int ExpectedVisualNodeCount,
    int ExpectedVisualMeshCount,
    List<RigidMeshSpec> Meshes,
    List<NodeRenameSpec> NodeRenames);

public sealed record RigidMeshSpec(
    int MeshIndex,
    string ExpectedSourceNode,
    string DefaultTargetContainerNode,
    List<RigidBoneMap> BoneMappings,
    List<InvalidRigidBindingSpec>? InvalidRigidBindings = null,
    List<NonUnitRigidWeightSpec>? NonUnitRigidWeights = null);

public sealed record InvalidRigidBindingSpec(int ExpectedNormalW, List<int> VertexIndices, string TargetContainerNode);

public sealed record RigidBoneMap(string SourceVisualNode, string TargetContainerNode);
public sealed record NodeRenameSpec(string From, string To);

public sealed record NonUnitRigidWeightSpec(int ExpectedSourceBone, int ExpectedWeightBits, List<int> VertexIndices, string TargetContainerNode);
