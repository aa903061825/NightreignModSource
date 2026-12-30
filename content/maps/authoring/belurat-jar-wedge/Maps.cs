using SoulsFormats;
using System.Collections;
using System.Reflection;
static partial class Check {
 static int orderShift,atoms,counts,partsShift,modelsShift;
 static int[] pm,mm;
 static Dictionary<string,int> dec,inst;
 static void Same(object a,object b,string path){
  if(a==null||b==null){Need(a==b,path);atoms++;return;}
  Type t=a.GetType();Need(t==b.GetType(),path);
  if(t.IsPrimitive||t.IsEnum||a is string){
   if(a is float f)Need(BitConverter.SingleToInt32Bits(f)==BitConverter.SingleToInt32Bits((float)b),path);
   else if(a is double d)Need(BitConverter.DoubleToInt64Bits(d)==BitConverter.DoubleToInt64Bits((double)b),path);
   else if(!Equals(a,b))throw new Exception($"{path}: {a}->{b}");
   atoms++;return;
  }
  if(a is IList x&&b is IList y){Need(x.Count==y.Count,path);for(int k=0;k<x.Count;k++)Same(x[k],y[k],path+"["+k+"]");return;}
  foreach(var f in Fields(t)){
   string key=f.Name.Replace("k__BackingField","").Trim('<','>');
   var l=f.GetValue(a);var r=f.GetValue(b);
   if(a is MSB_NR.Model model&&key=="InstanceCount"){
    Need((int)l-(int)r==dec.GetValueOrDefault(model.Name)&&(int)r==inst.GetValueOrDefault(model.Name),path);
    if(!Equals(l,r))counts++;else atoms++;
   }else if(l is int i&&r is int j&&i!=j&&i>=0&&j>=0&&key=="ModelIndex"&&a is MSB_NR.Part&&mm[i]==j)modelsShift++;
   else if(l is int v&&r is int z&&v!=z&&v>=0&&z>=0&&(key.EndsWith("PartIndex")||(a is MSB_NR.Part.Asset&&System.Text.RegularExpressions.Regex.IsMatch(key,@"^PartIndex[1-6]$")))&&pm[v]==z)partsShift++;
   else if(key=="TypeIndex"&&a is MSB_NR.Part.MapPiece&& !Equals(l,r)&&pm[Convert.ToInt32(l)]==Convert.ToInt32(r)&&Convert.ToInt32(r)>=0)orderShift++;
   else if(key=="TypeIndex"&&a is MSB_NR.Model.MapPiece&& !Equals(l,r)&&mm[Convert.ToInt32(l)]==Convert.ToInt32(r)&&Convert.ToInt32(r)>=0)orderShift++;
   else Same(l,r,path+"."+key);
  }
 }
 static int[] Remap(IEnumerable<string> before,IEnumerable<string> after,HashSet<string> gone){
   int n=0;var kept=after.ToArray();var map=before.Select(s=>gone.Contains(s)?-1:kept[n]==s?n++:throw new Exception("ordering "+s)).ToArray();
   Need(n==kept.Length,"remap count");return map;
 }
 static void Maps(){
  string dst=Path.Combine(output,"mapstudio");Directory.CreateDirectory(dst);
  var list=File.ReadAllLines(Path.Combine(D,"removed.tsv")).Skip(1).Select(l=>l.Split('\t')).ToList();
  using var log=new StreamWriter(Path.Combine(D,"fields.txt")){AutoFlush=true};
  foreach(var t in tiles.Take(1)){
   var before=Map(t);var full=before.Parts.MapPieces.ToList();var mods=before.Models.MapPieces.ToList();
   var ids=list.Where(r=>r[0]==t).ToDictionary(r=>r[1],r=>r[2]);
   var rm=ids.Keys.ToHashSet();var gone=full.Where(p=>rm.Contains(p.Name)).ToList();
   Need(gone.Count==rm.Count&&gone.All(p=>ids[p.Name]==p.ModelName&&p.EntityData.EntityID==0&&p.EntityData.EntityGroupIDs.All(x=>x==0)),"MSB plan");
   dec=gone.GroupBy(p=>p.ModelName).ToDictionary(g=>g.Key,g=>g.Count());
   var oldP=before.Parts.GetEntries().Select(p=>p.Name).ToList();var oldM=before.Models.GetEntries().Select(p=>p.Name).ToList();
   before.Parts.MapPieces.RemoveAll(p=>rm.Contains(p.Name));
   inst=before.Parts.GetEntries().GroupBy(p=>p.ModelName).ToDictionary(g=>g.Key,g=>g.Count());
   var unused=dec.Keys.Where(k=>!inst.ContainsKey(k)).ToHashSet();
   Need(before.Models.MapPieces.RemoveAll(x=>unused.Contains(x.Name))==unused.Count,"models");
   var path=Path.Combine(dst,t+".msb.dcx");
   if(gone.Count>0){
    var tmp=Map(t);
    tmp.Parts.MapPieces.RemoveAll(p=>rm.Contains(p.Name));
    tmp.Models.MapPieces.RemoveAll(x=>unused.Contains(x.Name));
    tmp.Write(path);
   }else path=Path.Combine(MapDir,t+".msb.dcx");
   var after=MSB_NR.Read(path);
   Need(before.Compression==after.Compression&&before.Parts.ConnectCollisions.Count==after.Parts.ConnectCollisions.Count,"compression/connect");
   pm=Remap(oldP,after.Parts.GetEntries().Select(p=>p.Name),rm);
   mm=Remap(oldM,after.Models.GetEntries().Select(p=>p.Name),unused);
   orderShift=counts=atoms=partsShift=modelsShift=0;Same(before,after,t);
   for(int i=0;i<full.Count;i++)if(rm.Contains(full[i].Name))after.Parts.MapPieces.Insert(i,full[i]);
   for(int i=0;i<mods.Count;i++)if(unused.Contains(mods[i].Name))after.Models.MapPieces.Insert(i,mods[i]);
   var raw=DCX.Decompress(File.ReadAllBytes(Path.Combine(MapDir,t+".msb.dcx")));
   Need(after.Write(DCX.Type.None).AsSpan().SequenceEqual(raw.Span),"MSB restore "+t);
   bool packedSame=after.Write(before.Compression).AsSpan().SequenceEqual(File.ReadAllBytes(Path.Combine(MapDir,t+".msb.dcx")));
   string line=$"{t} PASS deleted={gone.Count} deletedModels={unused.Count} remaining={before.Parts.MapPieces.Count} links={before.Parts.ConnectCollisions.Count} unchangedFields={atoms} modelCounts={counts} partIndices={partsShift} modelIndices={modelsShift} typeIndices={orderShift} restoredExact=true compression={after.Compression} compressedExact={packedSame} sha256={Hash(path)}";
   log.WriteLine(line);Console.WriteLine(line);
  }
 }
}


