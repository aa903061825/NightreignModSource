using SoulsFormats;
using System.Numerics;
using System.Security.Cryptography;
using System.Text.Json;

// Restore source attributes only after complete original triangle/UV
// correspondence. No nearest vertex or uniform-color fallback is admitted.
public static class RestoreUnityVertexAttributes
{
 public record Pin(string Path,string Sha256);
 public record Binding(int MeshIndex,string MaterialName,Pin Source,Pin? PositionGate=null);
 public record Plan(string Schema,Pin Model,List<Binding> Bindings,float[] SourceUvScale,float[] SourceUvOffset,float UvTolerance,string Output,bool AuditOnly=false,bool AllowTriangleSubset=false);
 static string Hash(byte[] b)=>Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
 static void Need(bool b,string s){if(!b)throw new InvalidDataException(s);}
 static float[] Floats(JsonElement d,string k)=>d.GetProperty(k).EnumerateArray().Select(x=>x.GetSingle()).ToArray();
 public static int Run(string planPath,string reportPath,Action<string,FLVER2> preserve)
 {
  var opt=new JsonSerializerOptions{PropertyNameCaseInsensitive=true,WriteIndented=true};var p=JsonSerializer.Deserialize<Plan>(File.ReadAllText(planPath),opt)!;
  Need(p.Schema=="ShaderAdapter.RestoreUnityVertexAttributes.v1","Unknown schema");
  Need(!File.Exists(p.Output)&&!File.Exists(reportPath),"Fresh outputs required");
  Need(p.SourceUvScale.Length==2&&p.SourceUvOffset.Length==2&&p.UvTolerance>0&&p.UvTolerance<=1f/1024,"Explicit bounded UV transform required");
  var bytes=File.ReadAllBytes(p.Model.Path);Need(Hash(bytes)==p.Model.Sha256,"Stale native model");var model=FLVER2.Read(bytes);
  Need(p.Bindings.Count>0&&p.Bindings.Select(x=>x.MeshIndex).Distinct().Count()==p.Bindings.Count,"Unique explicit meshes required");
  var receipts=new List<object>();var maps=new Dictionary<int,int[]>();var values=new Dictionary<int,(float[] Color,float[] Uv)>();
  int[][] orders=[[0,1,2],[0,2,1],[1,0,2],[1,2,0],[2,0,1],[2,1,0]];
  foreach(var b in p.Bindings){
   var source=File.ReadAllBytes(b.Source.Path);Need(Hash(source)==b.Source.Sha256,"Stale original mesh");using var doc=JsonDocument.Parse(source);var d=doc.RootElement;
   var uv=Floats(d,"m_UV0");var uv1=Floats(d,"m_UV1");var color=Floats(d,"m_Colors");var indices=d.GetProperty("m_Indices").EnumerateArray().Select(x=>x.GetInt32()).ToArray();
   var mesh=model.Meshes[b.MeshIndex];Need(model.Materials[mesh.MaterialIndex].Name==b.MaterialName,"Selected material changed");
   var face=mesh.FaceSets.Single(f=>f.Flags==0);Need(!face.TriangleStrip&&(p.AllowTriangleSubset||indices.Length==face.Indices.Count)&&indices.Length%3==0&&face.Indices.Count%3==0,"Complete original triangle list required");
   int count=d.GetProperty("m_VertexCount").GetInt32();Need(color.Length==count*4&&uv.Length==count*2&&uv1.Length==count*2,"Complete source attributes required");
   var candidates=new List<(int[] Map,int[] Order,float Error)>();
   if(p.AllowTriangleSubset){
    Vector3[]? nativeReference=null,sourceReference=null;float positionTolerance=0;
    if(b.PositionGate is not null){
     var bytesGate=File.ReadAllBytes(b.PositionGate.Path);Need(Hash(bytesGate)==b.PositionGate.Sha256,"Stale original geometry gate");using var gd=JsonDocument.Parse(bytesGate);var gate=gd.RootElement;
     Need(gate.GetProperty("schema").GetString()=="ShaderAdapter.SourceTriangleIdentityGate.v1"&&gate.GetProperty("nativeMeshIndex").GetInt32()==b.MeshIndex,"Geometry identity scope differs");
     foreach(string property in new[]{"sourceInterchange","nativeAuthoringGeometry"}){var v=gate.GetProperty(property);Need(Hash(File.ReadAllBytes(v.GetProperty("path").GetString()!))==v.GetProperty("sha256").GetString(),"Original source geometry pin differs");}
     var expectedIndices=gate.GetProperty("nativeIndices").EnumerateArray().Select(v=>v.GetInt32()).ToArray();Need(face.Indices.SequenceEqual(expectedIndices),"Original authored triangle order differs");
     var expectedUv=gate.GetProperty("nativeUv").EnumerateArray().Select(v=>v.EnumerateArray().Select(x=>x.GetSingle()).ToArray()).ToArray();Need(expectedUv.Length==mesh.Vertices.Count,"Original authored vertex count differs");
     for(int k=0;k<expectedUv.Length;k++)Need(Math.Abs(expectedUv[k][0]-mesh.Vertices[k].UVs[0].X)<=p.UvTolerance&&Math.Abs(expectedUv[k][1]-mesh.Vertices[k].UVs[0].Y)<=p.UvTolerance,"Original authored UV gate differs");
     nativeReference=gate.GetProperty("positions").EnumerateArray().Select(v=>new Vector3(v[0].GetSingle(),v[1].GetSingle(),v[2].GetSingle())).ToArray();var xyz=Floats(doc.RootElement,"m_Vertices");sourceReference=Enumerable.Range(0,xyz.Length/3).Select(k=>new Vector3(xyz[k*3],xyz[k*3+1],xyz[k*3+2])).ToArray();positionTolerance=gate.GetProperty("maximumSourcePositionErrorMeters").GetSingle();
    }
    var subset=SourceAttributeSubset.Match(mesh.Vertices.Select(v=>new Vector2(v.UVs[0].X,v.UVs[0].Y)).ToArray(),face.Indices.ToArray(),uv,uv1,color,indices,p.SourceUvScale,p.SourceUvOffset,p.UvTolerance,nativeReference,sourceReference,positionTolerance);
    candidates.Add((subset.Map,new[]{-1,-1,-1},subset.Error));
   }
   else foreach(var order in orders){
    var map=Enumerable.Repeat(-1,mesh.Vertices.Count).ToArray();float error=0;bool valid=true;
    for(int f=0;f<indices.Length&&valid;f+=3)for(int c=0;c<3;c++){
     int ni=face.Indices[f+c],si=indices[f+order[c]];var t=mesh.Vertices[ni].UVs[0];
     float ex=Math.Abs(t.X-(uv[si*2]*p.SourceUvScale[0]+p.SourceUvOffset[0])),ey=Math.Abs(t.Y-(uv[si*2+1]*p.SourceUvScale[1]+p.SourceUvOffset[1]));error=Math.Max(error,Math.Max(ex,ey));
     if(error>p.UvTolerance){valid=false;break;}
     if(map[ni]>=0&&map[ni]!=si){int prev=map[ni];if(!color.AsSpan(si*4,4).SequenceEqual(color.AsSpan(prev*4,4))||!uv1.AsSpan(si*2,2).SequenceEqual(uv1.AsSpan(prev*2,2))){valid=false;break;}}
     map[ni]=si;
    }
    if(valid&&map.All(x=>x>=0))candidates.Add((map,order,error));
   }
   Need(candidates.Count==1,"Original triangle correspondence is not unique/complete for "+b.MaterialName);
   var selected=candidates[0];maps.Add(b.MeshIndex,selected.Map);values.Add(b.MeshIndex,(color,uv1));
   receipts.Add(new{mesh=b.MeshIndex,b.MaterialName,source=b.Source,nativeVertices=mesh.Vertices.Count,sourceVertices=count,triangles=face.Indices.Count/3,sourceTriangles=indices.Length/3,p.AllowTriangleSubset,b.PositionGate,cornerOrder=selected.Order,maxUvError=selected.Error,allVerticesMapped=true});
  }
  if(!p.AuditOnly){
   foreach(var b in p.Bindings){
    var mesh=model.Meshes[b.MeshIndex];var v=values[b.MeshIndex];var map=maps[b.MeshIndex];
    Need(mesh.Vertices.All(x=>x.Colors.Count==0&&x.UVs.Count==2),"Expected empty color channel and two UV channels");
    // A private new color stream leaves all existing stream layouts intact.
    const int colorStream=4;
    Need(mesh.VertexBuffers.All(x=>x.BufferIndex!=colorStream)&&mesh.VertexBuffers.SelectMany(x=>model.BufferLayouts[x.LayoutIndex]).All(x=>x.Stream!=colorStream),"Native reserved color stream is occupied");
    int layout=model.BufferLayouts.Count;model.BufferLayouts.Add(new FLVER2.BufferLayout{new FLVER.LayoutMember(FLVER.LayoutType.UByte4Norm,FLVER.LayoutSemantic.VertexColor,0,colorStream)});
    mesh.VertexBuffers.Add(new FLVER2.VertexBuffer(layout){BufferIndex=colorStream});
    for(int i=0;i<mesh.Vertices.Count;i++){
     int s=map[i];var vertex=mesh.Vertices[i];vertex.Colors.Add(new FLVER.VertexColor(v.Color[s*4+3],v.Color[s*4],v.Color[s*4+1],v.Color[s*4+2]));
     vertex.UVs[1]=new Vector3(v.Uv[s*2]*p.SourceUvScale[0]+p.SourceUvOffset[0],v.Uv[s*2+1]*p.SourceUvScale[1]+p.SourceUvOffset[1],0);
    }
   }
   Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(p.Output))!);model.Write(p.Output);preserve(p.Output,model);var read=FLVER2.Read(p.Output);
   foreach(var b in p.Bindings){var m=read.Meshes[b.MeshIndex];var valuesForMesh=values[b.MeshIndex];var map=maps[b.MeshIndex];Need(m.Vertices.Count==map.Length&&m.Vertices.All(v=>v.Colors.Count==1&&v.UVs.Count==2),"Attribute channel readback differs");
    Need(m.VertexBuffers.Last().BufferIndex==4&&read.BufferLayouts[m.VertexBuffers.Last().LayoutIndex].Single().Stream==4,"Color stream slot readback differs");
    for(int i=0;i<map.Length;i++){int s=map[i];var c=m.Vertices[i].Colors[0];var uv=m.Vertices[i].UVs[1];float[] channels=[c.R,c.G,c.B,c.A];for(int k=0;k<4;k++)Need(Math.Abs(channels[k]-valuesForMesh.Color[s*4+k])<=1f/255+0.000001f,"Original color value readback differs");Need(Math.Abs(uv.X-(valuesForMesh.Uv[s*2]*p.SourceUvScale[0]+p.SourceUvOffset[0]))<=1f/1024&&Math.Abs(uv.Y-(valuesForMesh.Uv[s*2+1]*p.SourceUvScale[1]+p.SourceUvOffset[1]))<=1f/1024,"Original secondary UV value readback differs");}
   }
   // Structural inverse protects skeletons, weights, positions, normals,
   // materials, face sets, GX and every unselected mesh.
   var inverse=FLVER2.Read(p.Output);var original=FLVER2.Read(bytes);
   foreach(var b in p.Bindings){var m=inverse.Meshes[b.MeshIndex];m.VertexBuffers=original.Meshes[b.MeshIndex].VertexBuffers;for(int i=0;i<m.Vertices.Count;i++){m.Vertices[i].Colors.Clear();m.Vertices[i].UVs[1]=original.Meshes[b.MeshIndex].Vertices[i].UVs[1];}}
   while(inverse.BufferLayouts.Count>original.BufferLayouts.Count)inverse.BufferLayouts.RemoveAt(inverse.BufferLayouts.Count-1);
   string temp=Path.GetTempFileName();try{inverse.Write(temp);preserve(temp,inverse);var canonical=Path.GetTempFileName();try{original.Write(canonical);preserve(canonical,original);Need(File.ReadAllBytes(temp).SequenceEqual(File.ReadAllBytes(canonical)),"Geometry/rig/material inverse changed protected fields");}finally{File.Delete(canonical);}}finally{File.Delete(temp);}
  }
  Need(Hash(File.ReadAllBytes(p.Model.Path))==p.Model.Sha256&&p.Bindings.All(b=>Hash(File.ReadAllBytes(b.Source.Path))==b.Source.Sha256),"Source changed during restoration");
  File.WriteAllText(reportPath,JsonSerializer.Serialize(new{state=p.AuditOnly?"ORIGINAL_TRIANGLE_CORRESPONDENCE_VERIFIED":"SOURCE_ATTRIBUTES_RESTORED_NATIVE_SHADER_BINDING_REQUIRED",model=p.Model,meshes=receipts,geometryAndRigPreserved=true,gameplayAccepted=false},opt));Console.WriteLine("UNITY_ATTRIBUTE_CHECKED "+p.Bindings.Count);return 0;
 }
}
