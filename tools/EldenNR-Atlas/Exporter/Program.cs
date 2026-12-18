using System.Runtime.InteropServices;
using System.Text.Json;
using System.Text.RegularExpressions;

Console.OutputEncoding=new System.Text.UTF8Encoding(false);
try {
    var words=new List<string>();
    var options=new Dictionary<string,string>();
    for(int i=0;i<args.Length;i++) {
        if(args[i] is "--game" or "--overlay" or "--base" or "--cache")options[args[i]]=Path.GetFullPath(args[++i]);
        else words.Add(args[i]);
    }
    string game=options["--game"];
    string cache=options["--cache"];
    string overlay=options["--overlay"];
    if(!Directory.Exists(overlay))throw new DirectoryNotFoundException(overlay);
    // 按指定顺序从增量目录和底包读取文件
    string? baseOverlay=options.GetValueOrDefault("--base");
    if(baseOverlay!=null&&(!Directory.Exists(baseOverlay)||string.Equals(baseOverlay.TrimEnd('\\'),overlay.TrimEnd('\\'),StringComparison.OrdinalIgnoreCase)))baseOverlay=null;
    foreach(var dir in new[]{game,overlay,baseOverlay}.OfType<string>())if((Path.GetFullPath(cache).TrimEnd('\\')+"\\").StartsWith(Path.GetFullPath(dir).TrimEnd('\\')+"\\",StringComparison.OrdinalIgnoreCase))
        throw new IOException("Cache must be outside the input directories");
    // Andre's Oodle loader checks cwd. Resolve every input/output before changing cwd.
    Directory.SetCurrentDirectory(game);
    NativeLibrary.Load(Path.Combine(game,"oo2core_9_win64.dll"));
    var files=new Files(overlay,game,cache,baseOverlay);
    var atlas=new Atlas(files);
    bool Chr(string id)=>Regex.IsMatch(id,@"^c[0-9]{4}$");
    string output=words.ToArray() switch {
        ["index"]=>atlas.Index(),
        ["scene",var m] when Regex.IsMatch(m,@"^m\d\d_\d\d_\d\d_\d\d$")=>atlas.Scene(m),
        ["chr",var c] when Chr(c)=>atlas.Character(c),
        ["anim",var c,var clip] when Chr(c)&&Regex.IsMatch(clip,@"^a\d{3}_\d{6}$")=>atlas.Animation(c,clip),
        _=>throw new ArgumentException("Exporter index | scene mXX_XX_XX_XX | chr cXXXX | anim cXXXX aXXX_XXXXXX --overlay dir [--base dir] --game dir --cache dir")
    };
    if(words[0] is "scene" or "chr")atlas.Index();
    files.SaveStamps();
    IO.Log(new {@event="done",output});
    return 0;
} catch(Exception ex) {
    Console.Error.WriteLine(ex);
    IO.Log(new {@event="error",message=ex.Message});
    return 1;
}
