using System.Numerics;
using SoulsFormats;

static class Layer
{
    // mklayer <msbDir> <mapRoot> <town.bin> <top grid prefix> <out prefix> <out mask dir> <tile>...
    // Gaps the top-height grid cannot see: structural, facing-up map piece surfaces UNDER the visual top (eaves,
    // walkways and roofs over lower roofs), with head room (no structural visual surface 0.25..1.9 m above) and no
    // collision from 1 m below to 1.9 m above (collision over it means the player stands on that instead). Only gaps a player can walk into count: cells next to (8-neighbour)
    // a cell with collision within 0.6 m of the gap height, grown over 8-connected gap cells (height step < 1.5 m).
    // Per cell the highest such gap is written as a grid mkgrid can read (<out>.vis/.col/.own/.names, col all
    // empty, owner names end in |MapPiece) and <out mask dir>/mask.u8 marks the cells.
    public static int MkLayer(string[] a)
    {
        string msbDir = Path.GetFullPath(a[0]), mapRoot = string.Join(";", a[1].Split(';', StringSplitOptions.RemoveEmptyEntries).Select(Path.GetFullPath));
        string binPath = Path.GetFullPath(a[2]), topPre = Path.GetFullPath(a[3]), outPre = Path.GetFullPath(a[4]), maskDir = Path.GetFullPath(a[5]);
        var tiles = a.Skip(6).Select(Path.GetFileName).ToArray();
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        const int N = 1200, KC = 32, KV = 64; const float X0 = 10580, Z0 = 9044, CS = 0.5f;
        var topb = File.ReadAllBytes(topPre + ".vis.f32"); var top = new float[N * N]; Buffer.BlockCopy(topb, 0, top, 0, topb.Length);
        var colH = new float[N * N * KC]; var colN = new byte[N * N]; long colOver = 0;
        var visH = new float[N * N * KV]; var visN = new byte[N * N]; long visOver = 0;

        void Raster(Vector3 p, Vector3 q, Vector3 r, Action<int, float> put)
        {
            float minx = MathF.Min(p.X, MathF.Min(q.X, r.X)), maxx = MathF.Max(p.X, MathF.Max(q.X, r.X));
            float minz = MathF.Min(p.Z, MathF.Min(q.Z, r.Z)), maxz = MathF.Max(p.Z, MathF.Max(q.Z, r.Z));
            int i0 = Math.Max(0, (int)MathF.Ceiling((minx - X0) / CS - 0.5f)), i1 = Math.Min(N - 1, (int)MathF.Floor((maxx - X0) / CS - 0.5f));
            int j0 = Math.Max(0, (int)MathF.Ceiling((minz - Z0) / CS - 0.5f)), j1 = Math.Min(N - 1, (int)MathF.Floor((maxz - Z0) / CS - 0.5f));
            if (i0 > i1 || j0 > j1) return;
            float d = (q.X - p.X) * (r.Z - p.Z) - (r.X - p.X) * (q.Z - p.Z);
            if (MathF.Abs(d) < 1e-9f) return;
            for (int j = j0; j <= j1; j++)
                for (int i = i0; i <= i1; i++)
                {
                    float x = X0 + (i + 0.5f) * CS, z = Z0 + (j + 0.5f) * CS;
                    float u = ((q.X - x) * (r.Z - z) - (r.X - x) * (q.Z - z)) / d;
                    float v = ((r.X - x) * (p.Z - z) - (p.X - x) * (r.Z - z)) / d;
                    float w = 1 - u - v;
                    if (u < -1e-4f || v < -1e-4f || w < -1e-4f) continue;
                    put(j * N + i, u * p.Y + v * q.Y + w * r.Y);
                }
        }
        // heights per cell, merged within 0.05 m
        void PutC(int k, float y)
        {
            int n = colN[k], b = k * KC;
            for (int s = 0; s < n; s++) if (MathF.Abs(colH[b + s] - y) < 0.05f) return;
            if (n >= KC) { colOver++; return; }
            colH[b + n] = y; colN[k] = (byte)(n + 1);
        }
        void PutV(int k, float y)
        {
            int n = visN[k], b = k * KV;
            for (int s = 0; s < n; s++) if (MathF.Abs(visH[b + s] - y) < 0.05f) return;
            if (n >= KV) { visOver++; return; }
            visH[b + n] = y; visN[k] = (byte)(n + 1);
        }
        using (var br = new BinaryReader(File.OpenRead(binPath)))
        {
            long count = br.BaseStream.Length / 40;
            var f = new float[9];
            for (long t = 0; t < count; t++)
            {
                for (int k = 0; k < 9; k++) f[k] = br.ReadSingle();
                br.ReadInt32();
                Raster(new Vector3(f[0], f[1], f[2]), new Vector3(f[3], f[4], f[5]), new Vector3(f[6], f[7], f[8]), PutC);
            }
        }
        Console.WriteLine($"collision heights loaded, overflow {colOver}");

        var skipMat = new[] { "tree", "leaf", "leaves", "foliage", "grass", "ivy", "plant", "speedtree", "cloth", "water", "fog", "sky" };
        const FLVER2.FaceSet.FSFlags skip = FLVER2.FaceSet.FSFlags.LodLevel1 | FLVER2.FaceSet.FSFlags.LodLevel2 | FLVER2.FaceSet.FSFlags.MotionBlur;
        var names = new List<string>();
        // LAYER_PROBE="x,z;x,z": print every visual and collision height at those cells
        var probe = new HashSet<int>(); var probeHits = new List<string>();
        foreach (var pr in (Environment.GetEnvironmentVariable("LAYER_PROBE") ?? "").Split(';', StringSplitOptions.RemoveEmptyEntries))
        {
            var xz = pr.Split(',').Select(float.Parse).ToArray();
            probe.Add((int)((xz[1] - Z0) / CS) * N + (int)((xz[0] - X0) / CS));
        }
        var placed = new List<(int owner, Vector3[] tri)>();  // structural world triangles, facing up or down
        foreach (var tile in tiles)
        {
            var origin = new Vector3(int.Parse(tile[4..6]) * 256, 0, int.Parse(tile[7..9]) * 256);
            var msb = MSB_NR.Read(Path.Combine(msbDir, tile + ".msb.dcx"));
            var cache = new Dictionary<string, List<Vector3[]>>();  // p, q, r, summed vertex normal
            foreach (var part in msb.Parts.MapPieces)
            {
                if (part.ModelName == "m789296") continue;
                if (!cache.TryGetValue(part.ModelName, out var list))
                {
                    string file = mapRoot.Split(';').Select(r => Path.Combine(r, tile, $"{tile}_{part.ModelName.TrimStart('m')}.mapbnd.dcx")).FirstOrDefault(File.Exists) ?? "";
                    list = new List<Vector3[]>();
                    if (file != "")
                    {
                        var bnd = BND4.Read(file);
                        var ff = bnd.Files.FirstOrDefault(x => x.Name.EndsWith(".flver", StringComparison.OrdinalIgnoreCase));
                        if (ff != null)
                        {
                            var fl = FLVER2.Read(ff.Bytes);
                            foreach (var m in fl.Meshes)
                            {
                                string mat = fl.Materials[m.MaterialIndex].MTD.ToLowerInvariant();
                                if (skipMat.Any(w => mat.Contains(w))) continue;
                                var fs = m.FaceSets.FirstOrDefault(x => (x.Flags & skip) == 0);
                                if (fs == null) continue;
                                var idx = fs.Triangulate(true);
                                for (int i = 0; i + 2 < idx.Count; i += 3)
                                    list.Add(new[] { m.Vertices[idx[i]].Position, m.Vertices[idx[i + 1]].Position, m.Vertices[idx[i + 2]].Position,
                                                     m.Vertices[idx[i]].Normal + m.Vertices[idx[i + 1]].Normal + m.Vertices[idx[i + 2]].Normal });
                            }
                        }
                    }
                    cache[part.ModelName] = list;
                }
                if (list.Count == 0) continue;
                names.Add($"{tile}|{part.Name}|{part.ModelName}|MapPiece");
                int owner = names.Count - 1;
                var r = part.Rotation * (MathF.PI / 180);
                var M = Matrix4x4.CreateScale(part.Scale) * Matrix4x4.CreateRotationX(r.X) * Matrix4x4.CreateRotationZ(r.Z) *
                        Matrix4x4.CreateRotationY(r.Y) * Matrix4x4.CreateTranslation(part.Position + origin);
                foreach (var t in list)
                {
                    var p = Vector3.Transform(t[0], M); var q = Vector3.Transform(t[1], M); var w = Vector3.Transform(t[2], M);
                    if (MathF.Max(p.X, MathF.Max(q.X, w.X)) < X0 || MathF.Min(p.X, MathF.Min(q.X, w.X)) > X0 + N * CS) continue;
                    if (MathF.Max(p.Z, MathF.Max(q.Z, w.Z)) < Z0 || MathF.Min(p.Z, MathF.Min(q.Z, w.Z)) > Z0 + N * CS) continue;
                    Raster(p, q, w, PutV);
                    if (probe.Count > 0)
                    {
                        var nn = Vector3.TransformNormal(t[3], M); float nl = nn.Length();
                        Raster(p, q, w, (k, y) => { if (probe.Contains(k)) probeHits.Add($"  probe {k % N},{k / N} vis y={y:F2} ny={(nl > 0 ? nn.Y / nl : 0):F2} {names[owner]}"); });
                    }
                    // facing from the vertex normals (winding is not reliable): ceilings and undersides are no floor
                    var n = Vector3.TransformNormal(t[3], M); float len = n.Length();
                    var g = Vector3.Cross(q - p, w - p); float glen = g.Length();
                    if (len > 1e-6f && glen > 1e-6f && n.Y / len >= 0.3f && MathF.Abs(g.Y) / glen >= 0.3f) placed.Add((owner, new[] { p, q, w }));
                }
            }
            Console.WriteLine($"{tile}: parts so far {names.Count}, facing-up triangles {placed.Count}");
        }
        Console.WriteLine($"visual heights loaded, overflow {visOver}");

        var gap = new float[N * N]; Array.Fill(gap, float.NegativeInfinity);
        var own = new int[N * N]; Array.Fill(own, -1);
        var gapCount = new byte[N * N];
        bool HasCol(int k, float lo, float hi) { int b = k * KC; for (int s = 0; s < colN[k]; s++) { float c = colH[b + s]; if (c >= lo && c <= hi) return true; } return false; }
        bool Roof(int k, float y) { int b = k * KV; for (int s = 0; s < visN[k]; s++) { float v = visH[b + s]; if (v > y + 0.25f && v <= y + 1.9f) return true; } return false; }
        // ROOF_EXCL=<prefix>: updraft columns (scripts/updraft_excl.py) get nothing
        float[]? elo = null, ehi = null;
        var excl = Environment.GetEnvironmentVariable("ROOF_EXCL");
        if (!string.IsNullOrEmpty(excl))
        {
            var lb = File.ReadAllBytes(excl + ".lo.f32"); elo = new float[N * N]; Buffer.BlockCopy(lb, 0, elo, 0, lb.Length);
            var hb = File.ReadAllBytes(excl + ".hi.f32"); ehi = new float[N * N]; Buffer.BlockCopy(hb, 0, ehi, 0, hb.Length);
        }
        foreach (var (owner, t) in placed)
            Raster(t[0], t[1], t[2], (k, y) =>
            {
                if (y > 300 || float.IsNegativeInfinity(top[k]) || y > top[k] - 0.35f) return;  // the top layer is mkgrid's
                if (elo != null && y >= elo[k] && y <= ehi![k]) return;
                if (Roof(k, y) || HasCol(k, y - 1.0f, y + 1.9f)) return;
                if (y > gap[k] + 0.05f) { if (!float.IsNegativeInfinity(gap[k])) gapCount[k]++; gap[k] = y; own[k] = owner; }
            });
        foreach (var h in probeHits.OrderBy(x => x)) Console.WriteLine(h);
        foreach (int k in probe) Console.WriteLine($"  probe {k % N},{k / N} top={top[k]:F2} gap={gap[k]:F2} col=[{string.Join(" ", Enumerable.Range(0, colN[k]).Select(s => colH[k * KC + s]).OrderBy(x => x).Select(x => x.ToString("F2")))}]");
        int raw = gap.Count(float.IsFinite);
        // reachable: next to a cell with collision within 0.6 m of the gap height, then grown over connected gap cells
        var reach = new bool[N * N]; var q0 = new List<int>();
        for (int k = 0; k < N * N; k++)
        {
            if (!float.IsFinite(gap[k])) continue;
            int ci = k % N, cj = k / N;
            for (int dj = -1; dj <= 1 && !reach[k]; dj++)
                for (int di = -1; di <= 1; di++)
                {
                    int i = ci + di, j = cj + dj;
                    if ((di == 0 && dj == 0) || i < 0 || j < 0 || i >= N || j >= N) continue;
                    if (HasCol(j * N + i, gap[k] - 0.6f, gap[k] + 0.6f)) { reach[k] = true; q0.Add(k); break; }
                }
        }
        int seeds = q0.Count;
        for (int h = 0; h < q0.Count; h++)
        {
            int c = q0[h], ci = c % N, cj = c / N;
            for (int dj = -1; dj <= 1; dj++)
                for (int di = -1; di <= 1; di++)
                {
                    int i = ci + di, j = cj + dj;
                    if (i < 0 || j < 0 || i >= N || j >= N) continue;
                    int n = j * N + i;
                    if (!reach[n] && float.IsFinite(gap[n]) && MathF.Abs(gap[n] - gap[c]) < 1.5f) { reach[n] = true; q0.Add(n); }
                }
        }
        var mask = new byte[N * N];
        var col = new float[N * N]; Array.Fill(col, float.NegativeInfinity);
        int kept = 0; var band = new int[4]; var perOwner = new Dictionary<string, int>();
        for (int k = 0; k < N * N; k++)
        {
            if (!reach[k]) { gap[k] = float.NegativeInfinity; own[k] = -1; continue; }
            mask[k] = 1; kept++;
            band[gap[k] < 100 ? 0 : gap[k] < 150 ? 1 : gap[k] < 200 ? 2 : 3]++;
            var nm = names[own[k]].Split('|')[2];
            perOwner[nm] = perOwner.GetValueOrDefault(nm) + 1;
        }
        Console.WriteLine($"LAYER|raw={raw * CS * CS:F0}m2|reachable={kept * CS * CS:F0}m2|seeds={seeds}|<100={band[0] * CS * CS:F0}|100-150={band[1] * CS * CS:F0}|150-200={band[2] * CS * CS:F0}|200-300={band[3] * CS * CS:F0}|stacked={gapCount.Count(x => x > 0)}");
        foreach (var kv in perOwner.OrderByDescending(x => x.Value).Take(15)) Console.WriteLine($"  {kv.Key}\t{kv.Value * CS * CS:F1}m2");
        void Save(string path, float[] g) { using var w = new BinaryWriter(File.Create(path)); foreach (var x in g) w.Write(x); }
        Directory.CreateDirectory(Path.GetDirectoryName(outPre)!);
        Save(outPre + ".vis.f32", gap); Save(outPre + ".col.f32", col);
        using (var w = new BinaryWriter(File.Create(outPre + ".own.i32"))) foreach (var x in own) w.Write(x);
        File.WriteAllLines(outPre + ".names.txt", names);
        Directory.CreateDirectory(maskDir);
        File.WriteAllBytes(Path.Combine(maskDir, "mask.u8"), mask);
        return 0;
    }
}
