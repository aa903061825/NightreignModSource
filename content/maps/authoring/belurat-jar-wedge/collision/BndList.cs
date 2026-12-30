using SoulsFormats;

static class BndList
{
    // bndlist <bnd.dcx>...: BND4 header fields and members (id, flags, name, size); DCX type of the file
    public static int Run(string[] a)
    {
        a = a.Select(Path.GetFullPath).ToArray();
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        foreach (var p in a)
        {
            var raw = File.ReadAllBytes(p);
            var dec = DCX.Decompress(raw, out DCX.Type t).ToArray();
            var b = BND4.Read(dec);
            Console.WriteLine($"{Path.GetFileName(p)} dcx={t} version={b.Version} format={b.Format} unicode={b.Unicode} ext={b.Extended} bigEndian={b.BigEndian} bitBigEndian={b.BitBigEndian} unk04={b.Unk04} unk05={b.Unk05}");
            foreach (var f in b.Files) Console.WriteLine($"  {f.ID}\t{f.Flags}\t{f.Name}\t{f.Bytes.Length}");
        }
        return 0;
    }
}
