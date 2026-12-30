using SoulsFormats;
using System.Numerics;
using System.Text.Json;
using System.Security.Cryptography;
using V=System.Numerics.Vector3;
using Mesh=SoulsFormats.FLVER2.Mesh;
var root=Directory.GetCurrentDirectory();
Directory.SetCurrentDirectory(AppContext.BaseDirectory);
var output=Path.Combine(root,"out6");
var src=Path.Combine(root,"out5");
var prior=Path.Combine(root,"build6","head");
var proof=Path.Combine(root,"proof7");
var records=new Dictionary<string,object>();
var msbs=new List<object>();
var jobs=JsonSerializer.Deserialize<Job[]>(File.ReadAllText(Path.Combine(root,"build7","jobs.json")))!;
static string Hash(byte[] p)=>Convert.ToHexString(SHA256.HashData(p)).ToLowerInvariant();
static float[] X(V v)=>[v.X,v.Y,v.Z];
static string Model(string k)=>"m"+k[^6..];
static string Rel(string key)=>Path.Combine("map","m60",key[..12],key+".mapbnd.dcx");
static void Need(bool ok,string why){if(!ok)throw new InvalidDataException(why);}
static (V lo,V hi) Box(IEnumerable<FLVER.Vertex> v){
 V lo=new(float.MaxValue),hi=new(float.MinValue);
 foreach(var p in v){lo=V.Min(lo,p.Position);hi=V.Max(hi,p.Position);}
 return(lo,hi);
}
static object Stats(FLVER2 f,int bytes)=>new{size=bytes,lo=X(f.Header.BoundingBoxMin),hi=X(f.Header.BoundingBoxMax),
 meshes=f.Meshes.Select(m=>new{center=X(m.BoundingBox.Unk),half=X(m.BoundingBox.Min),rot=X(m.BoundingBox.Max),mtd=f.Materials[m.MaterialIndex].MTD,material=f.Materials[m.MaterialIndex].Name,vertices=m.Vertices.Count,sets=m.FaceSets.Select(s=>new{kind=s.Flags.ToString(),n=s.Indices.Count/3}).ToArray()}).ToArray()};
static void Save(string dest,byte[] bytes){
 Directory.CreateDirectory(Path.GetDirectoryName(dest)!);
 if(File.Exists(dest))Need(File.ReadAllBytes(dest).AsSpan().SequenceEqual(bytes),"existing output "+dest);
 else File.WriteAllBytes(dest,bytes);
}
foreach(var h in jobs){
 var bank=BND4.Read(DCX.Decompress(File.ReadAllBytes(Path.Combine(src,Rel(h.key))),out DCX.Type zip).ToArray());
 var current=bank.Files.Single(t=>t.Name.EndsWith(".flver"));
 var orig=BND4.Read(File.ReadAllBytes(Path.Combine(prior,Rel(h.key)))).Files.Single(t=>t.Name.EndsWith(".flver"));
 var before=FLVER2.Read(orig.Bytes);var f=FLVER2.Read(current.Bytes);var v9=FLVER2.Read(current.Bytes);
 var data=current.Bytes.ToArray();
 Need(f.Meshes.Count==before.Meshes.Count && f.Nodes.Count==1,"source");
 var indices=new List<int>();var pieces=new List<Mesh>();var pad=new V(.004f);
 for(int i=0;i<f.Meshes.Count;i++){
    var m=f.Meshes[i];var first=before.Meshes[i];int split=first.Vertices.Count;
    if(split==m.Vertices.Count)continue;
    Need(split<m.Vertices.Count && m.FaceSets.Count==3 && m.BoundingBox.Max==V.Zero,"mesh");
    m.Vertices.RemoveRange(0,split);
    for(int l=0;l<3;l++){
       var fs=m.FaceSets[l];
       Need(!fs.TriangleStrip && fs.Flags==first.FaceSets[l].Flags,"LOD");
       fs.Indices.RemoveRange(0,first.FaceSets[l].Indices.Count);
       for(int j=0;j<fs.Indices.Count;j++)fs.Indices[j]-=split;
       Need(fs.Indices.Count%3==0 && fs.Indices.Count>0 && fs.Indices.All(v=>v>=0 && v<m.Vertices.Count),"bad index");
    }
    Need(m.FaceSets.All(t=>t.Indices.SequenceEqual(m.FaceSets[0].Indices)),"LOD mismatch");
    var (lo,hi)=Box(m.Vertices);
    m.BoundingBox.Min=(hi-lo)*.5f+pad;m.BoundingBox.Unk=(hi+lo)*.5f;m.BoundingBox.Max=V.Zero;
    indices.Add(i);pieces.Add(m);
 }
 Need(pieces.Count>0,"empty");
 f.Meshes.Clear();f.Meshes.AddRange(pieces);
 var all=Box(pieces.SelectMany(m=>m.Vertices));
 f.Header.BoundingBoxMin=f.Nodes[0].BoundingBoxMin=all.lo-pad;
 f.Header.BoundingBoxMax=f.Nodes[0].BoundingBoxMax=all.hi+pad;
 var railBytes=f.Write();
 foreach(var file in bank.Files)file.Name=file.Name.Replace(h.key,h.rail,StringComparison.OrdinalIgnoreCase).Replace(h.key[^6..],h.rail[^6..],StringComparison.OrdinalIgnoreCase);
 current.Bytes=railBytes;
 var dest=Path.Combine(output,Rel(h.rail));
 Save(dest,DCX.Compress(bank.Write(),zip).ToArray());
 var res=BND4.Read(DCX.Decompress(File.ReadAllBytes(dest),out DCX.Type cmp).ToArray());
 var fl=res.Files.Single(t=>t.Name.EndsWith(".flver"));
 Need(cmp==zip && fl.Name.Contains(h.rail[^6..]) && fl.Bytes.Span.SequenceEqual(railBytes),"name, compression, readback");
 var actual=FLVER2.Read(fl.Bytes);
 Need(actual.Meshes.Count==indices.Count && actual.Materials.Count==v9.Materials.Count,"counts");
 for(int j=0;j<indices.Count;j++){
    int i=indices[j];var a=actual.Meshes[j];var dst=before.Meshes[i];var m9=v9.Meshes[i];
    Need(a.MaterialIndex==dst.MaterialIndex && a.MaterialIndex==m9.MaterialIndex && a.FaceSets.Count==3,"material");
    var mat=actual.Materials[a.MaterialIndex];var old=v9.Materials[a.MaterialIndex];
    Need(mat.Name==old.Name && mat.MTD==old.MTD && mat.Textures.Select(t=>t.Path).SequenceEqual(old.Textures.Select(t=>t.Path)),"textures");
    var box=a.BoundingBox;
    foreach(var v in a.Vertices){
       var d=V.Abs(v.Position-box.Unk)-box.Min;
       Need(d.X<=0 && d.Y<=0 && d.Z<=0 && v.Position==V.Clamp(v.Position,actual.Header.BoundingBoxMin,actual.Header.BoundingBoxMax),"bounds");
    }
    var offset=dst.Vertices.Count;dst.Vertices.AddRange(a.Vertices);
    for(int l=0;l<3;l++){
       var fs=a.FaceSets[l];Need(fs.Flags==m9.FaceSets[l].Flags && fs.CullBackfaces==m9.FaceSets[l].CullBackfaces,"passes");
       dst.FaceSets[l].Indices.AddRange(fs.Indices.Select(n=>n+offset));
    }
    dst.BoundingBox.Min=m9.BoundingBox.Min;dst.BoundingBox.Max=m9.BoundingBox.Max;dst.BoundingBox.Unk=m9.BoundingBox.Unk;
 }
 before.Header.BoundingBoxMin=v9.Header.BoundingBoxMin;before.Header.BoundingBoxMax=v9.Header.BoundingBoxMax;
 before.Nodes[0].BoundingBoxMin=v9.Nodes[0].BoundingBoxMin;before.Nodes[0].BoundingBoxMax=v9.Nodes[0].BoundingBoxMax;
 Need(before.Write().SequenceEqual(data),"reassembly "+h.key);
 records[h.rail]=new{source=h.key,indices,rail=Stats(actual,(int)new FileInfo(dest).Length),v9Hash=Hash(data),reassembled=true,hostRestored=Hash(orig.Bytes.ToArray()),files=res.Files.Select(f=>f.Name).ToArray()};
 Console.WriteLine(h.key+" -> "+h.rail+" "+pieces.Count+" meshes OK");
}
foreach(var set in jobs.GroupBy(h=>h.key[..12])){
 var tile=set.Key;var rel=Path.Combine("map","mapstudio",tile+".msb.dcx");
 var input=File.ReadAllBytes(Path.Combine(prior,rel));
 var raw=DCX.Decompress(input,out DCX.Type cmp).ToArray();var m=MSB_NR.Read(raw);
 var canon=m.Write();
 foreach(var h in set){
    var part=m.Parts.MapPieces.Single(v=>v.ModelName==Model(h.key));
    Need(part.Name==h.part && part.EntityData.Unk08==h.old,"MSB batch");
    Need(!m.Models.MapPieces.Any(q=>q.Name==Model(h.rail)),"model key");
    var model=(MSB_NR.Model.MapPiece)m.Models.MapPieces.Single(q=>q.Name==part.ModelName).DeepCopy();
    model.Name=Model(h.rail);
    model.SibPath=model.SibPath.Replace(h.key[^6..],h.rail[^6..],StringComparison.OrdinalIgnoreCase);
    m.Models.MapPieces.Add(model);
    var p=(MSB_NR.Part.MapPiece)part.DeepCopy();
    p.Name=model.Name+"_0000";p.ModelName=model.Name;p.InstanceID=0;p.EntityData.EntityID=0;
    var prop=p.EntityData.GetType().GetProperty("Unk08");
    prop.SetValue(p.EntityData,Convert.ChangeType(h.draw,prop.PropertyType));
    foreach(var pi in typeof(MSB_NR.Part.MapPiece).GetProperties().Where(e=>e.Name.StartsWith("PartName")&&e.PropertyType==typeof(string)))
       if((string)pi.GetValue(p)==part.Name)pi.SetValue(p,p.Name);
    m.Parts.MapPieces.Add(p);
 }
 var dest=Path.Combine(output,rel);Save(dest,DCX.Compress(m.Write(),cmp).ToArray());
 var check=MSB_NR.Read(DCX.Decompress(File.ReadAllBytes(dest)).ToArray());var verify=new List<object>();
 foreach(var h in set){
    var part=check.Parts.MapPieces.Single(p=>p.ModelName==Model(h.key));
    var rail=check.Parts.MapPieces.Single(p=>p.ModelName==Model(h.rail));
    Need(part.Name==h.part && part.EntityData.Unk08==h.old && rail.EntityData.Unk08==h.draw && rail.EntityData.EntityID==0,"MSB identity");
    Need(part.Position==rail.Position && part.Rotation==rail.Rotation && part.Scale==rail.Scale,"placement");
    verify.Add(new{model=h.key,rail=h.rail,part=part.Name,row=rail.EntityData.Unk08,hostCount=1,railCount=1,xyz=X(rail.Position),rot=X(rail.Rotation),scale=X(rail.Scale)});
    check.Parts.MapPieces.Remove(rail);
    check.Models.MapPieces.Remove(check.Models.MapPieces.Single(t=>t.Name==Model(h.rail)));
 }
 var restored=check.Write();
 var clean=MSB_NR.Read(canon).Write();
 bool exact=restored.SequenceEqual(canon),roundtrip=restored.SequenceEqual(clean);
 if(!exact){
    var changes=Enumerable.Range(0,Math.Min(restored.Length,canon.Length)).Where(i=>restored[i]!=canon[i]).ToArray();
    Console.WriteLine($"{tile} restored={restored.Length} reference={canon.Length} normalized={roundtrip} diff={changes.Length} first={string.Join(",",changes.Take(8))}");
    File.WriteAllBytes(Path.Combine(root,"build7",tile+".pre.bin"),canon);
    File.WriteAllBytes(Path.Combine(root,"build7",tile+".post.bin"),restored);
 }
 Need(exact,"Uncompressed MSB difference "+tile);
 msbs.Add(new{tile,verify,exact,roundtrip,source=Hash(raw),canonical=Hash(canon),restoredHash=Hash(restored)});
 Console.WriteLine(tile+" placements, MSB roundtrip OK");
}
File.WriteAllText(Path.Combine(proof,"separation.json"),JsonSerializer.Serialize(new{records,msbs},new JsonSerializerOptions{WriteIndented=true}));
record Job(string key,string part,int old,int draw,string rail,int[] panels);
