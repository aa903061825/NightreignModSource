using System.Numerics;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization;
using SoulsFormats;

// Private static pickup silhouettes, using an exact native Item_Falloff carrier.
// Weighted source vertices are already in model-space bind pose. Rigid vertices
// are brought into that same space through their actual node hierarchy.
public static class WeaponGroundModelCommand
{
    public sealed record Plan(string Schema, string Source, string SourceSha256,
        string Donor, string DonorSha256, string Output, string ModelName,
        int ExpectedSourceMeshCount, int[] MeshIndices, float MaxDimension,
        float[] RotationDegrees, string WeightedPose);
    static readonly JsonSerializerOptions Options = new() { PropertyNameCaseInsensitive = true,
        WriteIndented = true, UnmappedMemberHandling = JsonUnmappedMemberHandling.Disallow };
    static void Need(bool ok, string why) { if (!ok) throw new InvalidDataException(why); }
    static string Hash(string p) => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(p))).ToLowerInvariant();
    static Vector3 Minimum(IEnumerable<Vector3> v) => v.Aggregate(new Vector3(float.PositiveInfinity), Vector3.Min);
    static Vector3 Maximum(IEnumerable<Vector3> v) => v.Aggregate(new Vector3(float.NegativeInfinity), Vector3.Max);
    static float[] Vec(Vector3 v) => [v.X, v.Y, v.Z];
    static bool Finite(Vector3 v) => float.IsFinite(v.X) && float.IsFinite(v.Y) && float.IsFinite(v.Z);
    // The pinned NR Item_Falloff carriers store an oriented box here, despite
    // SoulsFormats' legacy Min/Max/Unk property names: half extents, Euler
    // rotation (Rz * Rx * Ry), and center. Header/node bounds remain min/max.
    // This contract is guarded against the actual donor geometry below; it
    // must not be applied to unrelated FLVER meshes based on version alone.
    static bool GroundBoundsContain(FLVER2.Mesh.BoundingBoxes? b, IEnumerable<Vector3> positions)
    {
        if (b is null || !Finite(b.Min) || !Finite(b.Max) || !Finite(b.Unk)
            || b.Min.X <= 0 || b.Min.Y <= 0 || b.Min.Z <= 0) return false;
        var rotation = Matrix4x4.CreateRotationZ(b.Max.Z) * Matrix4x4.CreateRotationX(b.Max.X)
            * Matrix4x4.CreateRotationY(b.Max.Y);
        if (!Matrix4x4.Invert(rotation, out var inverse)) return false;
        var limit = b.Min + new Vector3(0.00005f);
        return positions.All(p => {
            var local = Vector3.Abs(Vector3.Transform(p - b.Unk, inverse));
            return Finite(local) && local.X <= limit.X && local.Y <= limit.Y && local.Z <= limit.Z;
        });
    }
    static FLVER2.Mesh.BoundingBoxes GroundBounds(IEnumerable<Vector3> positions)
    {
        var min = Minimum(positions); var max = Maximum(positions);
        return new FLVER2.Mesh.BoundingBoxes {
            Min = (max - min) / 2 + new Vector3(0.000002f),
            Max = Vector3.Zero,
            Unk = (min + max) / 2
        };
    }
    static Matrix4x4 Local(FLVER.Node n) => Matrix4x4.CreateScale(n.Scale)
        * Matrix4x4.CreateRotationX(n.Rotation.X) * Matrix4x4.CreateRotationZ(n.Rotation.Z)
        * Matrix4x4.CreateRotationY(n.Rotation.Y) * Matrix4x4.CreateTranslation(n.Translation);

    public sealed record PreviewModel(string Label, string Path, string Sha256);
    public sealed record PreviewPlan(string Schema, PreviewModel[] Models);
    public static int ExportPreview(string request, string output)
    {
        var plan = JsonSerializer.Deserialize<PreviewPlan>(File.ReadAllText(request), Options)!;
        Need(plan.Schema == "EldenNR.GroundPreview.v1" && !File.Exists(output), "Fresh ground preview output required");
        var results = new List<object>();
        foreach (var item in plan.Models) {
            Need(Hash(item.Path) == item.Sha256, "Stale preview model");
            var f = FLVER2.Read(item.Path); var vertices = new List<float[]>(); var triangles = new List<int[]>();
            foreach (var mesh in f.Meshes) {
                Need(!mesh.UseBoneWeights && mesh.NodeIndex == 0 && f.Nodes.Count == 1,
                    "Preview requires a baked static pickup");
                int offset = vertices.Count;
                foreach (var v in mesh.Vertices) { Need(Finite(v.Position), "Nonfinite preview vertex"); vertices.Add(Vec(v.Position)); }
                foreach (var face in mesh.FaceSets.Where(s => (int)s.Flags == 0)) {
                    for (int i = 0; i + 2 < face.Indices.Count; i += face.TriangleStrip ? 1 : 3) {
                        int a=face.Indices[i], b=face.Indices[i+1], c=face.Indices[i+2];
                        if (a==b || b==c || a==c || a<0 || b<0 || c<0 || a>=mesh.Vertices.Count || b>=mesh.Vertices.Count || c>=mesh.Vertices.Count) continue;
                        if (face.TriangleStrip && (i&1)==1) (b,c)=(c,b);
                        triangles.Add([a+offset,b+offset,c+offset]);
                    }
                }
            }
            Need(triangles.Count > 0, "Empty ground preview topology");
            results.Add(new { item.Label, item.Path, item.Sha256, vertices, triangles });
        }
        File.WriteAllText(output, JsonSerializer.Serialize(new { schema="EldenNR.GroundPreviewGeometry.v1", models=results }, Options));
        Console.WriteLine($"GROUND_PREVIEW_EXPORTED models={results.Count}"); return 0;
    }

    public static int Run(string request, string report)
    {
        var p = JsonSerializer.Deserialize<Plan>(File.ReadAllText(request), Options)!;
        Need(p.Schema == "EldenNR.WeaponGroundModel.v1", "Unsupported ground model schema");
        Need(Hash(p.Source) == p.SourceSha256.ToLowerInvariant() && Hash(p.Donor) == p.DonorSha256.ToLowerInvariant(), "Stale model input");
        Need(!File.Exists(p.Output) && !File.Exists(report), "Fresh model output/report required");
        Need(Path.GetFullPath(p.Output) != Path.GetFullPath(p.Source) && Path.GetFullPath(p.Output) != Path.GetFullPath(p.Donor), "In-place output rejected");
        Need(System.Text.RegularExpressions.Regex.IsMatch(p.ModelName, @"^s[0-9]{5,9}$")
            && Path.GetFileName(p.Output) == p.ModelName + ".flver", "Private SFX model basename required");
        Need(p.RotationDegrees.Length == 3 && p.RotationDegrees.All(float.IsFinite)
            && float.IsFinite(p.MaxDimension) && p.MaxDimension >= 0.1f && p.MaxDimension <= 2f, "Invalid silhouette transform");
        Need(p.WeightedPose == "frozen-model-space-bind-pose", "Explicit bind-pose freeze contract required");
        var src = FLVER2.Read(p.Source); var dst = FLVER2.Read(p.Donor);
        Need(src.Header.Version is 0x2001A or 0x20021 && dst.Header.Version == 0x20021
            && !src.Header.BigEndian && !dst.Header.BigEndian, "ER/NR source and native NR donor required");
        Need(src.Meshes.Count == p.ExpectedSourceMeshCount && p.MeshIndices.Length > 0
            && p.MeshIndices.Distinct().Count() == p.MeshIndices.Length
            && p.MeshIndices.All(i => i >= 0 && i < src.Meshes.Count), "Source mesh selection changed");
        Need(dst.Nodes.Count == 1 && dst.Meshes.Count == 1 && dst.Materials.Count == 1
            && dst.Materials[0].MTD.Contains("S[Item_Falloff]") && !dst.Meshes[0].UseBoneWeights
            && dst.Nodes[0].Translation == Vector3.Zero && dst.Nodes[0].Rotation == Vector3.Zero
            && dst.Nodes[0].Scale == Vector3.One, "Native static Item_Falloff carrier required");
        var carrier = dst.Meshes[0];
        Need(GroundBoundsContain(carrier.BoundingBox, carrier.Vertices.Select(v => v.Position)),
            "Native Item_Falloff oriented bounds contract differs from donor geometry");
        var donorLayout = carrier.VertexBuffers.SelectMany(b => dst.BufferLayouts[b.LayoutIndex]).ToArray();
        Need(donorLayout.Count(l => l.Semantic == FLVER.LayoutSemantic.Position) == 1
            && donorLayout.Count(l => l.Semantic == FLVER.LayoutSemantic.UV) == 1
            && donorLayout.Count(l => l.Semantic == FLVER.LayoutSemantic.VertexColor) == 1
            && donorLayout.Single(l => l.Semantic == FLVER.LayoutSemantic.BoneIndices).Type == FLVER.LayoutType.UShort2
            && !donorLayout.Any(l => l.Semantic == FLVER.LayoutSemantic.BoneWeights), "Unsupported native ground stream contract");
        var cache = new Dictionary<int, Matrix4x4>(); var visiting = new HashSet<int>();
        Matrix4x4 World(int i) {
            Need(i >= 0 && i < src.Nodes.Count, "Invalid rigid source node");
            if (cache.TryGetValue(i, out var value)) return value;
            Need(visiting.Add(i), "Source node cycle"); value = Local(src.Nodes[i]);
            if (src.Nodes[i].ParentIndex >= 0) value *= World(src.Nodes[i].ParentIndex);
            visiting.Remove(i); return cache[i] = value;
        }
        var rotation = Matrix4x4.CreateRotationX(p.RotationDegrees[0] * MathF.PI / 180f)
            * Matrix4x4.CreateRotationZ(p.RotationDegrees[2] * MathF.PI / 180f)
            * Matrix4x4.CreateRotationY(p.RotationDegrees[1] * MathF.PI / 180f);
        var baked = new List<(int Index, FLVER2.Mesh Mesh, Vector3[] Positions, Vector3[] Normals, Vector4[] Tangents)>();
        foreach (int mi in p.MeshIndices) {
            var mesh = src.Meshes[mi]; Need(mesh.Vertices.Count > 0, "Empty selected mesh");
            var pos = new Vector3[mesh.Vertices.Count]; var normals = new Vector3[pos.Length]; var tangents = new Vector4[pos.Length];
            for (int vi = 0; vi < pos.Length; vi++) {
                var v = mesh.Vertices[vi]; Need(v.UVs.Count > 0 && v.Tangents.Count > 0, "Source lacks UV0/tangent0");
                Matrix4x4 transform = rotation;
                if (!mesh.UseBoneWeights) {
                    int ni = v.NormalW >= 0 && v.NormalW < src.Nodes.Count ? v.NormalW : mesh.NodeIndex;
                    transform = World(ni) * rotation;
                } else {
                    float sum = 0;
                    for (int k = 0; k < 4; k++) { float weight = v.BoneWeights[k];
                        Need(float.IsFinite(weight) && weight >= 0, "Malformed skin weight");
                        if (weight > 0) { Need(v.BoneIndices[k] >= 0 && v.BoneIndices[k] < src.Nodes.Count, "Malformed bind-pose influence"); sum += weight; }
                    }
                    // Zero-influence padding vertices also carry model-space
                    // positions; the pickup is static and never runs skinning.
                    Need(mesh.BoneIndices.Count == 0, $"Direct model-space weighted source required mesh={mi} vertex={vi} palette={mesh.BoneIndices.Count}");
                }
                Need(Matrix4x4.Invert(transform, out var inverse), "Singular source transform");
                pos[vi] = Vector3.Transform(v.Position, transform);
                var normal = Vector3.TransformNormal(v.Normal, Matrix4x4.Transpose(inverse));
                normals[vi] = normal.LengthSquared() > 0 ? Vector3.Normalize(normal) : normal;
                var tangent = Vector3.TransformNormal(new(v.Tangents[0].X, v.Tangents[0].Y, v.Tangents[0].Z), transform);
                if (tangent.LengthSquared() > 0) tangent = Vector3.Normalize(tangent);
                tangents[vi] = new(tangent, v.Tangents[0].W);
                Need(Finite(pos[vi]) && Finite(normals[vi]) && Finite(tangent), $"Nonfinite source geometry mesh={mi} vertex={vi} normal={v.Normal} tangent={v.Tangents[0]}");
            }
            baked.Add((mi, mesh, pos, normals, tangents));
        }
        var min = Minimum(baked.SelectMany(m => m.Positions)); var max = Maximum(baked.SelectMany(m => m.Positions));
        var size = max - min; float longest = Math.Max(size.X, Math.Max(size.Y, size.Z));
        Need(longest > 0.0001f, "Degenerate silhouette"); float scale = p.MaxDimension / longest;
        var center = (min + max) / 2; var donorCenter = (Minimum(carrier.Vertices.Select(v => v.Position)) + Maximum(carrier.Vertices.Select(v => v.Position))) / 2;
        var meshes = new List<FLVER2.Mesh>(); var evidence = new List<object>();
        foreach (var item in baked) {
            var mesh = item.Mesh; string sourceMaterial = src.Materials[mesh.MaterialIndex].Name;
            var faces = mesh.FaceSets.Where(f => (int)f.Flags == 0).ToList();
            Need(faces.Count > 0, "Selected mesh lacks base face set");
            Need(faces.All(f => f.Indices.All(i => i == 0xffff || i == -1 || (i >= 0 && i < mesh.Vertices.Count))), "Invalid selected face index");
            var vertices = new List<FLVER.Vertex>();
            for (int vi = 0; vi < item.Positions.Length; vi++) {
                var v = new FLVER.Vertex(); v.Position = (item.Positions[vi] - center) * scale + donorCenter;
                v.Normal = item.Normals[vi]; v.NormalW = 0; v.Tangents.Add(item.Tangents[vi]);
                v.UVs.Add(mesh.Vertices[vi].UVs[0]); v.Colors.Add(new FLVER.VertexColor(1f, 1f, 1f, 1f));
                vertices.Add(v);
            }
            mesh.Vertices = vertices; mesh.MaterialIndex = 0; mesh.NodeIndex = 0; mesh.UseBoneWeights = false;
            mesh.Dynamic = carrier.Dynamic; mesh.BoneIndices.Clear(); mesh.FaceSets = faces;
            mesh.VertexBuffers = carrier.VertexBuffers.Select((b, i) => new FLVER2.VertexBuffer(b.LayoutIndex) { BufferIndex = i, EdgeCompressed = false }).ToList();
            mesh.BoundingBox = GroundBounds(vertices.Select(v => v.Position));
            Need(GroundBoundsContain(mesh.BoundingBox, vertices.Select(v => v.Position)),
                "Ground mesh oriented bounds omit geometry");
            meshes.Add(mesh); evidence.Add(new { sourceMesh = item.Index, vertices = vertices.Count,
                sourceMaterial, selectedBaseFaceSets = faces.Count,
                renderBounds = new { halfExtents = Vec(mesh.BoundingBox.Min), rotation = Vec(mesh.BoundingBox.Max),
                    center = Vec(mesh.BoundingBox.Unk) } });
        }
        dst.Meshes = meshes; dst.Dummies.Clear(); dst.Nodes[0].Name = p.ModelName + "_item";
        dst.Header.BoundingBoxMin = Minimum(meshes.SelectMany(m => m.Vertices.Select(v => v.Position)));
        dst.Header.BoundingBoxMax = Maximum(meshes.SelectMany(m => m.Vertices.Select(v => v.Position)));
        dst.Nodes[0].BoundingBoxMin = dst.Header.BoundingBoxMin; dst.Nodes[0].BoundingBoxMax = dst.Header.BoundingBoxMax;
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(p.Output))!);
        string temp = p.Output + ".tmp-" + Guid.NewGuid().ToString("N");
        try {
            dst.Write(temp); var read = FLVER2.Read(temp);
            Need(read.Header.Version == 0x20021 && read.Nodes.Count == 1 && read.Meshes.Count == meshes.Count, "Ground model structure readback");
            Need(JsonSerializer.Serialize(read.Materials) == JsonSerializer.Serialize(dst.Materials)
                && JsonSerializer.Serialize(read.GXLists) == JsonSerializer.Serialize(dst.GXLists)
                && JsonSerializer.Serialize(read.BufferLayouts) == JsonSerializer.Serialize(dst.BufferLayouts), "Native material/GX/layout readback");
            for (int i = 0; i < meshes.Count; i++) {
                var a = meshes[i]; var b = read.Meshes[i];
                Need(b.Vertices.Count == a.Vertices.Count && b.NodeIndex == 0 && !b.UseBoneWeights && b.MaterialIndex == 0, "Static ground binding readback");
                Need(b.BoundingBox is not null && b.BoundingBox.Min == a.BoundingBox.Min
                    && b.BoundingBox.Max == a.BoundingBox.Max && b.BoundingBox.Unk == a.BoundingBox.Unk
                    && GroundBoundsContain(b.BoundingBox, b.Vertices.Select(v => v.Position)),
                    "Ground mesh oriented bounds readback");
                Need(a.FaceSets.Count == b.FaceSets.Count && a.FaceSets.Zip(b.FaceSets).All(t => t.First.Indices.SequenceEqual(t.Second.Indices)), "Source topology readback");
                for (int vi = 0; vi < a.Vertices.Count; vi++) {
                    var av = a.Vertices[vi]; var bv = b.Vertices[vi];
                    Need(Vector3.Distance(av.Position, bv.Position) < 0.000002f && Vector3.Distance(av.Normal, bv.Normal) < 0.025f
                        && bv.NormalW == 0 && bv.BoneIndices[0] == 0 && bv.BoneIndices[1] == 0
                        && bv.Colors.Count == 1 && bv.Colors[0].A == 1f, $"Ground vertex readback mesh={i} vertex={vi} positionError={Vector3.Distance(av.Position,bv.Position)} normalError={Vector3.Distance(av.Normal,bv.Normal)} normalW={bv.NormalW} bones={bv.BoneIndices[0]},{bv.BoneIndices[1]} colors={bv.Colors.Count} alpha={(bv.Colors.Count>0?bv.Colors[0].A:0)}");
                }
            }
            File.Move(temp, p.Output);
            File.WriteAllText(report, JsonSerializer.Serialize(new { schema = "EldenNR.WeaponGroundModelReport.v1", status = "PASS",
                source = p.Source, sourceSha256 = p.SourceSha256, donor = p.Donor, donorSha256 = p.DonorSha256,
                output = p.Output, outputSha256 = Hash(p.Output), sourceBounds = new { min = Vec(min), max = Vec(max) },
                outputBounds = new { min = Vec(read.Header.BoundingBoxMin), max = Vec(read.Header.BoundingBoxMax) }, scale,
                nativeMaterial = read.Materials[0].MTD, meshes = evidence, nativeStaticStreamsAndBindingReadBack = true,
                nativeGroundOrientedBoundsReadBack = true,
                sourceBaseTopologyPreserved = true, weightedPose = p.WeightedPose, gameplayVerified = false }, Options));
            Console.WriteLine($"WEAPON_GROUND_MODEL_PASS model={p.ModelName} meshes={meshes.Count} vertices={meshes.Sum(m => m.Vertices.Count)}"); return 0;
        } finally { if (File.Exists(temp)) File.Delete(temp); }
    }
}
