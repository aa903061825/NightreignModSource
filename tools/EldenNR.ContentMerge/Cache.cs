using System.Text.Json;
using System.Security.Cryptography;
using System.Text.RegularExpressions;

namespace EldenNR.ContentMerge;

public sealed partial class Engine
{
    sealed record Receipt(string Key,Dictionary<string,string> Files, Dictionary<string,int> Counts);
    static void RemoveStage(string stage)
    {
        // Only called for private directories created by this engine, while holding the key lock.
        Plain(stage);
        foreach(var f in new DirectoryInfo(stage).EnumerateFileSystemInfos())
        {
            Plain(f.FullName);
            if(f is DirectoryInfo) RemoveStage(f.FullName);
            else File.Delete(f.FullName);
        }
        Directory.Delete(stage);
    }
    static Receipt? Verified(string dir,string key,Dictionary<string,string[]> plan,Fingerprints hashes)
    {
        if(!Directory.Exists(dir)) return null;
        try
        {
            var receipt=Read<Receipt>(Safe(dir,"ready.json"));
            if(receipt.Key!=key || receipt.Files==null || receipt.Counts==null || receipt.Files.Count!=plan.Count) return null;
            foreach(var name in plan.Keys)
                if(!receipt.Files.TryGetValue(name,out var expected) || hashes.Digest(Safe(dir,"overlay/"+name))!=expected) return null;
            return receipt;
        }
        catch(Exception e) when(e is IOException or JsonException or InvalidDataException) { return null; } // discard and rebuild
    }
    static string CheckPack(string source, Manifest m, Fingerprints hashes,CancellationToken token)
    {
        var changes=Safe(source,"changes");
        Check(m.Files.Count is >1 and <=10000 && m.Files.ContainsKey(Before),"Missing guards or invalid file count");
        var files=ListFiles(changes).ToHashSet(StringComparer.Ordinal);
        Check(files.Count==m.Files.Count && files.SetEquals(m.Files.Keys),"Missing or undeclared changes");
        foreach(var (name,sha) in m.Files)
        {
            token.ThrowIfCancellationRequested();
            Check(hashes.Digest(Safe(changes,name))==sha,"Pack hash mismatch: "+name);
        }
        return Sha(JsonSerializer.SerializeToUtf8Bytes(m,Json));
    }
    static string Fingerprint(string pack, SortedDictionary<string,string> paths,Fingerprints hashes,CancellationToken token)
    {
        using var h=IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        h.AppendData(Utf8.GetBytes(EngineVersion+"\0"+pack));
        foreach(var (rel,path) in paths)
        {
            token.ThrowIfCancellationRequested();
            Check(!Directory.Exists(path),"Target is a directory: "+rel);
            h.AppendData(Utf8.GetBytes("\0"+rel+"\0"+(File.Exists(path)?hashes.Digest(path):"absent")));
        }
        return Convert.ToHexString(h.GetHashAndReset()).ToLowerInvariant();
    }
    public Result Apply(string baseline,string pack,string cache,IReadOnlyDictionary<string,string>? prior=null,
        CancellationToken token=default,Action? merging=null,int limit=200)
    {
        string id=Path.GetFileName(pack),version="",file=Marker;
        string? key=null;
        Work? w=null;
        try
        {
            pack=Path.GetFullPath(pack);
            var m=Read<Manifest>(Safe(pack,Marker)); Identity(m); id=m.Id; version=m.Version;
            var bucket=Directory.CreateDirectory(Path.Combine(Path.GetFullPath(cache),"pack-merge-v1")).FullName;
            Plain(bucket);
            using var hashes=new Fingerprints(bucket,m.Id);
            var packHash=CheckPack(pack,m,hashes,token);
            var plan=Plan(m.Files.Keys);
            var paths=new SortedDictionary<string,string>(StringComparer.Ordinal);
            foreach(var rel in plan.Keys)
            {
                file=rel;
                var path=prior!=null && prior.TryGetValue(rel,out var overridePath) ? overridePath : Safe(baseline,rel);
                var dir=Path.GetDirectoryName(path);
                while(!string.IsNullOrEmpty(dir) && !Directory.Exists(dir))
                { Check(!File.Exists(dir),"Parent is a file"); dir=Path.GetDirectoryName(dir); }
                paths.Add(rel,path);
            }
            file=Marker;
            key=Fingerprint(packHash,paths,hashes,token);
            string final=Safe(bucket,key), stage=Safe(bucket,key+".building");
            using var lease=new FileStream(Safe(bucket,key+".lock"),FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None);
            Result Success(Receipt r,bool hit)
            {
                hashes.Commit();
                return new Result(id,version,pack,key,hit,Path.Combine(final,"overlay"),r.Files,r.Counts,[])
                    { FingerprintBytesRead=hashes.Bytes, FingerprintsReused=hashes.Hits };
            }
            if(Directory.Exists(stage)) RemoveStage(stage);
            if(Verified(final,key,plan,hashes) is {} existing) return Success(existing,true);
            if(Directory.Exists(final)) RemoveStage(final);
            merging?.Invoke();
            var changes=Safe(pack,"changes");
            w=new(this,changes,false,Read<SortedDictionary<string,string>>(Safe(changes,Before)),token,
                m.Files.ContainsKey(Kept)?Read<SortedDictionary<string,string>>(Safe(changes,Kept)):null,limit);
            var overlay=Directory.CreateDirectory(Path.Combine(stage,"overlay")).FullName;
            try
            {
                var receipt=new Receipt(key,new(IgnoreCase),w.Stats);
                foreach(var (rel,items) in plan)
                {
                    string dest=Safe(overlay,rel);
                    int known=w.Problems.Count;
                    try { w.Run(rel,items,paths[rel],dest); }
                    catch(Exception e) when(e is InvalidDataException or FormatException) { w.Fail(w.Unit,e.Message); }
                    if(w.Problems.Count==known) receipt.Files.Add(rel,hashes.Digest(dest));
                }
                if(w.Problems.Count>0) return new(id,version,pack,key,false,null,new(),new(),[.. w.Problems]);
                w.Complete();
                token.ThrowIfCancellationRequested();
                Check(Fingerprint(packHash,paths,hashes,token)==key && CheckPack(pack,Read<Manifest>(Safe(pack,Marker)),hashes,token)==packHash,
                    "Input changed during merge");
                Save(Path.Combine(stage,"ready.json"),JsonSerializer.SerializeToUtf8Bytes(receipt,Json));
                Directory.Move(stage,final);
                return Success(receipt,false);
            }
            finally { if(Directory.Exists(stage)) RemoveStage(stage); }
        }
        catch(Exception e) when(e is not (OperationCanceledException or OutOfMemoryException))
        {
            return new(id,version,pack,key,false,null,new(),new(),[new(w?.FileName??file,w?.Unit??"",e.Message)]);
        }
    }

    // A failed pack contributes no paths. Later packs see the last successful value of every file.
    public Result[] ApplyOrdered(string baseline,IEnumerable<string> packs,string cache,
        Dictionary<string,string> desired,CancellationToken token=default,Action? merging=null)
    {
        var results=new List<Result>();
        foreach(var pack in packs)
        {
            token.ThrowIfCancellationRequested();
            var r=Apply(baseline,pack,cache,desired,token,merging);
            results.Add(r);
            if(r.Applied) foreach(var rel in r.Files.Keys) desired[rel]=Path.Combine(r.Output!,rel);
        }
        Prune(cache,results.Select(r=>r.CacheKey).OfType<string>().ToHashSet());
        return results.ToArray();
    }
    // Each update of the base makes a new ~300 MB entry. Keep what is in use plus the latest other one.
    static void Prune(string cache,HashSet<string> used)
    {
        try
        {
            var bucket=new DirectoryInfo(Path.Combine(Path.GetFullPath(cache),"pack-merge-v1"));
            if(!bucket.Exists) return;
            foreach(var old in bucket.EnumerateDirectories().Where(d=>Regex.IsMatch(d.Name,@"\A[0-9a-f]{64}\z") && !used.Contains(d.Name))
                .OrderByDescending(d=>d.CreationTimeUtc).Skip(1).ToArray())
            {
                string gate=Path.Combine(bucket.FullName,old.Name+".lock");
                using(new FileStream(gate,FileMode.OpenOrCreate,FileAccess.ReadWrite,FileShare.None)) RemoveStage(old.FullName);
                File.Delete(gate);
            }
        }
        catch(Exception e) when(e is IOException or UnauthorizedAccessException) { } // in use elsewhere; next launch retries
    }
}
