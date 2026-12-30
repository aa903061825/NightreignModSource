using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.RegularExpressions;
using SoulsFormats;
using Native = System.Runtime.InteropServices.NativeLibrary;

namespace EldenNR.ContentMerge;

public sealed record Problem(string File, string Unit, string Reason)
{
    // Set when the author may keep their side: the place, the hash of the package's side, and that side in words.
    [JsonIgnore] public string? Place { get; init; }
    [JsonIgnore] public string Seen { get; init; } = "";
    [JsonIgnore] public string Now { get; init; } = "";
}
public sealed record Result(string Id, string Version, string Source, string? CacheKey, bool CacheHit,
    string? Output, Dictionary<string,string> Files, Dictionary<string,int> Counts, Problem[] Problems)
{
    public bool Applied => Output != null && Problems.Length == 0;
    public long FingerprintBytesRead { get; init; }
    public int FingerprintsReused { get; init; }
}
internal sealed record Manifest(int Api, string Id, string Version, SortedDictionary<string,string> Files);

public sealed partial class Engine
{
    public const string EngineVersion = "1.0.4";
    public const string Marker = "eldennr-pack.json";
    const string Before = "before.json", Kept = "keep.json", Hks = "action/script/c0000.hks", Player = "chr/c0000.anibnd.dcx",
        Common = "event/common.emevd.dcx", Reg = "regulation.bin";
    static readonly JsonSerializerOptions Json = new(JsonSerializerDefaults.General)
    {
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        UnmappedMemberHandling = JsonUnmappedMemberHandling.Disallow,
        MaxDepth = 32
    };
    static readonly StringComparer IgnoreCase = StringComparer.OrdinalIgnoreCase;
    static readonly UTF8Encoding Utf8 = new(false, true);
    static readonly object LoaderLock = new();
    static string? loadedOodle;
    readonly string gameDirectory;
    public Engine(string gameDirectory) => this.gameDirectory = Path.GetFullPath(gameDirectory);

    // Resolve native codecs only from launcher dependencies and the selected game, never the input pack.
    void RequireOodle()
    {
        lock (LoaderLock)
        {
            var path = Path.Combine(gameDirectory, "oo2core_9_win64.dll");
            if (loadedOodle != null) { Check(IgnoreCase.Equals(loadedOodle,path),"Game directory changed"); return; }
            var handle = Native.Load(path);
            Native.SetDllImportResolver(typeof(BND4).Assembly, (n,_,_) =>
                n is "oo2core_9_win64" or "oo2core_9_win64.dll" ? handle : IntPtr.Zero);
            Oodle.Oodle9Ptr = handle;
            loadedOodle = path;
        }
    }
    static Engine() => Encoding.RegisterProvider(CodePagesEncodingProvider.Instance);
    static void Check(bool ok,string why) { if (!ok) throw new InvalidDataException(why); }
    static string Sha(ReadOnlySpan<byte> bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
    public static string Hash(string path)
    {
        using var f = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read,1,FileOptions.SequentialScan);
        return Hash(f);
    }
    static string Hash(FileStream f)
    {
        using var hash=IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        byte[] buffer=System.Buffers.ArrayPool<byte>.Shared.Rent(1<<20);
        try
        {
            int n;
            while((n=f.Read(buffer))>0) hash.AppendData(buffer,0,n);
            return Convert.ToHexString(hash.GetHashAndReset()).ToLowerInvariant();
        }
        finally { System.Buffers.ArrayPool<byte>.Shared.Return(buffer); }
    }
    static void Unique(JsonElement el)
    {
        if(el.ValueKind == JsonValueKind.Object)
        {
            var keys = new HashSet<string>(StringComparer.Ordinal);
            foreach(var p in el.EnumerateObject()) { Check(keys.Add(p.Name),"Duplicate JSON key " + p.Name); Unique(p.Value); }
        }
        else if(el.ValueKind == JsonValueKind.Array) foreach(var item in el.EnumerateArray()) Unique(item);
    }
    static T Read<T>(string path)
    {
        Check(new FileInfo(path).Length <= 64L<<20,"JSON too large");
        using var doc = JsonDocument.Parse(File.ReadAllText(path,Utf8),new JsonDocumentOptions {MaxDepth=32});
        Unique(doc.RootElement);
        return doc.RootElement.Deserialize<T>(Json) ?? throw new InvalidDataException("Empty JSON");
    }
    static void Save(string dest,byte[] data)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(dest)!);
        using var f = new FileStream(dest,FileMode.CreateNew,FileAccess.Write,FileShare.None);
        f.Write(data); f.Flush(true);
    }
    static void Plain(string p)
    {
        if ((File.GetAttributes(p) & FileAttributes.ReparsePoint)!=0) throw new IOException("Link rejected: "+p);
    }
    static string Safe(string root,string rel)
    {
        Check(!string.IsNullOrEmpty(rel) && rel.Length<=360 && !rel.Contains('\\') && !Path.IsPathRooted(rel),"Unsafe path: "+rel);
        var path=Path.GetFullPath(root);
        Plain(path);
        foreach(var s in rel.Split('/'))
        {
            Check(s.Length is >0 and <=160 && !s.EndsWith('.') && !s.EndsWith(' ') &&
                !s.Any(c=>c<32 || "<>:\"|?*".Contains(c)) &&
                !Regex.IsMatch(s,@"^(CON|PRN|AUX|NUL|COM[0-9¹²³]|LPT[0-9¹²³])(\.|$)",RegexOptions.IgnoreCase|RegexOptions.CultureInvariant),
                "Unsafe path: "+rel);
            path=Path.Combine(path,s);
            if(File.Exists(path) || Directory.Exists(path)) Plain(path);
        }
        return path;
    }
    static IEnumerable<string> ListFiles(string root)
    {
        Plain(root);
        var stack=new Stack<string>(); stack.Push(root);
        while(stack.TryPop(out var dir))
        foreach(var node in new DirectoryInfo(dir).EnumerateFileSystemInfos())
        {
            Plain(node.FullName);
            if(node is DirectoryInfo) stack.Push(node.FullName);
            else yield return Path.GetRelativePath(root,node.FullName).Replace('\\','/');
        }
    }
    static string Target(string name)
    {
        var p=name.Split('/');
        if(name is "params.json" || (p.Length==2 && p[0]=="params" && name.EndsWith(".csv",StringComparison.Ordinal))) return Reg;
        if(name=="events.json") return Common;
        if(name=="c0000.hks.patch") return Hks;
        if(name=="animations.json") return Player;
        if(p.Length==3 && p[0]=="msg" && p[1] is "item" or "menu" && p[2].EndsWith(".fmg.json",StringComparison.Ordinal))
            return $"msg/zhocn/{p[1]}_dlc01.msgbnd.dcx";
        if(p.Length==3 && p[0]=="icons" && p[1] is "h" or "l" && p[2].EndsWith(".blocks",StringComparison.Ordinal))
            return $"menu/01_common_{p[1]}.tpf.dcx";
        if(p.Length>=3 && p[0] is "members" or "new" &&
            p[1] is "action" or "asset" or "chr" or "event" or "map" or "material" or "menu" or "msg" or "parts" or "script" or "sfx" or "sound")
        {
            string rel=p[0]=="new" ? name[4..] : string.Join('/',p[1..^1]);
            if(rel.EndsWith(".dcx",StringComparison.Ordinal) && (p[0]=="new" || rel.EndsWith("bnd.dcx",StringComparison.Ordinal))) return rel;
        }
        throw new InvalidDataException("Unsupported change: "+name);
    }
    sealed class Work(Engine engine, string source, bool capture, SortedDictionary<string,string> before, CancellationToken token,
        SortedDictionary<string,string>? keep=null, int limit=200)
    {
        public readonly Engine Codec=engine;
        public readonly bool Capture=capture;
        public readonly CancellationToken Token=token;
        public readonly Dictionary<string,int> Stats = new();
        public readonly HashSet<string> Used=new(StringComparer.Ordinal);
        public string FileName=Marker, Unit="";
        public readonly List<Problem> Problems=new();
        // A clash. Merging goes on so the author sees every clash at once; the pack still stays off.
        public void Fail(string unit,string reason) { if(Problems.Count<limit) Problems.Add(new(FileName,unit,reason)); }
        // Both sides changed this place. True when the author has seen exactly this value of ours and kept theirs (Update); otherwise a clash.
        public bool Keep(string place,string unit,string reason,ReadOnlySpan<byte> ours,Func<string> now)
        {
            place=FileName+"|"+place;
            string seen=Sha(ours);
            if(keep!=null && keep.GetValueOrDefault(place)==seen) { Add("kept"); return true; }
            if(Problems.Count<limit) Problems.Add(new(FileName,unit,reason) { Place=place,Seen=seen,Now=now() });
            return false;
        }
        public string Input(string name) => Safe(source,name);
        public string Guard(string key,Func<string> current)
        {
            Check(Used.Add(key),"Repeated guard: "+key);
            if(Capture) before.Add(key,current());
            return before.TryGetValue(key,out var value) && value!=null ? value :
                throw new InvalidDataException("Missing original: "+key);
        }
        public void Complete() => Check(Used.Count==before.Count,"Unconsumed original in before.json");
        public void Add(string k,int n=1) => Stats[k]=Stats.GetValueOrDefault(k)+n;
        public void Run(string file,string[] changes,string input,string? dest)
        {
            Token.ThrowIfCancellationRequested();
            FileName=file; Unit="";
            if(changes.Any(x=>x.StartsWith("new/",StringComparison.Ordinal)))
            {
                Check(changes.Length==1,"Mixed new and edit");
                string data=Input(changes[0]); string sha=Hash(data);
                Check(!Directory.Exists(input) && (!File.Exists(input) || sha==Hash(input)),"New file already exists with different content");
                if(dest!=null)
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(dest)!);
                    using(var a=System.IO.File.OpenRead(data))
                    using(var b=new FileStream(dest,FileMode.CreateNew,FileAccess.Write,FileShare.None)) { a.CopyTo(b); b.Flush(true); }
                    Check(Hash(dest)==sha,"New file readback");
                }
                Add("newFiles"); return;
            }
            Check(File.Exists(input),"Missing base file");
            if(file==Reg) { Parameters(this,changes,input,dest); return; }
            if(file==Hks) { Script(this,input,dest); return; }
            if(file==Common) { Check(changes is ["events.json"],"Invalid events input"); Events(this,input,dest); return; }
            if(file.EndsWith(".tpf.dcx",StringComparison.Ordinal)) { Textures(this,changes,input,dest); return; }
            BinderChanges(this,changes,input,dest);
        }
    }
    static void Identity(Manifest m)
    {
        Check(m.Api==1,"Unsupported pack API "+m.Api);
        Check(Regex.IsMatch(m.Id,@"\A[A-Za-z0-9][A-Za-z0-9_.-]{0,95}\z") &&
            !string.IsNullOrWhiteSpace(m.Version) && m.Version.Length<=96 && !m.Version.Any(char.IsControl),"Invalid pack identity");
    }
    static Dictionary<string,string[]> Plan(IEnumerable<string> files)
    {
        var groups=files.Where(p=>p!=Before && p!=Kept).GroupBy(Target,StringComparer.Ordinal).OrderBy(g=>g.Key switch
            { Hks=>0, Common=>1, Player=>3, Reg=>4, _ when g.Key.EndsWith(".tpf.dcx",StringComparison.Ordinal)=>5, _=>2 });
        var plan=groups.ToDictionary(g=>g.Key,g=>g.Order(StringComparer.Ordinal).ToArray(),IgnoreCase);
        Check(plan.Count is >0 and <=4096,"Empty or oversized change set");
        foreach(var f in plan.Keys)
        {
            var parent=Path.GetDirectoryName(f);
            while(!string.IsNullOrEmpty(parent))
            {
                Check(!plan.ContainsKey(parent.Replace('\\','/')),"File/directory collision: "+f);
                parent=Path.GetDirectoryName(parent);
            }
        }
        return plan;
    }

    // Author operation only: capture originals once, on the exact authoring baseline.
    public void Pack(string baseline,string content,string output,string id,string version,CancellationToken token=default)
    {
        output=Path.GetFullPath(output);
        Check(!Directory.Exists(output) && !File.Exists(output),"Choose a new output directory");
        var names=ListFiles(content).Order(StringComparer.Ordinal).ToArray();
        Check(!names.Contains(Before,IgnoreCase) && !names.Contains(Kept,IgnoreCase) && names.Distinct(IgnoreCase).Count()==names.Length,"Duplicate or reserved input");
        var manifest=new Manifest(1,id,version,new(StringComparer.Ordinal));
        Identity(manifest);
        var plan=Plan(names);
        string stage=output+".building-"+Guid.NewGuid().ToString("N");
        var changes=Directory.CreateDirectory(Path.Combine(stage,"changes")).FullName;
        var guards=new SortedDictionary<string,string>(StringComparer.Ordinal);
        var w=new Work(this,changes,true,guards,token);
        try
        {
            foreach(var name in names)
            {
                string input=Safe(content,name),dest=Safe(changes,name);
                Directory.CreateDirectory(Path.GetDirectoryName(dest)!);
                File.Copy(input,dest);
                manifest.Files.Add(name,Hash(dest));
            }
            foreach(var (rel,items) in plan) w.Run(rel,items,Safe(baseline,rel),null);
            if(w.Problems.Count>0)
            {
                var all=string.Join('\n',w.Problems.Select(x=>$"{x.File}  {x.Unit}: {x.Reason}"));
                w.FileName="Nothing was packed"; w.Unit="";
                throw new InvalidDataException("\n"+all);
            }
            string originals=Path.Combine(changes,Before);
            Save(originals,JsonSerializer.SerializeToUtf8Bytes(guards,Json));
            manifest.Files.Add(Before,Hash(originals));
            Save(Path.Combine(stage,Marker),JsonSerializer.SerializeToUtf8Bytes(manifest,Json));
            Directory.Move(stage,output);
        }
        catch(Exception e) when(e is not OperationCanceledException)
        { throw new InvalidDataException($"{w.FileName} {w.Unit}: {e.Message}",e); }
        finally { if(Directory.Exists(stage)) RemoveStage(stage); }
    }

    // Author operation only: the package changed places this pack changes too. Writes a copy of the pack that keeps the author's side of
    // each, as long as the package's side stays what it is now. The originals stay, so everything else is still merged as before.
    // Left = what an answer can't settle (a taken ID, a missing row, an invalid script). Then nothing is written.
    public (Problem[] Kept,Problem[] Left) Update(string baseline,string pack,string output,string version,CancellationToken token=default)
    {
        output=Path.GetFullPath(output); pack=Path.GetFullPath(pack);
        Check(!Directory.Exists(output) && !File.Exists(output),"Choose a new output directory");
        string cache=output+".cache-"+Guid.NewGuid().ToString("N"),stage=output+".building-"+Guid.NewGuid().ToString("N");
        try
        {
            var first=Apply(baseline,pack,cache,null,token,null,int.MaxValue);
            var left=first.Problems.Where(p=>p.Place==null).ToArray();
            if(left.Length>0 || first.Applied) return ([],left);
            var old=Read<Manifest>(Safe(pack,Marker));
            var m=new Manifest(1,old.Id,version,new(old.Files,StringComparer.Ordinal)); Identity(m);
            var keep=m.Files.ContainsKey(Kept) ? Read<SortedDictionary<string,string>>(Safe(pack,"changes/"+Kept)) : new();
            foreach(var p in first.Problems) keep[p.Place!]=p.Seen;
            string changes=Path.Combine(stage,"changes");
            foreach(var name in old.Files.Keys.Where(n=>n!=Kept))
            {
                string to=Path.Combine(changes,name); Directory.CreateDirectory(Path.GetDirectoryName(to)!);
                File.Copy(Safe(pack,"changes/"+name),to);
            }
            Save(Path.Combine(changes,Kept),JsonSerializer.SerializeToUtf8Bytes(keep,Json));
            m.Files[Kept]=Hash(Path.Combine(changes,Kept));
            Save(Path.Combine(stage,Marker),JsonSerializer.SerializeToUtf8Bytes(m,Json));
            var again=Apply(baseline,stage,cache,null,token,null,int.MaxValue);
            if(!again.Applied) return ([],again.Problems);
            Directory.Move(stage,output);
            return (first.Problems,[]);
        }
        finally { foreach(var dir in new[]{cache,stage}) if(Directory.Exists(dir)) RemoveStage(dir); }
    }
}
