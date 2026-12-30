using System.Diagnostics;
using System.Text;
using System.Text.Json;
using EldenNR.ContentMerge;

Console.InputEncoding=Console.OutputEncoding=new UTF8Encoding(false);
var watch=Stopwatch.StartNew();
var web=new JsonSerializerOptions(JsonSerializerDefaults.Web);
var pretty=new JsonSerializerOptions(web){WriteIndented=true};
try
{
    // One request line in; "merging" when there is work to do; one answer line out.
    if(args is ["--launch"])
    {
        var request=JsonSerializer.Deserialize<Request>(Console.In.ReadLine()??"",web)??throw new InvalidDataException("No request");
        new Thread(()=>{ while(Console.In.ReadLine()!=null) { } Environment.Exit(3); }){IsBackground=true}.Start(); // the caller is gone
        var desired=new Dictionary<string,string>(request.Desired,StringComparer.OrdinalIgnoreCase);
        var results=new Engine(request.Game).ApplyOrdered(request.Root,request.Packs,request.Cache,desired,default,()=>Console.WriteLine("merging"));
        Console.WriteLine(JsonSerializer.Serialize(new {results,desired},web));
        return 0;
    }
    if(args is ["pack",var game,var root,var content,var output,var id,var version])
    {
        new Engine(game).Pack(root,content,output,id,version);
        Console.WriteLine(JsonSerializer.Serialize(new {id,version,output,elapsedMs=watch.ElapsedMilliseconds},pretty));
        return 0;
    }
    // The package moved on and this pack is off: keep the author's side of every clash.
    if(args is ["update",var gameNow,var package,var pack,var newPack,var newVersion])
    {
        var (kept,left)=new Engine(gameNow).Update(package,pack,newPack,newVersion);
        object Show(Problem p)=>new {p.File,p.Unit,p.Reason,p.Now};
        Console.WriteLine(JsonSerializer.Serialize(new {written=kept.Length>0?newPack:null,kept=kept.Select(Show),left=left.Select(Show),elapsedMs=watch.ElapsedMilliseconds},
            new JsonSerializerOptions(pretty){Encoder=System.Text.Encodings.Web.JavaScriptEncoder.UnsafeRelaxedJsonEscaping}));
        return left.Length>0?2:0;
    }
    if(args is ["event-hash",var gameDir,var baseDir,var eventId])
    {
        Console.WriteLine(new Engine(gameDir).OriginalEventHash(baseDir,long.Parse(eventId)));
        return 0;
    }
    if(args.Length>=5 && args[0]=="merge")
    {
        var desired=new Dictionary<string,string>(StringComparer.OrdinalIgnoreCase);
        var results=new Engine(args[1]).ApplyOrdered(args[2],args.Skip(4),args[3],desired);
        Console.WriteLine(JsonSerializer.Serialize(new {engine=Engine.EngineVersion,results,desired,elapsedMs=watch.ElapsedMilliseconds},pretty));
        return results.All(r=>r.Applied)?0:2;
    }
    Console.Error.WriteLine("EldenNRContentMerge pack GAME_DIR AUTHOR_BASE CONTENT NEW_PACK ID VERSION\nEldenNRContentMerge merge GAME_DIR BASE CACHE PACK [PACK ...]\nEldenNRContentMerge update GAME_DIR PACKAGE PACK NEW_PACK VERSION\nEldenNRContentMerge event-hash GAME_DIR BASE EVENT_ID");
    return 64;
}
catch(Exception e) { Console.Error.WriteLine(e); return 1; }

sealed record Request(string Game,string Root,string Cache,string[] Packs,Dictionary<string,string> Desired);
