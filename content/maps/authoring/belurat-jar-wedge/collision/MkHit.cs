using System.Numerics;

static class MkHit
{
    // mkhit <template.hkx> <tris.f32> <out dir> <first id> <max tris>: tile-local triangles (9 float32 each, winding
    // kept) -> h<id>.hkx (+ h<id>.tris.f32 for verify), split in order every <max tris>.
    public static int Run(string[] a)
    {
        string tpl = Path.GetFullPath(a[0]), src = Path.GetFullPath(a[1]), dir = Path.GetFullPath(a[2]);
        int id = int.Parse(a[3]), maxTris = int.Parse(a[4]);
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        var f = File.ReadAllBytes(src);
        if (f.Length % 36 != 0) throw new Exception("tris.f32 size");
        var tris = new List<Vector3[]>();
        for (int o = 0; o < f.Length; o += 36)
        {
            var t = new Vector3[3];
            for (int k = 0; k < 3; k++) t[k] = new Vector3(BitConverter.ToSingle(f, o + 12 * k), BitConverter.ToSingle(f, o + 12 * k + 4), BitConverter.ToSingle(f, o + 12 * k + 8));
            tris.Add(t);
        }
        Directory.CreateDirectory(dir);
        for (int s0 = 0; s0 < tris.Count; s0 += maxTris)
        {
            var chunk = tris.Skip(s0).Take(maxTris).ToList();
            Roof.WriteHit(tpl, chunk, Path.Combine(dir, $"h{id}.hkx"), $"h{id}");
            using (var w = new BinaryWriter(File.Create(Path.Combine(dir, $"h{id}.tris.f32"))))
                foreach (var t in chunk) foreach (var v in t) { w.Write(v.X); w.Write(v.Y); w.Write(v.Z); }
            Console.WriteLine($"HIT|h{id}|tris={chunk.Count}");
            id++;
        }
        return 0;
    }
}
