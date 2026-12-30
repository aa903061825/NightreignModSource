using System.Numerics;
using SoulsFormats;

static class Wall
{
    // mkwall <msbDir> <mapRoot> <town.bin> <out dir> <tile>...
    // Walls a player can walk into (v13, README section 20): structural visual triangles steeper than ~70 deg whose
    // surface passes through a standing body (0.3..1.8 m above a near-horizontal collision surface in the same or a
    // neighbouring 0.5 m cell) with no steep collision within one cell and 0.6 m of height there. Each such triangle
    // becomes collision as a whole: <out>/<tile>/walls.tris.f32 (tile-local, tile of the centroid).
    // Covered drops are only reported (<out>/drops.tsv): a cell next to a standable collision floor f with no
    // collision in [f-3, f+1.9] but structural visual 2..6 m above f, i.e. walking in looks like entering a room and
    // ends in a fall. ROOF_EXCL (updraft columns, lo/hi grids) keeps both out of the columns.
    public static int Run(string[] a)
    {
        string msbDir = Path.GetFullPath(a[0]), mapRoot = string.Join(";", a[1].Split(';', StringSplitOptions.RemoveEmptyEntries).Select(Path.GetFullPath));
        string binPath = Path.GetFullPath(a[2]), outDir = Path.GetFullPath(a[3]);
        var tiles = a.Skip(4).Select(Path.GetFileName).ToArray();
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        const int N = 1200, KF = 24, KW = 48, KV = 48; const float X0 = 10580, Z0 = 9044, CS = 0.5f;
        var floorH = new float[N * N * KF]; var floorN = new byte[N * N]; var floorFill = new bool[N * N * KF];
        // rows of town.bin -> part; floors of the roof fills (models h789900..h789929) are the new walkable roofs
        var fillRows = File.ReadLines(Path.ChangeExtension(binPath, ".tsv")).Skip(1).Select(l => l.Split('	'))
            .Where(c => System.Text.RegularExpressions.Regex.IsMatch(c[3], "^h7899[0-2][0-9]$")).Select(c => int.Parse(c[0])).ToHashSet();
        bool fillOnly = Environment.GetEnvironmentVariable("WALL_ALL_FLOORS") != "1";
        bool curFill = false;
        var wallLo = new short[N * N * KW]; var wallHi = new short[N * N * KW]; var wallN = new byte[N * N];   // steep collision: height intervals * 20
        long overF = 0, overW = 0, overV = 0;
        var visH = new float[N * N * KV]; var visN = new byte[N * N];
        float[]? exLo = null, exHi = null;
        var ex = Environment.GetEnvironmentVariable("ROOF_EXCL");
        if (!string.IsNullOrEmpty(ex))
        {
            exLo = new float[N * N]; exHi = new float[N * N];
            Buffer.BlockCopy(File.ReadAllBytes(ex + ".lo.f32"), 0, exLo, 0, N * N * 4);
            Buffer.BlockCopy(File.ReadAllBytes(ex + ".hi.f32"), 0, exHi, 0, N * N * 4);
        }
        bool Excluded(int k, float y) => exLo != null && y >= exLo[k] && y <= exHi![k];
        int Cell(float x, float z)
        {
            int i = (int)MathF.Floor((x - X0) / CS), j = (int)MathF.Floor((z - Z0) / CS);
            return i < 0 || j < 0 || i >= N || j >= N ? -1 : j * N + i;
        }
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
        // points on the triangle every <step> m (vertical triangles have no area in plan, so Raster misses them)
        void Sample(Vector3 p, Vector3 q, Vector3 r, float step, Action<int, float> put)
        {
            float e = MathF.Max((q - p).Length(), MathF.Max((r - p).Length(), (r - q).Length()));
            int n = Math.Max(1, (int)MathF.Ceiling(e / step));
            for (int i = 0; i <= n; i++)
                for (int j = 0; i + j <= n; j++)
                {
                    var s = p + (q - p) * (i / (float)n) + (r - p) * (j / (float)n);
                    int k = Cell(s.X, s.Z);
                    if (k >= 0) put(k, s.Y);
                }
        }
        void PutF(int k, float y)
        {
            int n = floorN[k], b = k * KF;
            for (int s = 0; s < n; s++) if (MathF.Abs(floorH[b + s] - y) < 0.05f) { floorFill[b + s] |= curFill; return; }
            if (n >= KF) { overF++; return; }
            floorH[b + n] = y; floorFill[b + n] = curFill; floorN[k] = (byte)(n + 1);
        }
        // grow the interval within 0.3 m of y, else start one; merge_walls() joins intervals that grew together
        void PutW(int k, float y)
        {
            short v = (short)Math.Clamp(MathF.Round(y * 20), short.MinValue, short.MaxValue);
            int n = wallN[k], b = k * KW;
            for (int s = 0; s < n; s++)
                if (v >= wallLo[b + s] - 6 && v <= wallHi[b + s] + 6)
                {
                    if (v < wallLo[b + s]) wallLo[b + s] = v;
                    if (v > wallHi[b + s]) wallHi[b + s] = v;
                    return;
                }
            if (n >= KW)
            {
                // full: join the two closest intervals (coverage only grows, so no wall is added by mistake)
                overW++;
                var iv = Enumerable.Range(0, n).Select(s => (lo: wallLo[b + s], hi: wallHi[b + s])).OrderBy(x => x.lo).ToList();
                int best = 0; for (int s = 1; s + 1 < n; s++) if (iv[s + 1].lo - iv[s].hi < iv[best + 1].lo - iv[best].hi) best = s;
                iv[best] = (iv[best].lo, Math.Max(iv[best].hi, iv[best + 1].hi)); iv.RemoveAt(best + 1);
                for (int s = 0; s < iv.Count; s++) { wallLo[b + s] = iv[s].lo; wallHi[b + s] = iv[s].hi; }
                n = iv.Count;
            }
            wallLo[b + n] = v; wallHi[b + n] = v; wallN[k] = (byte)(n + 1);
        }
        void PutV(int k, float y)
        {
            int n = visN[k], b = k * KV;
            for (int s = 0; s < n; s++) if (MathF.Abs(visH[b + s] - y) < 0.05f) return;
            if (n >= KV) { overV++; return; }
            visH[b + n] = y; visN[k] = (byte)(n + 1);
        }
        long colTris = 0;
        using (var br = new BinaryReader(File.OpenRead(binPath)))
        {
            long count = br.BaseStream.Length / 40;
            var f = new float[9];
            for (long t = 0; t < count; t++)
            {
                for (int k = 0; k < 9; k++) f[k] = br.ReadSingle();
                curFill = fillRows.Contains(br.ReadInt32());
                var p = new Vector3(f[0], f[1], f[2]); var q = new Vector3(f[3], f[4], f[5]); var r = new Vector3(f[6], f[7], f[8]);
                var g = Vector3.Cross(q - p, r - p); float gl = g.Length();
                if (gl < 1e-8f) continue;
                if (MathF.Abs(g.Y) / gl >= 0.6f) Raster(p, q, r, PutF);
                else Sample(p, q, r, 0.2f, PutW);
                colTris++;
            }
        }
        for (int k = 0; k < N * N; k++)
        {
            int n = wallN[k], b = k * KW;
            if (n < 2) continue;
            var iv = Enumerable.Range(0, n).Select(s => (lo: wallLo[b + s], hi: wallHi[b + s])).OrderBy(x => x.lo).ToList();
            var m = new List<(short lo, short hi)> { iv[0] };
            foreach (var x in iv.Skip(1))
                if (x.lo <= m[^1].hi + 6) m[^1] = (m[^1].lo, Math.Max(m[^1].hi, x.hi)); else m.Add(x);
            for (int s = 0; s < m.Count; s++) { wallLo[b + s] = m[s].lo; wallHi[b + s] = m[s].hi; }
            wallN[k] = (byte)m.Count;
        }
        Console.WriteLine($"collision: {colTris} triangles, overflow floors {overF} walls {overW}");

        var skipMat = new[] { "tree", "leaf", "leaves", "foliage", "grass", "ivy", "plant", "speedtree", "cloth", "water", "fog", "sky", "decal" };
        const FLVER2.FaceSet.FSFlags skip = FLVER2.FaceSet.FSFlags.LodLevel1 | FLVER2.FaceSet.FSFlags.LodLevel2 | FLVER2.FaceSet.FSFlags.MotionBlur;
        var steep = new List<(Vector3 p, Vector3 q, Vector3 r, string owner, string mat)>();
        foreach (var tile in tiles)
        {
            var origin = new Vector3(int.Parse(tile[4..6]) * 256, 0, int.Parse(tile[7..9]) * 256);
            var msb = MSB_NR.Read(Path.Combine(msbDir, tile + ".msb.dcx"));
            var cache = new Dictionary<string, List<(Vector3[] t, string mat)>>();
            foreach (var part in msb.Parts.MapPieces)
            {
                if (part.ModelName == "m789296") continue;   // the author's sea
                if (!cache.TryGetValue(part.ModelName, out var list))
                {
                    string file = mapRoot.Split(';').Select(r => Path.Combine(r, tile, $"{tile}_{part.ModelName.TrimStart('m')}.mapbnd.dcx")).FirstOrDefault(File.Exists) ?? "";
                    list = new List<(Vector3[], string)>();
                    if (file != "")
                    {
                        var ff = BND4.Read(file).Files.FirstOrDefault(x => x.Name.EndsWith(".flver", StringComparison.OrdinalIgnoreCase));
                        if (ff != null)
                        {
                            var fl = FLVER2.Read(ff.Bytes);
                            foreach (var m in fl.Meshes)
                            {
                                if (m.Dynamic != 0) continue;
                                string mat = Path.GetFileNameWithoutExtension(fl.Materials[m.MaterialIndex].MTD.Replace('\\', '/'));
                                if (skipMat.Any(w => mat.ToLowerInvariant().Contains(w))) continue;
                                var fs = m.FaceSets.FirstOrDefault(x => (x.Flags & skip) == 0);
                                if (fs == null) continue;
                                var idx = fs.Triangulate(true);
                                for (int i = 0; i + 2 < idx.Count; i += 3)
                                    list.Add((new[] { m.Vertices[idx[i]].Position, m.Vertices[idx[i + 1]].Position, m.Vertices[idx[i + 2]].Position }, mat));
                            }
                        }
                    }
                    cache[part.ModelName] = list;
                }
                if (list.Count == 0) continue;
                var rot = part.Rotation * (MathF.PI / 180);
                var M = Matrix4x4.CreateScale(part.Scale) * Matrix4x4.CreateRotationX(rot.X) * Matrix4x4.CreateRotationZ(rot.Z) *
                        Matrix4x4.CreateRotationY(rot.Y) * Matrix4x4.CreateTranslation(part.Position + origin);
                string owner = $"{tile}|{part.Name}|{part.ModelName}";
                foreach (var (t, mat) in list)
                {
                    var p = Vector3.Transform(t[0], M); var q = Vector3.Transform(t[1], M); var w = Vector3.Transform(t[2], M);
                    if (MathF.Max(p.X, MathF.Max(q.X, w.X)) < X0 || MathF.Min(p.X, MathF.Min(q.X, w.X)) > X0 + N * CS) continue;
                    if (MathF.Max(p.Z, MathF.Max(q.Z, w.Z)) < Z0 || MathF.Min(p.Z, MathF.Min(q.Z, w.Z)) > Z0 + N * CS) continue;
                    var g = Vector3.Cross(q - p, w - p); float gl = g.Length();
                    if (gl < 1e-8f) continue;
                    Raster(p, q, w, PutV);
                    if (MathF.Abs(g.Y) / gl < 0.35f) steep.Add((p, q, w, owner, mat));
                }
            }
            Console.WriteLine($"{tile}: steep visual triangles so far {steep.Count}");
        }

        int[] nb = { 0, 1, -1, N, -N, N + 1, N - 1, -N + 1, -N - 1 };
        bool Inside(int k) => k >= 0 && k < N * N;
        // a standing body at floor f in some cell of the 3x3 around k reaches height y
        bool Body(int k, float y)
        {
            foreach (var d in nb)
            {
                int c = k + d; if (!Inside(c)) continue;
                for (int s = 0; s < floorN[c]; s++)
                {
                    float f = floorH[c * KF + s], h = y - f;
                    if (h < 0.3f || h > 1.8f || (fillOnly && !floorFill[c * KF + s])) continue;
                    bool roofed = false;   // a collision surface 0.2..1.9 m above: the underside of something, nobody stands there
                    for (int t = 0; t < floorN[c]; t++) { float g = floorH[c * KF + t] - f; if (g > 0.2f && g <= 1.9f) { roofed = true; break; } }
                    if (!roofed) return true;
                }
            }
            return false;
        }
        bool Covered(int k, float y)
        {
            short v = (short)MathF.Round(y * 20);
            foreach (var d in nb)
            {
                int c = k + d; if (!Inside(c)) continue;
                for (int s = 0; s < wallN[c]; s++) if (v >= wallLo[c * KW + s] - 12 && v <= wallHi[c * KW + s] + 12) return true;   // 0.6 m
            }
            return false;
        }
        var outTris = new Dictionary<string, List<Vector3[]>>();
        var byMat = new Dictionary<string, int>(); var byOwner = new Dictionary<string, int>();
        int taken = 0, excluded = 0;
        foreach (var (p, q, r, owner, mat) in steep)
        {
            int total = 0, open = 0; bool inEx = false;
            Sample(p, q, r, 0.25f, (k, y) =>
            {
                total++;
                if (Excluded(k, y)) inEx = true;
                if (Body(k, y) && !Covered(k, y)) open++;
            });
            if (open < Math.Min(2, total)) continue;
            if (inEx) { excluded++; continue; }
            var c = (p + q + r) / 3;
            string tile = $"m60_{(int)MathF.Floor(c.X / 256 + 0.5f):00}_{(int)MathF.Floor(c.Z / 256 + 0.5f):00}_60";
            if (!tiles.Contains(tile)) tile = tiles.OrderBy(t => Vector2.Distance(new Vector2(int.Parse(t[4..6]) * 256, int.Parse(t[7..9]) * 256), new Vector2(c.X, c.Z))).First();
            var o = new Vector3(int.Parse(tile[4..6]) * 256, 0, int.Parse(tile[7..9]) * 256);
            if (!outTris.TryGetValue(tile, out var lst)) outTris[tile] = lst = new List<Vector3[]>();
            lst.Add(new[] { p - o, q - o, r - o });
            byMat[mat] = byMat.GetValueOrDefault(mat) + 1; byOwner[owner] = byOwner.GetValueOrDefault(owner) + 1;
            taken++;
        }
        // covered drops next to the new roofs: the next cell has no collision from 3 m below to 1.9 m above the floor,
        // a visual surface 2..6 m over it (inside a building / under a roof) and nothing to land on within 12 m.
        // With a visual floor within 0.6 m of the floor height it gets a floor (0.5 m quad at that height, like
        // mkgrid), otherwise the shared edge with the floor cell gets a blocker (floor - 0.5 .. floor + 2.5).
        bool ColNear(int c, float lo, float hi)
        {
            for (int s = 0; s < floorN[c]; s++) { float f = floorH[c * KF + s]; if (f >= lo && f <= hi) return true; }
            for (int s = 0; s < wallN[c]; s++) if (wallHi[c * KW + s] / 20f >= lo && wallLo[c * KW + s] / 20f <= hi) return true;
            return false;
        }
        float Below(int c, float y)   // highest collision under y, -inf if none
        {
            float b = float.NegativeInfinity;
            for (int s = 0; s < floorN[c]; s++) { float f = floorH[c * KF + s]; if (f < y && f > b) b = f; }
            for (int s = 0; s < wallN[c]; s++) { float h = wallHi[c * KW + s] / 20f, l = wallLo[c * KW + s] / 20f; float t = MathF.Min(h, y); if (l < y && t > b) b = t; }
            return b;
        }
        Vector3 Ctr(int k) => new Vector3(X0 + (k % N + 0.5f) * CS, 0, Z0 + (k / N + 0.5f) * CS);
        var drop = new Dictionary<int, (float f, float vis, int from)>();
        int[] nb4 = { 1, -1, N, -N };
        for (int k = 0; k < N * N; k++)
            for (int s = 0; s < floorN[k]; s++)
            {
                if (fillOnly && !floorFill[k * KF + s]) continue;
                float f = floorH[k * KF + s];
                if (ColNear(k, f + 0.2f, f + 1.9f)) continue;   // no head room: not a floor anyone stands on
                foreach (var d in nb4)
                {
                    int c = k + d; if (!Inside(c) || drop.ContainsKey(c)) continue;
                    if (Math.Abs(c % N - k % N) > 1) continue;
                    if (ColNear(c, f - 3, f + 1.9f) || Excluded(c, f)) continue;
                    if (f - Below(c, f) < 12) continue;
                    bool roofed = false; float vf = float.NaN;
                    for (int t = 0; t < visN[c]; t++)
                    {
                        float v = visH[c * KV + t];
                        if (v > f + 2 && v <= f + 6) roofed = true;
                        if (MathF.Abs(v - f) <= 0.6f && (float.IsNaN(vf) || MathF.Abs(v - f) < MathF.Abs(vf - f))) vf = v;
                    }
                    if (roofed) drop[c] = (f, vf, k);
                }
            }
        int floorsAdded = 0, blockers = 0;
        void Emit(Vector3 c, Vector3[] t)
        {
            string tile = $"m60_{(int)MathF.Floor(c.X / 256 + 0.5f):00}_{(int)MathF.Floor(c.Z / 256 + 0.5f):00}_60";
            if (!tiles.Contains(tile)) tile = tiles.OrderBy(x => Vector2.Distance(new Vector2(int.Parse(x[4..6]) * 256, int.Parse(x[7..9]) * 256), new Vector2(c.X, c.Z))).First();
            var o = new Vector3(int.Parse(tile[4..6]) * 256, 0, int.Parse(tile[7..9]) * 256);
            if (!outTris.TryGetValue(tile, out var lst)) outTris[tile] = lst = new List<Vector3[]>();
            lst.Add(t.Select(v => v - o).ToArray());
        }
        foreach (var (c, (f, vf, from)) in drop)
        {
            var m = Ctr(c); float h = CS / 2;
            if (!float.IsNaN(vf))
            {
                var a0 = new Vector3(m.X - h, vf, m.Z - h); var a1 = new Vector3(m.X + h, vf, m.Z - h);
                var a2 = new Vector3(m.X + h, vf, m.Z + h); var a3 = new Vector3(m.X - h, vf, m.Z + h);
                Emit(m, new[] { a0, a2, a1 }); Emit(m, new[] { a0, a3, a2 }); floorsAdded++;
            }
            else
            {
                var e = (Ctr(from) + m) / 2; var dir = m - Ctr(from); var side = new Vector3(-dir.Z, 0, dir.X) / dir.Length() * h;
                var b0 = e - side + new Vector3(0, f - 0.5f, 0); var b1 = e + side + new Vector3(0, f - 0.5f, 0);
                var b2 = e + side + new Vector3(0, f + 2.5f, 0); var b3 = e - side + new Vector3(0, f + 2.5f, 0);
                Emit(e, new[] { b0, b1, b2 }); Emit(e, new[] { b0, b2, b3 }); blockers++;
            }
        }
        var seen = new HashSet<int>(); var clusters = new List<(int n, int fl, float x, float y, float z, float minx, float maxx, float minz, float maxz)>();
        foreach (var k0 in drop.Keys)
        {
            if (!seen.Add(k0)) continue;
            var st = new Stack<int>(); st.Push(k0); var mem = new List<int>();
            while (st.Count > 0)
            {
                int k = st.Pop(); mem.Add(k);
                foreach (var d in nb) { int c = k + d; if (d != 0 && drop.TryGetValue(c, out var fc) && MathF.Abs(fc.f - drop[k].f) < 1 && seen.Add(c)) st.Push(c); }
            }
            float sx = 0, sy = 0, sz = 0, a0 = 1e9f, a1 = -1e9f, b0 = 1e9f, b1 = -1e9f;
            foreach (var k in mem) { var q = Ctr(k); sx += q.X; sz += q.Z; sy += drop[k].f; a0 = MathF.Min(a0, q.X); a1 = MathF.Max(a1, q.X); b0 = MathF.Min(b0, q.Z); b1 = MathF.Max(b1, q.Z); }
            clusters.Add((mem.Count, mem.Count(k => !float.IsNaN(drop[k].vis)), sx / mem.Count, sy / mem.Count, sz / mem.Count, a0, a1, b0, b1));
        }
        Directory.CreateDirectory(outDir);
        using (var w = new StreamWriter(Path.Combine(outDir, "drops.tsv")))
        {
            w.WriteLine("cells\twith_visual_floor\tx\tfloor_y\tz\tminx\tmaxx\tminz\tmaxz");
            foreach (var c in clusters.OrderByDescending(c => c.n)) w.WriteLine($"{c.n}\t{c.fl}\t{c.x:F1}\t{c.y:F1}\t{c.z:F1}\t{c.minx:F1}\t{c.maxx:F1}\t{c.minz:F1}\t{c.maxz:F1}");
        }
        foreach (var (tile, lst) in outTris)
        {
            Directory.CreateDirectory(Path.Combine(outDir, tile));
            using var w = new BinaryWriter(File.Create(Path.Combine(outDir, tile, "walls.tris.f32")));
            foreach (var t in lst) foreach (var v in t) { w.Write(v.X); w.Write(v.Y); w.Write(v.Z); }
            Console.WriteLine($"WALL|{tile}|tris={lst.Count}");
        }
        using (var w = new StreamWriter(Path.Combine(outDir, "walls-by-material.tsv")))
            foreach (var kv in byMat.OrderByDescending(x => x.Value)) w.WriteLine($"{kv.Value}\t{kv.Key}");
        using (var w = new StreamWriter(Path.Combine(outDir, "walls-by-part.tsv")))
            foreach (var kv in byOwner.OrderByDescending(x => x.Value)) w.WriteLine($"{kv.Value}\t{kv.Key}");
        Console.WriteLine($"MKWALL|steep={steep.Count}|walls={taken}|excluded={excluded}|dropCells={drop.Count}|dropClusters={clusters.Count}|dropFloors={floorsAdded}|dropBlockers={blockers}|overflow={overF}/{overW}/{overV}");
        return 0;
    }
}
