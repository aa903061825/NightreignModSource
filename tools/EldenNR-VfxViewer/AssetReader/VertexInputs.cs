using System.Security.Cryptography;
using System.Text.Json;
using SoulsFormats;

/// <summary>Read-only, source-pinned FLVER vertex channels omitted by legacy preview packets.</summary>
public static class VertexInputs {
 public static int Run(string packetPath,string outputPath) {
  string Sha(string p)=>Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(p))).ToLowerInvariant();
  void Need(bool ok,string message){if(!ok)throw new InvalidDataException(message);}
  Need(!File.Exists(outputPath),"Fresh vertex-input output required");
  using var packet=JsonDocument.Parse(File.ReadAllText(packetPath));var root=packet.RootElement;
  Need(root.GetProperty("schema").GetString()=="EldenNR.ShaderPreviewPacket.v1","Unsupported mesh packet");
  string sourcePath=root.GetProperty("source").GetProperty("path").GetString()!,sourceHash=Sha(sourcePath),packetHash=Sha(packetPath);
  Need(sourceHash==root.GetProperty("source").GetProperty("sha256").GetString(),"Original FLVER source identity differs");
  var source=FLVER2.Read(sourcePath);var meshes=new List<object>();double maxLegacyUvError=0;
  foreach(var item in root.GetProperty("meshes").EnumerateArray()) {
   int id=item.GetProperty("meshIndex").GetInt32();Need(id>=0&&id<source.Meshes.Count,"Original mesh index missing");var m=source.Meshes[id];int count=m.Vertices.Count;
   Need(count>0&&item.GetProperty("positions").GetArrayLength()==count*3,"Source vertex extent differs");
   Need(item.GetProperty("materialIndex").GetInt32()==m.MaterialIndex,"Source material index differs");
   int common=m.Vertices.Min(v=>v.UVs.Count),maximum=m.Vertices.Max(v=>v.UVs.Count);Need(common>=1&&common==maximum,"Missing or nonuniform original UV streams");
   var uv0=item.GetProperty("uv").EnumerateArray().Select(x=>x.GetSingle()).ToArray();Need(uv0.Length==2*count,"Legacy UV extent differs");
   double direct=0,flipped=0;for(int i=0;i<count;i++){var v=m.Vertices[i].UVs[0];Need(float.IsFinite(v.X)&&float.IsFinite(v.Y),"Nonfinite original UV");direct=Math.Max(direct,Math.Max(Math.Abs(uv0[2*i]-v.X),Math.Abs(uv0[2*i+1]-v.Y)));flipped=Math.Max(flipped,Math.Max(Math.Abs(uv0[2*i]-v.X),Math.Abs(uv0[2*i+1]-(1-v.Y))));}
   bool flip=flipped<direct;double error=Math.Min(direct,flipped);Need(error<2e-7,"Source vertex order/primary UV differs from pinned packet");
   if(common>1&&item.TryGetProperty("uvExtra",out var second)){var old=second.EnumerateArray().Select(x=>x.GetSingle()).ToArray();Need(old.Length==2*count,"Secondary UV extent differs");for(int i=0;i<count;i++){var v=m.Vertices[i].UVs[1];error=Math.Max(error,Math.Max(Math.Abs(old[2*i]-v.X),Math.Abs(old[2*i+1]-(flip?1-v.Y:v.Y))));}Need(error<2e-7,"Source second UV/order differs from pinned packet");}
   maxLegacyUvError=Math.Max(maxLegacyUvError,error);var channels=new Dictionary<int,float[]>();
   for(int channel=2;channel<common;channel++){var values=new float[count*2];for(int i=0;i<count;i++){var v=m.Vertices[i].UVs[channel];values[2*i]=v.X;values[2*i+1]=flip?1-v.Y:v.Y;Need(float.IsFinite(values[2*i])&&float.IsFinite(values[2*i+1]),"Nonfinite additional UV");}channels[channel]=values;}
   meshes.Add(new{meshIndex=id,materialIndex=m.MaterialIndex,vertexCount=count,sourceUvSets=common,uvOrientation=flip?"FLVER (u,1-v), verified against both legacy channels":"FLVER (u,v), verified against both legacy channels",legacyUvError=error,uvSets=channels});
  }
  Need(Sha(sourcePath)==sourceHash&&Sha(packetPath)==packetHash,"Original input changed during read");
  Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(outputPath))!);
  var result=new{schema="EldenNR.SourceVertexInputs.v1",sourceSha256=sourceHash,packetSha256=packetHash,sourcePath,packetPath,coordinateContract=root.GetProperty("coordinateSystem").GetString(),maxLegacyUvError,meshes,limits=new[]{"Additional source UV channels only; native tangent4, vertex constant buffers and draw policy are not restored."}};
  using(var output=new FileStream(outputPath,FileMode.CreateNew,FileAccess.Write))JsonSerializer.Serialize(output,result);
  Console.WriteLine(JsonSerializer.Serialize(new{status="ORIGINAL_FLVER_ADDITIONAL_UVS_EXPORTED",meshes=meshes.Count,maxLegacyUvError,sha256=Sha(outputPath),outputPath}));return 0;
 }
}
