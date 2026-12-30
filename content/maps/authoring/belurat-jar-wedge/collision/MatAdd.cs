using SoulsFormats;

static class MatAdd
{
    // matadd <base matbinbnd> <out matbinbnd> <ER matbinbnd> <er stem>=<new stem>...
    // ER map matbins added to an NR allmaterial the way the Belurat author's Fate17_Native_* ones are: shader path cut
    // to the file name, source = <new stem>.matxml, key = Adler-32 of the UTF-16LE source, sampler paths cut to the
    // file name (NR samplers name the texture only: AET001_121_a.tif). Params and sampler slots are kept (NR's own
    // matbins on the same shaders carry the same names and keys). Members go under Map_m60_00\matxml with IDs after
    // the last one; binder header and DCX from the base. Readback checks every member.
    public static int Run(string[] a)
    {
        string basePath = Path.GetFullPath(a[0]), outPath = Path.GetFullPath(a[1]), erPath = Path.GetFullPath(a[2]);
        var pairs = a.Skip(3).Select(x => x.Split('=')).ToList();
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        var bnd = BND4.Read(DCX.Decompress(File.ReadAllBytes(basePath), out DCX.Type dcxType).ToArray());
        var er = BND4.Read(DCX.Decompress(File.ReadAllBytes(erPath)).ToArray());
        int nextId = bnd.Files.Max(f => f.ID) + 1;
        var added = new Dictionary<string, byte[]>();
        foreach (var p in pairs)
        {
            string from = p[0], to = p[1];
            var src = er.Files.Single(f => Path.GetFileName(f.Name.Replace('\\', '/')).Equals(from + ".matbin", StringComparison.OrdinalIgnoreCase));
            var name = @"W:\CL\data\Target\INTERROOT_win64\material\matbin\Map_m60_00\matxml\" + to + ".matbin";
            if (bnd.Files.Any(f => Path.GetFileName(f.Name.Replace('\\', '/')).Equals(to + ".matbin", StringComparison.OrdinalIgnoreCase)))
                throw new Exception("already present: " + to);
            var m = MATBIN.Read(src.Bytes);
            m.ShaderPath = Path.GetFileName(m.ShaderPath.Replace('\\', '/'));
            m.SourcePath = to + ".matxml";
            m.Key = Adler32(System.Text.Encoding.Unicode.GetBytes(m.SourcePath));
            foreach (var s in m.Samplers) s.Path = Path.GetFileName(s.Path.Replace('\\', '/'));
            var bytes = m.Write();
            bnd.Files.Add(new BinderFile(src.Flags, nextId, name, bytes));
            added[name] = bytes;
            Console.WriteLine($"{nextId} {name} shader={m.ShaderPath} key={m.Key:X8} samplers={string.Join(",", m.Samplers.Select(s => s.Path))}");
            nextId++;
        }
        Directory.CreateDirectory(Path.GetDirectoryName(outPath)!);
        File.WriteAllBytes(outPath, DCX.Compress(bnd.Write(), dcxType).ToArray());
        var chk = BND4.Read(DCX.Decompress(File.ReadAllBytes(outPath)).ToArray());
        var orig = BND4.Read(DCX.Decompress(File.ReadAllBytes(basePath)).ToArray());
        int bad = 0;
        foreach (var f in orig.Files)
        {
            var g = chk.Files.SingleOrDefault(x => x.ID == f.ID && x.Name == f.Name);
            if (g == null || !g.Bytes.Span.SequenceEqual(f.Bytes.Span)) bad++;
        }
        foreach (var (name, bytes) in added)
        {
            var g = chk.Files.SingleOrDefault(x => x.Name == name);
            if (g == null || !g.Bytes.Span.SequenceEqual(bytes)) bad++;
            else MATBIN.Read(g.Bytes);
        }
        if (bad > 0) { Console.WriteLine($"READBACK BAD {bad}"); return 1; }
        Console.WriteLine($"OK {outPath} {chk.Files.Count} members ({orig.Files.Count} + {added.Count}), {dcxType}");
        return 0;
    }

    static uint Adler32(byte[] d)
    {
        uint s1 = 1, s2 = 0;
        foreach (var b in d) { s1 = (s1 + b) % 65521; s2 = (s2 + s1) % 65521; }
        return (s2 << 16) | s1;
    }
}
