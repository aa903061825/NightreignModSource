using System.Numerics;
using System.Security.Cryptography;
using System.Text.Json;
using SoulsFormats;

// Read-only static packet export for an independently labelled shader preview.
public static class ExportShaderPreview
{
    public sealed record Pin(string Path, string Sha256);
    public sealed record Selection(int MeshIndex, string NativeMaterial, string SourceMaterial);
    public sealed record Plan(string Schema, Pin Model, string Output, int ExpectedMeshCount, Selection[] Meshes, bool AllowMissingTangents = false, bool IncludeSkinning = false);
    static readonly JsonSerializerOptions Opt = new() { PropertyNameCaseInsensitive = true, PropertyNamingPolicy = JsonNamingPolicy.CamelCase };
    static void Need(bool ok, string message) { if (!ok) throw new InvalidDataException(message); }
    static string Hash(string path) => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant();
    static Vector3 Packet(Vector3 v) => new(v.X, -v.Z, v.Y);
    static void Add(List<float> list, Vector3 value) { Need(float.IsFinite(value.X) && float.IsFinite(value.Y) && float.IsFinite(value.Z), "Nonfinite geometry"); list.AddRange([value.X,value.Y,value.Z]); }
    public static int Run(string recipe, string report)
    {
        var p = JsonSerializer.Deserialize<Plan>(File.ReadAllText(recipe), Opt)!;
        Need(p.Schema == "EldenNR.ShaderPreviewPacket.v1" && !File.Exists(p.Output), "Fresh shader preview output required");
        Need(Hash(p.Model.Path) == p.Model.Sha256 && p.Meshes.Select(x=>x.MeshIndex).Distinct().Count()==p.Meshes.Length, "Stale or ambiguous source");
        var f = FLVER2.Read(p.Model.Path); Need(f.Meshes.Count == p.ExpectedMeshCount, "Model coverage differs");
        Matrix4x4 World(int i) {
            var matrix=Matrix4x4.Identity; var seen=new HashSet<int>();
            while(i>=0) { Need(i<f.Nodes.Count && seen.Add(i),"Invalid rigid hierarchy");var n=f.Nodes[i];matrix*=Matrix4x4.CreateScale(n.Scale)*Matrix4x4.CreateRotationX(n.Rotation.X)*Matrix4x4.CreateRotationZ(n.Rotation.Z)*Matrix4x4.CreateRotationY(n.Rotation.Y)*Matrix4x4.CreateTranslation(n.Translation);i=n.ParentIndex; }
            return matrix;
        }
        var meshes=new List<object>();var counts=new List<object>();
        foreach(var s in p.Meshes) {
            Need(s.MeshIndex>=0 && s.MeshIndex<f.Meshes.Count,"Mesh outside model");var m=f.Meshes[s.MeshIndex];var material=f.Materials[m.MaterialIndex];Need(material.Name==s.NativeMaterial,"Material identity differs");
            var positions=new List<float>();var normals=new List<float>();var tangents=new List<float>();var colors=new List<float>();var uv=new List<float>();var uvExtra=new List<float>();
            var skinIndices=new List<int>();var skinWeights=new List<float>();
            bool nativeTangents=m.Vertices.All(v=>v.Tangents.Count>0);
            Need(nativeTangents || p.AllowMissingTangents,"Missing native tangents");
            foreach(var v in m.Vertices) {
                Need(v.UVs.Count>0,"Missing native UV attributes");var position=v.Position;var normal=v.Normal;var tangent=nativeTangents?new Vector3(v.Tangents[0].X,v.Tangents[0].Y,v.Tangents[0].Z):Vector3.Zero;
                if(!m.UseBoneWeights){int i=v.NormalW>=0 && v.NormalW<f.Nodes.Count?v.NormalW:m.NodeIndex;var matrix=World(i);position=Vector3.Transform(position,matrix);normal=Vector3.TransformNormal(normal,matrix);tangent=Vector3.TransformNormal(tangent,matrix);}
                Add(positions,Packet(position));Add(normals,Packet(normal));if(nativeTangents){Add(tangents,Packet(tangent));tangents.Add(v.Tangents[0].W>=0?1:-1);}
                uv.AddRange([v.UVs[0].X,1-v.UVs[0].Y]);var second=v.UVs.Count>1?v.UVs[1]:v.UVs[0];uvExtra.AddRange([second.X,1-second.Y]);
                // Float arguments select linear white; integer 1 would choose
                // the byte overload and accidentally export 1/255.
                var c=v.Colors.Count>0?v.Colors[0]:new FLVER.VertexColor(1f,1f,1f,1f);colors.AddRange([c.R,c.G,c.B,c.A]);
                if(p.IncludeSkinning) {
                    if(m.UseBoneWeights) {
                        float sum=0;
                        for(int lane=0;lane<4;lane++) {
                            float w=v.BoneWeights[lane];Need(float.IsFinite(w)&&w>=0,"Invalid native skin weight");
                            int index=v.BoneIndices[lane];
                            if(w>0) {if(m.BoneIndices.Count>0){Need(index>=0&&index<m.BoneIndices.Count,"Skin palette index outside mesh");index=m.BoneIndices[index];}Need(index>=0&&index<f.Nodes.Count,"Skin index outside native rig");}
                            else index=0;
                            skinIndices.Add(index);skinWeights.Add(w);sum+=w;
                        }
                        Need(Math.Abs(sum-1)<.02f,"Native weighted vertex has incomplete influences");
                    } else {
                        int index=v.NormalW>=0&&v.NormalW<f.Nodes.Count?v.NormalW:m.NodeIndex;
                        Need(index>=0&&index<f.Nodes.Count,"Rigid skin vertex has no native bone");
                        skinIndices.AddRange([index,0,0,0]);skinWeights.AddRange([1,0,0,0]);
                    }
                }
            }
            var indices=new List<int>();foreach(var face in m.FaceSets.Where(x=>(int)x.Flags==0)) {
                var triangles=face.Triangulate(false);for(int i=0;i+2<triangles.Count;i+=3){int a=triangles[i],b=triangles[i+1],c=triangles[i+2];if(a==b || b==c || a==c)continue;Need(a>=0&&b>=0&&c>=0&&a<m.Vertices.Count&&b<m.Vertices.Count&&c<m.Vertices.Count,"Bad triangle");indices.AddRange([a,b,c]);}
            }
            Need(indices.Count>0,"Empty selected mesh");
            meshes.Add(new{meshIndex=s.MeshIndex,materialIndex=m.MaterialIndex,material=s.NativeMaterial,sourceMaterial=s.SourceMaterial,positions,normals,tangents,nativeTangents,vertexColors=colors,uv,uvExtra,indices,skinIndices,skinWeights,nativeCullBackfaces=m.FaceSets.Where(x=>(int)x.Flags==0).All(x=>x.CullBackfaces),nativeTextures=material.Textures.Select(x=>new{x.ParamName,x.Path})});counts.Add(new{meshIndex=s.MeshIndex,vertices=m.Vertices.Count,triangles=indices.Count/3,skinVertices=skinWeights.Count/4});
        }
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(p.Output))!);
        var skinRig=p.IncludeSkinning?f.Nodes.Select(n=>new{name=n.Name,parent=n.ParentIndex,translation=new[]{n.Translation.X,n.Translation.Y,n.Translation.Z},rotation=new[]{n.Rotation.X,n.Rotation.Y,n.Rotation.Z},scale=new[]{n.Scale.X,n.Scale.Y,n.Scale.Z}}).ToArray():null;
        File.WriteAllText(p.Output,JsonSerializer.Serialize(new{schema=p.Schema,source=p.Model,coordinateSystem="Z-up packet (native x,-z,y); source UV V restored",pose="Actual model-space bind pose; no animation",skinRig,meshes},Opt));
        using var read=JsonDocument.Parse(File.ReadAllText(p.Output));Need(read.RootElement.GetProperty("meshes").GetArrayLength()==p.Meshes.Length && Hash(p.Model.Path)==p.Model.Sha256,"Packet/source readback differs");
        if(p.IncludeSkinning){Need(read.RootElement.GetProperty("skinRig").GetArrayLength()==f.Nodes.Count,"Native rig readback differs");foreach(var mesh in read.RootElement.GetProperty("meshes").EnumerateArray())Need(mesh.GetProperty("skinIndices").GetArrayLength()==mesh.GetProperty("positions").GetArrayLength()/3*4&&mesh.GetProperty("skinWeights").GetArrayLength()==mesh.GetProperty("skinIndices").GetArrayLength(),"Native skin packet coverage differs");}
        File.WriteAllText(report,JsonSerializer.Serialize(new{state="READ_ONLY_NATIVE_SHADER_PREVIEW_PACKET",source=p.Model,output=p.Output,sha256=Hash(p.Output),meshes=counts,excludedMeshes=Enumerable.Range(0,f.Meshes.Count).Except(p.Meshes.Select(x=>x.MeshIndex)),sourceUnchanged=true,gameplay=false},Opt));
        Console.WriteLine("SHADER_PREVIEW_PACKET "+p.Meshes.Length);return 0;
    }
}
