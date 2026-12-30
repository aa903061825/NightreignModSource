using System.Numerics;

static class Grid
{
    // mkgrid <grid prefix> <template.hkx> <outDir> <firstId> <maxTris> <minCluster m2> <mask dir> <tile>...
    // mask dir = mkroof output: only cells in its mask.u8 (visual top = a triangle of a structural material, no
    // foliage/cloth/water, facing up, within 0.35 m) count, so tree canopies and banners stay out. Without mask.u8
    // the cells under mkroof's selected triangles are used.
    // Collision for visual tops with nothing under them, built from the 0.5 m top-height grid instead of the visual
    // triangles: "bad" cells (visual top > collision top + 1 m, top < 300 m, not the sea m789296), clusters under
    // minCluster dropped; aligned quadtree blocks (32..1 cells) that one plane fits within 0.12 m become one quad;
    // single cells take the plane of their 3x3 bad neighbourhood when it fits, else stay flat. Blocks steeper than
    // |n.y| 0.3 are left out. Each block goes to the tile holding its centre, as tile-local triangles.
    public static int MkGrid(string[] a)
    {
        string pre = Path.GetFullPath(a[0]), tpl = Path.GetFullPath(a[1]), outDir = Path.GetFullPath(a[2]);
        int firstId = int.Parse(a[3]), maxTris = int.Parse(a[4]);
        // "<m2>a": small clusters stay when one of their cells borders a cell whose collision is within 0.6 m of its
        // visual top at a height step < 1 m (a roof edge or seam a player can walk onto), only isolated ones go
        bool rescue = a[5].EndsWith("a");
        float minCluster = float.Parse(a[5].TrimEnd('a'));
        string maskDir = Path.GetFullPath(a[6]);
        var tiles = a.Skip(7).Select(Path.GetFileName).ToArray();
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        const int N = 1200; const float X0 = 10580, Z0 = 9044, CS = 0.5f, TOL = 0.12f;
        var b0 = File.ReadAllBytes(pre + ".vis.f32"); var vis = new float[N * N]; Buffer.BlockCopy(b0, 0, vis, 0, b0.Length);
        var b1 = File.ReadAllBytes(pre + ".col.f32"); var col = new float[N * N]; Buffer.BlockCopy(b1, 0, col, 0, b1.Length);
        var own = File.ReadAllBytes(pre + ".own.i32"); var names = File.ReadAllLines(pre + ".names.txt");
        var bad = new bool[N * N];
        var why = new byte[N * N];  // cells left out: 1 not structural, 2 small cluster, 3 steep (written as reason.u8)
        for (int k = 0; k < N * N; k++)
        {
            if (float.IsNegativeInfinity(vis[k]) || vis[k] > 300) continue;
            int o = BitConverter.ToInt32(own, k * 4);
            if (o < 0 || names[o].Contains("|m789296|") || !names[o].EndsWith("|MapPiece")) continue;
            float c = float.IsNegativeInfinity(col[k]) ? -1e4f : col[k];
            if (vis[k] - c > 1.0f) bad[k] = true;
        }
        // ROOF_EXCL=<prefix>: updraft columns (scripts/updraft_excl.py, .lo/.hi height range per cell) get nothing
        var excl = Environment.GetEnvironmentVariable("ROOF_EXCL");
        if (!string.IsNullOrEmpty(excl))
        {
            var lb = File.ReadAllBytes(excl + ".lo.f32"); var elo = new float[N * N]; Buffer.BlockCopy(lb, 0, elo, 0, lb.Length);
            var hb = File.ReadAllBytes(excl + ".hi.f32"); var ehi = new float[N * N]; Buffer.BlockCopy(hb, 0, ehi, 0, hb.Length);
            int ex = 0;
            for (int k = 0; k < N * N; k++) if (bad[k] && vis[k] >= elo[k] && vis[k] <= ehi[k]) { bad[k] = false; why[k] = 4; ex++; }
            Console.WriteLine($"updraftExcluded={ex * CS * CS:F0}m2");
        }
        var mask = new bool[N * N];
        var mfile = Path.Combine(maskDir, "mask.u8");
        if (File.Exists(mfile)) { var mb = File.ReadAllBytes(mfile); for (int k = 0; k < N * N; k++) mask[k] = mb[k] != 0; }
        else foreach (var f in Directory.GetFiles(maskDir, "h*.tris.f32", SearchOption.AllDirectories))
        {
            string tn = Path.GetFileName(Path.GetDirectoryName(f)!);
            float ox = int.Parse(tn[4..6]) * 256, oz = int.Parse(tn[7..9]) * 256;
            var fb = File.ReadAllBytes(f); var fv = new float[fb.Length / 4]; Buffer.BlockCopy(fb, 0, fv, 0, fb.Length);
            for (int t = 0; t + 9 <= fv.Length; t += 9)
            {
                var p = new Vector3(fv[t] + ox, fv[t + 1], fv[t + 2] + oz); var q = new Vector3(fv[t + 3] + ox, fv[t + 4], fv[t + 5] + oz); var r = new Vector3(fv[t + 6] + ox, fv[t + 7], fv[t + 8] + oz);
                float minx = MathF.Min(p.X, MathF.Min(q.X, r.X)), maxx = MathF.Max(p.X, MathF.Max(q.X, r.X));
                float minz = MathF.Min(p.Z, MathF.Min(q.Z, r.Z)), maxz = MathF.Max(p.Z, MathF.Max(q.Z, r.Z));
                int i0 = Math.Max(0, (int)MathF.Ceiling((minx - X0) / CS - 0.5f)), i1 = Math.Min(N - 1, (int)MathF.Floor((maxx - X0) / CS - 0.5f));
                int j0 = Math.Max(0, (int)MathF.Ceiling((minz - Z0) / CS - 0.5f)), j1 = Math.Min(N - 1, (int)MathF.Floor((maxz - Z0) / CS - 0.5f));
                float d = (q.X - p.X) * (r.Z - p.Z) - (r.X - p.X) * (q.Z - p.Z);
                if (MathF.Abs(d) < 1e-9f) continue;
                for (int j = j0; j <= j1; j++)
                    for (int i = i0; i <= i1; i++)
                    {
                        float x = X0 + (i + 0.5f) * CS, z = Z0 + (j + 0.5f) * CS;
                        float u = ((q.X - x) * (r.Z - z) - (r.X - x) * (q.Z - z)) / d, v = ((r.X - x) * (p.Z - z) - (p.X - x) * (r.Z - z)) / d, w = 1 - u - v;
                        if (u < -1e-4f || v < -1e-4f || w < -1e-4f) continue;
                        float y = u * p.Y + v * q.Y + w * r.Y;
                        int k = j * N + i;
                        if (MathF.Abs(y - vis[k]) < 0.35f) mask[k] = true;
                    }
            }
        }
        int unmasked = 0;
        for (int k = 0; k < N * N; k++) if (bad[k] && !mask[k]) { bad[k] = false; unmasked++; why[k] = 1; }
        Console.WriteLine($"notStructural={unmasked * CS * CS:F0}m2");
        // drop small clusters (finials, pole tops, scattered decoration) — 8-connected, same-height steps allowed
        var lab = new int[N * N]; int nl = 0, dropped = 0, rescued = 0;
        for (int k = 0; k < N * N; k++)
        {
            if (!bad[k] || lab[k] != 0) continue;
            var q = new List<int> { k }; lab[k] = ++nl;
            for (int h = 0; h < q.Count; h++)
            {
                int c = q[h], ci = c % N, cj = c / N;
                for (int dj = -1; dj <= 1; dj++)
                    for (int di = -1; di <= 1; di++)
                    {
                        int i = ci + di, j = cj + dj;
                        if (i < 0 || j < 0 || i >= N || j >= N) continue;
                        int n = j * N + i;
                        if (bad[n] && lab[n] == 0 && MathF.Abs(vis[n] - vis[c]) < 1.5f) { lab[n] = nl; q.Add(n); }
                    }
            }
            bool walkIn = false;
            if (rescue && q.Count * CS * CS < minCluster)
                foreach (int c in q)
                {
                    int ci = c % N, cj = c / N;
                    for (int dj = -1; dj <= 1 && !walkIn; dj++)
                        for (int di = -1; di <= 1; di++)
                        {
                            int i = ci + di, j = cj + dj;
                            if (i < 0 || j < 0 || i >= N || j >= N) continue;
                            int n = j * N + i;
                            if (!float.IsNegativeInfinity(col[n]) && MathF.Abs(vis[n] - col[n]) < 0.6f && MathF.Abs(vis[n] - vis[c]) < 1.0f) { walkIn = true; break; }
                        }
                    if (walkIn) break;
                }
            if (walkIn) rescued += q.Count;
            else if (q.Count * CS * CS < minCluster) { foreach (int c in q) { bad[c] = false; why[c] = 2; } dropped += q.Count; }
        }
        int nbad = bad.Count(x => x);
        Console.WriteLine($"badCells={nbad} area={nbad * CS * CS:F0}m2 droppedSmall={dropped * CS * CS:F0}m2 keptSmallNextToWalkable={rescued * CS * CS:F0}m2");

        // plane fit y = A x + B z + C over cell centres (local coordinates around the block centre)
        bool Fit(IEnumerable<int> cells, float cx, float cz, out float A, out float B, out float C)
        {
            double sxx = 0, sxz = 0, szz = 0, sx = 0, sz = 0, sy = 0, sxy = 0, szy = 0; int n = 0;
            var pts = new List<(float x, float z, float y)>();
            foreach (int k in cells)
            {
                float x = X0 + (k % N + 0.5f) * CS - cx, z = Z0 + (k / N + 0.5f) * CS - cz, y = vis[k];
                pts.Add((x, z, y));
                sxx += x * x; sxz += x * z; szz += z * z; sx += x; sz += z; sy += y; sxy += x * y; szy += z * y; n++;
            }
            A = B = 0; C = n > 0 ? (float)(sy / n) : 0;
            if (n >= 3)
            {
                // normal equations, 3x3
                double[,] m = { { sxx, sxz, sx }, { sxz, szz, sz }, { sx, sz, n } };
                double[] r = { sxy, szy, sy };
                double det = m[0, 0] * (m[1, 1] * m[2, 2] - m[1, 2] * m[2, 1]) - m[0, 1] * (m[1, 0] * m[2, 2] - m[1, 2] * m[2, 0]) + m[0, 2] * (m[1, 0] * m[2, 1] - m[1, 1] * m[2, 0]);
                if (Math.Abs(det) > 1e-9)
                {
                    double D(int col)
                    {
                        var t = (double[,])m.Clone();
                        for (int i = 0; i < 3; i++) t[i, col] = r[i];
                        return t[0, 0] * (t[1, 1] * t[2, 2] - t[1, 2] * t[2, 1]) - t[0, 1] * (t[1, 0] * t[2, 2] - t[1, 2] * t[2, 0]) + t[0, 2] * (t[1, 0] * t[2, 1] - t[1, 1] * t[2, 0]);
                    }
                    A = (float)(D(0) / det); B = (float)(D(1) / det); C = (float)(D(2) / det);
                }
            }
            foreach (var p in pts) if (MathF.Abs(A * p.x + B * p.z + C - p.y) > TOL) return false;
            return true;
        }

        var quads = new List<(Vector3[] q, int tile)>();
        var used = new bool[N * N]; int outside = 0;
        void Emit(int i0, int j0, int size, float A, float B, float C, float cx, float cz)
        {
            if (1 / MathF.Sqrt(A * A + B * B + 1) < 0.3f)  // steeper than ~73°: wall, not a landing
            {
                for (int j = j0; j < j0 + size && j < N; j++) for (int i = i0; i < i0 + size && i < N; i++) why[j * N + i] = 3;
                return;
            }
            float xa = X0 + i0 * CS, xb = X0 + (i0 + size) * CS, za = Z0 + j0 * CS, zb = Z0 + (j0 + size) * CS;
            Vector3 P(float x, float z) => new(x, A * (x - cx) + B * (z - cz) + C, z);
            var q = new[] { P(xa, za), P(xb, za), P(xb, zb), P(xa, zb) };
            // tile whose 256 m square (centred on its origin) is nearest the block centre
            int ti = 0; float best = float.MaxValue;
            for (int t = 0; t < tiles.Length; t++)
            {
                float ox = int.Parse(tiles[t][4..6]) * 256, oz = int.Parse(tiles[t][7..9]) * 256;
                float dx = MathF.Max(0, MathF.Abs(cx - ox) - 128), dz = MathF.Max(0, MathF.Abs(cz - oz) - 128);
                if (dx * dx + dz * dz < best) { best = dx * dx + dz * dz; ti = t; }
            }
            if (best > 0) outside++;
            quads.Add((q, ti));
        }
        void Block(int i0, int j0, int size)
        {
            var cells = new List<int>();
            bool full = true, any = false;
            for (int j = j0; j < j0 + size && j < N; j++)
                for (int i = i0; i < i0 + size && i < N; i++)
                {
                    int k = j * N + i;
                    if (bad[k] && !used[k]) { cells.Add(k); any = true; } else full = false;
                }
            if (!any) return;
            float cx = X0 + (i0 + size / 2f) * CS, cz = Z0 + (j0 + size / 2f) * CS;
            if (full && size > 1 && Fit(cells, cx, cz, out var A, out var B, out var C))
            {
                foreach (int k in cells) used[k] = true;
                Emit(i0, j0, size, A, B, C, cx, cz);
                return;
            }
            if (size > 1)
            {
                int h = size / 2;
                Block(i0, j0, h); Block(i0 + h, j0, h); Block(i0, j0 + h, h); Block(i0 + h, j0 + h, h);
                return;
            }
            // single cell: plane of the bad 3x3 neighbourhood if it fits, else flat
            int k0 = cells[0], ci = k0 % N, cj = k0 / N;
            var nb = new List<int>();
            for (int dj = -1; dj <= 1; dj++)
                for (int di = -1; di <= 1; di++)
                {
                    int i = ci + di, j = cj + dj;
                    if (i < 0 || j < 0 || i >= N || j >= N) continue;
                    int n = j * N + i;
                    if (bad[n] && MathF.Abs(vis[n] - vis[k0]) < 0.6f) nb.Add(n);
                }
            used[k0] = true;
            if (nb.Count >= 4 && Fit(nb, cx, cz, out var A1, out var B1, out var C1)) Emit(i0, j0, 1, A1, B1, C1, cx, cz);
            else Emit(i0, j0, 1, 0, 0, vis[k0], cx, cz);
        }
        for (int j = 0; j < N; j += 32)
            for (int i = 0; i < N; i += 32)
                Block(i, j, 32);
        Console.WriteLine($"outsideTiles={outside} quads={quads.Count} by size: " + string.Join(" ", quads.GroupBy(q => MathF.Round(q.q[1].X - q.q[0].X, 1)).OrderBy(g => g.Key).Select(g => $"{g.Key}m:{g.Count()}")));

        Directory.CreateDirectory(outDir);
        File.WriteAllBytes(Path.Combine(outDir, "reason.u8"), why);
        int id = firstId;
        for (int ti = 0; ti < tiles.Length; ti++)
        {
            string tile = tiles[ti];
            var origin = new Vector3(int.Parse(tile[4..6]) * 256, 0, int.Parse(tile[7..9]) * 256);
            var tris = new List<Vector3[]>();
            foreach (var (q, t) in quads.Where(x => x.tile == ti))
            {
                // wind so the normal points up (same as the visual tops seen from above)
                tris.Add(new[] { q[0] - origin, q[2] - origin, q[1] - origin });
                tris.Add(new[] { q[0] - origin, q[3] - origin, q[2] - origin });
            }
            Console.WriteLine($"TILE|{tile}|tris={tris.Count}");
            for (int s0 = 0; s0 < tris.Count; s0 += maxTris)
            {
                var chunk = tris.Skip(s0).Take(maxTris).ToList();
                string dir = Path.Combine(outDir, tile);
                Directory.CreateDirectory(dir);
                Roof.WriteHit(tpl, chunk, Path.Combine(dir, $"h{id}.hkx"), $"h{id}");
                using (var w = new BinaryWriter(File.Create(Path.Combine(dir, $"h{id}.tris.f32"))))
                    foreach (var t in chunk) foreach (var v in t) { w.Write(v.X); w.Write(v.Y); w.Write(v.Z); }
                Console.WriteLine($"HIT|{tile}|h{id}|tris={chunk.Count}");
                id++;
            }
        }
        return 0;
    }
}
