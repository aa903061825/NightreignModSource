using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.RegularExpressions;
using SoulsFormats;

static class IO {
    public static readonly JsonSerializerOptions Json = new() {
        IncludeFields=true, Encoder=System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
        NumberHandling=JsonNumberHandling.AllowNamedFloatingPointLiterals
    };
    public static string Res(string name)=>Path.Combine(AppContext.BaseDirectory,"Res",name);
    public static string Hash(ReadOnlySpan<byte> bytes)=>Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
    public static string Hash(string s)=>Hash(Encoding.UTF8.GetBytes(s));
    public static void Write(string path,byte[] bytes) {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        string tmp=path+"."+Guid.NewGuid()+".tmp";
        File.WriteAllBytes(tmp,bytes);
        File.Move(tmp,path,true);
    }
    public static void Save(string path,object data)=>Write(path,JsonSerializer.SerializeToUtf8Bytes(data,Json));
    public static void Log(object value)=>Console.WriteLine(JsonSerializer.Serialize(value,Json));
    public static void Progress(int done,int total,string what)=>Log(new {@event="progress",done,total,what});
}

sealed class Files {
    public readonly string Overlay,Game,Cache;
    public readonly string? Base;
    public string Out(string relative)=>Path.Combine(Cache,relative.Replace('/','\\'));
    readonly Dictionary<ulong,(string file,Archive.HeaderFile member,string revision)> packed=new();
    readonly Dictionary<string,string> hashes=new(StringComparer.OrdinalIgnoreCase);
    // 散文件的 SHA256 按「路径＋大小＋修改时间」记在缓存里，热启动不用再把几 GB 的 bnd 全读一遍
    sealed record LooseStamp(long length,long ticks,string sha256);
    readonly Dictionary<string,LooseStamp> looseStamps;
    bool stampsDirty;
    string StampFile=>Out(".atlas/loose-stamps.json");
    readonly string[] dictionary;
    public Files(string overlay,string game,string cache,string? baseOverlay=null) {
        (Overlay,Game,Cache,Base)=(overlay,game,cache,baseOverlay);
        Dictionary<string,LooseStamp>? saved=null;
        try { saved=JsonSerializer.Deserialize<Dictionary<string,LooseStamp>>(File.ReadAllBytes(StampFile)); } catch { /* 没有或坏了就重算 */ }
        looseStamps=new(saved??new(),StringComparer.OrdinalIgnoreCase);
        string keys=File.ReadAllText(IO.Res("ArchiveKeys.cs")).Split("Dictionary<string, string> NightreignKeys =")[1].Split("};")[0];
        foreach(Match match in Regex.Matches(keys,"\\[\"(.+?)\"\\]\\s*=\\s*@\"([^\"]+)\"")) {
            string id=match.Groups[1].Value;
            if(id.StartsWith("sd")) continue; // Skip audio archives.
            string head=Path.Combine(game,id+".bhd"), body=Path.ChangeExtension(head,"bdt");
            if(!File.Exists(head))continue;
            var buf=File.ReadAllBytes(head);
            string hash=IO.Hash(buf), local=Out(".atlas/"+id+"-"+hash+".bhd");
            if(File.Exists(local))buf=File.ReadAllBytes(local);
            else {
                IO.Progress(0,1,"BHD "+id);
                if(!buf.AsSpan(0,4).SequenceEqual("BHD5"u8))buf=Archive.DecryptHeader(buf,match.Groups[2].Value);
                IO.Write(local,buf);
            }
            var bdt=new FileInfo(body);
            string revision=IO.Hash($"{Path.GetFullPath(body)}|{hash}|{bdt.Length}|{bdt.LastWriteTimeUtc.Ticks}");
            foreach(var (h,f) in Archive.ReadEldenRingHeader(buf))packed.TryAdd(h,(body,f,revision));
        }
        dictionary=File.ReadLines(IO.Res("EldenRingNightreignDictionary.txt")).Where(l=>l.StartsWith('/')&&(l.EndsWith(".msb.dcx")||l.EndsWith(".anibnd.dcx"))).Select(l=>l[1..].ToLowerInvariant()).ToArray();
    }
    public IEnumerable<string> List(string dir,string pattern) {
        var loose=new[]{Overlay,Base}.Where(o=>o!=null).Select(o=>Path.Combine(o!,dir)).Where(Directory.Exists)
            .SelectMany(root=>Directory.EnumerateFiles(root,pattern)).Select(x=>dir+"/"+Path.GetFileName(x).ToLowerInvariant());
        return loose.Concat(dictionary.Where(p=>p.StartsWith(dir+"/")&&System.IO.Enumeration.FileSystemName.MatchesSimpleExpression(pattern,Path.GetFileName(p))&&Exists(p))).Distinct().Order();
    }
    static ulong Key(string path)=>Archive.HashPath(Archive.Normalize(path));
    public string? Loose(string p)=>File.Exists(Path.Combine(Overlay,p))?Path.Combine(Overlay,p):Base!=null&&File.Exists(Path.Combine(Base,p))?Path.Combine(Base,p):File.Exists(Path.Combine(Game,p))?Path.Combine(Game,p):null;
    public bool FromOverlay(string path)=>path.StartsWith(Overlay,StringComparison.OrdinalIgnoreCase)||Base!=null&&path.StartsWith(Base,StringComparison.OrdinalIgnoreCase);
    public bool Exists(string p)=>Loose(p)!=null||packed.ContainsKey(Key(p));
    public string Stamp(string path) {
        if(hashes.TryGetValue(path,out var h))return h;
        if(Loose(path) is string l) {
            var info=new FileInfo(l);
            string full=info.FullName;
            if(looseStamps.TryGetValue(full,out var known)&&known.length==info.Length&&known.ticks==info.LastWriteTimeUtc.Ticks)
                return hashes[path]=known.sha256;
            string sha;
            using(var stream=File.OpenRead(l))sha=Convert.ToHexString(SHA256.HashData(stream));
            looseStamps[full]=new LooseStamp(info.Length,info.LastWriteTimeUtc.Ticks,sha);
            stampsDirty=true;
            return hashes[path]=sha;
        }
        return hashes[path]=packed.TryGetValue(Key(path),out var a)?a.revision:"-";
    }
    public string Signature(IEnumerable<string> paths,string version)=>IO.Hash(version+"\n"+string.Join("\n",paths.Select(p=>p+"="+Stamp(p))));
    public byte[] Read(string path) {
        if(Loose(path) is string loose)return File.ReadAllBytes(loose);
        if(!packed.TryGetValue(Key(path),out var a))throw new FileNotFoundException(path);
        var f=a.member;
        using var bdt=File.OpenRead(a.file);
        bdt.Position=f.DataOffset;
        byte[] bytes=new byte[f.DataLength];
        bdt.ReadExactly(bytes);
        if(f.Encryption!=null)Archive.DecryptFile(f.Encryption,bytes);
        if(f.UnpaddedDataLength>0)Array.Resize(ref bytes,f.UnpaddedDataLength);
        return bytes;
    }
    public List<BinderFile> Bnd(string p)=>BND4.Read(Read(p)).Files;
    public void SaveStamps() {
        if(!stampsDirty)return;
        // 已经不存在的文件（被清掉的测试包）顺手删掉
        foreach(var k in looseStamps.Keys.Where(k=>!File.Exists(k)).ToList())looseStamps.Remove(k);
        IO.Write(StampFile,JsonSerializer.SerializeToUtf8Bytes(looseStamps));
        stampsDirty=false;
    }
}
