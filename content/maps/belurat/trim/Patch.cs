using SoulsFormats;
using System.Collections;
using System.Reflection;
using CC=SoulsFormats.MSB_NR.Part.ConnectCollision;
static partial class Check{
 static int atoms,derived,idx;
 static StreamWriter log,adjust;
 static bool bitEq(object x,object y)=>x switch {
   float f=>BitConverter.SingleToInt32Bits(f)==BitConverter.SingleToInt32Bits((float)y),
   double d=>BitConverter.DoubleToInt64Bits(d)==BitConverter.DoubleToInt64Bits((double)y),
   _=>Equals(x,y)};
 static void Compare(object x,object y,string path){
   if(x==null||y==null){Need(x==y,"null diff "+path);atoms++;return;}
   Type t=x.GetType();Need(y.GetType()==t,"type diff "+path);
   if(t.IsPrimitive||t.IsEnum||x is string){
      Need(bitEq(x,y),$"field diff {path}: {x} -> {y}");atoms++;return;
   }
   if(x is IList a && y is IList b){
      Need(a.Count==b.Count,"list count "+path);
      for(int i=0;i<a.Count;i++)Compare(a[i],b[i],path+"["+i+"]");
      return;
   }
   foreach(var f in Fields(t)){
     var key=f.Name.Replace("k__BackingField","").Trim('<','>');
     string kp=path+"."+key;var l=f.GetValue(x);var r=f.GetValue(y);
     if(x is MSB_NR.Model model&&key=="InstanceCount"){
        var loss=removed.GetValueOrDefault(model.Name);
        Need((int)l-(int)r==loss && (int)r==instances.GetValueOrDefault(model.Name),"model count "+kp);
        if(loss!=0){derived++;adjust.WriteLine($"{kp}\t{model.Name}\t{l}\t{r}\tInstanceCount");}
     }else if(l is int a1&&r is int b1&&a1!=b1&&(key.EndsWith("PartIndex")|| (x is MSB_NR.Part.Asset && System.Text.RegularExpressions.Regex.IsMatch(key,@"^PartIndex[1-6]$"))) && partKeys[a1]==newKeys[b1]&&partRemap.GetValueOrDefault(a1,-99)==b1){
        idx++;adjust.WriteLine($"{kp}\t{partKeys[a1]}\t{a1}\t{b1}\tPartIndex");
     }else Compare(l,r,kp);
   }
 }
 static Dictionary<string,int> removed,instances;
 static Dictionary<int,int> partRemap;
 static string[] partKeys,newKeys;
 static void Verify(string path,string t){
   var orig=Map(t);var result=MSB_NR.Read(path);
   var gone=orig.Parts.ConnectCollisions.Where(c=>tiles.Contains(dest(c))).ToList();
   removed=gone.GroupBy(c=>c.ModelName).ToDictionary(g=>g.Key,g=>g.Count());
   instances=result.Parts.GetEntries().GroupBy(c=>c.ModelName).ToDictionary(g=>g.Key,g=>g.Count());
   newKeys=result.Parts.GetEntries().Select(p=>p.Name).ToArray();partRemap=new();partKeys=orig.Parts.GetEntries().Select(p=>p.Name).ToArray();int ord=0,k=0;
   foreach(var p in orig.Parts.GetEntries()){if(!gone.Contains(p as CC))partRemap[ord]=k++;ord++;}
   var full=orig.Parts.ConnectCollisions.ToList();
   orig.Parts.ConnectCollisions.RemoveAll(c=>gone.Contains(c));
   Need(result.Parts.ConnectCollisions.All(c=>c.MapID[0]==12),"m12");
   atoms=derived=idx=0;
   Compare(orig,result,t);
   Need(orig.Compression==result.Compression,"compression");
   // Reconstitute the base using only removed links. Everything else comes from disk readback.
   for(int i=0;i<full.Count;i++)if(gone.Contains(full[i]))result.Parts.ConnectCollisions.Insert(i,full[i]);
   var raw=DCX.Decompress(File.ReadAllBytes(Path.Combine(MapDir,t+".msb.dcx"))).ToArray();
   var restored=result.Write(DCX.Type.None).ToArray();
   Need(raw.AsSpan().SequenceEqual(restored),$"reconstituted MSB not identical {t} {raw.Length} vs {restored.Length}");
   string msg=$"{t} PASS dropped={gone.Count} m12={orig.Parts.ConnectCollisions.Count} mapPieces={orig.Parts.MapPieces.Count} collisions={orig.Parts.Collisions.Count} models={orig.Models.GetEntries().Count} exactScalars={atoms} modelCountUpdates={derived} remappedPartRefs={idx} restoredBytes={raw.Length} restoredExact=true sha256={Hash(path)}";
   Console.WriteLine(msg);log.WriteLine(msg);
 }
 static void Patch(){
   Need(File.ReadAllLines(Path.Combine(D,"references.txt")).Last()=="PASS references=0 internal=480 retained_m12=2","references");
   string root=Path.Combine(D,"verified");Directory.CreateDirectory(root);
   using var report=log=new StreamWriter(Path.Combine(D,"fields.txt")){AutoFlush=true};
   using var rebuilt=adjust=new StreamWriter(Path.Combine(D,"derived.tsv")){AutoFlush=true};adjust.WriteLine("field\tobject\tbase\tresult\tkind");
   foreach(string t in tiles){
     var m=Map(t);
     Need(File.ReadAllText(Path.Combine(D,"references.txt")).Contains("sha256="+Hash(Path.Combine(MapDir,t+".msb.dcx"))),"unexpected base");
     m.Parts.ConnectCollisions.RemoveAll(c=>tiles.Contains(dest(c))&&dest(c)!=t);
     var path=Path.Combine(root,t+".msb.dcx");
     m.Write(path);
     Verify(path,t);
   }
 }
}

