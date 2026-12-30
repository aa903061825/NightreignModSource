static class Seal
{
    // seal <occ.i64> <query.i64> <out.u8>: which occupied cells touch open air (README 第 24 节).
    // occ = sorted cell*4096 + floor((y+200)/0.25) of every collision triangle (colnodes.py); free space per column = runs of
    // empty bins between occupied ones (plus below the lowest and above the highest). Air = every free run connected to
    // the sky (each column's top run) through runs of 4-neighbour columns that share at least one bin. Leaky collision only
    // lets more air in, so anything not reached is sealed in for sure.
    // query: cell*4096 + bin of sample points on triangles; out = 1 when the bin right above/below in the same column, or
    // the same bin in a 4-neighbour column, is air.
    const int N = 1920, LO = -1, HI = 4096;  // grid of colnodes.py

    public static int Run(string[] a)
    {
        var occ = System.Runtime.InteropServices.MemoryMarshal.Cast<byte, long>(File.ReadAllBytes(a[0])).ToArray();
        var qry = System.Runtime.InteropServices.MemoryMarshal.Cast<byte, long>(File.ReadAllBytes(a[1])).ToArray();
        var colStart = new int[N * N + 1];
        // free runs per column
        var lo = new List<short>(); var hi = new List<short>();
        int k = 0;
        for (int c = 0; c < N * N; c++)
        {
            colStart[c] = lo.Count;
            int prev = LO - 1;  // last occupied bin
            while (k < occ.Length && occ[k] / 4096 == c)
            {
                int b = (int)(occ[k] % 4096);
                if (b > prev + 1) { lo.Add((short)(prev + 1)); hi.Add((short)(b - 1)); }
                prev = b; k++;
            }
            lo.Add((short)(prev + 1)); hi.Add((short)HI);
        }
        colStart[N * N] = lo.Count;
        int nr = lo.Count;
        var air = new bool[nr];
        var q = new Queue<int>();
        for (int c = 0; c < N * N; c++) { int r = colStart[c + 1] - 1; air[r] = true; q.Enqueue(r); }
        var rcol = new int[nr];
        for (int c = 0; c < N * N; c++) for (int r = colStart[c]; r < colStart[c + 1]; r++) rcol[r] = c;
        while (q.Count > 0)
        {
            int r = q.Dequeue(), c = rcol[r], cx = c % N, cz = c / N;
            foreach (var (dx, dz) in new[] { (1, 0), (-1, 0), (0, 1), (0, -1) })
            {
                int tx = cx + dx, tz = cz + dz;
                if (tx < 0 || tx >= N || tz < 0 || tz >= N) continue;
                int t = tz * N + tx;
                for (int s = colStart[t]; s < colStart[t + 1]; s++)
                {
                    if (lo[s] > hi[r]) break;
                    if (hi[s] < lo[r] || air[s]) continue;
                    air[s] = true; q.Enqueue(s);
                }
            }
        }
        int RunAt(int c, int b)
        {
            int s = colStart[c], e = colStart[c + 1] - 1;
            while (s <= e) { int m = (s + e) / 2; if (hi[m] < b) s = m + 1; else if (lo[m] > b) e = m - 1; else return m; }
            return -1;
        }
        bool IsAir(int c, int b) { int r = RunAt(c, b); return r >= 0 && air[r]; }
        var outb = new byte[qry.Length];
        int exposed = 0;
        for (int i = 0; i < qry.Length; i++)
        {
            int c = (int)(qry[i] / 4096), b = (int)(qry[i] % 4096), cx = c % N, cz = c / N;
            bool e = IsAir(c, b + 1) || IsAir(c, b - 1);
            if (!e) foreach (var (dx, dz) in new[] { (1, 0), (-1, 0), (0, 1), (0, -1) })
                {
                    int tx = cx + dx, tz = cz + dz;
                    if (tx < 0 || tx >= N || tz < 0 || tz >= N) { e = true; break; }
                    if (IsAir(tz * N + tx, b)) { e = true; break; }
                }
            outb[i] = (byte)(e ? 1 : 0); exposed += outb[i];
        }
        File.WriteAllBytes(a[2], outb);
        Console.WriteLine($"SEAL|runs={nr}|air={air.Count(x => x)}|queries={qry.Length}|exposed={exposed}");
        return 0;
    }
}
