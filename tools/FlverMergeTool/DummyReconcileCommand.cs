using SoulsFormats;
using System.Numerics;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

public static class DummyReconcileCommand
{
    public static int Run(string targetPath, string sourcePath, string policyPath, string outputPath, string reportPath, Action<string, FLVER2>? preserveNativeSlots = null)
    {
        string targetFull = Path.GetFullPath(targetPath);
        string sourceFull = Path.GetFullPath(sourcePath);
        string policyFull = Path.GetFullPath(policyPath);
        string outputFull = Path.GetFullPath(outputPath);
        string reportFull = Path.GetFullPath(reportPath);

        RequireFile(targetFull, "Target FLVER");
        RequireFile(sourceFull, "Source FLVER");
        RequireFile(policyFull, "Dummy-reconcile policy");
        RequireDistinct(outputFull, targetFull, "Output", "target");
        RequireDistinct(outputFull, sourceFull, "Output", "source");

        DummyReconcilePolicy policy = JsonSerializer.Deserialize<DummyReconcilePolicy>(
            File.ReadAllText(policyFull), new JsonSerializerOptions { PropertyNameCaseInsensitive = true })
            ?? throw new InvalidDataException("Dummy-reconcile policy is empty.");
        if (!string.Equals(policy.Schema, "EldenNR.FlverMergeTool.DummyReconcilePolicy.v1", StringComparison.Ordinal))
            throw new InvalidDataException("Unsupported dummy-reconcile policy schema: " + policy.Schema);
        if (policy.Changes.Count == 0)
            throw new InvalidDataException("Dummy-reconcile policy must declare at least one change.");

        string targetSha = FileSha(targetFull);
        string sourceSha = FileSha(sourceFull);
        RequireHash(targetSha, policy.ExpectedTargetSha256, "Target");
        RequireHash(sourceSha, policy.ExpectedSourceSha256, "Source");

        FLVER2 target = FLVER2.Read(targetFull);
        FLVER2 source = FLVER2.Read(sourceFull);
        if (target.Nodes.Count != policy.ExpectedTargetNodeCount
            || target.Dummies.Count != policy.ExpectedTargetDummyCount
            || source.Nodes.Count != policy.ExpectedSourceNodeCount
            || source.Dummies.Count != policy.ExpectedSourceDummyCount)
            throw new InvalidDataException("Dummy-reconcile node or dummy count gate failed.");

        int[] replacementIndices = policy.Changes
            .Where(spec => IsOperation(spec, "Replace"))
            .Select(spec => spec.TargetIndex ?? -1)
            .ToArray();
        if (replacementIndices.Any(index => index < 0))
            throw new InvalidDataException("Every Replace change must declare TargetIndex.");
        if (replacementIndices.Distinct().Count() != replacementIndices.Length)
            throw new InvalidDataException("Dummy-reconcile policy contains duplicate replacement target indices.");
        if (policy.Changes.Any(spec => !IsOperation(spec, "Replace") && !IsOperation(spec, "Append")))
            throw new InvalidDataException("Dummy-reconcile operation must be Replace or Append.");

        string nonDummyBefore = Fingerprint(NonDummySnapshot(target));
        string[] targetDummyBefore = target.Dummies.Select(dummy => Fingerprint(DummySnapshot(dummy))).ToArray();
        var expectedReplacementSemantics = new Dictionary<int, string>();
        var expectedAppendSemantics = new List<string>();
        var changes = new List<object>();

        foreach (DummyReconcileSpec spec in policy.Changes)
        {
            FLVER.Dummy[] sourceMatches = source.Dummies.Where(dummy =>
                dummy.ReferenceID == spec.SourceReferenceID
                && dummy.Unk30 == spec.SourceUnk30
                && dummy.Unk34 == spec.SourceUnk34
                && string.Equals(NodeName(source, dummy.ParentBoneIndex), spec.SourceParentBone, StringComparison.Ordinal)
                && string.Equals(NodeName(source, dummy.AttachBoneIndex), spec.SourceAttachBone, StringComparison.Ordinal))
                .ToArray();
            if (sourceMatches.Length != 1)
                throw new InvalidDataException($"Expected exactly one source dummy for ReferenceID={spec.SourceReferenceID}, found {sourceMatches.Length}.");

            FLVER.Dummy sourceDummy = sourceMatches[0];
            var mapped = new FLVER.Dummy(sourceDummy)
            {
                ReferenceID = spec.OutputReferenceID ?? sourceDummy.ReferenceID,
                ParentBoneIndex = ResolveNode(target, spec.OutputParentBone),
                AttachBoneIndex = ResolveNode(target, spec.OutputAttachBone)
            };
            if (spec.OutputPosition is not null)
            {
                if (spec.OutputPosition.Length != 3 || spec.OutputPosition.Any(v => !float.IsFinite(v) || MathF.Abs(v) > 10000))
                    throw new InvalidDataException("OutputPosition must contain three finite bounded model-space coordinates.");
                mapped.Position = new Vector3(spec.OutputPosition[0], spec.OutputPosition[1], spec.OutputPosition[2]);
            }
            if (spec.OutputReferenceID is short remappedId
                && (remappedId < 0 || target.Dummies.Where((_, i) => !IsOperation(spec, "Replace") || i != spec.TargetIndex)
                    .Any(dummy => dummy.ReferenceID == remappedId)))
                throw new InvalidDataException("OutputReferenceID must be a nonnegative unused target reference: " + remappedId + ".");

            object? before = null;
            int outputIndex;
            if (IsOperation(spec, "Replace"))
            {
                int targetIndex = spec.TargetIndex!.Value;
                if (targetIndex < 0 || targetIndex >= target.Dummies.Count)
                    throw new InvalidDataException("Replacement TargetIndex is out of range: " + targetIndex + ".");
                if (spec.ExpectedTargetReferenceID is null || spec.ExpectedTargetUnk30 is null
                    || spec.ExpectedTargetUnk34 is null || spec.ExpectedTargetParentBone is null
                    || spec.ExpectedTargetAttachBone is null)
                    throw new InvalidDataException("Replace change must declare every ExpectedTarget field.");

                FLVER.Dummy existing = target.Dummies[targetIndex];
                if (existing.ReferenceID != spec.ExpectedTargetReferenceID.Value
                    || existing.Unk30 != spec.ExpectedTargetUnk30.Value
                    || existing.Unk34 != spec.ExpectedTargetUnk34.Value
                    || !string.Equals(NodeName(target, existing.ParentBoneIndex), spec.ExpectedTargetParentBone, StringComparison.Ordinal)
                    || !string.Equals(NodeName(target, existing.AttachBoneIndex), spec.ExpectedTargetAttachBone, StringComparison.Ordinal))
                    throw new InvalidDataException("Replacement target gate failed at dummy index " + targetIndex + ".");

                before = DummySemanticSnapshot(target, existing);
                target.Dummies[targetIndex] = mapped;
                outputIndex = targetIndex;
                expectedReplacementSemantics.Add(targetIndex, Fingerprint(DummySemanticSnapshot(target, mapped)));
            }
            else
            {
                if (spec.TargetIndex is not null)
                    throw new InvalidDataException("Append change must not declare TargetIndex.");
                if (target.Dummies.Any(dummy => dummy.ReferenceID == mapped.ReferenceID
                    && dummy.Unk30 == mapped.Unk30 && dummy.Unk34 == mapped.Unk34))
                    throw new InvalidDataException("Append would duplicate target dummy identity for ReferenceID=" + mapped.ReferenceID + ".");

                target.Dummies.Add(mapped);
                outputIndex = target.Dummies.Count - 1;
                expectedAppendSemantics.Add(Fingerprint(DummySemanticSnapshot(target, mapped)));
            }

            changes.Add(new
            {
                spec.Operation,
                OutputIndex = outputIndex,
                Before = before,
                Source = DummySemanticSnapshot(source, sourceDummy),
                After = DummySemanticSnapshot(target, mapped)
            });
        }

        Directory.CreateDirectory(Path.GetDirectoryName(outputFull)!);
        Directory.CreateDirectory(Path.GetDirectoryName(reportFull)!);
        string temp = outputFull + ".tmp-" + Guid.NewGuid().ToString("N");
        try
        {
            target.Write(temp);
            preserveNativeSlots?.Invoke(temp, target);
            FLVER2 readback = FLVER2.Read(temp);
            if (readback.Dummies.Count != policy.ExpectedTargetDummyCount + expectedAppendSemantics.Count)
                throw new InvalidDataException("Dummy-reconcile readback dummy count mismatch.");
            if (!string.Equals(Fingerprint(NonDummySnapshot(readback)), nonDummyBefore, StringComparison.Ordinal))
                throw new InvalidDataException("Dummy-reconcile readback changed a non-dummy FLVER domain.");

            for (int index = 0; index < policy.ExpectedTargetDummyCount; index++)
            {
                if (expectedReplacementSemantics.TryGetValue(index, out string? expected))
                {
                    string actual = Fingerprint(DummySemanticSnapshot(readback, readback.Dummies[index]));
                    if (!string.Equals(actual, expected, StringComparison.Ordinal))
                        throw new InvalidDataException("Replaced dummy semantic readback mismatch at index " + index + ".");
                }
                else
                {
                    string actual = Fingerprint(DummySnapshot(readback.Dummies[index]));
                    if (!string.Equals(actual, targetDummyBefore[index], StringComparison.Ordinal))
                        throw new InvalidDataException("Unchanged target dummy was modified at index " + index + ".");
                }
            }

            string[] appendedActual = readback.Dummies.Skip(policy.ExpectedTargetDummyCount)
                .Select(dummy => Fingerprint(DummySemanticSnapshot(readback, dummy))).ToArray();
            if (!appendedActual.SequenceEqual(expectedAppendSemantics, StringComparer.Ordinal))
                throw new InvalidDataException("Appended dummy semantic readback mismatch.");
            if (!string.Equals(FileSha(targetFull), targetSha, StringComparison.OrdinalIgnoreCase)
                || !string.Equals(FileSha(sourceFull), sourceSha, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("A protected dummy-reconcile input changed during execution.");

            File.Move(temp, outputFull, true);
            object report = new
            {
                Schema = "EldenNR.FlverMergeTool.DummyReconcileReport.v1",
                Target = new { Path = targetFull, Sha256 = targetSha, Nodes = policy.ExpectedTargetNodeCount, Dummies = policy.ExpectedTargetDummyCount },
                Source = new { Path = sourceFull, Sha256 = sourceSha, Nodes = policy.ExpectedSourceNodeCount, Dummies = policy.ExpectedSourceDummyCount },
                Policy = new { Path = policyFull, Sha256 = FileSha(policyFull) },
                Output = new { Path = outputFull, Sha256 = FileSha(outputFull), Nodes = readback.Nodes.Count, Dummies = readback.Dummies.Count },
                Changes = changes,
                Verification = new
                {
                    ParsedReadback = true,
                    AllNonDummyDomainsPreserved = true,
                    EveryUnchangedTargetDummyPreserved = true,
                    ReplacementsVerifiedInPlace = true,
                    AppendsVerifiedAtEnd = true,
                    SourceAndTargetBoneNamesResolvedSeparately = true,
                    ProtectedInputsUnchanged = true
                }
            };
            File.WriteAllText(reportFull, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
            Console.WriteLine($"FlverDummyReconcile|Changes={policy.Changes.Count}|Output={outputFull}|Report={reportFull}");
            return 0;
        }
        catch (Exception exception)
        {
            object failure = new
            {
                Schema = "EldenNR.FlverMergeTool.DummyReconcileFailure.v1",
                Error = exception.Message,
                Target = new { Path = targetFull, Sha256 = targetSha },
                Source = new { Path = sourceFull, Sha256 = sourceSha },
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

    private static bool IsOperation(DummyReconcileSpec spec, string value) =>
        string.Equals(spec.Operation, value, StringComparison.OrdinalIgnoreCase);

    private static object NonDummySnapshot(FLVER2 model) => new
    {
        Header = new
        {
            model.Header.BigEndian,
            model.Header.Version,
            Min = Vector3Bits(model.Header.BoundingBoxMin),
            Max = Vector3Bits(model.Header.BoundingBoxMax),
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
        Materials = model.Materials.Select(material => new
        {
            material.Name,
            material.MTD,
            material.GXIndex,
            material.Index,
            Textures = material.Textures.Select(texture => new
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
        }).ToArray(),
        GXLists = model.GXLists.Select(gx => new
        {
            gx.TerminatorID,
            gx.TerminatorLength,
            Items = gx.Select(item => new { item.ID, item.Unk04, Data = BytesSha(item.Data) }).ToArray()
        }).ToArray(),
        Nodes = model.Nodes.Select(node => new
        {
            node.Name,
            node.ParentIndex,
            node.FirstChildIndex,
            node.NextSiblingIndex,
            node.PreviousSiblingIndex,
            Translation = Vector3Bits(node.Translation),
            Rotation = Vector3Bits(node.Rotation),
            Scale = Vector3Bits(node.Scale),
            Min = Vector3Bits(node.BoundingBoxMin),
            Max = Vector3Bits(node.BoundingBoxMax),
            Flags = (int)node.Flags
        }).ToArray(),
        Meshes = model.Meshes.Select(mesh => new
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
            Buffers = mesh.VertexBuffers.Select(buffer => new { buffer.EdgeCompressed, buffer.BufferIndex, buffer.LayoutIndex }).ToArray(),
            Vertices = mesh.Vertices.Select(VertexSnapshot).ToArray()
        }).ToArray(),
        Layouts = model.BufferLayouts.Select(layout => new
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
        }).ToArray(),
        BaseSkeleton = model.Skeletons?.BaseSkeleton.Select(BoneSnapshot).ToArray() ?? [],
        AllSkeletons = model.Skeletons?.AllSkeletons.Select(BoneSnapshot).ToArray() ?? []
    };

    private static object VertexSnapshot(FLVER.Vertex vertex) => new
    {
        Position = Vector3Bits(vertex.Position),
        BoneWeights = Enumerable.Range(0, 4).Select(index => FloatBits(vertex.BoneWeights[index])).ToArray(),
        BoneIndices = Enumerable.Range(0, 4).Select(index => vertex.BoneIndices[index]).ToArray(),
        Normal = Vector3Bits(vertex.Normal),
        vertex.NormalW,
        UVs = vertex.UVs.Select(Vector3Bits).ToArray(),
        Tangents = vertex.Tangents.Select(Vector4Bits).ToArray(),
        Bitangent = Vector4Bits(vertex.Bitangent),
        Colors = vertex.Colors.Select(color => new[] { FloatBits(color.A), FloatBits(color.R), FloatBits(color.G), FloatBits(color.B) }).ToArray()
    };

    private static object BoneSnapshot(FLVER2.SkeletonSet.Bone bone) => new
    {
        bone.ParentIndex,
        bone.FirstChildIndex,
        bone.NextSiblingIndex,
        bone.PreviousSiblingIndex,
        bone.NodeIndex
    };

    private static object DummySnapshot(FLVER.Dummy dummy) => new
    {
        Position = Vector3Bits(dummy.Position),
        Forward = Vector3Bits(dummy.Forward),
        Upward = Vector3Bits(dummy.Upward),
        dummy.ReferenceID,
        dummy.ParentBoneIndex,
        dummy.AttachBoneIndex,
        Color = dummy.Color.ToArgb(),
        dummy.Flag1,
        dummy.UseUpwardVector,
        dummy.Unk30,
        dummy.Unk34
    };

    private static object DummySemanticSnapshot(FLVER2 model, FLVER.Dummy dummy) => new
    {
        Position = Vector3Bits(dummy.Position),
        Forward = Vector3Bits(dummy.Forward),
        Upward = Vector3Bits(dummy.Upward),
        dummy.ReferenceID,
        ParentBone = NodeName(model, dummy.ParentBoneIndex),
        AttachBone = NodeName(model, dummy.AttachBoneIndex),
        Color = dummy.Color.ToArgb(),
        dummy.Flag1,
        dummy.UseUpwardVector,
        dummy.Unk30,
        dummy.Unk34
    };

    private static short ResolveNode(FLVER2 model, string name)
    {
        if (string.Equals(name, "<none>", StringComparison.Ordinal)) return -1;
        int[] matches = model.Nodes.Select((node, index) => new { node.Name, index })
            .Where(value => string.Equals(value.Name, name, StringComparison.Ordinal))
            .Select(value => value.index).ToArray();
        if (matches.Length != 1)
            throw new InvalidDataException($"Expected exactly one target node named '{name}', found {matches.Length}.");
        return checked((short)matches[0]);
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

public sealed record DummyReconcilePolicy(
    string Schema,
    string ExpectedTargetSha256,
    string ExpectedSourceSha256,
    int ExpectedTargetNodeCount,
    int ExpectedTargetDummyCount,
    int ExpectedSourceNodeCount,
    int ExpectedSourceDummyCount,
    List<DummyReconcileSpec> Changes);

public sealed record DummyReconcileSpec(
    string Operation,
    int? TargetIndex,
    short SourceReferenceID,
    int SourceUnk30,
    int SourceUnk34,
    string SourceParentBone,
    string SourceAttachBone,
    short? ExpectedTargetReferenceID,
    int? ExpectedTargetUnk30,
    int? ExpectedTargetUnk34,
    string? ExpectedTargetParentBone,
    string? ExpectedTargetAttachBone,
    string OutputParentBone,
    string OutputAttachBone,
    short? OutputReferenceID = null,
    float[]? OutputPosition = null);
