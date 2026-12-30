using System.Text.Json;
using SoulsFormats;

namespace EldenNR.ContentMerge;

public sealed partial class Engine
{
    static BinderFile Member(BND4 b,string name)
    {
        // IDs alone are not unique (the high-res layout even has two 27s).
        var matches=b.Files.Where(x=>Path.GetFileName(x.Name)==name).ToArray();
        Check(matches.Length==1,$"{name}: expected one member, got {matches.Length}");
        return matches[0];
    }
    static void CompareBinder(BND4 expected,BND4 got)
    {
        Check(expected.Version==got.Version && expected.Format==got.Format && expected.Files.Count==got.Files.Count &&
            expected.Unicode==got.Unicode && expected.Extended==got.Extended && expected.BigEndian==got.BigEndian &&
            expected.BitBigEndian==got.BitBigEndian,"Binder header/count mismatch");
        for(int i=0;i<expected.Files.Count;i++)
        {
            var a=expected.Files[i]; var b=got.Files[i];
            Check(a.ID==b.ID && a.Name==b.Name && a.Flags==b.Flags && a.Bytes.AsSpan().SequenceEqual(b.Bytes),
                "Binder readback #"+i+" "+a.Name);
        }
    }
    sealed record Animation(int Id,string File,byte Flags);
    sealed record Addition(int Id,string Name,byte Flags);
    static void AddMember(Work w,BND4 b,Addition spec,string path)
    {
        Check(spec.Flags==2 && spec.Name.Length>0 && Path.GetFileName(spec.Name)==Path.GetFileName(path) &&
            !spec.Name.Split('\\','/').Contains(".."),"Bad binder entry metadata");
        byte[] payload=File.ReadAllBytes(w.Input(path));
        var hit=b.Files.Where(x=>x.ID==spec.Id || IgnoreCase.Equals(x.Name,spec.Name)).ToList();
        // Members have to stay in ID order; appended ones broke that.
        if(hit.Count==0) b.Files.Insert(b.Files.FindLastIndex(x=>x.ID<=spec.Id)+1,new((Binder.FileFlags)spec.Flags,spec.Id,spec.Name,payload));
        else Check(hit.Count==1 && hit[0].ID==spec.Id && hit[0].Name==spec.Name && (byte)hit[0].Flags==spec.Flags &&
            hit[0].Bytes.AsSpan().SequenceEqual(payload),"Occupied Binder ID or member name "+spec.Id);
        w.Add("addedMembers");
    }
    static void BinderChanges(Work w,string[] changes,string input,string? dest)
    {
        w.Codec.RequireOodle();
        var b=BND4.Read(input);
        var todo=changes.ToHashSet(StringComparer.Ordinal);
        if(todo.Remove("animations.json"))
        {
            string prefix=Path.GetDirectoryName(b.Files.First(x=>x.Name.EndsWith(".hkx",StringComparison.Ordinal)).Name)!;
            foreach(var a in Read<Animation[]>(w.Input("animations.json")))
            {
                w.Unit=a.File;
                string path="members/"+Player+"/"+a.File;
                Check(todo.Remove(path),"Missing or duplicate animation");
                if(a.File=="a900.tae")
                {
                    var f=Member(b,a.File);
                    Check(f.ID==a.Id && (byte)f.Flags==a.Flags,"TAE member changed");
                    f.Bytes=MergeTae(w,f.Bytes,File.ReadAllBytes(w.Input(path)));
                }
                else
                {
                    Check(a.File.EndsWith(".hkx",StringComparison.Ordinal),"Expected HKX");
                    AddMember(w,b,new(a.Id,prefix+"\\"+a.File,a.Flags),path);
                }
            }
        }
        foreach(string path in todo.Where(x=>x.EndsWith(".add.json",StringComparison.Ordinal)).ToArray())
        {
            w.Unit=path;
            string file=path[..^9];
            Check(todo.Remove(path) && todo.Remove(file),"Missing new member data");
            AddMember(w,b,Read<Addition>(w.Input(path)),file);
        }
        // Our texts before this pack: X.fmg and X_dlc01.fmg are one list to the game, the second one wins.
        var texts=todo.Any(x=>x.StartsWith("msg/",StringComparison.Ordinal)) ? b.Files.ToDictionary(x=>Path.GetFileName(x.Name),
            x=>FMG.Read(x.Bytes).Entries.Where(e=>!string.IsNullOrEmpty(e.Text)).ToLookup(e=>e.ID,e=>e.Text),StringComparer.Ordinal) : new();
        foreach(string path in todo)
        {
            string name=Path.GetFileName(path); w.Unit=name;
            if(path.StartsWith("msg/",StringComparison.Ordinal))
            {
                string own=name[..^5], twin=own.EndsWith("_dlc01.fmg",StringComparison.Ordinal) ? own[..^10]+".fmg" : own[..^4]+"_dlc01.fmg";
                Messages(w,Member(b,own),path,texts.GetValueOrDefault(twin));
                continue;
            }
            Check(path.StartsWith("members/",StringComparison.Ordinal),"Unexpected input "+path);
            var f=Member(b,name);
            var data=File.ReadAllBytes(w.Input(path));
            var old=w.Guard(path,()=>Sha(f.Bytes));
            if(old!=Sha(f.Bytes) && !data.AsSpan().SequenceEqual(f.Bytes) &&
                !w.Keep(path,name,"Both changed this member",f.Bytes,()=>"the whole file")) continue;
            f.Bytes=data;
            w.Add("replacedMembers");
        }
        if(dest==null) return;
        w.Unit="Binder readback";
        if(b.Compression.Type==DCX.Type.DCX_DFLT) WriteDflt(input,dest,b.Write(new DCX.NoCompressionInfo()));
        else Save(dest,b.Write());
        CompareBinder(b,BND4.Read(dest));
        w.Add("membersVerified",b.Files.Count);
    }
    static void Messages(Work w,BinderFile f,string path,ILookup<int,string>? twin)
    {
        var doc=FMG.Read(f.Bytes);
        var index=doc.Entries.ToLookup(e=>e.ID);
        var seen=new HashSet<int>();
        foreach(var (key,el) in Read<Dictionary<string,JsonElement>>(w.Input(path)))
        {
            int id=int.Parse(key,System.Globalization.CultureInfo.InvariantCulture);
            w.Unit=Path.GetFileName(f.Name)+"/"+id;
            Check(seen.Add(id),"Repeated text ID");
            bool replace=el.ValueKind==JsonValueKind.Object;
            var text=replace?el.GetProperty("text").GetString():el.GetString();
            Check(text!=null && !text.Contains('\0'),"Invalid FMG text");
            var current=index[id].ToList();
            if(replace)
            {
                string? before=el.GetProperty("before").GetString();
                // The author reworded it on purpose, so a later rewording of ours does not switch the pack off.
                if(w.Capture && !(current.Count==1 && current[0].Text==before)) { w.Fail(w.Unit,"The original text is different"); continue; }
                if(current.Count==1) current[0].Text=text;
                else { w.Fail(w.Unit,"Text no longer exists"); continue; }
            }
            // A copy of our text in the other list would hide every later change of ours.
            else if(twin!=null && twin.Contains(id) && (w.Capture || twin[id].First()!=text)) { w.Fail(w.Unit,"The package already has this text in "+(path.Contains("_dlc01.",StringComparison.Ordinal)?"the list without _dlc01":"the _dlc01 list")); continue; }
            else if(current.Count==0) doc.Entries.Add(new(id,text));
            else if(current.Count!=1 || w.Capture || current[0].Text!=text) { w.Fail(w.Unit,"Text ID taken"); continue; }
            w.Add("fmg");
        }
        doc.Entries.Sort((a,b)=>a.ID.CompareTo(b.ID));
        var expected=doc.Entries.Select(e=>(e.ID,e.Text)).ToArray();
        f.Bytes=doc.Write();
        Check(expected.SequenceEqual(FMG.Read(f.Bytes).Entries.Select(e=>(e.ID,e.Text))),"FMG readback");
    }

    // Hash each action as a one-animation TAE, keeping event groups, raw payloads, timings and mini headers.
    static Dictionary<long,string> Actions(TAE t)
    {
        var all=t.Animations;
        var result=new Dictionary<long,string>();
        try
        {
            foreach(var a in all)
            {
                t.Animations=[a];
                Check(result.TryAdd(a.ID,Sha(t.Write())),"Duplicate TAE action "+a.ID);
            }
        }
        finally { t.Animations=all; }
        return result;
    }
    static string TaeHeader(TAE t) => Sha(JsonSerializer.SerializeToUtf8Bytes(new {
        t.ID,t.Format,t.BigEndian,t.SkeletonName,t.SibName,t.EventBank,t.Flags,t.AnimCount2Value
    }));
    static byte[] MergeTae(Work w,byte[] current,byte[] wanted)
    {
        var live=TAE.Read(current); var author=TAE.Read(wanted);
        var original=w.Guard("a900.tae/header",()=>TaeHeader(live));
        Check(original==TaeHeader(live) && original==TaeHeader(author),"TAE header changed");
        var before=JsonSerializer.Deserialize<Dictionary<long,string>>(
            w.Guard("a900.tae/actions",()=>JsonSerializer.Serialize(Actions(live))))!;
        var now=Actions(live); var after=Actions(author);
        Check(before.Keys.All(after.ContainsKey),"TAE deletion not supported");
        var byId=live.Animations.ToDictionary(x=>x.ID);
        foreach(var a in author.Animations)
        {
            w.Unit="a900.tae/"+a.ID;
            var old=before.GetValueOrDefault(a.ID);
            if(after[a.ID]==old) continue;
            string? cur=now.GetValueOrDefault(a.ID);
            if(cur!=old && cur!=after[a.ID])
            {
                if(old==null || cur==null) { w.Fail(w.Unit,old==null?"TAE action ID taken":"TAE action no longer exists"); continue; }
                if(!w.Keep(w.Unit,w.Unit,"Both changed TAE action",Utf8.GetBytes(cur),()=>"the whole action")) continue;
            }
            byId[a.ID]=a; now[a.ID]=after[a.ID];
            w.Add(old==null?"taeAdded":"taeReplaced");
        }
        bool same=before.Count==live.Animations.Count && before.All(p=>now.ContainsKey(p.Key)) &&
            after.Count==now.Count && after.All(x=>now[x.Key]==x.Value);
        if(same) return wanted;
        live.Animations=byId.Values.OrderBy(a=>a.ID).ToList();
        var result=live.Write();
        var check=Actions(TAE.Read(result));
        Check(now.Count==check.Count && now.All(p=>check[p.Key]==p.Value),"TAE readback");
        return result;
    }
}
