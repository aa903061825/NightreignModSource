using SoulsFormats;
using System.Numerics;
using System.Text;
using System.Text.RegularExpressions;
using System.Security.Cryptography;
using System.Text.Json;
using HKLib.hk2018;
using HKLib.Serialization.hk2018.Binary;
static partial class Check {
 static string baseMap,output;
 static partial void Run(string[] args){
  var src=JsonDocument.Parse(File.ReadAllBytes(Path.Combine(D,"head/head.json"))).RootElement.GetProperty("files");
  baseMap=Path.Combine(D,"head","map");
  foreach(var t in tiles)foreach(char lev in "hl")foreach(var ext in new[]{"hkxbhd","hkxbdt"}){
   var f=Path.ChangeExtension(Bank(baseMap,t,lev),ext);Need(Hash(f)==src.GetProperty($"map/m60/{t}/"+Path.GetFileName(f)).GetProperty("sha").GetString(),f);
  }
  output=Path.Combine(D,"out/map");
  Directory.CreateDirectory(output);
  if(args[0]=="scan"){Scan();} if(args[0]=="pre")Dump(false);
  if(args[0]=="read")Dump(true); if(args[0]=="low")Dump(false,"l");
  if(args[0]=="diag")Diagnostic(); More(args[0]);
 }
 static partial void More(string mode);
 static Vector3 Origin(string t)=>new Vector3(int.Parse(t[4..6])*256,0,int.Parse(t[7..9])*256);
 static Matrix4x4 R(Vector3 a){
  var r=a*(MathF.PI/180);
  return Matrix4x4.CreateRotationX(r.X)*Matrix4x4.CreateRotationZ(r.Z)*Matrix4x4.CreateRotationY(r.Y);
 }
 static string Vec(Vector3 p)=>$"{p.X},{p.Y},{p.Z}";
 static string Mat(Matrix4x4 a)=>string.Join(",",new[]{a.M11,a.M12,a.M13,a.M21,a.M22,a.M23,a.M31,a.M32,a.M33,a.M41,a.M42,a.M43});
 static void Scan(){
  using var parts=new StreamWriter(Path.Combine(D,"all.tsv"));
  using var refs=new StreamWriter(Path.Combine(D,"refs.tsv"));
  using var sfx=new StreamWriter(Path.Combine(D,"effects.tsv"));
  parts.WriteLine("tile\tname\tmodel\tkind\tentity\tgroups\txyz\tscale\tmatrix");
  refs.WriteLine("tile\tname\tpath");
  sfx.WriteLine("tile\tname\txyz\tshape");
  var allnames=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
  allnames.UnionWith(File.ReadAllText(Path.Combine(D,"names.txt")).Trim().Split());
  foreach(var t in tiles){
   
   var msb=Map(t);Console.WriteLine($"{t} parts={msb.Parts.GetEntries().Count} enemies={msb.Parts.Enemies.Count} events={msb.Events.GetEntries().Count} regions={msb.Regions.GetEntries().Count}");var off=Origin(t)-new Vector3(10752,0,9344);
   foreach(var p in msb.Parts.GetEntries()){
    var e=(p as MSB_NR.Part.MapPiece)?.EntityData;var mat=Matrix4x4.CreateScale(p.Scale)*R(p.Rotation)*Matrix4x4.CreateTranslation(p.Position+off);
    parts.WriteLine($"{t}\t{p.Name}\t{p.ModelName}\t{p.GetType().Name}\t{e?.EntityID}\t{string.Join(",",e?.EntityGroupIDs.Where(x=>x!=0)??[])}\t{Vec(p.Position)}\t{Vec(p.Scale)}\t{Mat(mat)}");
   }
   foreach(var r in msb.Regions.GetEntries().Where(r=>r.GetType().Name=="SFX"))sfx.WriteLine($"{t}\t{r.Name}\t{Vec(r.Position+off)}\t{r.Shape.GetType().Name}");
   Visit(msb,t,(path,val)=>{
    if(val is string name&&allnames.Contains(name)&&!(path.Contains(".Parts.MapPieces[")&&path.EndsWith("].Name")))refs.WriteLine($"{t}\t{name}\t{path}");
   });
  }
  int n=0,ne=0;
  var re=new Regex(@"m\d{6}_\d{4}",RegexOptions.IgnoreCase|RegexOptions.CultureInvariant);
  foreach(var path in File.ReadAllLines(Path.Combine(D,"events.txt"))){
   var data=DCX.Decompress(File.ReadAllBytes(path)).ToArray();n++;ne+=EMEVD.Read(data).Events.Count;
   foreach(var s in new[]{Encoding.ASCII.GetString(data),Encoding.Unicode.GetString(data),Encoding.Unicode.GetString(data,1,data.Length-1)})
    foreach(Match h in re.Matches(s))if(allnames.Contains(h.Value))refs.WriteLine($"*\t{h.Value}\t{Path.GetFileName(path)}");
  }
  Console.WriteLine($"EMEVD={n} events={ne} parts={allnames.Count}");
 }
 static string Bank(string root,string t,char lev)=>Path.Combine(root,"m60",t,lev+t[1..]+".hkxbhd");
 static BXF4 ReadBank(string f)=>BXF4.Read(f,Path.ChangeExtension(f,".hkxbdt"));
 static HavokBinarySerializer Ser(BXF4 bank){
  var ser=new HavokBinarySerializer();
  var comp=bank.Files.FirstOrDefault(f=>f.Name.EndsWith(".compendium.dcx"));
  if(comp!=null)ser.LoadCompendium(new MemoryStream(DCX.Decompress(comp.Bytes).ToArray()));
  return ser;
 }
 static void Dump(bool after,string levels="hl"){
 foreach(char lev in levels){
  var stem=Path.Combine(D,(after?"post":"pre")+lev);
  using var tab=new StreamWriter(stem+".tsv");using var buf=new BinaryWriter(File.Create(stem+".bin"));
  tab.WriteLine("row\ttile\tpart\tmodel\thitFilter\tbody\tname\tshape\tlocal\tmatrix\tstart\tn");
  int id=0,first=0;
  foreach(var t in tiles){
   var path=Bank(baseMap,t,lev);
   var tgt=Bank(output,t,lev);
   var bank=ReadBank(after&&File.Exists(tgt)?tgt:path);
   var ser=Ser(bank);
   var mp=Path.Combine(output,"mapstudio",t+".msb.dcx");
   var msb=after&&File.Exists(mp)?MSB_NR.Read(mp):Map(t);
   foreach(var part in msb.Parts.Collisions){
    var file=bank.Files.Single(f=>f.Name.EndsWith("_"+part.ModelName[1..]+".hkx.dcx"));
    var objs=ser.ReadAllObjects(new MemoryStream(DCX.Decompress(file.Bytes).ToArray())).ToList();
    int bi=0;
    var pr=R(part.Rotation);
    var mat=pr*Matrix4x4.CreateTranslation(part.Position+Origin(t));
    var pm=pr*Matrix4x4.CreateTranslation(part.Position+(Origin(t)-new Vector3(10752,0,9344)));
    foreach(var sys in objs.OfType<hknpPhysicsSystemData>())foreach(var b in sys.m_bodyCinfos){
     var xf=Matrix4x4.CreateFromQuaternion(b.m_orientation)*Matrix4x4.CreateTranslation(b.m_position.X,b.m_position.Y,b.m_position.Z);
     var tris=new List<Vector3[]>();try{C.ShapeTris(b.m_shape,xf,tris,t);}catch(ArgumentOutOfRangeException) when (t==tiles[3] && part.ModelName=="h433700" && lev=='l'){Console.WriteLine($"Existing l433700 invalid primitive in section 54. v4 prefix faces={tris.Count} memberSHA={Convert.ToHexString(SHA256.HashData(file.Bytes.Span))}");}
     foreach(var tri in tris){
      foreach(var v in tri){var q=Vector3.Transform(v,mat);buf.Write(q.X);buf.Write(q.Y);buf.Write(q.Z);}
      buf.Write(id);
     }
     tab.WriteLine($"{id++}\t{t}\t{part.Name}\t{part.ModelName}\t{part.HitFilterID}\t{bi++}\t{b.m_name}\t{b.m_shape.GetType().Name}\t{Vec(part.Position)}\t{Mat(xf*pm)}\t{first}\t{tris.Count}");
     first+=tris.Count;
    }
    Need(bi>0,file.Name);
   }
   Console.WriteLine($"{lev} {t} bodies={id} faces={first}");
  }
 }}
}



