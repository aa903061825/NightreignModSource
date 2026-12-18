using System.Security.Cryptography;
using System.Text.Json;
using SoulsFormats;

// Exact native RGBA stream edit. The source geometry has already been authored
// by AuthorSourceSkinnedModel; this tool does not rewrite the FLVER container.
static class Program {
 record Pin(string Path,string Sha256);
 record Plan(string Schema,Pin Model,Pin Geometry,string Output,string Report);
 static readonly JsonSerializerOptions Opt=new(){PropertyNameCaseInsensitive=true,WriteIndented=true};
 static void Need(bool v,string m){if(!v)throw new InvalidDataException(m);}
 static string Sha(byte[] b)=>Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
 static byte[] Read(Pin p){var b=File.ReadAllBytes(p.Path);Need(Sha(b)==p.Sha256.ToLowerInvariant(),"Stale pinned input: "+p.Path);return b;}
 static int Field(FLVER2.VertexBuffer b,string name)=>(int)typeof(FLVER2.VertexBuffer).GetField(name,System.Reflection.BindingFlags.Instance|System.Reflection.BindingFlags.Public|System.Reflection.BindingFlags.NonPublic)!.GetValue(b)!;
 static int[] Color(FLVER.VertexColor c)=>new[]{c.R,c.G,c.B,c.A}.Select(x=>checked((int)Math.Round(x*255))).ToArray();
 public static int Main(string[] args){try{
  Need(args.Length==1,"SourceSfxVertexChannels request.json");var p=JsonSerializer.Deserialize<Plan>(File.ReadAllText(args[0]),Opt)!;
  Need(p.Schema=="EldenNR.SourceSfxVertexColors.v1","Wrong schema");
  Need(!File.Exists(p.Output)&&!File.Exists(p.Output+".pending")&&!File.Exists(p.Report),"Fresh output/report required");
  var original=Read(p.Model);var geoBytes=Read(p.Geometry);var f=FLVER2.Read(original);var g=JsonDocument.Parse(geoBytes).RootElement;
  Need(f.Header.Version==0x20021&&!f.Header.BigEndian,"NR little-endian source SFX model required");
  var meshes=g.GetProperty("meshes").EnumerateArray().ToArray();
  Need(meshes.Length==f.Meshes.Count&&g.GetProperty("nodeNames").EnumerateArray().Select(x=>x.GetString()).SequenceEqual(f.Nodes.Select(x=>x.Name)),"Source mesh/rig binding differs");
  int data=BitConverter.ToInt32(original,12);Need(data>=128&&data<original.Length,"Native vertex data offset");
  var output=(byte[])original.Clone();var changes=new List<(int Offset,byte[] Before,byte[] After)>();var seen=new HashSet<int>();
  for(int mi=0;mi<meshes.Length;mi++){
   var mesh=f.Meshes[mi];var src=meshes[mi];var verts=src.GetProperty("vertices").EnumerateArray().ToArray();
   Need(src.GetProperty("name").GetString()==f.Materials[mesh.MaterialIndex].Name&&verts.Length==mesh.Vertices.Count,"Exact source mesh name/count required");
   var candidates=mesh.VertexBuffers.Where(b=>f.BufferLayouts[b.LayoutIndex].Any(m=>m.Semantic==FLVER.LayoutSemantic.VertexColor&&m.Index==0)).ToArray();
   Need(candidates.Length==1,"Unique native source color stream required");var vb=candidates[0];var layout=f.BufferLayouts[vb.LayoutIndex];
   Need(!vb.EdgeCompressed&&layout.Count==1&&layout[0].Type==FLVER.LayoutType.UByte4Norm&&layout[0].Stream==vb.BufferIndex&&Field(vb,"VertexSize")==4&&Field(vb,"VertexCount")==verts.Length,"Exact native split UNorm8 RGBA stream required");
   int start=checked(data+Field(vb,"BufferOffset"));Need(start>=data&&checked(start+verts.Length*4)<=original.Length,"Color stream outside native buffer");
   for(int vi=0;vi<verts.Length;vi++){
    int at=checked(start+vi*4);Need(seen.Add(at),"Aliased source color stream");var color=verts[vi].GetProperty("color").EnumerateArray().Select(x=>x.GetInt32()).ToArray();
    Need(color.Length==4&&color.All(x=>x>=0&&x<=255)&&mesh.Vertices[vi].Colors.Count==1,"Explicit source RGBA8 required");
    Need(original.AsSpan(at,4).ToArray().Select(x=>(int)x).SequenceEqual(Color(mesh.Vertices[vi].Colors[0])),"Raw color contract disagrees with native parsed stream");
    var after=color.Select(x=>(byte)x).ToArray();changes.Add((at,original.AsSpan(at,4).ToArray(),after));after.CopyTo(output,at);
   }
  }
  Need(changes.Count>0,"No source color consumers");Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(p.Output))!);File.WriteAllBytes(p.Output+".pending",output);
  var rb=FLVER2.Read(p.Output+".pending");var inverse=(byte[])File.ReadAllBytes(p.Output+".pending").Clone();int total=0;
  for(int mi=0;mi<meshes.Length;mi++){
   var verts=meshes[mi].GetProperty("vertices").EnumerateArray().ToArray();
   for(int vi=0;vi<verts.Length;vi++){var expected=verts[vi].GetProperty("color").EnumerateArray().Select(x=>x.GetInt32());Need(rb.Meshes[mi].Vertices[vi].Colors.Count==1&&Color(rb.Meshes[mi].Vertices[vi].Colors[0]).SequenceEqual(expected),"Source color disk readback mismatch");total++;}
  }
  foreach(var c in changes)c.Before.CopyTo(inverse,c.Offset);Need(inverse.SequenceEqual(original),"Unselected native bytes changed");
  Need(Read(p.Model).SequenceEqual(original)&&Read(p.Geometry).SequenceEqual(geoBytes),"Pinned input changed");File.Move(p.Output+".pending",p.Output);
  File.WriteAllText(p.Report,JsonSerializer.Serialize(new{status="SOURCE_VERTEX_RGBA_NATIVE_READBACK_PASS",input=p.Model,sourceGeometry=p.Geometry,output=p.Output,sha256=Sha(output),vertices=total,meshes=meshes.Length,nativeSourceRgba8Exact=true,unselectedNativeBytesExact=true,changedByteCount=Enumerable.Range(0,original.Length).Count(i=>original[i]!=output[i]),inverseNativeBytesExact=true,gameplay="NOT_RUN"},Opt));
  Console.WriteLine("SOURCE_VERTEX_RGBA_NATIVE_READBACK_PASS "+total);return 0;
 }catch(Exception e){Console.Error.WriteLine(e);return 1;}}
}
