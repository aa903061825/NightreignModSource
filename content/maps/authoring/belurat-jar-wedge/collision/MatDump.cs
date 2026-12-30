using SoulsFormats;

static class MatDump
{
    // matdump <matbinbnd.dcx> <name substring>...: shader, params, samplers of matching matbins
    public static int Run(string[] a)
    {
        var path = Path.GetFullPath(a[0]);
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        var b = BND4.Read(DCX.Decompress(File.ReadAllBytes(path)).ToArray());
        if (a[1] == "-s")
        {
            // -s <shader substring>...: name + shader of matbins whose shader matches, and the distinct shader count
            var hits = b.Files.Select(f => (f, m: MATBIN.Read(f.Bytes))).Where(x => a.Skip(2).Any(s => x.m.ShaderPath.Contains(s, StringComparison.OrdinalIgnoreCase))).ToList();
            foreach (var g in hits.GroupBy(x => x.m.ShaderPath)) Console.WriteLine($"{g.Count(),5} {g.Key}  e.g. {g.First().f.Name} | {g.First().m.Samplers.FirstOrDefault()?.Path}");
            return 0;
        }
        foreach (var f in b.Files)
        {
            if (!a.Skip(1).Any(s => f.Name.Contains(s, StringComparison.OrdinalIgnoreCase))) continue;
            var m = MATBIN.Read(f.Bytes);
            Console.WriteLine($"== {f.ID} {f.Name} flags={f.Flags}");
            Console.WriteLine($"   shader={m.ShaderPath} source={m.SourcePath} key={m.Key:X}");
            foreach (var p in m.Params) Console.WriteLine($"   p {p.Name} {p.Type} = {Fmt(p.Value)} key={p.Key:X}");
            foreach (var s in m.Samplers) Console.WriteLine($"   s {s.Type} | {s.Path} key={s.Key:X} unk={s.Unk14}");
        }
        return 0;
    }
    static string Fmt(object v) => v is Array arr ? "[" + string.Join(",", arr.Cast<object>()) + "]" : v?.ToString() ?? "null";
}
