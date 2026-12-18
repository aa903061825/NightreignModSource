using SoulsFormats;
using System.Collections;
using System.Numerics;
using System.Reflection;
using System.Text;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;
using CC=SoulsFormats.MSB_NR.Part.ConnectCollision;

static partial class Check {
 static string[] tiles=["m60_42_36_60","m60_42_37_60","m60_43_36_60","m60_43_37_60"];
 static string D,B,MapDir;
 static string dest(CC c)=> $"m{c.MapID[0]:D2}_{c.MapID[1]:D2}_{c.MapID[2]:D2}_{c.MapID[3]:D2}";
 static void Need(bool test,string why){if(!test)throw new Exception(why);}
 static string Hash(string path)=>Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant();
 static Dictionary<Type,FieldInfo[]> fields=new();
 static FieldInfo[] Fields(Type t){
   if(!fields.ContainsKey(t)){
     var f=new List<FieldInfo>();
     for(var b=t;b!=null;b=b.BaseType) f.AddRange(b.GetFields(BindingFlags.Public|BindingFlags.NonPublic|BindingFlags.DeclaredOnly|BindingFlags.Instance));
     fields[t]=f.ToArray();
   }
   return fields[t];
 }
 static void Visit(object obj,string path,Action<string,object> check){
    if(obj==null){check(path,null);return;}
    Type t=obj.GetType();
    if(t.IsPrimitive||t.IsEnum||obj is string){check(path,obj);return;}
    if(obj is IEnumerable seq){
      int i=0;foreach(object q in seq) Visit(q,path+"["+(i++)+"]",check);
      check(path+".Count",i);return;
    }
    foreach(var f in Fields(t)) Visit(f.GetValue(obj),path+"."+f.Name.Replace("k__BackingField","").Trim('<','>'),check);
 }
 static MSB_NR Map(string t)=>MSB_NR.Read(Path.Combine(MapDir,t+".msb.dcx"));
 static void Main(string[] args){
   if(args.Length!=3) throw new ArgumentException("Usage: Inspect <overlay> <new output folder> <Smithbox directory>");
   D=Path.GetFullPath(args[1]); B=Path.GetFullPath(args[0]); MapDir=Path.Combine(B,"map/mapstudio");
   if(Directory.Exists(D))throw new IOException("Choose a new output folder");
   Directory.CreateDirectory(D);
   Directory.SetCurrentDirectory(Path.GetFullPath(args[2]));
   Refs();
   Patch();
 }
 static void Refs(){
   var hashes=Directory.GetFiles(Path.Combine(B,"event"),"*.emevd.dcx").Select(x=>"event/"+Path.GetFileName(x))
     .Concat(tiles.Select(t=>"map/mapstudio/"+t+".msb.dcx"))
     .ToDictionary(x=>x,x=>Hash(Path.Combine(B,x)));
   Need(hashes.Count > tiles.Length, "missing event inputs");
   var names=new HashSet<string>(StringComparer.OrdinalIgnoreCase);int kept=0,drop=0;
   var errors=new List<string>();
   using var cc=new StreamWriter(Path.Combine(D,"connect.tsv"));
   cc.WriteLine("tile\tname\tdest\tparent\tmodel\tentity\tgroups\tinstance\tverdict");
   using var log=new StreamWriter(Path.Combine(D,"references.txt")){AutoFlush=true};
   void Say(string s){Console.WriteLine(s);log.WriteLine(s);}
   foreach(var t in tiles){
     string file=t+".msb.dcx";
     Need(Hash(Path.Combine(MapDir,file))==hashes["map/mapstudio/"+file],"changed source MSB");
     var m=Map(t);var gone=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
     foreach(var c in m.Parts.ConnectCollisions){
       string target=dest(c);bool rm=tiles.Contains(target)&&target!=t;
       var e=c.EntityData;string gr=string.Join(",",e.EntityGroupIDs.Where(x=>x!=0));
       cc.WriteLine($"{t}\t{c.Name}\t{target}\t{c.ParentHitName}\t{c.ModelName}\t{e.EntityID}\t{gr}\t{c.InstanceID}\t{(rm?"remove":"keep")}");
       if(rm){
         Need(gone.Add(c.Name)&&m.Parts.GetEntries().Count(p=>p.Name==c.Name)==1,"ambiguous "+c.Name);
         if(e.EntityID!=0||gr.Length!=0)errors.Add("has addressable ID "+t+" "+c.Name);
         Need(m.Parts.Collisions.Any(p=>p.Name==c.ParentHitName&&p.ModelName==c.ModelName),"parent "+c.Name);
         drop++;names.Add(c.Name);
       }else{Need(c.MapID[0]==12,"unexpected destination");kept++;}
     }
     int strings=0,defs=0;
     Visit(m,t,(path,val)=>{
       if(val is not string name)return;strings++;
       if(!gone.Contains(name))return;
       if(path.Contains(".Parts.ConnectCollisions[")&&path.EndsWith("].Name"))defs++;
       else errors.Add(path+" -> "+name);
     });
     Need(defs==gone.Count,"definition scan "+defs);
     Say($"{t} delete={gone.Count} m12={m.Parts.ConnectCollisions.Count-gone.Count} events={m.Events.GetEntries().Count} regions={m.Regions.GetEntries().Count} parts={m.Parts.GetEntries().Count} strings={strings} sha256={hashes["map/mapstudio/"+file]}");
   }
   Need(drop==480&&kept==2,"unexpected counts");
   int ne=0,ni=0,nf=0;
   var re=new Regex(@"h\d{6}_\d{4}",RegexOptions.IgnoreCase|RegexOptions.CultureInvariant);
   foreach(var path in Directory.GetFiles(Path.Combine(B,"event"),"*.emevd.dcx")){
     Need(Hash(path)==hashes["event/"+Path.GetFileName(path)],path);
     var data=DCX.Decompress(File.ReadAllBytes(path)).ToArray();
     var e=EMEVD.Read(data); nf++;ne+=e.Events.Count;ni+=e.Events.Sum(x=>x.Instructions.Count);
     foreach(var s in new[]{Encoding.ASCII.GetString(data),Encoding.Unicode.GetString(data),Encoding.Unicode.GetString(data,1,data.Length-1)})
       foreach(Match h in re.Matches(s))if(names.Contains(h.Value))errors.Add(path+" -> "+h.Value);
   }
   Say($"EMEVD files={nf} events={ne} instructions={ni} raw names (ASCII/UTF16LE both alignments) checked. Entity and group target IDs absent on internal links: {errors.Count==0}. InstanceID is model-local.");
   foreach(var err in errors)Say(err);
   Need(errors.Count==0,"STOP: investigate references");
   Say($"PASS references=0 internal={drop} retained_m12={kept}");
 }
}
