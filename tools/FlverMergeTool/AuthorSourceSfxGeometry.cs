using System.Numerics;
using System.Security.Cryptography;
using System.Text.Json;
using SoulsFormats;

// Actual Unity effect mesh arrays into a real NR rigid render contract. The
// donor contributes declarations/GX/material metadata; no donor vertex, face,
// transform, bound or source animation is substituted for the original mesh.
public static class AuthorSourceSfxGeometry
{
    public sealed record Pin(string Path, string Sha256);
    public sealed record Identity(string Cab, string Id);
    public sealed record TextureBinding(string ParamName, string Path);
    public sealed record MaterialBinding(string Name, string Mtd, List<TextureBinding> Textures,
        Pin? Contract = null, string? ContractFormat = null, string? SourceMaterialCab = null,
        string? SourceMaterialId = null);
    public sealed record ModelPlan(int ModelId, Pin Geometry, Pin LayoutDonor, int DonorMeshIndex,
        string OutputFlver, MaterialBinding Material, float[][] Axis, float UnitScale,
        string UvPolicy, string AbsentColorPolicy, bool CullBackfaces, float BoundsPadding);
    public sealed record Plan(string Schema, List<ModelPlan> Models);
    public sealed record SourceGeometry(string Schema, Identity Identity, string Name, int VertexCount,
        float[][] Vertices, float[][] Normals, float[][] Tangents, float[][]? Colors, float[][] Uv0,
        float[][]? Uv1, float[][]? Uv2, float[][]? Uv3, float[][]? Uv4, float[][]? Uv5, float[][]? Uv6,
        float[][]? Uv7, int[] Indices, int[][] Triangles, JsonElement BoneMetadata, JsonElement? Skin);
    static readonly JsonSerializerOptions Options = new()
    { PropertyNameCaseInsensitive = true, WriteIndented = true, IncludeFields = true };

    static void Need(bool condition, string message)
    { if (!condition) throw new InvalidDataException(message); }
    static string Hash(byte[] data) => Convert.ToHexString(SHA256.HashData(data)).ToLowerInvariant();
    static byte[] Read(Pin pin)
    {
        byte[] data = File.ReadAllBytes(pin.Path);
        Need(Hash(data) == pin.Sha256.ToLowerInvariant(), "Stale source: " + pin.Path);
        return data;
    }
    static Vector3 V(float[] a)
    { Need(a.Length == 3 && a.All(float.IsFinite), "Invalid source Vector3"); return new(a[0], a[1], a[2]); }
    static float[] A(Vector3 v) => [v.X, v.Y, v.Z];
    static Matrix4x4 Axis(float[][] a)
    {
        Need(a.Length == 3 && a.All(row => row.Length == 3 && row.All(float.IsFinite)), "Explicit 3x3 axis required");
        var x = V(a[0]); var y = V(a[1]); var z = V(a[2]);
        Need(MathF.Abs(x.LengthSquared()-1)<1e-6f && MathF.Abs(y.LengthSquared()-1)<1e-6f
            && MathF.Abs(z.LengthSquared()-1)<1e-6f && MathF.Abs(Vector3.Dot(x,y))<1e-6f
            && MathF.Abs(Vector3.Dot(x,z))<1e-6f && MathF.Abs(Vector3.Dot(y,z))<1e-6f,
            "Axis must be orthonormal; unit conversion is separate");
        return new(a[0][0],a[0][1],a[0][2],0, a[1][0],a[1][1],a[1][2],0,
                   a[2][0],a[2][1],a[2][2],0, 0,0,0,1);
    }
    static object Layouts(FLVER2 f) => f.BufferLayouts.Select(l => l.Select(m => new
    {m.Stream,m.SpecialModifier,m.Type,m.Semantic,m.Index}).ToArray()).ToArray();
    static object Material(FLVER2.Material m) => new {m.Name,m.MTD,m.GXIndex,m.Index,
        Textures=m.Textures.Select(t=>new {t.ParamName,t.Path,t.TilingScale,t.TilingTypeU,t.TilingTypeV,t.Unk14,t.Unk18,t.Unk1C}).ToArray()};
    static string Fingerprint(object value) => Hash(JsonSerializer.SerializeToUtf8Bytes(value,Options));
    static float MaxError(Vector3 a, Vector3 b) => MathF.Max(MathF.Abs(a.X-b.X), MathF.Max(MathF.Abs(a.Y-b.Y),MathF.Abs(a.Z-b.Z)));
    static bool Contains(Vector3 min, Vector3 max, Vector3 p) => p.X>=min.X && p.Y>=min.Y && p.Z>=min.Z && p.X<=max.X && p.Y<=max.Y && p.Z<=max.Z;
    static void Bounds(Vector3 min, Vector3 max)
    { Need(A(min).Concat(A(max)).All(float.IsFinite) && min.X<max.X && min.Y<max.Y && min.Z<max.Z,"Invalid native bounds"); }
    static void NativeBounds(string path,Vector3 min,Vector3 max)
    {
        byte[] bytes=File.ReadAllBytes(path);
        int I(int offset)=>System.Buffers.Binary.BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(offset,4));
        Need(bytes.Length>=128&&System.Text.Encoding.ASCII.GetString(bytes,0,8)=="FLVER\0L\0"&&I(8)==0x20021
            && I(20)==0&&I(24)==1&&I(28)==1&&I(32)==1,"Actual native bounds header identity differs");
        int node=128+I(20)*64+I(24)*32,mesh=node+I(28)*128,bounds=I(mesh+24);
        Need(bounds>=128&&bounds+24<=bytes.Length,"Actual native mesh bounds offset invalid");
        Vector3 VAt(int offset)=>new(BitConverter.ToSingle(bytes,offset),BitConverter.ToSingle(bytes,offset+4),BitConverter.ToSingle(bytes,offset+8));
        Need(VAt(40)==min&&VAt(52)==max&&VAt(node+48)==min&&VAt(node+64)==max
            && VAt(bounds)==min&&VAt(bounds+12)==max,"Actual header/node/mesh native bounds bytes differ");
    }

    static object Build(ModelPlan p, Action<string,FLVER2> preserve)
    {
        Need(p.ModelId >= 0 && !File.Exists(p.OutputFlver) && !File.Exists(p.OutputFlver+".readback.json"),"Fresh output and valid model ID required");
        byte[] geometryBytes=Read(p.Geometry), donorBytes=Read(p.LayoutDonor);
        var g=JsonSerializer.Deserialize<SourceGeometry>(geometryBytes,Options)!;
        Need(g.Schema=="UnityVfxPort.SourceGeometry.v1" && g.VertexCount>0 && g.Vertices.Length==g.VertexCount
            && g.Normals.Length==g.VertexCount && g.Tangents.Length==g.VertexCount && g.Uv0.Length==g.VertexCount,"Source geometry schema/count mismatch");
        Need(g.Skin is null || g.Skin.Value.ValueKind==JsonValueKind.Null,"Source skin cannot be silently discarded");
        Need(g.BoneMetadata.GetProperty("m_BindPose").GetArrayLength()==0
            && g.BoneMetadata.GetProperty("m_BoneNameHashes").GetArrayLength()==0,"Source bones cannot be silently discarded");
        Need(new[]{g.Uv1,g.Uv2,g.Uv3,g.Uv4,g.Uv5,g.Uv6,g.Uv7}.All(x=>x is null || x.Length==0),
            "Additional real source UVs require an exact native multi-UV layout; never replace them with zero");
        Need(g.Colors is null || g.Colors.Length==g.VertexCount,"Source color count mismatch");
        Need(p.AbsentColorPolicy=="UNITY_DEFAULT_WHITE" && p.UvPolicy=="SOURCE_UNCHANGED", "Explicit Unity default-color and unchanged-UV policies required");
        Need(float.IsFinite(p.UnitScale)&&p.UnitScale>0&&float.IsFinite(p.BoundsPadding)&&p.BoundsPadding>0&&p.BoundsPadding<=1,"Invalid explicit scale/padding");
        Matrix4x4 axis=Axis(p.Axis); float parity=axis.GetDeterminant()<0?-1:1;
        var f=FLVER2.Read(donorBytes);
        Need(f.Header.Version==0x20021&&!f.Header.BigEndian&&p.DonorMeshIndex>=0&&p.DonorMeshIndex<f.Meshes.Count,"Real little-endian NR donor required");
        var prototype=f.Meshes[p.DonorMeshIndex];
        Need(!prototype.UseBoneWeights && prototype.BoneIndices.Count==0 && prototype.Vertices.Count>0 && prototype.NodeIndex>=0,"Actual non-skinned native SFX declaration required");
        var declarations=prototype.VertexBuffers.SelectMany(b=>f.BufferLayouts[b.LayoutIndex]).ToArray();
        Need(prototype.VertexBuffers.All(b=>!b.EdgeCompressed) && prototype.VertexBuffers.Select(b=>b.BufferIndex).Distinct().Count()==prototype.VertexBuffers.Count,"Unique uncompressed native stream slots required");
        foreach(var b in prototype.VertexBuffers)Need(f.BufferLayouts[b.LayoutIndex].All(m=>m.Stream==b.BufferIndex),"Native stream ID differs from declaration");
        foreach(var semantic in new[]{FLVER.LayoutSemantic.Position,FLVER.LayoutSemantic.Normal,FLVER.LayoutSemantic.Tangent,FLVER.LayoutSemantic.UV,FLVER.LayoutSemantic.VertexColor})
            Need(declarations.Count(m=>m.Semantic==semantic)==1,"Native carrier must preserve one source "+semantic+" stream");
        Need(declarations.Single(m=>m.Semantic==FLVER.LayoutSemantic.Position).Type==FLVER.LayoutType.Float3
            && declarations.Single(m=>m.Semantic==FLVER.LayoutSemantic.UV).Type==FLVER.LayoutType.Short2
            && declarations.Single(m=>m.Semantic==FLVER.LayoutSemantic.Normal).Type==FLVER.LayoutType.UByte4
            && declarations.Single(m=>m.Semantic==FLVER.LayoutSemantic.Tangent).Type==FLVER.LayoutType.UByte4
            && declarations.Single(m=>m.Semantic==FLVER.LayoutSemantic.VertexColor).Type==FLVER.LayoutType.UByte4Norm,
            "This exact source author supports the proven native Float3/UByte4/Short2 SFX render contract");
        Need(declarations.Count(m=>m.Semantic==FLVER.LayoutSemantic.BoneIndices)==1
            && declarations.Single(m=>m.Semantic==FLVER.LayoutSemantic.BoneIndices).Type==FLVER.LayoutType.UShort2
            && !declarations.Any(m=>m.Semantic==FLVER.LayoutSemantic.BoneWeights),"Native rigid identity binding requires UShort2 without skin weights");
        string layoutFingerprint=Fingerprint(Layouts(f));
        var nativeMaterial=f.Materials[prototype.MaterialIndex];
        var material=new FLVER2.Material{Name=p.Material.Name,MTD=p.Material.Mtd,GXIndex=nativeMaterial.GXIndex,Index=0};
        Need(p.Material.Textures.Count>0 && p.Material.Textures.Select(t=>t.ParamName).Distinct().Count()==p.Material.Textures.Count,"Exact nonempty material sampler contract required");
        string[] contractSamplers;
        byte[]? contractBytes=null;
        if(p.Material.Contract is not null)
        {
            contractBytes=Read(p.Material.Contract);
            contractSamplers=p.Material.ContractFormat switch
            {
                "MATBIN"=>MATBIN.Read(contractBytes).Samplers.Select(s=>s.Type).ToArray(),
                "MTD"=>MTD.Read(contractBytes).Textures.Select(s=>s.Type).ToArray(),
                _=>throw new InvalidDataException("Explicit MTD or MATBIN contract format required")
            };
        }
        else
        {
            Need(p.Material.Mtd==nativeMaterial.MTD,"A private material requires its real pinned sampler contract");
            contractSamplers=nativeMaterial.Textures.Select(t=>t.ParamName).ToArray();
        }
        Need(contractSamplers.Length==contractSamplers.Distinct().Count() && contractSamplers.ToHashSet().SetEquals(p.Material.Textures.Select(t=>t.ParamName)),"Material/MTD exact sampler schema mismatch");
        foreach(var s in p.Material.Textures)
        {
            var template=nativeMaterial.Textures.FirstOrDefault(t=>t.ParamName==s.ParamName) ?? nativeMaterial.Textures[0];
            material.Textures.Add(new FLVER2.Texture{ParamName=s.ParamName,Path=s.Path,TilingScale=Vector2.One,
                TilingTypeU=template.TilingTypeU,TilingTypeV=template.TilingTypeV,Unk14=template.Unk14,Unk18=template.Unk18,Unk1C=template.Unk1C});
        }
        var mesh=new FLVER2.Mesh{NodeIndex=0,MaterialIndex=0,UseBoneWeights=false,BoundingBox=new()};
        mesh.VertexBuffers=prototype.VertexBuffers.Select(b=>new FLVER2.VertexBuffer(b.LayoutIndex){BufferIndex=b.BufferIndex,EdgeCompressed=false}).ToList();
        var min=new Vector3(float.PositiveInfinity);var max=new Vector3(float.NegativeInfinity);
        foreach(int i in Enumerable.Range(0,g.VertexCount))
        {
            var pos=Vector3.TransformNormal(V(g.Vertices[i]),axis)*p.UnitScale;
            var normal=Vector3.TransformNormal(V(g.Normals[i]),axis);
            Need(g.Tangents[i].Length==4&&g.Tangents[i].All(float.IsFinite)&&MathF.Abs(g.Tangents[i][3])==1,"Source tangent dimensions/sign invalid");
            var tangent=Vector3.TransformNormal(V(g.Tangents[i][..3]),axis);
            Need(g.Uv0[i].Length==2&&g.Uv0[i].All(float.IsFinite)&&g.Uv0[i].All(v=>v*2048>=short.MinValue&&v*2048<=short.MaxValue),"UV0 exceeds native Short2 range");
            Need(A(normal).Concat(A(tangent)).All(v=>v>=-1.000001f&&v<=1.000001f),"Source normal/tangent exceeds native normalized range");
            var vertex=new FLVER.Vertex{Position=pos,Normal=normal,NormalW=0};
            vertex.BoneIndices[0]=0;vertex.BoneIndices[1]=0;
            vertex.Tangents.Add(new(tangent,g.Tangents[i][3]*parity));
            vertex.UVs.Add(new(g.Uv0[i][0],g.Uv0[i][1],0));
            float[] color=g.Colors?[i] ?? [1,1,1,1];
            Need(color.Length==4&&color.All(v=>float.IsFinite(v)&&v>=0&&v<=1),"Source RGBA must fit native UNorm");
            vertex.Colors.Add(new FLVER.VertexColor(color[3],color[0],color[1],color[2]));
            mesh.Vertices.Add(vertex);min=Vector3.Min(min,pos);max=Vector3.Max(max,pos);
        }
        var indices=g.Triangles.SelectMany(t=>
        {Need(t.Length==3&&t.All(i=>i>=0&&i<g.VertexCount),"Invalid source triangle");return parity<0?new[]{t[0],t[2],t[1]}:t;}).ToList();
        Need(indices.Count==g.Indices.Length&&indices.Count>0&&indices.Count%3==0,"Full source triangle coverage required");
        mesh.FaceSets=[new FLVER2.FaceSet(FLVER2.FaceSet.FSFlags.None,false,p.CullBackfaces,0,indices)];
        min-=new Vector3(p.BoundsPadding);max+=new Vector3(p.BoundsPadding);Bounds(min,max);
        mesh.BoundingBox.Min=min;mesh.BoundingBox.Max=max;mesh.BoundingBox.Unk=Vector3.Zero;
        var node=new FLVER.Node{Name="VFX_Source_"+p.ModelId,ParentIndex=-1,FirstChildIndex=-1,NextSiblingIndex=-1,PreviousSiblingIndex=-1,
            Translation=Vector3.Zero,Rotation=Vector3.Zero,Scale=Vector3.One,BoundingBoxMin=min,BoundingBoxMax=max,Flags=FLVER.Node.NodeFlags.Mesh|FLVER.Node.NodeFlags.Bone};
        f.Nodes=[node];f.Skeletons=new FLVER2.SkeletonSet{BaseSkeleton=[new(0)],AllSkeletons=[new(0)]};f.Dummies=[];
        f.Materials=[material];f.Meshes=[mesh];f.Header.BoundingBoxMin=min;f.Header.BoundingBoxMax=max;
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(p.OutputFlver))!);
        f.Write(p.OutputFlver);preserve(p.OutputFlver,f);
        var rb=FLVER2.Read(p.OutputFlver);var rm=rb.Meshes.Single();
        Need(rb.Header.Version==0x20021&&Fingerprint(Layouts(rb))==layoutFingerprint,"Actual NR version/layout readback failed");
        Need(rm.VertexBuffers.Select(b=>(b.BufferIndex,b.LayoutIndex)).SequenceEqual(mesh.VertexBuffers.Select(b=>(b.BufferIndex,b.LayoutIndex)))
            && rm.VertexBuffers.All(b=>rb.BufferLayouts[b.LayoutIndex].All(m=>m.Stream==b.BufferIndex)),"Actual native sparse stream contract failed");
        Need(!rm.UseBoneWeights&&rm.BoneIndices.Count==0&&rm.NodeIndex==0&&rm.Vertices.Count==g.VertexCount&&rb.Nodes.Count==1
            && rb.Nodes[0].Translation==Vector3.Zero&&rb.Nodes[0].Rotation==Vector3.Zero&&rb.Nodes[0].Scale==Vector3.One
            && rb.Skeletons.BaseSkeleton.Single().NodeIndex==0&&rb.Skeletons.AllSkeletons.Single().NodeIndex==0,"Actual rigid identity carrier differs");
        Need(rm.FaceSets.Single().Indices.SequenceEqual(indices)&&rm.FaceSets.Single().CullBackfaces==p.CullBackfaces,"Actual source topology/culling differs");
        float positionError=0,normalError=0,tangentError=0,uvError=0,colorError=0;
        for(int i=0;i<g.VertexCount;i++)
        {
            var expected=mesh.Vertices[i];var actual=rm.Vertices[i];
            positionError=Math.Max(positionError,MaxError(actual.Position,expected.Position));
            normalError=Math.Max(normalError,MaxError(actual.Normal,expected.Normal));
            tangentError=Math.Max(tangentError,MaxError(new(actual.Tangents[0].X,actual.Tangents[0].Y,actual.Tangents[0].Z),new(expected.Tangents[0].X,expected.Tangents[0].Y,expected.Tangents[0].Z)));
            Need(Math.Sign(actual.Tangents[0].W)==Math.Sign(expected.Tangents[0].W),"Actual source tangent handedness changed");
            uvError=Math.Max(uvError,MaxError(actual.UVs[0],expected.UVs[0]));
            var c=actual.Colors.Single();var ec=expected.Colors.Single();colorError=Math.Max(colorError,new[]{MathF.Abs(c.R-ec.R),MathF.Abs(c.G-ec.G),MathF.Abs(c.B-ec.B),MathF.Abs(c.A-ec.A)}.Max());
            Need(actual.NormalW==0&&actual.BoneIndices[0]==0&&actual.BoneIndices[1]==0&&Contains(min,max,actual.Position),"Actual rigid vertex/bounds invalid");
        }
        Need(positionError==0&&normalError<=1f/127+tolerance&&tangentError<=1f/127+tolerance&&uvError<=.5f/2048+tolerance&&colorError<=.5f/255+tolerance,"Actual source attribute exceeds declared native quantization precision");
        Need(Fingerprint(Material(rb.Materials.Single()))==Fingerprint(Material(material)),"Actual material/sampler readback differs");
        Bounds(rb.Header.BoundingBoxMin,rb.Header.BoundingBoxMax);Bounds(rb.Nodes[0].BoundingBoxMin,rb.Nodes[0].BoundingBoxMax);Bounds(rm.BoundingBox.Min,rm.BoundingBox.Max);
        Need(rb.Header.BoundingBoxMin==min&&rb.Header.BoundingBoxMax==max&&rb.Nodes[0].BoundingBoxMin==min&&rb.Nodes[0].BoundingBoxMax==max
            && rm.BoundingBox.Min==min&&rm.BoundingBox.Max==max,"Actual header/node/mesh bounds differ");
        NativeBounds(p.OutputFlver,min,max);
        Need(Read(p.Geometry).SequenceEqual(geometryBytes)&&Read(p.LayoutDonor).SequenceEqual(donorBytes)
            &&(p.Material.Contract is null||Read(p.Material.Contract).SequenceEqual(contractBytes!)),"Protected source changed");
        string outputHash=Hash(File.ReadAllBytes(p.OutputFlver));
        File.WriteAllText(p.OutputFlver+".readback.json",JsonSerializer.Serialize(new
        {schema="EldenNR.SourceSfxGeometryReadback.v1",modelId=p.ModelId,source=g.Identity,sourceName=g.Name,flver=p.OutputFlver,sha256=outputHash,
            vertices=rm.Vertices.Select(v=>new {p=A(v.Position),n=A(v.Normal),t=new[]{v.Tangents[0].X,v.Tangents[0].Y,v.Tangents[0].Z,v.Tangents[0].W},uv=new[]{v.UVs[0].X,v.UVs[0].Y},c=new[]{v.Colors[0].R,v.Colors[0].G,v.Colors[0].B,v.Colors[0].A}}),
            indices=rm.FaceSets[0].Indices,streams=rm.VertexBuffers.Select(b=>new {b.BufferIndex,b.LayoutIndex}),bounds=new {min=A(min),max=A(max)},material=Material(rb.Materials.Single())},Options));
        return new {modelId=p.ModelId,source=g.Identity,sourceName=g.Name,flver=p.OutputFlver,sha256=outputHash,sourceGeometry=p.Geometry,
            renderContract=p.LayoutDonor,p.Material,vertexCount=g.VertexCount,indexCount=indices.Count,sourceAttributesPreservedWithinNativePrecision=true,
            positionError,normalError,tangentError,uvError,colorError,sourceColorsPresent=g.Colors is not null,
            absentColorPolicy=p.AbsentColorPolicy,realNativeStreams=true,rigidIdentityCarrier=true,nativeHeaderNodeMeshBoundsReadback=true,
            sourceUnchanged=true,sourceAnimationObjectsImported=0,gameplay="NOT_RUN"};
    }
    const float tolerance=1e-6f;
    public static int Run(string planPath,string reportPath,Action<string,FLVER2> preserve)
    {
        var plan=JsonSerializer.Deserialize<Plan>(File.ReadAllText(planPath),Options)!;
        Need(plan.Schema=="EldenNR.AuthorSourceSfxGeometry.v1"&&plan.Models.Count>0&&!File.Exists(reportPath),"Valid source SFX recipe and fresh report required");
        Need(plan.Models.Select(m=>m.ModelId).Distinct().Count()==plan.Models.Count&&plan.Models.Select(m=>Path.GetFullPath(m.OutputFlver)).Distinct(StringComparer.OrdinalIgnoreCase).Count()==plan.Models.Count,"Duplicate model ID/output");
        var rows=plan.Models.Select(m=>Build(m,preserve)).ToArray();
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new {schema="EldenNR.AuthorSourceSfxGeometry.Report.v1",status="PASS",models=rows,gameplay="NOT_RUN"},Options));
        Console.WriteLine("SOURCE_SFX_GEOMETRY_READBACK_PASS "+rows.Length);return 0;
    }
}
