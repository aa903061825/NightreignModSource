using System.Numerics;
using System.Security.Cryptography;
using System.Text.Json;
using SoulsFormats;

// Bounds-only native FLVER repair. Patch original bytes, avoiding any vertex
// requantization or changes to sparse native vertex stream indices.
public static class RepairRenderBounds
{
    public record Pin(string Path,string Sha256);
    public record Plan(string Schema,Pin Flver,List<Pin> Inputs,string InputDirectory,string OutputDirectory,string OutputFlver,string Oodle,List<string> Parts,float MeshPadding,float ModelPadding,float NodePadding,Pin? VertexPositions=null,Dictionary<int,int>? MeshNodes=null,Pin? SourcePartsFlver=null);
    static string Hash(byte[] b)=>Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
    static void Need(bool b,string m){if(!b)throw new InvalidDataException(m);}
    static float[] A(Vector3 v)=>[v.X,v.Y,v.Z];
    public static int Run(string planPath,string reportPath)
    {
        var options=new JsonSerializerOptions{PropertyNameCaseInsensitive=true,WriteIndented=true};
        var p=JsonSerializer.Deserialize<Plan>(File.ReadAllText(planPath),options)!;
        Need(p.Schema=="EldenNR.RepairRenderBounds.v1","Unsupported schema");
        foreach(var pin in p.Inputs.Append(p.Flver).Concat(p.SourcePartsFlver is null?Array.Empty<Pin>():new[]{p.SourcePartsFlver}))Need(Hash(File.ReadAllBytes(pin.Path))==pin.Sha256.ToLowerInvariant(),"Stale input "+pin.Path);
        Need(!Directory.Exists(p.OutputDirectory)&&!File.Exists(p.OutputFlver)&&!File.Exists(reportPath),"Fresh output required");
        Need(new[]{p.MeshPadding,p.ModelPadding,p.NodePadding}.All(x=>float.IsFinite(x)&&x>=0&&x<=1),"Explicit padding must be finite, 0..1m");
        Need(p.Parts.Count>0&&p.Parts.Distinct().Count()==p.Parts.Count,"Distinct parts required");
        System.Runtime.InteropServices.NativeLibrary.Load(p.Oodle);
        var source=File.ReadAllBytes(p.Flver.Path);var bytes=(byte[])source.Clone();var f=FLVER2.Read(source);
        Need(!f.Header.BigEndian&&f.Header.Version==0x20021&&source.AsSpan(0,8).SequenceEqual("FLVER\0L\0"u8),"Only uncompressed little-endian Nightreign 0x20021 supported");
        int I(int offset)=>BitConverter.ToInt32(source,offset);
        Need(I(20)==f.Dummies.Count&&I(24)==f.Materials.Count&&I(28)==f.Nodes.Count&&I(32)==f.Meshes.Count,"Native table counts differ");
        int nodeTable=checked(128+f.Dummies.Count*64+f.Materials.Count*32),meshTable=checked(nodeTable+f.Nodes.Count*128);
        var spans=new List<(int Offset,byte[] Before,byte[] After)>();var edits=new List<object>();var patchedBytes=new HashSet<int>();
        void Patch(int offset,Vector3 old,Vector3 value){
            Need(offset>=0&&offset+12<=bytes.Length&&A(value).All(float.IsFinite),"Invalid patch range/value");
            var before=A(old).SelectMany(BitConverter.GetBytes).ToArray();var after=A(value).SelectMany(BitConverter.GetBytes).ToArray();
            Need(source.AsSpan(offset,12).SequenceEqual(before),"Native field offset mismatch at "+offset);
            Need(Enumerable.Range(offset,12).All(patchedBytes.Add),"Overlapping native fields");
            after.CopyTo(bytes,offset);spans.Add((offset,before,after));
        }
        var nodeEdits=new List<object>();
        // Reuse only already registered, unweighted identity root mesh carriers.
        // Change each selected mesh's NodeIndex in place; never modify the rig,
        // node flags, SkeletonSet registrations or any vertex skin binding.
        if(p.MeshNodes is {Count:>0}){
            Need(f.Skeletons!=null,"Mesh reassignment requires native SkeletonSets");
            var weighted=f.Meshes.SelectMany(m=>m.Vertices).SelectMany(v=>Enumerable.Range(0,4).Where(k=>v.BoneWeights[k]>0).Select(k=>v.BoneIndices[k])).ToHashSet();
            foreach(var pair in p.MeshNodes){
                int mi=pair.Key,ni=pair.Value;Need(mi>=0&&mi<f.Meshes.Count&&ni>=0&&ni<f.Nodes.Count,"Mesh node mapping out of range");
                var n=f.Nodes[ni];Need((int)n.Flags==4&&n.ParentIndex==-1&&n.ComputeLocalTransform()==Matrix4x4.Identity&&!weighted.Contains(ni),"New carrier must be an unweighted identity root Mesh node");
                Need(f.Skeletons!.BaseSkeleton.Count(x=>x.NodeIndex==ni)==1&&f.Skeletons.AllSkeletons.Count(x=>x.NodeIndex==ni)==1,"New carrier must be registered once in each native SkeletonSet");
                int offset=checked(meshTable+mi*48+16),old=f.Meshes[mi].NodeIndex;Need(I(offset)==old,"Native mesh NodeIndex offset mismatch");
                if(old==ni)continue;
                Need(Enumerable.Range(offset,4).All(patchedBytes.Add),"Overlapping mesh index field");
                var previous=BitConverter.GetBytes(old);var after=BitConverter.GetBytes(ni);after.CopyTo(bytes,offset);spans.Add((offset,previous,after));f.Meshes[mi].NodeIndex=ni;
                nodeEdits.Add(new{mesh=mi,before=old,after=ni,node=n.Name,registration="EXISTING_BOTH_TABLES_EXACT",skinConsumers=0});
            }
        }
        int positionEdits=0;
        // Optional same-topology cosmetic positions. Only the observed native
        // standalone Float3 position stream is supported; all normal, UV,
        // tangent, weight and topology bytes stay original. Bone-proxy cloth
        // remains independent of these display vertices; mesh cloth callers
        // must separately establish their deformation compatibility.
        if(p.VertexPositions!=null){
            Need(Hash(File.ReadAllBytes(p.VertexPositions.Path))==p.VertexPositions.Sha256.ToLowerInvariant(),"Stale vertex positions");
            var positions=JsonSerializer.Deserialize<List<float[][]>>(File.ReadAllText(p.VertexPositions.Path))!;
            Need(positions.Count==f.Meshes.Count,"Position mesh count differs");
            int table=checked(meshTable+f.Meshes.Count*48+I(80)*32),data=I(12);
            Need(I(36)==f.Meshes.Sum(m=>m.VertexBuffers.Count),"Native buffer count differs");
            for(int mi=0;mi<f.Meshes.Count;mi++){
                var mesh=f.Meshes[mi];Need(positions[mi].Length==mesh.Vertices.Count,"Position vertex count differs");
                int found=0;
                foreach(var vb in mesh.VertexBuffers){
                    Need(I(table)==vb.BufferIndex&&I(table+4)==vb.LayoutIndex&&I(table+12)==mesh.Vertices.Count&&!vb.EdgeCompressed,"Native position buffer identity differs");
                    var layout=f.BufferLayouts[vb.LayoutIndex];
                    if(layout.Any(m=>m.Semantic==FLVER.LayoutSemantic.Position)){
                        found++;Need(layout.Count==1&&layout[0].Semantic==FLVER.LayoutSemantic.Position&&layout[0].Type==FLVER.LayoutType.Float3&&I(table+8)==12&&I(table+24)==mesh.Vertices.Count*12,"Only standalone Float3 positions supported");
                        int start=checked(data+I(table+28));
                        for(int vi=0;vi<mesh.Vertices.Count;vi++){
                            var a=positions[mi][vi];Need(a.Length==3&&a.All(float.IsFinite),"Invalid cosmetic position");
                            var old=mesh.Vertices[vi].Position;var value=new Vector3(a[0],a[1],a[2]);
                            Need(Vector3.Distance(old,value)<=.1f,"Cosmetic position exceeds 10cm guard");
                            if(old!=value){Patch(checked(start+vi*12),old,value);mesh.Vertices[vi].Position=value;positionEdits++;}
                        }
                    }
                    table+=32;
                }
                Need(found==1,"Exactly one native position stream required");
            }
        }
        var modelMin=new Vector3(float.PositiveInfinity);var modelMax=new Vector3(float.NegativeInfinity);
        var world=new Matrix4x4[f.Nodes.Count];var states=new byte[f.Nodes.Count];
        Matrix4x4 World(int i){Need(i>=0&&i<f.Nodes.Count&&states[i]!=1,"Invalid/cyclic node hierarchy");if(states[i]==2)return world[i];states[i]=1;var n=f.Nodes[i];world[i]=n.ComputeLocalTransform();if(n.ParentIndex>=0)world[i]*=World(n.ParentIndex);states[i]=2;return world[i];}
        var inv=new Matrix4x4[f.Nodes.Count];for(int i=0;i<f.Nodes.Count;i++)Need(Matrix4x4.Invert(World(i),out inv[i]),"Singular node transform "+i);
        var points=Enumerable.Range(0,f.Nodes.Count).Select(_=>new List<Vector3>()).ToArray();
        for(int mi=0;mi<f.Meshes.Count;mi++){
            var m=f.Meshes[mi];Need(m.UseBoneWeights&&m.BoneIndices.Count==0&&m.BoundingBox!=null&&m.Vertices.Count>0,"Direct skinned bounded mesh required");
            Need(m.NodeIndex>=0&&m.NodeIndex<f.Nodes.Count&&((int)f.Nodes[m.NodeIndex].Flags&5)==4,"Invalid referenced mesh node");
            var min=new Vector3(float.PositiveInfinity);var max=new Vector3(float.NegativeInfinity);
            foreach(var v in m.Vertices){
                Need(A(v.Position).All(float.IsFinite),"Nonfinite vertex");min=Vector3.Min(min,v.Position);max=Vector3.Max(max,v.Position);
                points[m.NodeIndex].Add(Vector3.Transform(v.Position,inv[m.NodeIndex]));
                for(int k=0;k<4;k++)if(v.BoneWeights[k]>0){int bi=v.BoneIndices[k];Need(bi>=0&&bi<f.Nodes.Count,"Bone index out of range");if(bi!=m.NodeIndex)points[bi].Add(Vector3.Transform(v.Position,inv[bi]));}
            }
            modelMin=Vector3.Min(modelMin,min);modelMax=Vector3.Max(modelMax,max);
            int offset=I(meshTable+mi*48+24);Need(offset!=0,"Missing native mesh bounds");
            var paddedMin=min-new Vector3(p.MeshPadding);var paddedMax=max+new Vector3(p.MeshPadding);
            var half=Vector3.Max((paddedMax-paddedMin)*.5f,new Vector3(1e-6f));var center=(paddedMin+paddedMax)*.5f;
            Patch(offset,m.BoundingBox!.Min,half);Patch(offset+12,m.BoundingBox.Max,Vector3.Zero);Patch(offset+24,m.BoundingBox.Unk,center);
            edits.Add(new{domain="mesh",index=mi,beforeMin=A(m.BoundingBox.Min),beforeMax=A(m.BoundingBox.Max),beforeCenter=A(m.BoundingBox.Unk),afterHalfExtents=A(half),afterRotation=A(Vector3.Zero),afterCenter=A(center),envelopeMin=A(paddedMin),envelopeMax=A(paddedMax)});
        }
        modelMin-=new Vector3(p.ModelPadding);modelMax+=new Vector3(p.ModelPadding);
        Patch(40,f.Header.BoundingBoxMin,modelMin);Patch(52,f.Header.BoundingBoxMax,modelMax);
        edits.Add(new{domain="header",beforeMin=A(f.Header.BoundingBoxMin),beforeMax=A(f.Header.BoundingBoxMax),afterMin=A(modelMin),afterMax=A(modelMax)});
        var referenced=f.Meshes.Select(m=>m.NodeIndex).ToHashSet();
        for(int i=0;i<f.Nodes.Count;i++)if(points[i].Count>0){
            float pad=referenced.Contains(i)?p.ModelPadding:p.NodePadding;var min=points[i].Aggregate(Vector3.Min)-new Vector3(pad);var max=points[i].Aggregate(Vector3.Max)+new Vector3(pad);var n=f.Nodes[i];
            Patch(nodeTable+i*128+48,n.BoundingBoxMin,min);Patch(nodeTable+i*128+64,n.BoundingBoxMax,max);
            edits.Add(new{domain="node",index=i,name=n.Name,referencedMesh=referenced.Contains(i),beforeMin=A(n.BoundingBoxMin),beforeMax=A(n.BoundingBoxMax),afterMin=A(min),afterMax=A(max)});
        }
        Directory.CreateDirectory(Path.GetDirectoryName(p.OutputFlver)!);File.WriteAllBytes(p.OutputFlver,bytes);
        var written=File.ReadAllBytes(p.OutputFlver);var read=FLVER2.Read(written);
        foreach(var span in spans)Need(written.AsSpan(span.Offset,span.After.Length).SequenceEqual(span.After),"Actual selected native field mismatch");
        Need(read.Meshes.Count==f.Meshes.Count&&read.Nodes.Count==f.Nodes.Count,"Actual FLVER parse mismatch");
        for(int mi=0;mi<f.Meshes.Count;mi++)Need(read.Meshes[mi].NodeIndex==f.Meshes[mi].NodeIndex&&read.Meshes[mi].Vertices.Select(v=>v.Position).SequenceEqual(f.Meshes[mi].Vertices.Select(v=>v.Position)),"Actual mesh node/position differs");
        Need(read.Header.BoundingBoxMin==modelMin&&read.Header.BoundingBoxMax==modelMax,"Actual model bounds differ");
        Need(read.Meshes.All(m=>MeshVolume.Contains(m.BoundingBox,m.Vertices.Select(v=>v.Position))),"Written native oriented mesh volume misses geometry");
        foreach(int ni in referenced){var n=read.Nodes[ni];Need(A(n.BoundingBoxMin).Concat(A(n.BoundingBoxMax)).All(float.IsFinite)&&n.BoundingBoxMin.X<n.BoundingBoxMax.X&&n.BoundingBoxMin.Y<n.BoundingBoxMax.Y&&n.BoundingBoxMin.Z<n.BoundingBoxMax.Z,"Referenced node still invalid");}
        // Restore only the declared bound spans, proving EVERY other byte exact:
        // streams, vertices, rig, flags, names, GX, materials, indices and layout.
        var restored=(byte[])written.Clone();foreach(var s in spans)s.Before.CopyTo(restored,s.Offset);Need(restored.SequenceEqual(source),"Unowned native byte changed");
        Directory.CreateDirectory(p.OutputDirectory);
        foreach(var src in Directory.EnumerateFiles(p.InputDirectory,"*",SearchOption.AllDirectories)){var dst=Path.Combine(p.OutputDirectory,Path.GetRelativePath(p.InputDirectory,src));Directory.CreateDirectory(Path.GetDirectoryName(dst)!);File.Copy(src,dst);}
        var parts=new List<object>();
        byte[] partSource=p.SourcePartsFlver==null?source:File.ReadAllBytes(p.SourcePartsFlver.Path);
        foreach(var part in p.Parts){var path=Path.Combine(p.OutputDirectory,"parts",part);var b=BND4.Read(path);var entry=b.Files.Single(q=>q.Name.EndsWith(".flver",StringComparison.OrdinalIgnoreCase));Need(entry.Bytes.SequenceEqual(partSource),"Part has different pinned source FLVER");var old=b.Files.ToDictionary(q=>q.ID,q=>Hash(q.Bytes));entry.Bytes=written;b.Write(path);var rb=BND4.Read(path);Need(rb.Files.Select(q=>q.ID).SequenceEqual(b.Files.Select(q=>q.ID)),"Binder order changed");foreach(var e in rb.Files)Need(Hash(e.Bytes)==(e.ID==entry.ID?Hash(written):old[e.ID]),"Other binder member changed");parts.Add(new{part,sha256=Hash(File.ReadAllBytes(path)),otherMembers="BYTE_IDENTICAL"});}
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{schema=p.Schema,status=nodeEdits.Count>0?"MESH_NODES_AND_BOUNDS_NATIVE_BYTE_PATCH_READBACK_PASS":positionEdits==0?"BOUNDS_ONLY_NATIVE_BYTE_PATCH_READBACK_PASS":"POSITIONS_AND_BOUNDS_NATIVE_BYTE_PATCH_READBACK_PASS",sourceSha256=Hash(source),partSourceSha256=Hash(partSource),outputSha256=Hash(written),editedSpans=spans.Count,positionEdits,meshNodeEdits=nodeEdits,edits,p.MeshPadding,p.ModelPadding,p.NodePadding,unusedNodes="UNCHANGED",protectedFlver=nodeEdits.Count>0?"EVERY_NON_SELECTED_NODEINDEX_NON_POSITION_NON_BOUNDS_BYTE_IDENTICAL":positionEdits==0?"EVERY_NON_BOUNDS_BYTE_IDENTICAL":"EVERY_NON_POSITION_NON_BOUNDS_BYTE_IDENTICAL",parts,gameplay="NOT_RUN",causality="Finite bounds and mesh carrier registration verified; disappearance root cause remains a gameplay hypothesis"},options));
        Console.WriteLine("RENDER_BOUNDS_READBACK_PASS "+reportPath);return 0;
    }
}

internal static class MeshVolume
{
    static bool Finite(Vector3 v)=>float.IsFinite(v.X)&&float.IsFinite(v.Y)&&float.IsFinite(v.Z);
    static float[] A(Vector3 v)=>[v.X,v.Y,v.Z];
    public static bool Contains(FLVER2.Mesh.BoundingBoxes? b,IEnumerable<Vector3> points)
    {
        if(b==null||!Finite(b.Min)||!Finite(b.Max)||!Finite(b.Unk)||b.Min.X<=0||b.Min.Y<=0||b.Min.Z<=0)return false;
        var rotation=Matrix4x4.CreateRotationZ(b.Max.Z)*Matrix4x4.CreateRotationX(b.Max.X)*Matrix4x4.CreateRotationY(b.Max.Y);
        if(!Matrix4x4.Invert(rotation,out var inverse))return false;
        var limit=b.Min+new Vector3(.0001f);
        return points.All(p=>{var v=Vector3.Abs(Vector3.Transform(p-b.Unk,inverse));return Finite(v)&&v.X<=limit.X&&v.Y<=limit.Y&&v.Z<=limit.Z;});
    }
    // Called only after an actual native direct-skin donor has established this layout.
}
