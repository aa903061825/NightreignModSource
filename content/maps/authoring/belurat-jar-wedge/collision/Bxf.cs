using SoulsFormats;

static class Bxf
{
    // bxfadd <in.hkxbhd> <out dir> <file.hkx>...: copy of a map collision binder (bhd + bdt next to it) with the given
    // hkx files added as <binder stem>_<id>.hkx.dcx (id = file name digits), named like the binder's first hkx entry,
    // KRAK-compressed, IDs continuing after the last, entries kept in name order. Read-back check: every old entry
    // byte-identical, every new one decompresses to the input file.
    public static int Add(string[] a)
    {
        a = a.Select(Path.GetFullPath).ToArray();
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        string bhd = a[0], bdt = Path.ChangeExtension(bhd, ".hkxbdt"), outDir = a[1];
        var bnd = BXF4.Read(bhd, bdt);
        // BXF_DROP=id,id,… (v16): entries named <stem>_<id>.hkx.dcx are removed first (collisions re-cut into new files)
        var drop = (Environment.GetEnvironmentVariable("BXF_DROP") ?? "").Split(',', StringSplitOptions.RemoveEmptyEntries).ToHashSet();
        int dropped = bnd.Files.RemoveAll(f => drop.Contains(f.Name[(f.Name.LastIndexOf('_') + 1)..].Replace(".hkx.dcx", "", StringComparison.OrdinalIgnoreCase)));
        if (dropped != drop.Count) throw new Exception($"BXF_DROP matched {dropped} of {drop.Count}");
        var old = bnd.Files.Select(f => (f.ID, f.Name, Bytes: f.Bytes.ToArray())).ToList();
        var tpl = bnd.Files.First(f => f.Name.EndsWith(".hkx.dcx", StringComparison.OrdinalIgnoreCase));
        // always KRAK: SoulsFormats writes DFLT with a header 4 bytes short and the game keeps re-reading such files
        // (README section 9), even though the author's entries are DFLT
        DCX.Decompress(tpl.Bytes, out DCX.Type tplType);
        var dcxType = DCX.Type.DCX_KRAK;
        string stem = Path.GetFileNameWithoutExtension(bhd);  // h60_42_37_60 / l60_42_37_60
        string dir = tpl.Name[..(tpl.Name.Length - Path.GetFileName(tpl.Name).Length)];
        int nextId = bnd.Files.Max(f => f.ID) + 1;
        var added = new List<(string name, byte[] raw)>();
        // BXF_REPLACE=1 (v15): an entry of the same name gets the new bytes, ID and flags kept (filtered roof fills)
        bool replace = Environment.GetEnvironmentVariable("BXF_REPLACE") == "1";
        var replaced = new HashSet<string>();
        foreach (var p in a.Skip(2))
        {
            string id = new string(Path.GetFileNameWithoutExtension(p).Where(char.IsDigit).ToArray());
            string name = $"{dir}{stem}_{id}.hkx.dcx";
            var raw = File.ReadAllBytes(p);
            var have = bnd.Files.SingleOrDefault(f => f.Name.Equals(name, StringComparison.OrdinalIgnoreCase));
            if (have != null)
            {
                if (!replace) throw new Exception("exists " + name);
                have.Bytes = DCX.Compress(raw, dcxType).ToArray(); replaced.Add(have.Name);
            }
            else bnd.Files.Add(new BinderFile(tpl.Flags, nextId++, name, DCX.Compress(raw, dcxType).ToArray()));
            added.Add((name, raw));
        }
        bool sorted = old.Zip(old.Skip(1)).All(t => string.CompareOrdinal(t.First.Name, t.Second.Name) < 0);
        if (sorted) bnd.Files.Sort((x, y) => string.CompareOrdinal(x.Name, y.Name));
        Directory.CreateDirectory(outDir);
        string ob = Path.Combine(outDir, Path.GetFileName(bhd)), od = Path.ChangeExtension(ob, ".hkxbdt");
        File.Delete(ob); File.Delete(od);
        bnd.Write(ob, od);
        var back = BXF4.Read(ob, od);
        int err = 0;
        foreach (var (id, name, bytes) in old)
        {
            var f = back.Files.SingleOrDefault(x => x.Name == name);
            if (replaced.Contains(name)) { if (f == null || f.ID != id) { Console.WriteLine("BAD replaced " + name); err++; } else Console.WriteLine($"  = {name} id={id} replaced"); continue; }
            if (f == null || f.ID != id || !f.Bytes.Span.SequenceEqual(bytes)) { Console.WriteLine("CHANGED " + name); err++; }
        }
        foreach (var (name, raw) in added)
        {
            var f = back.Files.SingleOrDefault(x => x.Name == name);
            if (f == null || !DCX.Decompress(f.Bytes).Span.SequenceEqual(raw)) { Console.WriteLine("BAD " + name); err++; }
            else Console.WriteLine($"  + {name} id={f.ID} {f.Bytes.Length} bytes");
        }
        bool hdrSame = back.Version == bnd.Version && back.Format == bnd.Format && back.Unicode == bnd.Unicode && back.Extended == bnd.Extended;
        Console.WriteLine($"BXFADD|{Path.GetFileName(bhd)}|dcx={dcxType} (first entry {tplType})|files {old.Count + dropped}->{back.Files.Count}|dropped={dropped}|replaced={replaced.Count}|ext={back.Extended}|nameSorted={sorted}|fmt={back.Format}|header={hdrSame}|errors={err}");
        return err == 0 ? 0 : 1;
    }

    // bxfget <in.hkxbhd> <id digits> <out.hkx>: the decompressed entry whose name ends in _<id>.hkx.dcx
    public static int Get(string[] a)
    {
        string bhd = Path.GetFullPath(a[0]), outPath = Path.GetFullPath(a[2]);
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        var bnd = BXF4.Read(bhd, Path.ChangeExtension(bhd, ".hkxbdt"));
        var f = bnd.Files.Single(x => x.Name.EndsWith($"_{a[1]}.hkx.dcx", StringComparison.OrdinalIgnoreCase));
        File.WriteAllBytes(outPath, DCX.Decompress(f.Bytes).ToArray());
        Console.WriteLine($"BXFGET|{f.Name}|id={f.ID}");
        return 0;
    }
}
