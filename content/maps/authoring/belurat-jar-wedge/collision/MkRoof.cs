using System.Numerics;
using HKLib.hk2018;
using HKLib.Serialization.hk2018.Binary;
using SoulsFormats;

static class Roof
{
    // mkroof <msbDir> <mapRoot> <grid prefix> <template.hkx> <outDir> <firstId> <maxTris> <tile>...
    // Collision for visual top surfaces that have none: every LOD0 triangle of a map piece that is the highest visual
    // surface (within 0.35 m) over a "bad" grid cell (visual top > collision top + 1 m, below 300 m, not the sea
    // m789296), with |n.y| >= 0.3. Triangles go to tile-local extern-mesh hkx files cloned from the template
    // (author's own Fate62 contact), <= maxTris each, ids firstId, firstId+1, ... in tile order.
    // Writes <outDir>/<tile>/h<id>.hkx (raw tagfile) and <outDir>/<tile>/h<id>.tris.f32, and <outDir>/mask.u8 (grid
    // cells whose visual top is a non-foliage triangle facing up, for mkgrid); prints a summary.
    public static int MkRoof(string[] a)
    {
        string msbDir = Path.GetFullPath(a[0]), mapRoot = string.Join(";", a[1].Split(';', StringSplitOptions.RemoveEmptyEntries).Select(Path.GetFullPath)), pre = Path.GetFullPath(a[2]), tpl = Path.GetFullPath(a[3]), outDir = Path.GetFullPath(a[4]);
        int firstId = int.Parse(a[5]), maxTris = int.Parse(a[6]);
        var tiles = a.Skip(7).Select(Path.GetFileName).ToArray();
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        const int N = 1200; const float X0 = 10580, Z0 = 9044, CS = 0.5f;
        var vis = ReadF(pre + ".vis.f32"); var col = ReadF(pre + ".col.f32");
        var own = File.ReadAllBytes(pre + ".own.i32"); var names = File.ReadAllLines(pre + ".names.txt");
        int Own(int k) => BitConverter.ToInt32(own, k * 4);
        var bad = new bool[N * N];
        int nbad = 0;
        for (int k = 0; k < N * N; k++)
        {
            if (float.IsNegativeInfinity(vis[k]) || vis[k] > 300) continue;
            int o = Own(k);
            if (o >= 0 && names[o].Contains("|m789296|")) continue;
            float c = float.IsNegativeInfinity(col[k]) ? -1e4f : col[k];
            if (vis[k] - c > 1.0f) { bad[k] = true; nbad++; }
        }
        Console.WriteLine($"badCells={nbad} area={nbad * CS * CS:F0}m2");
        int Cell(float x, float z)
        {
            int i = (int)MathF.Floor((x - X0) / CS), j = (int)MathF.Floor((z - Z0) / CS);
            return i < 0 || j < 0 || i >= N || j >= N ? -1 : j * N + i;
        }
        var skipMat = new[] { "tree", "leaf", "leaves", "foliage", "grass", "ivy", "plant", "speedtree", "cloth", "water", "fog", "sky" };
        const FLVER2.FaceSet.FSFlags skip = FLVER2.FaceSet.FSFlags.LodLevel1 | FLVER2.FaceSet.FSFlags.LodLevel2 | FLVER2.FaceSet.FSFlags.MotionBlur;
        int id = firstId;
        var mask = new byte[N * N];
        foreach (var tile in tiles)
        {
            var origin = new Vector3(int.Parse(tile[4..6]) * 256, 0, int.Parse(tile[7..9]) * 256);
            var msb = MSB_NR.Read(Path.Combine(msbDir, tile + ".msb.dcx"));
            var meshCache = new Dictionary<string, (List<Vector3[]> tris, string mats)>();
            var keep = new List<Vector3[]>();
            var perModel = new Dictionary<string, int>();
            foreach (var part in msb.Parts.MapPieces)
            {
                if (part.ModelName == "m789296") continue;
                if (!meshCache.TryGetValue(part.ModelName, out var mesh))
                {
                    // mapRoot may list several roots (';'), first hit wins
                    string file = mapRoot.Split(';').Select(r => Path.Combine(r, tile, $"{tile}_{part.ModelName.TrimStart('m')}.mapbnd.dcx")).FirstOrDefault(File.Exists) ?? Path.Combine(mapRoot.Split(';')[0], tile, $"{tile}_{part.ModelName.TrimStart('m')}.mapbnd.dcx");
                    var list = new List<Vector3[]>();
                    string mats = "";
                    if (File.Exists(file))
                    {
                        var bnd = BND4.Read(file);
                        var ff = bnd.Files.FirstOrDefault(f => f.Name.EndsWith(".flver", StringComparison.OrdinalIgnoreCase));
                        if (ff != null)
                        {
                            var fl = FLVER2.Read(ff.Bytes);
                            mats = string.Join(";", fl.Materials.Select(m => Path.GetFileNameWithoutExtension(m.MTD)).Distinct());
                            foreach (var m in fl.Meshes)
                            {
                                string mat = fl.Materials[m.MaterialIndex].MTD.ToLowerInvariant();
                                if (skipMat.Any(w => mat.Contains(w))) continue;
                                var fs = m.FaceSets.FirstOrDefault(x => (x.Flags & skip) == 0);
                                if (fs == null) continue;
                                var idx = fs.Triangulate(true);
                                for (int i = 0; i + 2 < idx.Count; i += 3)
                                    list.Add(new[] { m.Vertices[idx[i]].Position, m.Vertices[idx[i + 1]].Position, m.Vertices[idx[i + 2]].Position });
                            }
                        }
                    }
                    mesh = (list, mats);
                    meshCache[part.ModelName] = mesh;
                }
                if (mesh.tris.Count == 0) continue;
                var r = part.Rotation * (MathF.PI / 180);
                var M = Matrix4x4.CreateScale(part.Scale) * Matrix4x4.CreateRotationX(r.X) * Matrix4x4.CreateRotationZ(r.Z) *
                        Matrix4x4.CreateRotationY(r.Y) * Matrix4x4.CreateTranslation(part.Position + origin);
                int added = 0;
                foreach (var t in mesh.tris)
                {
                    var p = Vector3.Transform(t[0], M); var q = Vector3.Transform(t[1], M); var w = Vector3.Transform(t[2], M);
                    var n = Vector3.Cross(q - p, w - p);
                    float len = n.Length();
                    if (len < 1e-6f || MathF.Abs(n.Y) / len < 0.3f) continue;
                    // structural mask: every cell whose centre lies under this (non-foliage, facing up) triangle with the
                    // triangle within 0.35 m of the visual top there
                    {
                        float minx = MathF.Min(p.X, MathF.Min(q.X, w.X)), maxx = MathF.Max(p.X, MathF.Max(q.X, w.X));
                        float minz = MathF.Min(p.Z, MathF.Min(q.Z, w.Z)), maxz = MathF.Max(p.Z, MathF.Max(q.Z, w.Z));
                        int i0 = Math.Max(0, (int)MathF.Ceiling((minx - X0) / CS - 0.5f)), i1 = Math.Min(N - 1, (int)MathF.Floor((maxx - X0) / CS - 0.5f));
                        int j0 = Math.Max(0, (int)MathF.Ceiling((minz - Z0) / CS - 0.5f)), j1 = Math.Min(N - 1, (int)MathF.Floor((maxz - Z0) / CS - 0.5f));
                        float d = (q.X - p.X) * (w.Z - p.Z) - (w.X - p.X) * (q.Z - p.Z);
                        if (MathF.Abs(d) > 1e-9f)
                            for (int j = j0; j <= j1; j++)
                                for (int i = i0; i <= i1; i++)
                                {
                                    float x = X0 + (i + 0.5f) * CS, z = Z0 + (j + 0.5f) * CS;
                                    float u = ((q.X - x) * (w.Z - z) - (w.X - x) * (q.Z - z)) / d, v = ((w.X - x) * (p.Z - z) - (p.X - x) * (w.Z - z)) / d, bw = 1 - u - v;
                                    if (u < -1e-4f || v < -1e-4f || bw < -1e-4f) continue;
                                    int k = j * N + i;
                                    if (MathF.Abs(u * p.Y + v * q.Y + bw * w.Y - vis[k]) < 0.35f) mask[k] = 1;
                                }
                    }
                    var c = (p + q + w) / 3;
                    bool hit = false;
                    foreach (var s0 in new[] { c, Vector3.Lerp(c, p, 0.8f), Vector3.Lerp(c, q, 0.8f), Vector3.Lerp(c, w, 0.8f), (p + q) / 2, (q + w) / 2, (w + p) / 2 })
                    {
                        int k = Cell(s0.X, s0.Z);
                        if (k < 0 || !bad[k]) continue;
                        float y = p.Y - (n.X * (s0.X - p.X) + n.Z * (s0.Z - p.Z)) / n.Y;  // triangle plane at the sample
                        if (MathF.Abs(y - vis[k]) < 0.35f) { hit = true; break; }
                    }
                    if (!hit) continue;
                    keep.Add(new[] { p - origin, q - origin, w - origin });
                    added++;
                }
                if (added > 0)
                {
                    string key = part.ModelName + "\t" + mesh.mats;
                    perModel[key] = perModel.GetValueOrDefault(key) + added;
                }
            }
            foreach (var kv in perModel.OrderByDescending(x => x.Value).Take(15)) Console.WriteLine($"  {tile}\t{kv.Key}\t{kv.Value}");
            Console.WriteLine($"TILE|{tile}|tris={keep.Count}|models={perModel.Count}");
            // spatial order (64 m blocks) so each file is a compact patch, then chunks of maxTris
            keep = keep.OrderBy(t =>
            {
                var c = (t[0] + t[1] + t[2]) / 3 + origin;
                return (int)MathF.Floor((c.X - X0) / 64) * 100 + (int)MathF.Floor((c.Z - Z0) / 64);
            }).ToList();
            for (int s0 = 0; s0 < keep.Count; s0 += maxTris)
            {
                var chunk = keep.Skip(s0).Take(maxTris).ToList();
                string dir = Path.Combine(outDir, tile);
                Directory.CreateDirectory(dir);
                WriteHit(tpl, chunk, Path.Combine(dir, $"h{id}.hkx"), $"h{id}");
                using (var w = new BinaryWriter(File.Create(Path.Combine(dir, $"h{id}.tris.f32"))))
                    foreach (var t in chunk) foreach (var v in t) { w.Write(v.X); w.Write(v.Y); w.Write(v.Z); }
                Console.WriteLine($"HIT|{tile}|h{id}|tris={chunk.Count}");
                id++;
            }
        }
        Directory.CreateDirectory(outDir);
        File.WriteAllBytes(Path.Combine(outDir, "mask.u8"), mask);
        Console.WriteLine($"mask={mask.Count(x => x != 0) * CS * CS:F0}m2");
        return 0;
    }

    static float[] ReadF(string path) { var b = File.ReadAllBytes(path); var f = new float[b.Length / 4]; Buffer.BlockCopy(b, 0, f, 0, b.Length); return f; }

    // Template extern-mesh hkx with new triangles (3 vertices each, the template's material), a fresh 4-wide SIMD tree
    // (node 0 = empty sentinel, node 1 = root; inner slots hold node ids, leaf slots triangle ids; empty slots inverted)
    // and shape key bits = ceil(log2(triangles)) as in the author's files.
    public static void WriteHit(string tplPath, List<Vector3[]> tris, string outPath, string bodyName)
    {
        var ser = new HavokBinarySerializer();
        var root = (hkRootLevelContainer)ser.Read(tplPath);
        var scene = (hknpPhysicsSceneData)root.m_namedVariants.Select(v => v.m_variant).First(v => v is hknpPhysicsSceneData);
        if (scene.m_systemDatas.Count != 1 || scene.m_systemDatas[0].m_bodyCinfos.Count != 1) throw new Exception("template must have one body");
        var body = scene.m_systemDatas[0].m_bodyCinfos[0];
        var shape = (hknpExternMeshShape)body.m_shape;
        var geo = ((hknpDefaultExternMeshShapeGeometry)shape.m_geometry).m_geometry;
        int material = geo.m_triangles[0].m_material;
        geo.m_vertices.Clear(); geo.m_triangles.Clear();
        // Collision: bit-identical vertices are stored once (same triangles, same order, same tree;
        // only the vertex array shrinks — the old writer kept 3 private vertices per triangle)
        var vix = new Dictionary<Vector3, int>();
        int Vi(Vector3 v)
        {
            if (vix.TryGetValue(v, out int i)) return i;
            i = geo.m_vertices.Count; geo.m_vertices.Add(new Vector4(v, 1)); vix[v] = i; return i;
        }
        foreach (var t in tris)
            geo.m_triangles.Add(new hkGeometry.Triangle { m_a = Vi(t[0]), m_b = Vi(t[1]), m_c = Vi(t[2]), m_material = material });
        shape.m_numShapeKeyBits = (byte)Math.Max(1, (int)Math.Ceiling(Math.Log2(tris.Count)));
        var tree = ((hknpExternMeshShapeData)shape.m_boundingVolumeData).m_simdTree;
        tree.m_nodes.Clear();
        tree.m_isCompact = false;
        tree.m_nodes.Add(NewNode(true));
        var lo = tris.Select(t => Vector3.Min(t[0], Vector3.Min(t[1], t[2]))).ToArray();
        var hi = tris.Select(t => Vector3.Max(t[0], Vector3.Max(t[1], t[2]))).ToArray();
        // split off the first `take` items along the longest centroid axis (rest = the second group); child sizes are
        // whole subtrees (4^k) so leaves come out full
        List<List<int>> Split(List<int> items, int take)
        {
            if (items.Count <= take) return new() { items };
            Vector3 L = new(float.MaxValue), H = new(float.MinValue);
            foreach (int i in items) { var c = (lo[i] + hi[i]) / 2; L = Vector3.Min(L, c); H = Vector3.Max(H, c); }
            var e = H - L;
            Func<int, float> key = e.X >= e.Y && e.X >= e.Z ? i => lo[i].X + hi[i].X : e.Y >= e.Z ? i => lo[i].Y + hi[i].Y : i => lo[i].Z + hi[i].Z;
            var sorted = items.OrderBy(key).ToList();
            return new() { sorted.Take(take).ToList(), sorted.Skip(take).ToList() };
        }
        (Vector3, Vector3) Build(List<int> items, int nodeIndex)
        {
            var node = tree.m_nodes[nodeIndex];
            List<List<int>> groups;
            if (items.Count <= 4) { node.m_isLeaf = true; groups = items.Select(i => new List<int> { i }).ToList(); }
            else
            {
                node.m_isLeaf = false;
                int cap = 4; while (cap * 4 < items.Count) cap *= 4;
                groups = Split(items, 2 * cap).SelectMany(g => Split(g, cap)).Where(g => g.Count > 0).ToList();
            }
            Vector3 L = new(float.MaxValue), H = new(float.MinValue);
            for (int s = 0; s < 4; s++)
            {
                if (s >= groups.Count) { SetSlot(node, s, new(float.MaxValue), new(float.MinValue), 0); continue; }
                Vector3 l, h; uint data;
                if (node.m_isLeaf) { int i = groups[s][0]; l = lo[i]; h = hi[i]; data = (uint)i; }
                else
                {
                    int child = tree.m_nodes.Count;
                    tree.m_nodes.Add(NewNode(false));
                    (l, h) = Build(groups[s], child);
                    data = (uint)child;
                }
                SetSlot(node, s, l, h, data);
                L = Vector3.Min(L, l); H = Vector3.Max(H, h);
            }
            return (L, H);
        }
        tree.m_nodes.Add(NewNode(false));
        Build(Enumerable.Range(0, tris.Count).ToList(), 1);
        body.m_name = bodyName;
        using (var fs = File.Create(outPath)) ser.Write(root, fs);
    }

    static hkcdSimdTree.Node NewNode(bool emptyLeaf)
    {
        var n = new hkcdSimdTree.Node { m_isLeaf = emptyLeaf };  // m_data is a fixed uint[4]
        for (int s = 0; s < 4; s++) SetSlot(n, s, new(float.MaxValue), new(float.MinValue), 0);
        return n;
    }

    static void SetSlot(hkcdSimdTree.Node n, int s, Vector3 l, Vector3 h, uint data)
    {
        static Vector4 W(Vector4 v, int s, float x) { switch (s) { case 0: v.X = x; break; case 1: v.Y = x; break; case 2: v.Z = x; break; default: v.W = x; break; } return v; }
        n.m_lx = W(n.m_lx, s, l.X); n.m_hx = W(n.m_hx, s, h.X);
        n.m_ly = W(n.m_ly, s, l.Y); n.m_hy = W(n.m_hy, s, h.Y);
        n.m_lz = W(n.m_lz, s, l.Z); n.m_hz = W(n.m_hz, s, h.Z);
        n.m_data[s] = data;
    }
}
