using SoulsFormats;

static class BndGet
{
    // bndget <bnd.dcx> <out dir> <member name suffix>...: copy matching members out (raw bytes)
    public static int Run(string[] a)
    {
        string p = Path.GetFullPath(a[0]), outDir = Path.GetFullPath(a[1]);
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        var b = BND4.Read(DCX.Decompress(File.ReadAllBytes(p)).ToArray());
        Directory.CreateDirectory(outDir);
        foreach (var f in b.Files)
        {
            var n = Path.GetFileName(f.Name.Replace('\\', '/'));
            if (!a.Skip(2).Any(s => n.EndsWith(s, StringComparison.OrdinalIgnoreCase))) continue;
            File.WriteAllBytes(Path.Combine(outDir, n), f.Bytes.ToArray());
            Console.WriteLine($"GET|{f.ID}|{n}|{f.Bytes.Length}");
        }
        return 0;
    }
}
