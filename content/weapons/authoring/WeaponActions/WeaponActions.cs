using SoulsFormats;
using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using H=SoulsFormats.TAE.Animation.AnimMiniHeader;
using System.Text.Json;
static class WeaponActions {
 static void Require(bool ok,string where){if(!ok)throw new InvalidDataException(where);}
 static TAE.Animation Anim(TAE tae,int id)=>tae.Animations.Single(a=>a.ID==id);
 static int V(TAE.Event e,int off)=>BitConverter.ToInt32(e.GetParameterBytes(false),off);
 static string Sig(TAE.Animation a){
 var ev=string.Join("|",a.Events.Select(e=>$"{e.Type},{e.Unk04},{e.StartTime:R},{e.EndTime:R},{Convert.ToHexString(e.GetParameterBytes(false)).TrimEnd('0')},{a.EventGroups.IndexOf(e.Group)}"));
 return $"{a.ID}:{a.AnimFileName}:{JsonSerializer.Serialize(a.MiniHeader,a.MiniHeader.GetType())}:{string.Join("/",a.EventGroups.Select(g=>g.GroupType))}:{ev}";}
 static byte[] Plunge(byte[] source){
 var tae=TAE.Read(source);
 foreach(int id in new[]{31260,33260}){
 var a=Anim(tae,id);
 Require(a.MiniHeader is H.Standard h && h.ImportsHKX && h.ImportHKXSourceAnimID==161000000+id,"wrong loop");
 var template=Anim(tae,id-10).Events.Where(e=>e.Type==129&&V(e,0)==1&&V(e,4)==212006000).ToList();
 Require(template.Count==2&&!a.Events.Any(e=>e.Type==129&&V(e,0)==1),"swing anchor");
 var donor=template.First();
 var hits=a.Events.Where(e=>e.Type==1).OrderBy(e=>e.StartTime).ToList();
 Require(hits.Count==4&&hits.All(e=>V(e,8)==(id==31260?161:361))&&hits.Select((e,i)=>Math.Abs(e.StartTime-i/3f)<0.001).All(x=>x),"loop beats");
 var raw=donor.GetParameterBytes(false);
 Require(raw.Length >= 32 && V(donor,8)==100 && V(donor,12)==-1 && raw[28]==255,"swing parameters");
 // Two distinct passes of the blade in the plunge. Suppress a second attack sound on the same pass.
 var group=donor.Group?.GetClone();
 if(group!=null)a.EventGroups.Add(group);
 foreach(int k in new[]{1,3}){
  var se=donor.GetClone(false);se.StartTime=hits[k].StartTime;se.EndTime=se.StartTime+0.1f;se.Group=group;
  se.SetParameterBytes(false,(byte[])raw.Clone());a.Events.Add(se);
  Console.WriteLine($"a284/{id} add T129 1/212006000 at {se.StartTime:F4}..{se.EndTime:F4}");
 }}
 var result=tae.Write();
 var read=TAE.Read(result);
 Require(read.Animations.Count==tae.Animations.Count,"TAE count");
 foreach(var (a,b) in tae.Animations.Zip(read.Animations)){
  Require(Sig(a)==Sig(b),"TAE mismatch "+a.ID);
  if(a.ID==31260||a.ID==33260) Require(b.Events.Count(e=>e.Type==129&&V(e,4)==212006000)==2,"swing count");
 }
 return result;
 }
 static byte[] Torch(byte[] source){
 var t=TAE.Read(source);int changed=0;
 foreach(int id in new[]{40010,40015,40020,40025}){
  var a=Anim(t,id);
  var sounds=a.Events.Where(e=>e.Type==129&&V(e,0)==1&&V(e,4)==102560900).ToArray();
  Require(sounds.Length==2&&a.Events.Any(e=>e.Type==1&&V(e,8)==(id switch{40010=>7845,40015=>7851,40020=>7846,_=>7852})),"torch clip");
  foreach(var e in sounds){
   var bytes=e.GetParameterBytes(false);
   Require(bytes.Length>=32&&bytes[28]==0,"torch offset");
   bytes[28]=255;e.SetParameterBytes(false,bytes);
   Console.WriteLine($"a116/{id} T129 102560900 @{e.StartTime:F4} +28=255");changed++;
  }
 }
 Require(changed==8,"torch count");
 var data=t.Write();var reread=TAE.Read(data);
 Require(t.Animations.Count==reread.Animations.Count&&t.Animations.Select(Sig).SequenceEqual(reread.Animations.Select(Sig)),"torch layout");
 return data;
 }
 static byte[] Shield(byte[] source){
 var ser=new HavokBinarySerializer(HavokTypeRegistry.Load(Path.Combine(AppContext.BaseDirectory,"Res/HavokTypeRegistry20180100_Nightreign.xml")));
 List<IHavokObject> Read(byte[] d){using var s=new MemoryStream(d);return ser.ReadAllObjects(s).ToList();}
 var objects=Read(source);
 var graph=objects.OfType<hkbBehaviorGraph>().Single();
 var table=graph.m_data.m_stringData.m_animationNames;
 const string hk="a996_001140";
 int n=table.IndexOf(hk); if(n<0){n=table.Count;table.Add(hk);}
 foreach(string suffix in new[]{"","00","01"})foreach(int cat in new[]{47,48}){
 var name=$"SwordArtsOneShot_{cat}_CMSG"+suffix;
 var id=$"a633_04{cat}00";
 var selector=objects.OfType<CustomManualSelectorGenerator>().Single(x=>x.m_name==name);
 Require(selector.m_animId==40000+cat*100&&(int)selector.m_offsetType==18&&selector.m_enableTae==(suffix!="00"),"unexpected selector "+name);
 var clip=selector.m_generators.OfType<hkbClipGenerator>().Single(x=>x.m_name==id);
 Require(clip.m_animationName==id&&table[clip.m_animationInternalId]==id&&clip.m_triggers==null,"unexpected clip "+id);
 Console.WriteLine($"{name} {id} {clip.m_animationInternalId} -> {hk} {n}");
 clip.m_animationName=hk;clip.m_animationInternalId=checked((short)n);
 }
 using var ms=new MemoryStream();ser.Write(objects.OfType<hkRootLevelContainer>().SingleOrDefault() as IHavokObject??graph,ms);
 return ms.ToArray();

 }
 static void Main(string[] args) {
     if (args.Length != 3)
         throw new ArgumentException("WeaponActions <plunge|torch|shield> <input> <output>");
     var source = File.ReadAllBytes(args[1]);
     var result = args[0] switch {
         "plunge" => Plunge(source),
         "torch" => Torch(source),
         "shield" => Shield(source),
         _ => throw new ArgumentException("Unknown action")
     };
     using var output = File.Open(args[2], FileMode.CreateNew, FileAccess.Write);
     output.Write(result);
 }
}
