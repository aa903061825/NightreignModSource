using System.Numerics;
using System.Reflection;
using HKLib.hk2018;
using HKLib.Serialization.hk2018.Binary;

static class Verify
{
    // verify <hkx> <tris.f32> [template.hkx]: read a generated extern-mesh hkx back, compare its triangles with the
    // list it was built from, walk the SIMD tree (every triangle in exactly one leaf slot, each slot box holds its
    // triangle / child boxes, empty slots inverted) and dump scalar fields next to the template's.
    public static int Run(string[] a)
    {
        a = a.Select(Path.GetFullPath).ToArray();
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        var (body, shape, geo, tree) = Load(a[0]);
        var fb = File.ReadAllBytes(a[1]); var fv = new float[fb.Length / 4]; Buffer.BlockCopy(fb, 0, fv, 0, fb.Length);
        int n = fv.Length / 9, err = 0;
        if (geo.m_triangles.Count != n) { Console.WriteLine($"COUNT {geo.m_triangles.Count} != {n}"); err++; }
        var vs = geo.m_vertices;
        Vector3 V(int i) => new(vs[i].X, vs[i].Y, vs[i].Z);
        for (int t = 0; t < Math.Min(n, geo.m_triangles.Count); t++)
        {
            var tr = geo.m_triangles[t];
            var p = new[] { V(tr.m_a), V(tr.m_b), V(tr.m_c) };
            for (int k = 0; k < 3; k++)
                if (Vector3.Distance(p[k], new Vector3(fv[t * 9 + k * 3], fv[t * 9 + k * 3 + 1], fv[t * 9 + k * 3 + 2])) > 1e-4f) { if (err++ < 5) Console.WriteLine($"TRI {t} differs"); }
        }
        var seen = new int[geo.m_triangles.Count];
        int nodes = 0, maxDepth = 0;
        float F(Vector4 v, int s) => s switch { 0 => v.X, 1 => v.Y, 2 => v.Z, _ => v.W };
        void Walk(int ni, int depth, Vector3 pl, Vector3 ph)
        {
            nodes++; maxDepth = Math.Max(maxDepth, depth);
            var nd = tree.m_nodes[ni];
            for (int s = 0; s < 4; s++)
            {
                var l = new Vector3(F(nd.m_lx, s), F(nd.m_ly, s), F(nd.m_lz, s));
                var h = new Vector3(F(nd.m_hx, s), F(nd.m_hy, s), F(nd.m_hz, s));
                if (l.X > h.X) { if (nd.m_data[s] != 0 || l.X != float.MaxValue) { if (err++ < 5) Console.WriteLine($"EMPTY slot bad node {ni}"); } continue; }
                if (l.X < pl.X - 1e-4f || l.Y < pl.Y - 1e-4f || l.Z < pl.Z - 1e-4f || h.X > ph.X + 1e-4f || h.Y > ph.Y + 1e-4f || h.Z > ph.Z + 1e-4f) { if (err++ < 5) Console.WriteLine($"BOX outside parent node {ni} slot {s}"); }
                uint d = nd.m_data[s];
                if (nd.m_isLeaf)
                {
                    if (d >= seen.Length) { if (err++ < 5) Console.WriteLine($"LEAF index {d} out of range"); continue; }
                    seen[d]++;
                    var tr = geo.m_triangles[(int)d];
                    foreach (var p in new[] { V(tr.m_a), V(tr.m_b), V(tr.m_c) })
                        if (p.X < l.X - 1e-4f || p.Y < l.Y - 1e-4f || p.Z < l.Z - 1e-4f || p.X > h.X + 1e-4f || p.Y > h.Y + 1e-4f || p.Z > h.Z + 1e-4f) { if (err++ < 5) Console.WriteLine($"TRI {d} outside its leaf box"); }
                }
                else
                {
                    if (d <= 1 || d >= tree.m_nodes.Count) { if (err++ < 5) Console.WriteLine($"CHILD {d} bad"); continue; }
                    Walk((int)d, depth + 1, l, h);
                }
            }
        }
        if (!tree.m_nodes[0].m_isLeaf) { Console.WriteLine("node 0 not a leaf"); err++; }
        Walk(1, 1, new Vector3(float.MinValue), new Vector3(float.MaxValue));
        int miss = seen.Count(x => x == 0), dup = seen.Count(x => x > 1);
        if (nodes != tree.m_nodes.Count - 1) { Console.WriteLine($"NODES reached {nodes} of {tree.m_nodes.Count - 1}"); err++; }
        Console.WriteLine($"{Path.GetFileName(a[0])} body={body.m_name} tris={geo.m_triangles.Count} verts={vs.Count} keyBits={shape.m_numShapeKeyBits} nodes={tree.m_nodes.Count} depth={maxDepth} missing={miss} dup={dup} errors={err + miss + dup}");
        if (a.Length > 2)
        {
            var (tb, ts, tg, tt) = Load(a[2]);
            Dump("body", body, tb); Dump("shape", shape, ts);
            Dump("bvdata", shape.m_boundingVolumeData, ts.m_boundingVolumeData); Dump("tree", tree, tt);
        }
        return err + miss + dup == 0 ? 0 : 1;
    }

    static void Dump(string tag, object x, object y)
    {
        for (var t = x.GetType(); t != null && t != typeof(object); t = t.BaseType)
            foreach (var f in t.GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly))
            {
                var vx = f.GetValue(x); var vy = f.GetValue(y);
                string S(object? v) => v switch { null => "null", System.Collections.ICollection c => $"[{c.Count}]", _ => v.ToString() ?? "" };
                if (vx is hkReferencedObject && vx is not string) { Console.WriteLine($"  {tag}.{f.Name} = {vx.GetType().Name} / {vy?.GetType().Name}"); continue; }
                string sx = S(vx), sy = S(vy);
                Console.WriteLine($"  {tag}.{f.Name} = {sx}{(sx == sy ? "" : $"   (template {sy})")}");
            }
    }

    static (hknpBodyCinfo, hknpExternMeshShape, hkGeometry, hkcdSimdTree) Load(string path)
    {
        var ser = new HavokBinarySerializer();
        var raw = File.ReadAllBytes(path);
        if (SoulsFormats.DCX.Is(raw)) raw = SoulsFormats.DCX.Decompress(raw).ToArray();
        var root = (hkRootLevelContainer)ser.Read(new MemoryStream(raw));
        var scene = (hknpPhysicsSceneData)root.m_namedVariants.Select(v => v.m_variant).First(v => v is hknpPhysicsSceneData);
        var body = scene.m_systemDatas[0].m_bodyCinfos[0];
        var shape = (hknpExternMeshShape)body.m_shape;
        var geo = ((hknpDefaultExternMeshShapeGeometry)shape.m_geometry).m_geometry;
        var tree = ((hknpExternMeshShapeData)shape.m_boundingVolumeData).m_simdTree;
        return (body, shape, geo, tree);
    }
}
