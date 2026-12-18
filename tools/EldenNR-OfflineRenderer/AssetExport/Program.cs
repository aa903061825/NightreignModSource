using SoulsFormats;
using System.Numerics;
using System.Security.Cryptography;
using System.Text.Json;
using System.Runtime.InteropServices;

if(args.Length!=1) throw new ArgumentException("AssetExport <recipe.json>");
var opt=new JsonSerializerOptions{PropertyNameCaseInsensitive=true,PropertyNamingPolicy=JsonNamingPolicy.CamelCase,WriteIndented=true,IncludeFields=true};
var p=JsonSerializer.Deserialize<Recipe>(File.ReadAllText(args[0]),opt)!;
if(p.Schema!="EldenNR.OfflineAssetExport.v1" || Directory.Exists(p.Output)) throw new InvalidDataException("Fresh output and v1 schema required");
System.Runtime.InteropServices.NativeLibrary.Load(p.Oodle);
byte[] PinRead(Pin pin){var b=File.ReadAllBytes(pin.Path);if(Sha(b)!=pin.Sha256)throw new InvalidDataException("Stale input "+pin.Path);return b;}
string Save(string name,byte[] bytes){var path=Path.Combine(p.Output,name);Directory.CreateDirectory(Path.GetDirectoryName(path)!);File.WriteAllBytes(path,bytes);return name.Replace('\\','/');}
Directory.CreateDirectory(p.Output);
var part=PinRead(p.Parts);var bnd=BND4.Read(part);var mf=bnd.Files.Single(x=>x.Name.EndsWith(".flver",StringComparison.OrdinalIgnoreCase));var tf=bnd.Files.Single(x=>x.Name.EndsWith(".tpf",StringComparison.OrdinalIgnoreCase));
var f=FLVER2.Read(mf.Bytes);var tpf=TPF.Read(tf.Bytes);Save("original/model.flver",mf.Bytes);Save("original/textures.tpf",tf.Bytes);
var textures=tpf.Textures.Select(t=>{var bytes=t.HeaderizeExt(out var ext);var file=Save("textures/"+t.Name+ext,bytes);return new{t.Name,t.Format,t.Type,t.Mipmaps,file,sha256=Sha(bytes)};}).ToArray();
var meshes=new List<object>();
foreach(int i in p.MeshIndices){var m=f.Meshes[i];using var vb=new MemoryStream();using var sb=new MemoryStream();using var vw=new BinaryWriter(vb);using var sw=new BinaryWriter(sb);
 foreach(var v in m.Vertices){void V3(Vector3 a){vw.Write(a.X);vw.Write(a.Y);vw.Write(a.Z);}void V4(Vector4 a){vw.Write(a.X);vw.Write(a.Y);vw.Write(a.Z);vw.Write(a.W);}V3(v.Position);V3(v.Normal);V4(v.Tangents.Count>0?v.Tangents[0]:new Vector4(1,0,0,1));for(int u=0;u<2;u++){var a=v.UVs.Count>u?v.UVs[u]:v.UVs.Count>0?v.UVs[0]:Vector3.Zero;vw.Write(a.X);vw.Write(a.Y);}var c=v.Colors.Count>0?v.Colors[0]:new FLVER.VertexColor(1,1,1,1);V4(new(c.R,c.G,c.B,c.A));for(int q=0;q<4;q++)sw.Write(v.BoneIndices[q]);for(int q=0;q<4;q++)sw.Write(v.BoneWeights[q]);sw.Write(v.NormalW);}
 using var ib=new MemoryStream();using var iw=new BinaryWriter(ib);var faceSets=new List<object>();foreach(var fs in m.FaceSets.Where(x=>(int)x.Flags==0)){var start=(int)ib.Length/4;var tri=fs.Triangulate(false);for(int j=0;j+2<tri.Count;j+=3){int a=tri[j],c=tri[j+1],d=tri[j+2];if(a==c||c==d||d==a)continue;if(new[]{a,c,d}.Any(v=>v<0||v>=m.Vertices.Count))throw new InvalidDataException("Bad index");iw.Write((uint)a);iw.Write((uint)c);iw.Write((uint)d);}faceSets.Add(new{start,count=(int)ib.Length/4-start,fs.CullBackfaces,flags=(uint)fs.Flags});}
 var verts=vb.ToArray();var indices=ib.ToArray();var skin=sb.ToArray();if(verts.Length!=m.Vertices.Count*72 || skin.Length!=m.Vertices.Count*36)throw new InvalidDataException("Stride mismatch");
 var vp=Save($"geometry/mesh-{i}.vertices.bin",verts);var ip=Save($"geometry/mesh-{i}.indices.bin",indices);var sp=Save($"geometry/mesh-{i}.skin.bin",skin);
 meshes.Add(new{meshIndex=i,m.MaterialIndex,m.NodeIndex,m.UseBoneWeights,bonePalette=m.BoneIndices,vertexCount=m.Vertices.Count,indexCount=indices.Length/4,vertices=vp,indices=ip,skin=sp,vertexSha256=Sha(verts),indexSha256=Sha(indices),skinSha256=Sha(skin),faceSets,bounds=new{min=new[]{m.Vertices.Min(v=>v.Position.X),m.Vertices.Min(v=>v.Position.Y),m.Vertices.Min(v=>v.Position.Z)},max=new[]{m.Vertices.Max(v=>v.Position.X),m.Vertices.Max(v=>v.Position.Y),m.Vertices.Max(v=>v.Position.Z)}}});
}
var materials=f.Materials.Select((m,i)=>new{index=i,m.Name,m.MTD,m.GXIndex,textures=m.Textures.Select(t=>new{t.ParamName,t.Path,t.TilingScale,t.TilingTypeU,t.TilingTypeV})}).ToArray();
var nodes=f.Nodes.Select((n,i)=>new{index=i,n.Name,n.ParentIndex,n.FirstChildIndex,n.NextSiblingIndex,n.PreviousSiblingIndex,n.Translation,n.Rotation,n.Scale,n.BoundingBoxMin,n.BoundingBoxMax}).ToArray();
var matbins=new List<object>();var shaderFamilies=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
if(p.Materials!=null){var mb=BND4.Read(PinRead(p.Materials));foreach(var m in f.Materials){string name=Path.GetFileNameWithoutExtension(m.MTD.Replace('\\','/'));var file=mb.Files.SingleOrDefault(x=>Path.GetFileNameWithoutExtension(x.Name.Replace('\\','/')).Equals(name,StringComparison.OrdinalIgnoreCase));if(file==null){matbins.Add(new{name,state="MISSING"});continue;}var mat=MATBIN.Read(file.Bytes);Save("matbins/"+name+".matbin",file.Bytes);shaderFamilies.Add(Path.GetFileNameWithoutExtension(mat.ShaderPath.Replace('\\','/')));matbins.Add(new{name,mat.ShaderPath,mat.SourcePath,mat.Key,mat.Params,mat.Samplers,sha256=Sha(file.Bytes)});}}
var shaderMembers=new List<object>();if(p.Shaders!=null){var sh=BND4.Read(PinRead(p.Shaders));foreach(var x in sh.Files.Where(x=>shaderFamilies.Contains(Path.GetFileNameWithoutExtension(x.Name.Replace('\\','/'))))){var leaf=Path.GetFileName(x.Name.Replace('\\','/'));var file=Save("shaders/"+leaf,x.Bytes);var family=Path.GetFileNameWithoutExtension(leaf);var inner=BND4.Read(x.Bytes);var programs=inner.Files.Select(member=>{var name=Path.GetFileName(member.Name.Replace('\\','/'));var entry=Save("shaders/"+family+"/"+name,member.Bytes);return new{member.Name,file=entry,sha256=Sha(member.Bytes),bytes=member.Bytes.Length};}).ToArray();shaderMembers.Add(new{x.Name,file,sha256=Sha(x.Bytes),bytes=x.Bytes.Length,programs});}}
var packet=new{schema=p.Schema,source=p.Parts,modelMember=mf.Name,modelSha256=Sha(mf.Bytes),textureMember=tf.Name,textureSha256=Sha(tf.Bytes),coordinateSystem="Unchanged FLVER native coordinates and UVs",pose="Skinned bind pose; rigid vertices remain node-local and require node world transform",vertexStride=72,vertexLayout="float3 POSITION;float3 NORMAL;float4 TANGENT;float2 TEXCOORD0;float2 TEXCOORD1;float4 COLOR0",skinStride=36,skinLayout="int4 paletteIndices;float4 weights;int normalW",meshes,materials,nodes,textures,matbins,shaderMembers,excludedMeshes=Enumerable.Range(0,f.Meshes.Count).Except(p.MeshIndices),sourceUnchanged=Sha(File.ReadAllBytes(p.Parts.Path))==p.Parts.Sha256};
File.WriteAllText(Path.Combine(p.Output,"asset.json"),JsonSerializer.Serialize(packet,opt));Console.WriteLine($"EXPORTED {meshes.Count} meshes, {nodes.Length} nodes, {textures.Length} textures, {shaderMembers.Count} shader families");
static string Sha(byte[] b)=>Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
record Pin(string Path,string Sha256);
record Recipe(string Schema,Pin Parts,string Oodle,string Output,int[] MeshIndices,Pin? Materials=null,Pin? Shaders=null);
