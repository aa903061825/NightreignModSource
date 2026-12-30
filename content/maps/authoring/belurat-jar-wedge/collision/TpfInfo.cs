using SoulsFormats;

static class TpfInfo
{
    // tpfinfo <tpf.dcx>...: dcx type, header fields, textures (name, format, flags, size)
    public static int Run(string[] a)
    {
        a = a.Select(Path.GetFullPath).ToArray();
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        foreach (var p in a)
        {
            var raw = DCX.Decompress(File.ReadAllBytes(p), out DCX.Type t).ToArray();
            var tpf = TPF.Read(raw);
            Console.WriteLine($"{Path.GetFileName(p)} dcx={t} enc={tpf.Encoding} flag2={tpf.Flag2} platform={tpf.Platform}");
            foreach (var x in tpf.Textures) Console.WriteLine($"   {x.Name} fmt={x.Format} type={x.Type} mip={x.Mipmaps} flags1={x.Flags1} bytes={x.Bytes.Length} hdr={(x.Header == null ? "-" : $"{x.Header.Width}x{x.Header.Height}")}");
        }
        return 0;
    }
}
