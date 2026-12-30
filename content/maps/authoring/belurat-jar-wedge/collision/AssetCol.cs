using System.Numerics;
using HKLib.hk2018;
using HKLib.Serialization.hk2018.Binary;
using SoulsFormats;

static class AssetCol
{
    // assetcol <geomhkxbnd.dcx> [out.tris.f32]: decode every hkx in an asset collision binder (compendium in the same
    // binder if any) into asset-local triangles; prints members, triangle counts and bounds.
    public static int Run(string[] a)
    {
        a = a.Select(Path.GetFullPath).ToArray();
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        var bnd = BND4.Read(DCX.Decompress(File.ReadAllBytes(a[0])).ToArray());
        var ser = new HavokBinarySerializer();
        var comp = bnd.Files.FirstOrDefault(f => f.Name.EndsWith(".compendium", StringComparison.OrdinalIgnoreCase) || f.Name.EndsWith(".compendium.dcx", StringComparison.OrdinalIgnoreCase));
        if (comp != null) { var cb = comp.Bytes.ToArray(); if (DCX.Is(cb)) cb = DCX.Decompress(cb).ToArray(); ser.LoadCompendium(new MemoryStream(cb)); }
        var all = new List<Vector3[]>();
        foreach (var f in bnd.Files)
        {
            Console.WriteLine($"  member {f.Name} {f.Bytes.Length}");
            if (!f.Name.EndsWith(".hkx", StringComparison.OrdinalIgnoreCase) && !f.Name.EndsWith(".hkx.dcx", StringComparison.OrdinalIgnoreCase)) continue;
            var raw = f.Bytes.ToArray(); if (DCX.Is(raw)) raw = DCX.Decompress(raw).ToArray();
            var local = new List<Vector3[]>();
            foreach (var sys in ser.ReadAllObjects(new MemoryStream(raw)).OfType<hknpPhysicsSystemData>())
                foreach (var b in sys.m_bodyCinfos)
                {
                    var xf = Matrix4x4.CreateFromQuaternion(b.m_orientation) * Matrix4x4.CreateTranslation(b.m_position.X, b.m_position.Y, b.m_position.Z);
                    C.ShapeTris(b.m_shape, xf, local, f.Name);
                    Console.WriteLine($"    body {b.m_name} shape={b.m_shape?.GetType().Name}");
                }
            if (local.Count == 0) continue;
            var lo = local.SelectMany(t => t).Aggregate(new Vector3(float.MaxValue), Vector3.Min);
            var hi = local.SelectMany(t => t).Aggregate(new Vector3(float.MinValue), Vector3.Max);
            Console.WriteLine($"    tris={local.Count} lo={lo} hi={hi}");
            all.AddRange(local);
        }
        if (a.Length > 1)
            using (var w = new BinaryWriter(File.Create(a[1])))
                foreach (var t in all) foreach (var v in t) { w.Write(v.X); w.Write(v.Y); w.Write(v.Z); }
        Console.WriteLine($"ASSETCOL|tris={all.Count}");
        return 0;
    }
}
