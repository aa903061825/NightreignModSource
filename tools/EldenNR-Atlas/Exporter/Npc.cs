using System.Text.Json;
using SoulsFormats;

sealed class Npc {
    public static readonly string[] Sources=["regulation.bin","msg/zhocn/item.msgbnd.dcx","msg/zhocn/item_dlc01.msgbnd.dcx"];
    readonly Dictionary<int,PARAM.Row> rows;
    readonly Dictionary<int,string> names=[];
    readonly Dictionary<string,string> aliases=[];
    // Model -> zhoCN NpcName FMG ID. Several lords share rig numbers with other characters.
    static readonly Dictionary<string,int> LordNames=new() {
        ["c7500"]=907500000,["c7510"]=907510000,["c7511"]=907510000,
        ["c7520"]=907520000,["c7521"]=907520002,["c7530"]=907530000,
        ["c7540"]=907540000,["c7541"]=907540000,["c7560"]=907550000,
        ["c7561"]=907550000,["c7570"]=907550002,["c7600"]=907610000,
        ["c4900"]=907620000,["c4901"]=907620000
    };
    static readonly string[] Hosts=["c7500","c7510","c7520","c7540","c7560","c7600","c4900"];
    public Npc(Files fs) {
        var reg=SFUtil.DecryptNightreignRegulation(fs.Read(Sources[0]));
        var param=PARAM.Read(reg.Files.Single(f=>Path.GetFileName(f.Name)=="NpcParam.param").Bytes);
        param.ApplyParamdef(PARAMDEF.XmlDeserialize(IO.Res("NpcParam.xml")));
        rows=param.Rows.DistinctBy(r=>r.ID).ToDictionary(r=>r.ID);
        foreach(var path in Sources.Skip(1).Where(fs.Exists))
            foreach(var f in fs.Bnd(path).Where(f=>Path.GetFileName(f.Name).StartsWith("NpcName",StringComparison.OrdinalIgnoreCase)))
                foreach(var t in FMG.Read(f.Bytes).Entries)if(!string.IsNullOrWhiteSpace(t.Text))names[t.ID]=t.Text;
        using var doc=JsonDocument.Parse(File.ReadAllBytes(IO.Res("Characters.json")));
        foreach(var el in doc.RootElement.EnumerateArray())aliases[el.GetProperty("ID").GetString()!]=el.GetProperty("Name").GetString()??"";
    }
    public string Label(int v)=>v>=0&&v%10<Hosts.Length?(v>=10?"深夜 · ":"")+Name(Hosts[v%10]):$"变体 {v}";
    public string Name(string id,int row=-1) {
        var r=rows.GetValueOrDefault(row);
        if(r!=null&&Convert.ToInt32(r["nameId"].Value) is int n&&n>0&&names.TryGetValue(n,out string? own))return own;
        if(LordNames.TryGetValue(id,out int fmg)&&names.TryGetValue(fmg,out var name))return name;
        return id switch {
            "c0100"=>"事件占位","c1000"=>"入侵者占位","c2150"=>"雷球","c3610"=>"神谕众使者",
            "c4181"=>"玛利斯的水母","c5110"=>"玛利斯的触须",
            _=>!string.IsNullOrWhiteSpace(r?.Name)?r.Name:aliases.GetValueOrDefault(id,id)
        };
    }
    public int[] Ids(string id,IEnumerable<int> actual) {
        int n=int.Parse(id[1..]);
        return actual.Concat(rows.Keys.Where(k=>k/10000==n)).Where(rows.ContainsKey).Distinct().Order().ToArray();
    }
    public string? Reference(IEnumerable<int> ids,string field) {
        foreach(int i in ids)if(rows.TryGetValue(i,out var r)&&Convert.ToInt32(r[field].Value) is int value&&value>=0)return $"c{value:D4}";
        return null;
    }
    public ulong? Display(IEnumerable<int> ids) {
        foreach(int id in ids.Order())if(rows.TryGetValue(id,out var r)) {
            ulong value=0;
            for(int i=0;i<32;i++)if(Convert.ToInt32(r["modelDispMask"+i]?.Value)>0)value|=1UL<<i;
            return value;
        }
        return null;
    }
    public object Row(string chr,int id) {
        var r=rows[id];
        object F(string name)=>r[name].Value;
        var raw=r.Cells.GroupBy(c=>c.Def.InternalName).ToDictionary(g=>g.Key,g=>g.First().Value);
        return new {id,name=Name(chr,id),hp=F("hp"),poise=F("superArmorDurability"),
            cut=new {physical=F("neutralDamageCutRate"),slash=F("slashDamageCutRate"),strike=F("blowDamageCutRate"),thrust=F("thrustDamageCutRate"),
                magic=F("magicDamageCutRate"),fire=F("fireDamageCutRate"),lightning=F("thunderDamageCutRate"),holy=F("darkDamageCutRate")},
            resist=new {poison=F("resist_poison"),rot=F("resist_desease"),bleed=F("resist_blood"),frost=F("resist_freeze"),
                sleep=F("resist_sleep"),madness=F("resist_madness"),deathblight=F("resist_curse")},raw,rowName=r.Name};
    }
}
