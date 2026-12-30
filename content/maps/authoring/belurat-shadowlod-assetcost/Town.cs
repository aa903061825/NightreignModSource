using SoulsFormats;
using FS=SoulsFormats.FLVER2.FaceSet;
using System.Numerics;
using System.Text.Json;
using System.Collections.Concurrent;
class Town {
 static string w=Path.GetFullPath("."),src;
 static string[] tiles=["m60_42_36_60","m60_42_37_60","m60_43_36_60","m60_43_37_60"];
 static string msb(string t)=>Path.Combine(src,"mapstudio",t+".msb.dcx");
 static void Main(string[] a){
  src=a[0];Directory.SetCurrentDirectory(AppContext.BaseDirectory);
  var all=new ConcurrentBag<string>();
  var enabled=File.ReadAllLines(w+"/rows.txt").Select(int.Parse).ToHashSet();
  var dest=Path.Combine(w,"shadow","map");
  foreach(var t in tiles){
   var map=MSB_NR.Read(msb(t));var pieces=map.Parts.MapPieces;
   Console.WriteLine($"{t} {pieces.Count} {map.Parts.Assets.Count}");
   File.WriteAllLines(w+"/"+t+".assets",map.Parts.Assets.GroupBy(p=>p.ModelName).Select(g=>$"{g.Key}\t{g.Count()}\t{g.First().Name}\t{g.First().EntityData.Unk08}"));
   File.WriteAllLines(w+"/"+t+".parts",pieces.Select(p=>$"{p.ModelName}\t{p.Name}\t{p.EntityData.Unk08}"));
   Parallel.ForEach(pieces.Where(p=>enabled.Contains((int)p.EntityData.Unk08)).GroupBy(p=>p.ModelName),new ParallelOptions{MaxDegreeOfParallelism=4},g=>{
    var rel=Path.Combine("m60",t,t+"_"+g.Key[1..]+".mapbnd.dcx");
    var orig=Path.Combine(src,rel);
    void Report(string result,int fills=0,int n=0,string tris=""){
     foreach(var r in g.GroupBy(p=>p.EntityData.Unk08))all.Add($"{t}\t{g.Key}\t{r.Key}\t{r.Count()}\t{result}\t{fills}\t{n}\t{tris}");
    }
    if(!File.Exists(orig)){Report("missing");return;}
    var b=BND4.Read(DCX.Decompress(File.ReadAllBytes(orig),out DCX.Type ct).ToArray());
    var entry=b.Files.Single(v=>v.Name.EndsWith(".flver",StringComparison.OrdinalIgnoreCase));
    var f=FLVER2.Read(entry.Bytes);
    int fill=0;int[] tris=new int[3];
    FS.FSFlags[] levels=[0,FS.FSFlags.LodLevel1,FS.FSFlags.LodLevel2];
    bool Valid(FLVER2.Mesh m,FS fs){
     var idx=fs.Indices;
     if(fs.TriangleStrip||idx.Count==0||idx.Count%3!=0||idx.Any(i=>i<0||i>=m.Vertices.Count))return false;
     for(int i=0;i<idx.Count;i+=3){
      var v=m.Vertices[idx[i]].Position;
      if(Vector3.Cross(m.Vertices[idx[i+1]].Position-v,m.Vertices[idx[i+2]].Position-v).LengthSquared()>1e-18f)return true;
     }
     return false;
    }
    if(f.Meshes.Count==0){Report("empty");return;}
    foreach(var m in f.Meshes){
     if(m.Dynamic!=0||m.FaceSets.Any(x=>!levels.Contains(x.Flags))||m.FaceSets.GroupBy(x=>x.Flags).Any(z=>z.Count()!=1)){Report("special");return;}
     foreach(var l in levels){
      var fs=m.FaceSets.FirstOrDefault(x=>x.Flags==l);
      if(fs==null && l!=0 && f.Materials[m.MaterialIndex].MTD.Contains("FateShadow")){
       var s=m.FaceSets.Single(x=>x.Flags==0);
       fs=new FS(l,false,s.CullBackfaces,s.Unk06,new List<int>(s.Indices));m.FaceSets.Add(fs);fill++;
      }
      if(fs==null||!Valid(m,fs)){Report("unsafe");return;}
      tris[Array.IndexOf(levels,l)]+=fs.Indices.Count/3;
     }
    }
    if(fill>0){
     entry.Bytes=f.Write();var target=Path.Combine(dest,rel);
     Directory.CreateDirectory(Path.GetDirectoryName(target));File.WriteAllBytes(target,DCX.Compress(b.Write(),ct).ToArray());
     var post=FLVER2.Read(BND4.Read(DCX.Decompress(File.ReadAllBytes(target)).ToArray()).Files.Single(x=>x.Name==entry.Name).Bytes);
     if(post.Meshes.Count!=f.Meshes.Count)throw new Exception(rel);
     for(int i=0;i<f.Meshes.Count;i++){
      var before=f.Meshes[i];var after=post.Meshes[i];
      if(!after.Vertices.Select(v=>v.Position).SequenceEqual(before.Vertices.Select(v=>v.Position))||after.MaterialIndex!=before.MaterialIndex||after.FaceSets.Count!=3)throw new Exception(rel);
      foreach(var old in before.FaceSets){
       var fresh=after.FaceSets.Single(x=>x.Flags==old.Flags);
       if(!Valid(after,fresh)||!old.Indices.SequenceEqual(fresh.Indices)||old.CullBackfaces!=fresh.CullBackfaces)throw new Exception(rel);
      }
     }
    }
    Report("ok",fill,f.Meshes.Count,string.Join("\t",tris));
   });
  }
  File.WriteAllLines(w+"/audit.tsv",all.OrderBy(x=>x));
 }
}
