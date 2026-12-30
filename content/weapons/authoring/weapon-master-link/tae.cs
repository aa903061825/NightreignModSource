using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using SoulsFormats;
public class Mix {
 public static void Dump(BND4 b,string file){
 using var sw=new StreamWriter(file);
 var used=new HashSet<int>();
 foreach(var f in b.Files.Where(x=>x.Name.EndsWith(".tae"))){
 var name=Path.GetFileNameWithoutExtension(f.Name);
 var t=TAE.Read(f.Bytes);
 foreach(var a in t.Animations){
 bool want=a.ID%1000000 is 30400 or 32400 or 30700 or 32700 or 30500 or 32500 or 30505 or 32505 or 30510 or 32510;
 if(want)sw.WriteLine($"{name}\t{a.ID}\t0\t0\t-1\t{(a.MiniHeader is TAE.Animation.AnimMiniHeader.ImportOtherAnim imp ? imp.ImportFromAnimID:-1)}");
 foreach(var e in a.Events){
 if(e.Type!=2 && !(want && e.Type is 1 or 66 or 67))continue;
 var raw=e.GetParameterBytes(false);
 if(e.Type==2)used.Add(BitConverter.ToInt32(raw,8));
 if(want)sw.WriteLine($"{name}\t{a.ID}\t{e.StartTime:R}\t{e.EndTime:R}\t{e.Type}\t{Convert.ToHexString(raw)}");
 }
 }}
 File.WriteAllText(file+".judges",string.Join(" ",used.OrderBy(i=>i)));
 }
static int addedGroups;
 static int Lane(TAE.Event e){
 var bytes=e.GetParameterBytes(false);
 if(e.Type==2){
  int j=BitConverter.ToInt32(bytes,8);
  if(j>=9702 && j<=9704)return 9702;
  if(j>=9720 && j<=9721)return 9705;
  return j;
 }
 if(e.Type==67)return BitConverter.ToInt32(bytes,0);
 return e.Type;
 }
 static int GroupKind(TAE.Event e)=>e.Type==129?128:e.Type;
 static Dictionary<(int,long),List<TAE.Event>> plan=new();
 static int Group(string path)=>int.Parse(Path.GetFileNameWithoutExtension(path).Substring(1));
 public static void Edit(BND4 b,string path){
 foreach(var line in File.ReadLines(path)){
 var x=line.Split('\t'); var k=(int.Parse(x[0]),long.Parse(x[1]));
 var e=new TAE.Event(int.Parse(x[2])/30f,int.Parse(x[3])/30f,int.Parse(x[5]),0,Convert.FromHexString(x[4]),false);
 if(!plan.TryGetValue(k,out var list))plan.Add(k,list=new());
 list.Add(e);
 }
 var donor=TAE.Read(b.Files.Single(q=>Path.GetFileName(q.Name)=="a20.tae").Bytes);
 var counter=donor.Animations.Single(q=>q.ID==30700);
 var emit=counter.Events.First(x=>x.Type==2 && BitConverter.ToInt32(x.GetParameterBytes(false),8)==9703).Group;
 var carian=counter.Events.First(x=>x.Type==2 && BitConverter.ToInt32(x.GetParameterBytes(false),8)==9706).Group;
 var guard=counter.Events.First(x=>x.Type==67 && BitConverter.ToInt32(x.GetParameterBytes(false),0)==8420101).Group;
 var sound=counter.Events.First(x=>x.Type==129 && BitConverter.ToInt32(x.GetParameterBytes(false),4)==999999984).Group;
 var flash=counter.Events.First(x=>x.Type==96 && BitConverter.ToInt32(x.GetParameterBytes(false),0)==405030).Group;
 var affix=donor.Animations.Single(q=>q.ID==30500).Events.First(x=>x.Type==2 && BitConverter.ToInt32(x.GetParameterBytes(false),8)==9005).Group;
 foreach(var f in b.Files.Where(f=>f.Name.EndsWith(".tae"))){
 int m=Group(f.Name); if(!plan.Keys.Any(k=>k.Item1==m))continue;
 var t=TAE.Read(f.Bytes);
 foreach(var a in t.Animations)if(plan.TryGetValue((m,a.ID),out var plus)){
 var lanes=new Dictionary<int,TAE.EventGroup>();
 foreach(var e in plus){
   var key=Lane(e);
   if(!lanes.TryGetValue(key,out var grp)){
    var src=e.Type==129?sound:e.Type==96?flash:e.Type==67?guard:key==9702?emit:key==9705?carian:affix;
    if(src==null||src.GroupType!=GroupKind(e))throw new Exception("invalid donor");
    grp=src.GetClone();lanes.Add(key,grp);a.EventGroups.Add(grp);addedGroups++;
   }
   e.Group=grp;
   a.Events.Add(e);
 }

 }
 f.Bytes=t.Write();
 }}
 static int padding=0;
 static bool Original(TAE.Event a,TAE.Event b){
 if(Sig(a)==Sig(b))return true;
 var x=a.GetParameterBytes(false);var y=b.GetParameterBytes(false);
 if(a.Type!=b.Type || a.Unk04!=b.Unk04 || a.StartTime!=b.StartTime || a.EndTime!=b.EndTime || a.Group?.GroupType!=b.Group?.GroupType)return false;
 // SoulsFormats pads the final raw parameter block to 16 bytes, including the final group/next-header gap.
 if(x.Length%8==0 && y.Length==x.Length+8&&y.Take(x.Length).SequenceEqual(x)&&y.Skip(x.Length).All(v=>v==0)){padding++;return true;}
 return false;
 }
 static string Sig(TAE.Event e)=> $"{e.Type}|{e.Unk04}|{e.StartTime:R}|{e.EndTime:R}|{e.Group?.GroupType}|{Convert.ToHexString(e.GetParameterBytes(false))}";
 public static void Check(BND4 src,BND4 after){
 int adds=0,count=0,total=0; var keys=new HashSet<(int,long)>();
 if(src.Files.Count!=after.Files.Count)throw new Exception("count");
 for(int i=0;i<src.Files.Count;++i){
 var f=src.Files[i];var q=after.Files[i];
 if(q.ID!=f.ID||q.Name!=f.Name||q.Flags!=f.Flags)throw new Exception("member");
 if(f.Bytes.SequenceEqual(q.Bytes))continue;
 int m=Group(f.Name);count++;
 var ta=TAE.Read(f.Bytes);var tb=TAE.Read(q.Bytes);
 if(ta.Animations.Count!=tb.Animations.Count)throw new Exception("anim count");
 for(int j=0;j<ta.Animations.Count;j++){
 var a=ta.Animations[j];var n=tb.Animations[j];
 int c=a.Events.Count;total+=c;
 if(!a.EventGroups.Select(x=>x.GroupType).SequenceEqual(n.EventGroups.Take(a.EventGroups.Count).Select(x=>x.GroupType)))throw new Exception("source groups");
 if(!a.Events.Select(x=>x.Group==null?-1:a.EventGroups.IndexOf(x.Group)).SequenceEqual(n.Events.Take(c).Select(x=>x.Group==null?-1:n.EventGroups.IndexOf(x.Group))))throw new Exception("changed original group");

 if(a.ID!=n.ID || a.MiniHeader.Type!=n.MiniHeader.Type||a.AnimFileName!=n.AnimFileName||n.Events.Count<c||!a.Events.Zip(n.Events,Original).All(v=>v))throw new Exception($"old events a{m}:{a.ID}");
 if(!plan.TryGetValue((m,a.ID),out var plus)){if(n.Events.Count!=c)throw new Exception("unplanned events");continue;}
 if(!keys.Add((m,a.ID)) || n.Events.Count!=c+plus.Count || !plus.Zip(n.Events.Skip(c),Original).All(v=>v))throw new Exception($"added events a{m}:{a.ID}");
 var lanes=new Dictionary<int,int>();
 foreach(var e in n.Events.Skip(c)){
 if(e.Group==null || e.Group.GroupType!=GroupKind(e))throw new Exception("unindexed event");
 int key=Lane(e),idx=n.EventGroups.IndexOf(e.Group);
 if(idx<a.EventGroups.Count || (lanes.ContainsKey(key)&&lanes[key]!=idx) || (!lanes.ContainsKey(key)&&lanes.ContainsValue(idx)))throw new Exception("group partition");
 lanes[key]=idx;
 var raw=e.GetParameterBytes(false);
 if(!(e.Type==2&&BitConverter.ToInt16(raw,14)==2389||e.Type==67&&BitConverter.ToInt32(raw,0) is 9796200 or 9796201||(e.Type==96||e.Type==129)&&BitConverter.ToInt16(raw,16)==2389)||e.StartTime>=e.EndTime)throw new Exception("type, state or time");adds++;
 }
 }}
 if(keys.Count!=plan.Count)throw new Exception("target coverage");
 Console.WriteLine($"TAE_PASS members={count} actions={keys.Count} original={total} added={adds} gated={adds} aligned={padding} linked={adds} groups={addedGroups}");
 }
}



