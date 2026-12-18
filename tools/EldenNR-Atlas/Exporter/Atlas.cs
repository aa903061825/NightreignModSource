using System.Numerics;
using System.Text.Json;
using System.Text.RegularExpressions;
using SoulsFormats;
using static Pose;
using Dict=System.Collections.Generic.Dictionary<string,object?>;

sealed partial class Atlas(Files fs) {
    const string Arena="m19_00_00_00";
    readonly Geometry geometry=new(fs);
    Npc? npc;
    Npc Stats=>npc??=new Npc(fs);
    record Entry(string id,string name,int[] paramsUsed);
    record MapSummary(string signature,Entry[] characters,string[] models);
    static string MapName(string id)=>id switch {
        Arena=>"夜王战场","m10_00_00_00"=>"圆桌厅堂","m12_00_00_00"=>"第三天的门",
        "m16_00_00_00" or "m16_10_00_00" or "m18_00_00_00"=>"夜王战场",
        _ when Regex.IsMatch(id,@"^m60_4[23]_3[6-9]_60$")=>"塔之镇 "+id[4..9],
        _ when id.StartsWith("m60_")=>"宁姆韦德 "+id[4..],_=>id};
    static string Folder(string id)=>$"maps/{id}/";
    static string ChrModel(string id)=>$"chr/{id}/model.glb";
    static string Info(string id)=>$"chr/{id}/info.json";
    IEnumerable<(string map,Entry entry)> Entries() {
        string maps=fs.Out("maps");
        if(!Directory.Exists(maps))yield break;
        foreach(var dir in Directory.EnumerateDirectories(maps).Order()) {
            string meta=Path.Combine(dir,"scene.meta.json");
            if(!File.Exists(meta)||!File.Exists(Path.Combine(dir,"scene.json")))continue;
            foreach(var ent in JsonSerializer.Deserialize<MapSummary>(File.ReadAllBytes(meta))!.characters)yield return (Path.GetFileName(dir),ent);
        }
    }
    public string Index() {
        string path=fs.Out("index.json");
        var maps=fs.List("map/mapstudio","*.msb.dcx").Select(p=>Path.GetFileName(p).Split('.')[0])
            .Where(id=>Regex.IsMatch(id,@"^m\d\d_\d\d_\d\d_\d\d$")).Select(id=>new {id,name=MapName(id),exported=File.Exists(fs.Out(Folder(id)+"scene.json"))}).ToArray();
        var entries=Entries().ToLookup(pair=>pair.entry.id);
        var ids=entries.Select(g=>g.Key).ToHashSet();
        if(Directory.Exists(fs.Out("chr")))foreach(var dir in Directory.EnumerateDirectories(fs.Out("chr"))) {
            if(File.Exists(Path.Combine(dir,"info.json")))ids.Add(Path.GetFileName(dir));
        }
        var chrs=ids.Order().Select(id=>{
            var group=entries[id];
            string? name=group.FirstOrDefault().entry?.name;
            if(name==null) {using var doc=JsonDocument.Parse(File.ReadAllBytes(fs.Out(Info(id))));name=doc.RootElement.GetProperty("name").GetString();}
            return new {id,name,exported=File.Exists(fs.Out(Info(id)))&&File.Exists(fs.Out(ChrModel(id))),maps=group.Select(p=>p.map)};
        });
        byte[] bytes=JsonSerializer.SerializeToUtf8Bytes(new {schema="EldenNR.Atlas.Index.v1",maps,chrs},IO.Json);
        if(!File.Exists(path)||!bytes.AsSpan().SequenceEqual(File.ReadAllBytes(path)))IO.Write(path,bytes);
        return path;
    }
    static readonly Matrix4x4 C=Matrix4x4.CreateScale(-1,1,1);
    static Matrix4x4 Matrix(Vector3 p,Vector3 r,Vector3 scale) {
        r*=MathF.PI/180;
        return C*Matrix4x4.CreateScale(scale)*Matrix4x4.CreateRotationX(r.X)*Matrix4x4.CreateRotationZ(r.Z)*Matrix4x4.CreateRotationY(r.Y)*Matrix4x4.CreateTranslation(p)*C;
    }
    static object? Get(object x,string key)=>x.GetType().GetProperty(key)?.GetValue(x);
    static Dict Raw(object x,params string[] skip) {
        var d=new Dict();
        foreach(var p in x.GetType().GetProperties())if(p.CanRead&&p.GetIndexParameters().Length==0&&!skip.Contains(p.Name))d[p.Name]=p.GetValue(x);
        foreach(var p in x.GetType().GetFields())if(!skip.Contains(p.Name))d[p.Name]=p.GetValue(x);
        return d;
    }
    static MSB_NR.Part.EntityStruct? Entity(MSB_NR.Part p)=>Get(p,"EntityData") as MSB_NR.Part.EntityStruct;
    static int[]? Variant(int v)=>v<0?null:[v];
    static object Region(MSB_NR.Region r) {
        var shape=new Dict {["kind"]=r.Shape.GetType().Name};
        foreach(var prop in new[]{"Radius","Height","Width","Depth"})if(Get(r.Shape,prop) is object val)shape[prop.ToLowerInvariant()]=val;
        return new {name=r.Name,type=r.GetType().Name,shape,matrix=M(Matrix(r.Position,r.Rotation,Vector3.One)),
            game=new {position=V(r.Position),rotation=V(r.Rotation)},entityId=r.Common_EntityID,variations=Variant(r.Common_VariationID),raw=Raw(r,"Name","Position","Rotation")};
    }
    record Appearance(string? tex,ulong? mask,Dictionary<int,string> names);
    record SceneNames(string signature,Dictionary<string,Appearance> appearances,string[] lords);

    // Isolate the small part of regulation and FMGs used by the scene so a placement
    // edit never expands thousands of NpcParam rows. Include the actual model/row pairs.
    SceneNames Names(string id,IGrouping<string,MSB_NR.Part.EnemyBase>[] groups) {
        var usage=groups.ToDictionary(g=>g.Key,g=>g.Select(p=>p.NpcParamId).Distinct().Order().ToArray());
        string key=fs.Signature(Npc.Sources,"names-1/"+JsonSerializer.Serialize(usage));
        string path=fs.Out(Folder(id)+"names.json");
        if(File.Exists(path)&&JsonSerializer.Deserialize<SceneNames>(File.ReadAllBytes(path)) is SceneNames hit&&hit.signature==key)
            return hit;
        var data=new SceneNames(key,usage.ToDictionary(k=>k.Key,k=>new Appearance(
            Stats.Reference(k.Value,"normalChangeTexChrId"),Stats.Display(k.Value),
            k.Value.ToDictionary(n=>n,n=>Stats.Name(k.Key,n)))),
            id==Arena?Enumerable.Range(0,20).Select(Stats.Label).ToArray():[]);
        IO.Save(path,data);
        return data;
    }
    public string Scene(string id) {
        string input=$"map/mapstudio/{id}.msb.dcx",dest=fs.Out(Folder(id)+"scene.json"),meta=fs.Out(Folder(id)+"scene.meta.json");
        var bytes=fs.Read(input);
        var hash=IO.Hash(bytes);
        string? loose=fs.Loose(input);
        var source=new {msb=loose??input,origin=loose!=null&&fs.FromOverlay(loose)?"overlay":"vanilla",sha256=hash};
        var map=MSB_NR.Read(bytes);
        var parts=map.Parts.GetEntries();
        var regions=map.Regions.GetEntries();
        var groups=parts.OfType<MSB_NR.Part.EnemyBase>().Where(x=>x.ModelName!=null).GroupBy(x=>x.ModelName).ToArray();
        var names=Names(id,groups);
        string NpcName(string? key,int row)=>key!=null&&names.appearances.TryGetValue(key,out var look)?look.names[row]:key??"";
        var models=new Dictionary<string,(string file,ModelMeta meta)>();
        var requests=new List<(string name,string file,string input,string? chr,string? tex,ulong? mask)>();
        foreach(var g in groups){
            string name=g.Key;
            string path=$"chr/{name}.chrbnd.dcx";
            if(fs.Exists(path))requests.Add((name,ChrModel(name),path,name,names.appearances[name].tex,names.appearances[name].mask));
        }
        foreach(string name in parts.Where(p=>p.GetType().Name is "Asset" or "DummyAsset" or "MapPiece").Select(p=>p.ModelName).OfType<string>().Distinct()){
            var key=name.ToLowerInvariant();
            string path=key.StartsWith("aeg")?$"asset/aeg/{key[..6]}/{key}.geombnd.dcx":$"map/{id[..3]}/{id}/{id}_{key.TrimStart('m')}.mapbnd.dcx";
            string file=key.StartsWith("aeg")?$"models/{name}.glb":Folder(id)+name+".glb";
            if(fs.Exists(path))requests.Add((name,file,path,null,null,null));
        }
        foreach(var q in requests) {
            if(models.Count%25==0)IO.Progress(models.Count,requests.Count,id);
            models[q.name]=(q.file,geometry.Export(fs.Out(q.file),q.input,q.chr,q.tex,q.mask));
        }
        var signature=fs.Signature(Npc.Sources,"scene-3"+source.msb+hash+string.Join("|",models.Select(k=>k.Key+k.Value.meta.signature)));
        if(File.Exists(dest)&&File.Exists(meta)&&JsonSerializer.Deserialize<MapSummary>(File.ReadAllBytes(meta))?.signature==signature)return dest;
        var vs=parts.Select(p=>Entity(p)?.Variation??-1).Concat(regions.Select(r=>r.Common_VariationID)).Where(v=>v>=0).Distinct().Order()
            .Select(v=>new {id=v,label=v<names.lords.Length?names.lords[v]:$"变体 {v}"}).ToArray();
        var lo=new Vector3(float.MaxValue);var hi=-lo;
        void Include(Vector3 p){lo=Vector3.Min(lo,p);hi=Vector3.Max(hi,p);}
        Dict Part(MSB_NR.Part p) {
            string type=p.GetType().Name;
            var mat=Matrix(p.Position,p.Rotation,p.Scale);
            var ent=Entity(p);uint eid=ent?.EntityID??0;
            var groups=ent?.EntityGroupIDs.Where(i=>i!=0&&i!=uint.MaxValue).ToArray()??[];
            int v=ent?.Variation??-1;
            bool has=type is not ("Player" or "Collision" or "ConnectCollision");
            string? file=null;
            Include(mat.Translation);
            if(has&&p.ModelName!=null&&models.TryGetValue(p.ModelName,out var model)&&model.meta.vertices>0){
                file=model.file;
                if(model.meta.max.Zip(model.meta.min,(a,b)=>a-b).Max()<400)for(int i=0;i<8;i++){
                    float At(int j)=>(i&(1<<j))==0?model.meta.min[j]:model.meta.max[j];
                    Include(Vector3.Transform(new Vector3(At(0),At(1),At(2)),mat));
                }
            }
            int[]? vis=Variant(v);
            bool guest=id==Arena&&p is MSB_NR.Part.EnemyBase&&eid is >=19018000 and <19020000;
            if(guest)vis=[]; // Chain copies remain selectable under All, not initial encounters.
            if(id==Arena&&type=="Asset"&&v<0&&ent?.Unk05==1) {
                int[] links=groups.Where(g=>g is >=19006800 and <19006870).Select(g=>((int)g-19006800)/10).Distinct().ToArray();
                if(links.Length>0)vis=vs.Where(t=>links.Contains(t.id%10)).Select(t=>t.id).ToArray();
            }
            var result=new Dict {["name"]=p.Name,["model"]=p.ModelName,["type"]=type,["matrix"]=M(mat),["modelFile"]=file,
                ["game"]=new {position=V(p.Position),rotation=V(p.Rotation),scale=V(p.Scale)},["entityId"]=eid,["entityGroupIds"]=groups,
                ["variations"]=vis,["raw"]=Raw(p,"Name","ModelName","Position","Rotation","NpcParamId","NpcThinkParamId","CharaInitParamId","TalkID","Scale")};
            if(guest){result["chainGuest"]=true;result["loadedVariations"]=Variant(v);}
            if(p is MSB_NR.Part.EnemyBase enemy){
                result["npcParamId"]=enemy.NpcParamId;result["thinkParamId"]=enemy.NpcThinkParamId;
                result["charaInitId"]=enemy.CharaInitParamId;result["talkId"]=enemy.TalkID;
                result["npcName"]=NpcName(p.ModelName,enemy.NpcParamId);
            }
            return result;
        }
        var output=parts.Select(Part).ToArray();
        if(output.Length==0)lo=hi=Vector3.Zero;
        IO.Save(dest,new {schema="EldenNR.Atlas.Scene.v1",mapId=id,name=MapName(id),source,viewerFromGame=M(C),
            bounds=new {min=V(lo),max=V(hi)},variations=vs,parts=output,regions=regions.Select(Region)});
        IO.Save(meta,new MapSummary(signature,groups.Select(g=>new Entry(g.Key,NpcName(g.Key,g.First().NpcParamId),g.Select(p=>p.NpcParamId).Distinct().Order().ToArray())).ToArray(),models.Values.Select(x=>x.file).ToArray()));
        return dest;
    }
}
