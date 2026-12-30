using System.Globalization;

static class Reach
{
    // reach <dir> <up>: the search part of scripts/v16/reach.py (README 第 24 节). Inputs in <dir> (written by reach.py):
    //   node_cell.i32, node_y.f32 (standing points sorted by cell then height), occ.i64 (sorted cell*4096 + floor((y+200)/0.25)),
    //   node_reg.i32 (ER area hit index or -1), seeds.i32 (entrance), bigjumps.tsv (x y z jumpHeight, world),
    //   node_labok.u8 (optional, points allowed in the area labelling).
    // Grid as colnodes.py: 1920×1920, 0.5 m, origin 10360/8930, height bins from −200 m.
    // Outputs: stand.u8, reach.u8, lab1.i32, lab2.i32, gentle.u8 (walked to from the area hits without drops > 3 m).
    const int N = 1920; const double X0 = 10360, Z0 = 8930, CS = 0.5, YB = 0.25, Y0 = -200;
    static int[] cell = null!, cellStart = null!, occStart = null!; static float[] y = null!; static short[] occBin = null!;

    static int OccCount(int c, double lo, double hi)
    {
        int b0 = (int)Math.Floor((lo - Y0) / YB) + 1, b1 = (int)Math.Floor((hi - Y0) / YB);
        int s = occStart[c], e = occStart[c + 1], n = 0;
        for (int i = s; i < e; i++) { int b = occBin[i]; if (b > b1) break; if (b >= b0) n++; }
        return n;
    }

    static int TopBelow(int c, double h)
    {
        int best = -1;
        for (int i = cellStart[c]; i < cellStart[c + 1]; i++) { if (y[i] <= h) best = i; else break; }
        return best;
    }

    static (int, int)[] Off8 = null!, OffJ = null!;
    static bool[] stand = null!;

    static double maxDrop = double.PositiveInfinity;

    static void Step(int u, double up, double upj, List<int> outv)
    {
        int cx = cell[u] % N, cz = cell[u] / N; double f = y[u];
        for (int pass = 0; pass < 2; pass++)
        {
            var offs = pass == 0 ? Off8 : OffJ; double lim = pass == 0 ? up : upj;
            foreach (var (dx, dz) in offs)
            {
                int tx = cx + dx, tz = cz + dz;
                if (tx < 0 || tx >= N || tz < 0 || tz >= N) continue;
                int tc = tz * N + tx, v = TopBelow(tc, f + lim);
                if (v < 0 || !stand[v]) continue;
                double hi = Math.Max(f, y[v]);
                if (f - y[v] > maxDrop) continue;
                if (OccCount(tc, hi + 0.4, hi + 1.5) != 0) continue;
                if (pass == 1)
                {
                    int mc = (cz + dz / 2) * N + (cx + dx / 2);
                    if (OccCount(mc, f + 0.4, f + 1.5) != 0) continue;
                }
                outv.Add(v);
            }
        }
    }

    static bool IsEdge(int u)
    {
        int cx = cell[u] % N, cz = cell[u] / N; double f = y[u];
        foreach (var (dx, dz) in Off8)
        {
            int tx = cx + dx, tz = cz + dz;
            if (tx < 0 || tx >= N || tz < 0 || tz >= N) return true;
            int v = TopBelow(tz * N + tx, f + 0.6);
            if (v < 0 || y[v] < f - 1) return true;
        }
        return false;
    }

    // 跳下去能落到的点：水平距离 ≤ 2.5 + 7·√(2Δh/9.8)（冲刺跳水平 7 m/s，最多 15 m），落点 = 那格 f+1.2 以下最高的站立点，
    // 低于起跳点 1 m 以上；直线飞过去（起点、落点身体中心 +1 m）中途 ±0.5 m 内没有碰撞
    static void Air(int u, List<int> outv)
    {
        int cx = cell[u] % N, cz = cell[u] / N; double f = y[u]; const int R = 30;
        for (int dz = -R; dz <= R; dz++) for (int dx = -R; dx <= R; dx++)
            {
                int tx = cx + dx, tz = cz + dz;
                if (tx < 0 || tx >= N || tz < 0 || tz >= N) continue;
                double d = Math.Sqrt(dx * dx + dz * dz) * CS;
                if (d < 1.0 || d > 15) continue;
                int v = TopBelow(tz * N + tx, f + 1.2);
                if (v < 0 || !stand[v]) continue;
                double dh = f - y[v];
                if (dh < 1 || d > 2.5 + 7 * Math.Sqrt(2 * dh / 9.8)) continue;
                int n = (int)Math.Ceiling(d / 0.5); bool clear = true;
                for (int i = 1; i < n && clear; i++)
                {
                    double t = (double)i / n;
                    if (t * d < 0.75 || (1 - t) * d < 0.75) continue;
                    int sx = (int)Math.Floor(cx + 0.5 + dx * t), sz = (int)Math.Floor(cz + 0.5 + dz * t);
                    double sy = f + 1 + (y[v] - f) * t;
                    if (OccCount(sz * N + sx, sy - 0.5, sy + 0.5) != 0) clear = false;
                }
                if (clear) outv.Add(v);
            }
    }

    public static int Run(string[] a)
    {
        string dir = Path.GetFullPath(a[0]); double UP = double.Parse(a[1], CultureInfo.InvariantCulture);
        cell = Read<int>(Path.Combine(dir, "node_cell.i32")); y = Read<float>(Path.Combine(dir, "node_y.f32"));
        var reg = Read<int>(Path.Combine(dir, "node_reg.i32")); var ent = Read<int>(Path.Combine(dir, "seeds.i32"));
        var occ = Read<long>(Path.Combine(dir, "occ.i64"));
        int nn = cell.Length;
        cellStart = new int[N * N + 1];
        foreach (var c in cell) cellStart[c + 1]++;
        for (int i = 0; i < N * N; i++) cellStart[i + 1] += cellStart[i];
        occStart = new int[N * N + 1]; occBin = new short[occ.Length];
        for (int i = 0; i < occ.Length; i++) { int c = (int)(occ[i] / 4096); occStart[c + 1]++; occBin[i] = (short)(occ[i] % 4096); }
        for (int i = 0; i < N * N; i++) occStart[i + 1] += occStart[i];
        var o8 = new List<(int, int)>(); for (int dx = -1; dx <= 1; dx++) for (int dz = -1; dz <= 1; dz++) if (dx != 0 || dz != 0) o8.Add((dx, dz));
        Off8 = o8.ToArray();
        var oj = new SortedSet<(int, int)>();
        foreach (int r in new[] { 2, 3, 4, 5 }) for (int k = 0; k < 16; k++)
            { double an = k * Math.PI / 8; oj.Add(((int)Math.Round(r * Math.Cos(an), MidpointRounding.ToEven), (int)Math.Round(r * Math.Sin(an), MidpointRounding.ToEven))); }
        OffJ = oj.ToArray();
        stand = new bool[nn];
        for (int i = 0; i < nn; i++) stand[i] = OccCount(cell[i], y[i] + 0.4, y[i] + 1.5) == 0;
        // 1 reach
        var seeds = new List<int>(ent);
        for (int i = 0; i < nn; i++) if (reg[i] >= 0) seeds.Add(i);
        foreach (var line in File.ReadAllLines(Path.Combine(dir, "bigjumps.tsv")))
        {
            var p = line.Split('\t').Select(s => double.Parse(s, CultureInfo.InvariantCulture)).ToArray();
            double apex = p[1] + p[3] + 2; int r = (int)(40 / CS), ix = (int)((p[0] - X0) / CS), iz = (int)((p[2] - Z0) / CS);
            for (int gz = iz - r; gz <= iz + r; gz++) for (int gx = ix - r; gx <= ix + r; gx++)
                {
                    if (gx < 0 || gx >= N || gz < 0 || gz >= N || (gx - ix) * (gx - ix) + (gz - iz) * (gz - iz) > r * r) continue;
                    int v = TopBelow(gz * N + gx, apex); if (v >= 0) seeds.Add(v);
                }
        }
        var reach = new bool[nn]; var q = new Queue<int>(); var tmp = new List<int>();
        foreach (var s in seeds) if (stand[s] && !reach[s]) { reach[s] = true; q.Enqueue(s); }
        int airEdges = 0, airNew = 0;
        while (q.Count > 0)
        {
            int u = q.Dequeue(); tmp.Clear(); Step(u, UP, 1.2, tmp);
            foreach (var v in tmp) if (!reach[v]) { reach[v] = true; q.Enqueue(v); }
            // 从边上跳下去、空中飘：边上 = 相邻格往下 ≥ 1 m 或没有站立点
            if (!IsEdge(u)) continue;
            airEdges++; tmp.Clear(); Air(u, tmp);
            foreach (var v in tmp) if (!reach[v]) { reach[v] = true; q.Enqueue(v); airNew++; }
        }
        Console.WriteLine($"AIR|edges={airEdges}|new={airNew}");
        // 2 labels: walking only (up 1.0, jump 1.2), first two distinct areas in BFS order
        var lab1 = Enumerable.Repeat(-1, nn).ToArray(); var lab2 = Enumerable.Repeat(-1, nn).ToArray();
        var ql = new Queue<(int, int)>();
        // node_labok.u8 (optional): only these points take part (v16: points made only of our own fills = roofs ER never
        // let players reach; they keep drawing the whole town)
        string lp = Path.Combine(dir, "node_labok.u8");
        var labOk = File.Exists(lp) ? File.ReadAllBytes(lp).Select(b => b != 0).ToArray() : Enumerable.Repeat(true, nn).ToArray();
        for (int i = 0; i < nn; i++) if (reg[i] >= 0 && stand[i] && labOk[i]) { lab1[i] = reg[i]; ql.Enqueue((i, reg[i])); }
        while (ql.Count > 0)
        {
            var (u, L) = ql.Dequeue(); tmp.Clear(); Step(u, 1.0, 1.2, tmp);
            foreach (var v in tmp)
            {
                if (!labOk[v] || lab1[v] == L || lab2[v] == L) continue;
                if (lab1[v] < 0) { lab1[v] = L; ql.Enqueue((v, L)); }
                else if (lab2[v] < 0) { lab2[v] = L; ql.Enqueue((v, L)); }
            }
        }
        File.WriteAllBytes(Path.Combine(dir, "stand.u8"), stand.Select(b => (byte)(b ? 1 : 0)).ToArray());
        File.WriteAllBytes(Path.Combine(dir, "reach.u8"), reach.Select(b => (byte)(b ? 1 : 0)).ToArray());
        // 3 gentle.u8: walking from the area hits only (up 1.0, jump 1.2, never dropping more than 3 m per step, no updrafts,
        // no airborne moves) — floors the town uses as ground, as opposed to places you only get to by falling off it
        maxDrop = 3.0;
        var gentle = new bool[nn]; var qg = new Queue<int>();
        for (int i = 0; i < nn; i++) if (reg[i] >= 0 && stand[i]) { gentle[i] = true; qg.Enqueue(i); }
        while (qg.Count > 0)
        {
            int u = qg.Dequeue(); tmp.Clear(); Step(u, 1.0, 1.2, tmp);
            foreach (var v in tmp) if (!gentle[v]) { gentle[v] = true; qg.Enqueue(v); }
        }
        maxDrop = double.PositiveInfinity;
        File.WriteAllBytes(Path.Combine(dir, "gentle.u8"), gentle.Select(b => (byte)(b ? 1 : 0)).ToArray());
        Console.WriteLine($"GENTLE|reach={gentle.Count(b => b)}");
        Write(Path.Combine(dir, "lab1.i32"), lab1); Write(Path.Combine(dir, "lab2.i32"), lab2);
        Console.WriteLine($"REACH|nodes={nn}|stand={stand.Count(b => b)}|seeds={seeds.Count}|reach={reach.Count(b => b)}|labelled={lab1.Count(x => x >= 0)}|two={lab2.Count(x => x >= 0)}|jumpOffsets={OffJ.Length}");
        return 0;
    }

    static T[] Read<T>(string p) where T : struct => System.Runtime.InteropServices.MemoryMarshal.Cast<byte, T>(File.ReadAllBytes(p)).ToArray();
    static void Write<T>(string p, T[] v) where T : struct => File.WriteAllBytes(p, System.Runtime.InteropServices.MemoryMarshal.AsBytes(v.AsSpan()).ToArray());
}
