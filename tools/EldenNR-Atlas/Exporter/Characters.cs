using System.Text.Json;
using System.Text.RegularExpressions;
using System.Xml.Linq;
using HKLib.hk2018;
using SoulsFormats;
using Mini=SoulsFormats.TAE.Animation.AnimMiniHeader;

sealed partial class Atlas {
    static readonly Lazy<Dictionary<int,XElement>> Template=new(()=>XDocument.Load(IO.Res("TAE.Template.NR.xml")).Descendants("event")
        .GroupBy(e=>(int)e.Attribute("id")!).ToDictionary(g=>g.Key,g=>g.First()));
    static object TaeEvent(TAE.Event ev) {
        int type=ev.Type;
        var def=Template.Value.GetValueOrDefault(type);
        string typeName=def?.Attribute("name")?.Value??$"Event {type}";
        byte[] bytes=ev.GetParameterBytes(false);
        var values=new Dictionary<string,object>{{"hex",Convert.ToHexString(bytes)}};
        if(def!=null) {
            using var reader=new BinaryReader(new MemoryStream(bytes));
            foreach(var field in def.Elements()){
                long offset=reader.BaseStream.Position;
                string key=field.Attribute("name")?.Value??$"offset{offset}";
                if(values.ContainsKey(key))key+=$"@{offset}";
                try {
                    object? value=field.Name.LocalName switch {
                        "b"=>reader.ReadBoolean(),"s8"=>reader.ReadSByte(),"u8" or "x8"=>reader.ReadByte(),
                        "s16"=>reader.ReadInt16(),"u16" or "x16"=>reader.ReadUInt16(),
                        "s32"=>reader.ReadInt32(),"u32" or "x32"=>reader.ReadUInt32(),
                        "s64"=>reader.ReadInt64(),"u64" or "x64"=>reader.ReadUInt64(),
                        "f32"=>reader.ReadSingle(),"f64"=>reader.ReadDouble(),
                        "aob"=>Convert.ToHexString(reader.ReadBytes((int?)field.Attribute("length")??0)),_=>null
                    };
                    if(value==null)break;
                    values[key]=value;
                }catch(EndOfStreamException){break;}
            }
        }
        return new {type,typeName,start=ev.StartTime,end=ev.EndTime,@params=values};
    }
    record Clip(string file,string key,string rig,float duration,bool additive);
    record Catalog(string signature,string[] inputs,Dictionary<string,Clip> clips);
    static string BaseAni(string id)=>$"chr/{id}.anibnd.dcx";
    static string AnimName(long n)=>$"a{n/1000000:D3}_{n%1000000:D6}";
    static long Number(string key)=>long.Parse(key[1..].Replace("_",""));
    static string CatalogPath(string id)=>$"chr/{id}/clips.json";
    IEnumerable<string> AnimFiles(string id)=>fs.List("chr",id+"*.anibnd.dcx").Where(p=>p==BaseAni(id)||p.Contains("_div")||id=="c0000"&&p.Contains("_a"));
    string ClipVersion(string id)=>"chr-2/"+string.Join(",",Actual(id));
    int[] Actual(string id)=>Entries().Where(x=>x.entry.id==id).SelectMany(x=>x.entry.paramsUsed).Distinct().Order().ToArray();
    Catalog? Cached(string id) {
        string path=fs.Out(CatalogPath(id));
        if(!File.Exists(path)||!File.Exists(fs.Out(Info(id)))||!File.Exists(fs.Out(ChrModel(id))))return null;
        var data=JsonSerializer.Deserialize<Catalog>(File.ReadAllBytes(path))!;
        if(data.signature!=fs.Signature(data.inputs,ClipVersion(id)))return null;
        if(AnimFiles(id).Any(p=>!data.inputs.Contains(p)))return null;
        return data;
    }
    public string Character(string id) {
        string path=fs.Out(Info(id));
        if(Cached(id)!=null)return path;
        var actual=Actual(id);
        var ids=Stats.Ids(id,actual);
        var tex=Stats.Reference(ids,"normalChangeTexChrId");
        string? donor=Stats.Reference(ids,"RetargetReferenceChrId");
        string modelFile=ChrModel(id);
        var model=geometry.Export(fs.Out(modelFile),$"chr/{id}.chrbnd.dcx",id,tex,Stats.Display(actual.Length>0?actual:ids));
        var inputs=new HashSet<string>(Npc.Sources.Concat(model.inputs));
        var motions=new Dictionary<long,Clip>();
        var events=new Dictionary<long,TAE.Animation>();
        string[] rigs=donor==null||donor==id?[id]:[donor,id];
        foreach(string rig in rigs) {
            var files=AnimFiles(rig).ToArray();
            for(int i=0;i<files.Length;i++){
                string p=files[i];inputs.Add(p);
                IO.Progress(i,files.Length,p);
                var bnd=fs.Bnd(p);
                foreach(var entry in bnd.Where(f=>f.Name.EndsWith(".tae",StringComparison.OrdinalIgnoreCase))) {
                    var tae=TAE.Read(entry.Bytes);
                    foreach(var a in tae.Animations)events[a.ID]=a;
                }
                Havok? hk=null;
                foreach(var f in bnd.Where(f=>Regex.IsMatch(Path.GetFileName(f.Name),@"^a\d{3}_\d{6}\.hkx$",RegexOptions.IgnoreCase))) {
                    string key=Path.GetFileNameWithoutExtension(f.Name).ToLowerInvariant();
                    var objects=(hk??=new Havok(bnd)).Decode(f);
                    var anim=objects.OfType<hkaAnimation>().Single();
                    var bind=objects.OfType<hkaAnimationBinding>().Single();
                    motions[Number(key)]=new(p,key,rig,anim.m_duration,bind.m_blendHint!=0);
                }
            }
        }
        var clips=new Dictionary<string,Clip>();
        var anims=new List<object>();var unresolved=new List<object>();
        foreach(long n in motions.Keys.Union(events.Keys).Order()) {
            var a=events.GetValueOrDefault(n);
            long source=n;
            HashSet<long> seen=[];
            while(seen.Add(source)&&events.TryGetValue(source,out var current)) {
                if(current.MiniHeader is Mini.ImportOtherAnim import) {
                    source=import.ImportFromAnimID;
                    if(a?.Events.Count==0)a=events.GetValueOrDefault(source);
                } else if(current.MiniHeader is Mini.Standard {ImportsHKX:true} link)source=link.ImportHKXSourceAnimID;
                else break;
            }
            string key=AnimName(n);
            var list=a?.Events??[];
            var taeEvents=list.Select(TaeEvent).ToArray();
            if(!motions.TryGetValue(source,out var clip)&&!motions.TryGetValue(n,out clip)) {
                string file=Path.GetFileNameWithoutExtension(a?.AnimFileName??"");
                if(!Regex.IsMatch(file,@"^a\d{3}_\d{6}$")||!motions.TryGetValue(Number(file),out clip)) {
                    unresolved.Add(new {id=key,source,file,taeEvents});continue;
                }
            }
            clips[key]=clip;
            bool isAttack=list.Any(e=>e.Type is 1 or 2 or 304 or 307)||n%1000000 is >=3000 and <4000;
            anims.Add(new {id=key,clip.duration,isAttack,taeEvents,hkx=clip.key,sourceChr=clip.rig,clip.additive});
        }
        var name=Stats.Name(id,Actual(id).FirstOrDefault(-1));
        IO.Save(path,new {schema="EldenNR.Atlas.Chr.v1",id,name,modelFile,npcParams=ids.Select(i=>Stats.Row(id,i)),
            dummyPolys=model.dummies,anims,unresolvedTae=unresolved});
        IO.Save(fs.Out(CatalogPath(id)),new Catalog(fs.Signature(inputs,ClipVersion(id)),inputs.ToArray(),clips));
        return path;
    }
    public string Animation(string id,string key) {
        var data=Cached(id);
        if(data==null){Character(id);data=Cached(id)!;}
        if(!data.clips.TryGetValue(key,out var clip))throw new ArgumentException($"No animation {id} {key}");
        string path=fs.Out($"chr/{id}/anim/{key}.glb"),stamp=path+".sha256";
        string signature=fs.Signature([BaseAni(id),BaseAni(clip.rig),clip.file],"motion-1/"+key+"/"+clip.key);
        if(File.Exists(path)&&File.Exists(stamp)&&File.ReadAllText(stamp)==signature)return path;
        var bnd=fs.Bnd(clip.file);
        var source=Havok.Skeleton(clip.file==BaseAni(clip.rig)?bnd:fs.Bnd(BaseAni(clip.rig)));
        var target=id==clip.rig?source:Havok.Skeleton(fs.Bnd(BaseAni(id)));
        var f=bnd.Single(f=>Path.GetFileName(f.Name).Equals(clip.key+".hkx",StringComparison.OrdinalIgnoreCase));
        IO.Progress(0,1,key);
        Motion.Write(path,key,new Havok(bnd).Decode(f),source,target);
        IO.Write(stamp,System.Text.Encoding.ASCII.GetBytes(signature));
        return path;
    }
}
