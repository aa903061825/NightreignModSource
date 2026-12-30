// World-space triangles of every Collision part in some m60 tiles, decoded from the tiles' h hkxbhd with HKLib
// (hknpCompressedMeshShape: packed 11/11/10-bit section vertices + 21/21/22-bit shared vertices; quads split in two).
// usage: colgeom <msbDir> <mapRoot (…/map/m60)> <out.bin> <out.tsv> <tile>...
//   out.bin: per triangle 9 float32 (world xyz ×3) + int32 part row; out.tsv: row, tile, part, model, hitFilter
using System.Numerics;
using System.Reflection;
using HKLib.hk2018;
using HKLib.Serialization.hk2018.Binary;
using SoulsFormats;

static class C
{
    static int Main(string[] a)
    {
        if (a[0] == "top") return Top(a.Skip(1).ToArray());
        if (a[0] == "probe") return Probe(a.Skip(1).ToArray());
        if (a[0] == "mkroof") return Roof.MkRoof(a.Skip(1).ToArray());
        if (a[0] == "mkgrid") return Grid.MkGrid(a.Skip(1).ToArray());
        if (a[0] == "mklayer") return Layer.MkLayer(a.Skip(1).ToArray());
        if (a[0] == "mkwall") return Wall.Run(a.Skip(1).ToArray());
        if (a[0] == "verify") return Verify.Run(a.Skip(1).ToArray());
        if (a[0] == "bxfadd") return Bxf.Add(a.Skip(1).ToArray());
        if (a[0] == "bxfget") return Bxf.Get(a.Skip(1).ToArray());
        if (a[0] == "mats") return Mats.Run(a.Skip(1).ToArray());
        if (a[0] == "assetcol") return AssetCol.Run(a.Skip(1).ToArray());
        if (a[0] == "bndlist") return BndList.Run(a.Skip(1).ToArray());
        if (a[0] == "bndget") return BndGet.Run(a.Skip(1).ToArray());
        if (a[0] == "meshbb") return MeshBB.Run(a.Skip(1).ToArray());
        if (a[0] == "mkhit") return MkHit.Run(a.Skip(1).ToArray());
        if (a[0] == "matadd") return MatAdd.Run(a.Skip(1).ToArray());
        if (a[0] == "flvport") return FlvPort.Run(a.Skip(1).ToArray());
        if (a[0] == "tpfinfo") return TpfInfo.Run(a.Skip(1).ToArray());
        if (a[0] == "matdump") return MatDump.Run(a.Skip(1).ToArray());
        if (a[0] == "flvcmp") return FlvCmp.Run(a.Skip(1).ToArray());
        if (a[0] == "mattex") return MatTex.Run(a.Skip(1).ToArray());
        if (a[0] == "reach") return Reach.Run(a.Skip(1).ToArray());
        if (a[0] == "seal") return Seal.Run(a.Skip(1).ToArray());
        if (a[0] == "hkinfo") return HkInfo.Run(a.Skip(1).ToArray());
        a = a.Select(x => string.Join(";", x.Split(';', StringSplitOptions.RemoveEmptyEntries).Select(Path.GetFullPath))).ToArray();  // ';' lists: each root
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);  // SoulsFormats looks for oo2core in the current directory
        string msbDir = a[0], mapRoot = a[1];
        using var bin = new BinaryWriter(File.Create(a[2]));
        using var tsv = new StreamWriter(a[3]) { NewLine = "\n" };
        tsv.WriteLine("row\ttile\tpart\tmodel\thitFilter\tshape");
        int row = 0, badModels = 0;
        long tris = 0;
        foreach (var tile in a.Skip(4).Select(Path.GetFileName))
        {
            var origin = new Vector3(int.Parse(tile[4..6]) * 256, 0, int.Parse(tile[7..9]) * 256);
            var msb = MSB_NR.Read(Path.Combine(msbDir, tile + ".msb.dcx"));
            // mapRoot may list several roots (';'): the first holding this tile's h binder wins
            string dir = mapRoot.Split(';', StringSplitOptions.RemoveEmptyEntries).Select(r => Path.Combine(r, tile)).First(d => File.Exists(Path.Combine(d, "h" + tile[1..] + ".hkxbhd")));
            var bxf = BXF4.Read(Path.Combine(dir, "h" + tile[1..] + ".hkxbhd"), Path.Combine(dir, "h" + tile[1..] + ".hkxbdt"));
            var ser = new HavokBinarySerializer();
            var comp = bxf.Files.FirstOrDefault(f => f.Name.EndsWith(".compendium.dcx"));
            if (comp != null) ser.LoadCompendium(new MemoryStream(DCX.Decompress(comp.Bytes).ToArray()));
            var cache = new Dictionary<string, List<Vector3[]>>();
            var kinds = new Dictionary<string, string>();  // model -> body shape types (extern / compressed / ...), '+'-joined
            foreach (var part in msb.Parts.Collisions)
            {
                string id = part.ModelName[1..];
                if (!cache.TryGetValue(id, out var local))
                {
                    local = new();
                    var f = bxf.Files.FirstOrDefault(x => x.Name.EndsWith("_" + id + ".hkx.dcx"));
                    if (f == null) { Console.WriteLine($"MISSING|{tile}|{part.ModelName}"); badModels++; }
                    else
                    {
                        try
                        {
                            var objs = ser.ReadAllObjects(new MemoryStream(DCX.Decompress(f.Bytes).ToArray())).ToList();
                            kinds[id] = string.Join("+", objs.OfType<hknpPhysicsSystemData>().SelectMany(x => x.m_bodyCinfos)
                                .Select(b => b.m_shape switch { hknpExternMeshShape => "extern", hknpCompressedMeshShape => "compressed", null => "null", var o => o.GetType().Name })
                                .Distinct().OrderBy(x => x));
                            foreach (var sys in objs.OfType<hknpPhysicsSystemData>())
                                foreach (var b in sys.m_bodyCinfos)
                                {
                                    var xf = Matrix4x4.CreateFromQuaternion(b.m_orientation) * Matrix4x4.CreateTranslation(b.m_position.X, b.m_position.Y, b.m_position.Z);
                                    Shape(b.m_shape, xf, local, tile + "/" + part.ModelName);
                                }
                        }
                        catch (Exception e) { Console.WriteLine($"FAIL|{tile}|{part.ModelName}|{e.GetType().Name}: {e.Message}"); badModels++; }
                    }
                    cache[id] = local;
                }
                var r = part.Rotation * (MathF.PI / 180);
                var M = Matrix4x4.CreateRotationX(r.X) * Matrix4x4.CreateRotationZ(r.Z) *
                        Matrix4x4.CreateRotationY(r.Y) * Matrix4x4.CreateTranslation(part.Position + origin);
                foreach (var t in local)
                {
                    foreach (var v in t)
                    {
                        var w = Vector3.Transform(v, M);
                        bin.Write(w.X); bin.Write(w.Y); bin.Write(w.Z);
                    }
                    bin.Write(row);
                    tris++;
                }
                tsv.WriteLine($"{row}\t{tile}\t{part.Name}\t{part.ModelName}\t{part.HitFilterID}\t{kinds.GetValueOrDefault(id, "")}");
                row++;
            }
            Console.WriteLine($"TILE|{tile}|parts={msb.Parts.Collisions.Count}|models={cache.Count}|emptyModels={cache.Count(kv => kv.Value.Count == 0)}");
        }
        Console.WriteLine($"DONE|parts={row}|tris={tris}|badModels={badModels}");
        return 0;
    }

    // top <visual.obj> <collision.bin> <out prefix> <x0> <z0> <cells> <cell m>
    // Highest visual surface and highest collision surface per grid cell (world X/Z), plus which OBJ object owns the
    // visual top. Writes <prefix>.vis.f32, <prefix>.col.f32, <prefix>.own.i32 (row-major, z rows) and <prefix>.names.txt.
    static int Top(string[] a)
    {
        string objPath = a[0], binPath = a[1], pre = a[2];
        float x0 = float.Parse(a[3]), z0 = float.Parse(a[4]), cs = float.Parse(a[6]);
        int n = int.Parse(a[5]);
        var vis = new float[n * n]; var col = new float[n * n]; var own = new int[n * n];
        Array.Fill(vis, float.NegativeInfinity); Array.Fill(col, float.NegativeInfinity); Array.Fill(own, -1);
        void Raster(Vector3 p, Vector3 q, Vector3 r, float[] g, int owner)
        {
            float minx = MathF.Min(p.X, MathF.Min(q.X, r.X)), maxx = MathF.Max(p.X, MathF.Max(q.X, r.X));
            float minz = MathF.Min(p.Z, MathF.Min(q.Z, r.Z)), maxz = MathF.Max(p.Z, MathF.Max(q.Z, r.Z));
            int i0 = Math.Max(0, (int)MathF.Ceiling((minx - x0) / cs - 0.5f)), i1 = Math.Min(n - 1, (int)MathF.Floor((maxx - x0) / cs - 0.5f));
            int j0 = Math.Max(0, (int)MathF.Ceiling((minz - z0) / cs - 0.5f)), j1 = Math.Min(n - 1, (int)MathF.Floor((maxz - z0) / cs - 0.5f));
            if (i0 > i1 || j0 > j1) return;
            float d = (q.X - p.X) * (r.Z - p.Z) - (r.X - p.X) * (q.Z - p.Z);
            if (MathF.Abs(d) < 1e-9f) return;  // vertical in plan view
            for (int j = j0; j <= j1; j++)
                for (int i = i0; i <= i1; i++)
                {
                    float x = x0 + (i + 0.5f) * cs, z = z0 + (j + 0.5f) * cs;
                    float u = ((q.X - x) * (r.Z - z) - (r.X - x) * (q.Z - z)) / d;
                    float v = ((r.X - x) * (p.Z - z) - (p.X - x) * (r.Z - z)) / d;
                    float w = 1 - u - v;
                    if (u < -1e-4f || v < -1e-4f || w < -1e-4f) continue;
                    float y = u * p.Y + v * q.Y + w * r.Y;
                    int k = j * n + i;
                    if (y > g[k]) { g[k] = y; if (owner >= 0) own[k] = owner; }
                }
        }
        // collision triangles
        using (var br = new BinaryReader(File.OpenRead(binPath)))
        {
            long count = br.BaseStream.Length / 40;
            for (long t = 0; t < count; t++)
            {
                var f = new float[9];
                for (int k = 0; k < 9; k++) f[k] = br.ReadSingle();
                br.ReadInt32();
                Raster(new Vector3(f[0], f[1], f[2]), new Vector3(f[3], f[4], f[5]), new Vector3(f[6], f[7], f[8]), col, -1);
            }
        }
        // visual OBJ (global vertex numbering, "o name" groups)
        var names = new List<string>();
        var verts = new List<Vector3>(1 << 24);
        int cur = -1;
        foreach (var line in File.ReadLines(objPath))
        {
            if (line.Length < 2) continue;
            if (line[0] == 'v' && line[1] == ' ')
            {
                var sp = line.AsSpan(2);
                int a1 = sp.IndexOf(' '); var r1 = sp[(a1 + 1)..]; int a2 = r1.IndexOf(' ');
                verts.Add(new Vector3(float.Parse(sp[..a1]), float.Parse(r1[..a2]), float.Parse(r1[(a2 + 1)..])));
            }
            else if (line[0] == 'f')
            {
                var sp = line.AsSpan(2);
                int a1 = sp.IndexOf(' '); var r1 = sp[(a1 + 1)..]; int a2 = r1.IndexOf(' ');
                int ia = int.Parse(sp[..a1]) - 1, ib = int.Parse(r1[..a2]) - 1, ic = int.Parse(r1[(a2 + 1)..]) - 1;
                Raster(verts[ia], verts[ib], verts[ic], vis, cur);
            }
            else if (line[0] == 'o') { names.Add(line[2..]); cur = names.Count - 1; }
        }
        void Save(string path, float[] g) { using var w = new BinaryWriter(File.Create(path)); foreach (var x in g) w.Write(x); }
        Save(pre + ".vis.f32", vis); Save(pre + ".col.f32", col);
        using (var w = new BinaryWriter(File.Create(pre + ".own.i32"))) foreach (var x in own) w.Write(x);
        File.WriteAllLines(pre + ".names.txt", names);
        Console.WriteLine($"TOP|cells={n}x{n}|objects={names.Count}|verts={verts.Count}");
        return 0;
    }

    // probe <hkx> [roundtrip out]: bodies, shapes, extern-mesh fields; with an out path, write it back unchanged
    static int Probe(string[] a)
    {
        var ser = new HavokBinarySerializer();
        var raw = File.ReadAllBytes(a[0]);
        if (DCX.Is(raw)) raw = DCX.Decompress(raw).ToArray();
        var objs = ser.ReadAllObjects(new MemoryStream(raw)).ToList();
        Console.WriteLine($"objects={objs.Count} types={string.Join(",", objs.Select(o => o.GetType().Name).Distinct())}");
        foreach (var sys in objs.OfType<hknpPhysicsSystemData>())
            foreach (var b in sys.m_bodyCinfos)
            {
                Console.WriteLine($"body name={b.m_name} pos={b.m_position} rot={b.m_orientation} filter={b.m_collisionFilterInfo} mat={b.m_materialId} motion={b.m_motionType} quality={b.m_qualityId} shape={b.m_shape?.GetType().Name}");
                if (b.m_shape is hknpExternMeshShape e && e.m_geometry is hknpDefaultExternMeshShapeGeometry g)
                {
                    var bv = e.m_boundingVolumeData;
                    Console.WriteLine($"  extern verts={g.m_geometry.m_vertices.Count} tris={g.m_geometry.m_triangles.Count} mats={string.Join(",", g.m_geometry.m_triangles.Select(t => t.m_material).Distinct())} keyBits={e.m_numShapeKeyBits} flags={e.m_flags} radius={e.m_convexRadius} tagInfo={e.m_shapeTagCodecInfo} useMatTag={g.m_useTriangleMaterialAsShapeTag} bv={bv?.GetType().Name} matTable={e.m_materialTable?.GetType().Name} props={e.m_properties?.GetType().Name} dispatch={e.m_dispatchType} type={e.m_type} userData={e.m_userData}");
                    var f0 = g.m_geometry.m_vertices.Take(3).Select(v => v.ToString());
                    Console.WriteLine($"  v0..2 {string.Join(" ", f0)}");
                }
            }
        if (a.Length > 1)
        {
            var root = ser.Read(new MemoryStream(raw));
            using (var fs = File.Create(a[1])) ser.Write(root, fs);
            var back = File.ReadAllBytes(a[1]);
            Console.WriteLine($"roundtrip bytes {raw.Length} -> {back.Length} identical={raw.AsSpan().SequenceEqual(back)}");
        }
        return 0;
    }

    public static void ShapeTris(hknpShape s, Matrix4x4 xf, List<Vector3[]> outTris, string who) => Shape(s, xf, outTris, who);

    static void Shape(hknpShape s, Matrix4x4 xf, List<Vector3[]> outTris, string who)
    {
        switch (s)
        {
            case hknpCompressedMeshShape cms:
                Tree(((hknpCompressedMeshShapeData)cms.m_data).m_meshTree, xf, outTris, who);
                break;
            case hknpCompoundShape cs:
                foreach (var el in cs.m_instances.m_elements)
                {
                    var inst = el.GetType().GetFields().Select(fi => fi.GetValue(el)).OfType<hknpShapeInstance>().FirstOrDefault()
                               ?? (object)el as hknpShapeInstance;
                    if (inst == null || inst.m_shape == null) continue;
                    var sc = Matrix4x4.CreateScale(inst.m_scale.X, inst.m_scale.Y, inst.m_scale.Z);
                    Shape(inst.m_shape, sc * inst.m_transform * xf, outTris, who);
                }
                break;
            case hknpExternMeshShape ems when ems.m_geometry is hknpDefaultExternMeshShapeGeometry g:
                var vs = g.m_geometry.m_vertices;
                foreach (var t in g.m_geometry.m_triangles)
                {
                    Vector3 P(int i) => Vector3.Transform(new Vector3(vs[i].X, vs[i].Y, vs[i].Z), xf);
                    outTris.Add(new[] { P(t.m_a), P(t.m_b), P(t.m_c) });
                }
                break;
            case hknpConvexPolytopeShape cps:
            {
                // convex hull from its vertices: fan every face (faces index into m_indices -> vertices)
                var vv = cps.m_vertices;
                foreach (var f in cps.m_faces)
                {
                    var ff = f.GetType().GetFields();
                    int first = Convert.ToInt32(ff.First(x => x.Name == "m_firstIndex").GetValue(f));
                    int n = Convert.ToInt32(ff.First(x => x.Name == "m_numIndices").GetValue(f));
                    Vector3 Q(int k) { var v = vv[cps.m_indices[first + k]]; return Vector3.Transform(new Vector3(v.X, v.Y, v.Z), xf); }
                    for (int k = 1; k + 1 < n; k++) outTris.Add(new[] { Q(0), Q(k), Q(k + 1) });
                }
                break;
            }
            default:
                Console.WriteLine($"SHAPE|{who}|{s?.GetType().Name}");
                break;
        }
    }

    static void Tree(hknpCompressedMeshShapeTree t, Matrix4x4 xf, List<Vector3[]> outTris, string who)
    {
        var dmin = t.m_domain.m_min; var dmax = t.m_domain.m_max;
        var ext = new Vector3(dmax.X - dmin.X, dmax.Y - dmin.Y, dmax.Z - dmin.Z);
        var lo = new Vector3(float.MaxValue); var hi = new Vector3(float.MinValue);
        foreach (var s in t.m_sections)
        {
            var p = s.m_codecParms;
            Vector3 V(int idx)
            {
                if (idx < s.m_numPackedVertices)
                {
                    uint v = t.m_packedVertices[(int)s.m_firstPackedVertexIndex + idx];
                    return new Vector3((v & 0x7FF) * p[3] + p[0], ((v >> 11) & 0x7FF) * p[4] + p[1], ((v >> 22) & 0x3FF) * p[5] + p[2]);
                }
                int k = t.m_sharedVerticesIndex[(int)s.m_firstSharedVertexIndex + idx - s.m_numPackedVertices];
                ulong u = t.m_sharedVertices[k];
                return new Vector3(dmin.X + (u & 0x1FFFFF) * ext.X / 0x1FFFFF, dmin.Y + ((u >> 21) & 0x1FFFFF) * ext.Y / 0x1FFFFF,
                                   dmin.Z + ((u >> 42) & 0x3FFFFF) * ext.Z / 0x3FFFFF);
            }
            for (int k = 0; k < s.m_numPrimitives; k++)
            {
                var ind = t.m_primitives[(int)s.m_firstPrimitiveIndex + k].m_indices;
                var a = V(ind[0]); var b = V(ind[1]); var c = V(ind[2]);
                foreach (var q in new[] { a, b, c }) { lo = Vector3.Min(lo, q); hi = Vector3.Max(hi, q); }
                outTris.Add(new[] { Vector3.Transform(a, xf), Vector3.Transform(b, xf), Vector3.Transform(c, xf) });
                if (ind[3] != ind[2])
                {
                    var d = V(ind[3]);
                    lo = Vector3.Min(lo, d); hi = Vector3.Max(hi, d);
                    outTris.Add(new[] { Vector3.Transform(a, xf), Vector3.Transform(c, xf), Vector3.Transform(d, xf) });
                }
            }
        }
        // decoded vertices must sit inside the tree domain (small tolerance for the section codec rounding)
        const float tol = 0.05f;
        if (lo.X < dmin.X - tol || lo.Y < dmin.Y - tol || lo.Z < dmin.Z - tol || hi.X > dmax.X + tol || hi.Y > dmax.Y + tol || hi.Z > dmax.Z + tol)
            Console.WriteLine($"DOMAIN|{who}|decoded {lo}..{hi} domain {dmin}..{dmax}");
    }
}

