// Map tile tools on SoulsFormats (Belurat performance pass; README sections 9–10). Paths may be @listfiles.
//   stats <msb.dcx> <tileDir|-> <out.tsv> [assetRoots]   one row per part with its model's FLVER numbers
//   flver <file.dcx>...                    FLVER numbers (+ vertex / index bytes) of mapbnd / geombnd / loose flvers
//   props <msb.dcx> <out.tsv>              every field of map pieces and assets
//   allprops <msb.dcx> <out.tsv> [er]      every field of every entry (er = ER MSBE)
//   erlight <er msbe> <er light dir> <nr template light dir> <plan.tsv> <msb dir> <out root>   ER GI volumes -> m60 tiles
//   trim <msb.dcx> <tileDir> <minSize> <out.msb.dcx> <report.tsv>   drop map pieces under minSize metres
//   striplod[-noop] <outDir> <mapbnd>...   drop LOD1/LOD2 face sets identical to LOD0
//   krak <file.dcx>...                     rewrite DFLT DCX as KRAK
// Build: Tools/Nightreign-Regulation-CLI/deps/dotnet/dotnet.exe build -c Release -o ../../build/msbtool
using System.Globalization;
using System.Numerics;
using SoulsFormats;

static class P
{
    record FStat(int Meshes, long Tri0, long Tri1, long Tri2, long Verts, int Mats, int NoLodMeshes, Vector3 Size);

    static FStat Stat(FLVER2 f)
    {
        long t0 = 0, t1 = 0, t2 = 0, v = 0; int noLod = 0;
        foreach (var m in f.Meshes)
        {
            v += m.Vertices.Count;
            bool lod = false;
            foreach (var fs in m.FaceSets)
            {
                if ((fs.Flags & FLVER2.FaceSet.FSFlags.MotionBlur) != 0) continue;
                long n = fs.TriangleStrip ? Math.Max(0, fs.Indices.Count - 2) : fs.Indices.Count / 3;
                if ((fs.Flags & FLVER2.FaceSet.FSFlags.LodLevel1) != 0) { t1 += n; lod = true; }
                else if ((fs.Flags & FLVER2.FaceSet.FSFlags.LodLevel2) != 0) { t2 += n; lod = true; }
                else t0 += n;
            }
            if (!lod) noLod++;
        }
        var size = f.Header.BoundingBoxMax - f.Header.BoundingBoxMin;
        return new FStat(f.Meshes.Count, t0, t1, t2, v, f.Materials.Count, noLod, size);
    }

    static IEnumerable<(string name, FLVER2 f)> Flvers(string path)
    {
        var bytes = DCX.Decompress(File.ReadAllBytes(path)).ToArray();
        if (BND4.Is(bytes))
        {
            foreach (var bf in BND4.Read(bytes).Files)
                if (bf.Name.EndsWith(".flver", StringComparison.OrdinalIgnoreCase))
                    yield return (Path.GetFileName(bf.Name), FLVER2.Read(bf.Bytes));
        }
        else yield return (Path.GetFileName(path), FLVER2.Read(bytes));
    }

    static string F(float x) => x.ToString("0.#", CultureInfo.InvariantCulture);

    static int Main(string[] a)
    {
        // SoulsFormats looks for oo2core in the current directory
        // @list = one path per line (relative to the current directory)
        a = a.SelectMany((x, i) => i > 0 && x.StartsWith('@') ? File.ReadAllLines(x[1..]).Where(l => l.Trim().Length > 0) : new[] { x })
             .Select((x, i) => i == 0 || x == "-" || float.TryParse(x, NumberStyles.Float, CultureInfo.InvariantCulture, out _) ? x : string.Join(";", x.Trim().Split(';', StringSplitOptions.RemoveEmptyEntries).Select(Path.GetFullPath))).ToArray();
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        if (a.Length >= 4 && a[0] == "stats") return Stats(a[1], a[2], a[3], a.Length > 4 ? a[4] : null);
        if (a.Length >= 2 && a[0] == "krak") return Krak(a.Skip(1));
        if (a.Length >= 3 && a[0] == "props") return Props(a[1], a[2]);
        if (a.Length >= 3 && a[0] == "allprops") return AllProps(a[1], a[2], a.Length > 3 && Path.GetFileName(a[3]) == "er");  // args are made absolute paths
        if (a.Length >= 9 && a[0] == "geom") return Geom(a[1], a[2], Path.GetFileName(a[3]) == "-" ? "" : string.Join(";", a[3].Split(";")), Fl(a[4]), Fl(a[5]), Fl(a[6]), a[7], a.Skip(8));
        if (a.Length >= 3 && a[0] == "matbins")
        {
            // every matbin of the binders (first binder wins per name): lowercase name -> shader + samplers, as JSON
            var all = new Dictionary<string, object>();
            foreach (var p in a.Skip(2))
                foreach (var bf in BND4.Read(DCX.Decompress(File.ReadAllBytes(p)).ToArray()).Files)
                {
                    string n = Path.GetFileNameWithoutExtension(bf.Name).ToLowerInvariant();
                    if (all.ContainsKey(n)) continue;
                    var mb = MATBIN.Read(bf.Bytes);
                    all[n] = new { shader = Path.GetFileName(mb.ShaderPath), samplers = mb.Samplers.Select(s => new { type = s.Type, path = s.Path }).ToList() };
                }
            File.WriteAllText(a[1], System.Text.Json.JsonSerializer.Serialize(all));
            Console.WriteLine($"MATBINS|{all.Count}");
            return 0;
        }
        if (a.Length >= 9 && a[0] == "scene") return Scene(a[1], a[2], a[3], a[4], Fl(a[5]), Fl(a[6]), Fl(a[7]), a.Skip(8));
        if (a.Length >= 2 && a[0] == "btldump") { foreach (var f in a.Skip(1)) { var b = BTL.Read(f); Console.WriteLine($"BTL|{f}|version={b.Version}|dcx={b.Compression}|size={b.LightSize}|long={b.LongOffsets}|lights={b.Lights.Count}"); foreach (var l in b.Lights) Console.WriteLine(Row(l)); } return 0; }
        if (a.Length == 5 && a[0] == "btlport") return BtlPort(a[1], a[2], a[3], a[4]);
        if (a.Length >= 3 && a[0] == "emevdgrep") return EmevdGrep(a[1], a.Skip(2));
        if (a.Length >= 4 && a[0] == "msbedit") return MsbEdit(a[1], a[2], a[3]);
        if (a.Length >= 4 && a[0] == "emevdend") return EmevdEnd(a[1], a[2], a.Skip(3));
        if (a.Length >= 6 && a[0] == "emevdinit") return EmevdInit(a[1], a[2], long.Parse(a[3]), int.Parse(a[4]), int.Parse(a[5]), a.Skip(6));
        if (a.Length == 4 && a[0] == "emevdedit") return EmevdEdit(a[1], a[2], a[3]);
        if (a.Length >= 3 && a[0] == "flverobj")
        {
            // LOD0 triangles of the first FLVER in a binder (or a loose FLVER), model space, as OBJ
            CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
            var (_, f) = Flvers(a[1]).First();
            using var w = new StreamWriter(a[2]) { NewLine = "\n" };
            int vb = 1;
            foreach (var m in f.Meshes)
            {
                var fs = m.FaceSets.FirstOrDefault(x => (x.Flags & (FLVER2.FaceSet.FSFlags.LodLevel1 | FLVER2.FaceSet.FSFlags.LodLevel2 | FLVER2.FaceSet.FSFlags.MotionBlur)) == 0);
                if (fs == null) continue;
                foreach (var v in m.Vertices) w.WriteLine($"v {v.Position.X:F3} {v.Position.Y:F3} {v.Position.Z:F3}");
                var t = fs.Triangulate(true);
                for (int i = 0; i + 2 < t.Count; i += 3) w.WriteLine($"f {t[i] + vb} {t[i + 1] + vb} {t[i + 2] + vb}");
                vb += m.Vertices.Count;
            }
            return 0;
        }
        if (a.Length >= 7 && a[0] == "erlight") return ErLight(a[1], a[2], a[3], a[4], a[5], a[6]);
        if (a.Length >= 6 && a[0] == "trim") return Trim(a[1], a[2], float.Parse(a[3], CultureInfo.InvariantCulture), a[4], a[5]);
        if (a.Length >= 2 && a[0] == "lodcheck") return LodCheck(a.Skip(1));
        if (a.Length >= 2 && a[0] == "facesets") return FaceSetDump(a.Skip(1));
        if (a.Length >= 3 && a[0] == "striplod") return StripLod(a[1], a.Skip(2), false);
        if (a.Length >= 3 && a[0] == "striplod-noop") return StripLod(a[1], a.Skip(2), true);
        if (a.Length >= 2 && a[0] == "flver")
        {
            foreach (var p in a.Skip(1))
                foreach (var (n, f) in Flvers(p))
                {
                    var s = Stat(f);
                    // bytes: vertices (count × layout sizes) and indices by face set kind
                    long vb = 0; var ib = new Dictionary<string, long>();
                    foreach (var m in f.Meshes)
                    {
                        vb += (long)m.Vertices.Count * m.VertexBuffers.Sum(b => f.BufferLayouts[b.LayoutIndex].Size);
                        foreach (var fs in m.FaceSets)
                        {
                            string k = ((fs.Flags & FLVER2.FaceSet.FSFlags.MotionBlur) != 0 ? "mb" : "") +
                                       ((fs.Flags & FLVER2.FaceSet.FSFlags.LodLevel1) != 0 ? "L1" : (fs.Flags & FLVER2.FaceSet.FSFlags.LodLevel2) != 0 ? "L2" : "L0");
                            ib[k] = ib.GetValueOrDefault(k) + (long)fs.Indices.Count * (fs.Indices.Any(i => i > ushort.MaxValue + 1) ? 4 : 2);
                        }
                    }
                    string layouts = string.Join("+", f.BufferLayouts.Select(l => l.Size));
                    Console.WriteLine($"{n}\tmeshes={s.Meshes}\ttri0={s.Tri0}\ttri1={s.Tri1}\ttri2={s.Tri2}\tverts={s.Verts}\tnoLod={s.NoLodMeshes}\tsize={F(s.Size.X)},{F(s.Size.Y)},{F(s.Size.Z)}" +
                                      $"\tvbytes={vb}\tlayouts={layouts}\tibytes={string.Join(",", ib.OrderBy(x => x.Key).Select(x => x.Key + ":" + x.Value))}");
                }
            return 0;
        }
        Console.Error.WriteLine("usage: stats <msb.dcx> <tileDir|-> <out.tsv> | flver <file>...");
        return 2;
    }

    static string V(object v) => v switch
    {
        null => "null",
        System.Collections.IEnumerable e and not string => string.Join(",", e.Cast<object>().Select(x => Convert.ToString(x, CultureInfo.InvariantCulture))),
        _ => Convert.ToString(v, CultureInfo.InvariantCulture),
    };

    // One entry as text: type, then every public field (nested data blocks expanded as Block.Field=value).
    static string Row(object entry)
    {
        var cells = new List<string> { entry.GetType().Name };
        foreach (var pi in entry.GetType().GetProperties())
        {
            if (pi.GetIndexParameters().Length > 0) continue;
            var v = pi.GetValue(entry);
            if (v != null && v.GetType().IsClass && v is not string && v is not Array && v.GetType().Namespace == typeof(MSB_NR).Namespace)
            {
                foreach (var q in v.GetType().GetProperties())
                    if (q.GetIndexParameters().Length == 0) cells.Add($"{pi.Name}.{q.Name}={V(q.GetValue(v))}");
            }
            else cells.Add($"{pi.Name}={V(v)}");
        }
        return string.Join("\t", cells);
    }

    // Every entry of every param as text, keyed "param|name" (names repeat across params only).
    static List<string> Dump(MSB_NR m)
    {
        var rows = new List<string>();
        foreach (var e in m.Models.GetEntries()) rows.Add("M|" + Row(e));
        foreach (var e in m.Events.GetEntries()) rows.Add("E|" + Row(e));
        foreach (var e in m.Regions.GetEntries()) rows.Add("R|" + Row(e));
        foreach (var e in m.Routes.GetEntries()) rows.Add("T|" + Row(e));
        foreach (var e in m.Parts.GetEntries()) rows.Add("P|" + Row(e));
        return rows;
    }

    static MSB_NR RoundTrip(MSB_NR m, string tmp)
    {
        m.Write(tmp);
        var back = MSB_NR.Read(tmp);
        File.Delete(tmp);
        return back;
    }

    // Drops map pieces whose model is smaller than minSize (longest bounding-box side × largest scale) and the models
    // nothing uses any more. Checks: an untouched write reads back identical; the trimmed file reads back as exactly the
    // original minus the dropped entries.
    static int Trim(string msbIn, string tileDir, float minSize, string msbOut, string reportPath)
    {
        var msb = MSB_NR.Read(msbIn);
        string tile = Path.GetFileName(msbIn).Split('.')[0];
        var before = Dump(msb);
        if (!Dump(RoundTrip(msb, msbOut + ".noop.tmp")).SequenceEqual(before)) { Console.WriteLine("FAIL noop roundtrip"); return 1; }

        var size = new Dictionary<string, float>();
        float SizeOf(string model)
        {
            if (size.TryGetValue(model, out var s)) return s;
            string file = Path.Combine(tileDir, $"{tile}_{model.TrimStart('m')}.mapbnd.dcx");
            var f = Flvers(file).First().f;
            var d = f.Header.BoundingBoxMax - f.Header.BoundingBoxMin;
            return size[model] = Math.Max(d.X, Math.Max(d.Y, d.Z));
        }
        using var report = new StreamWriter(reportPath) { NewLine = "\n" };
        report.WriteLine("action\tname\tmodel\tsize");
        var drop = new HashSet<string>();
        foreach (var p in msb.Parts.MapPieces)
        {
            var sc = p.Scale;
            float s = SizeOf(p.ModelName) * Math.Max(Math.Abs(sc.X), Math.Max(Math.Abs(sc.Y), Math.Abs(sc.Z)));
            if (s < minSize) { drop.Add(p.Name); report.WriteLine($"drop\t{p.Name}\t{p.ModelName}\t{F(s)}"); }
        }
        if (drop.Count != msb.Parts.MapPieces.Select(p => p.Name).Where(drop.Contains).Count()) { Console.WriteLine("FAIL duplicate part names"); return 1; }
        int piecesBefore = msb.Parts.MapPieces.Count;
        msb.Parts.MapPieces.RemoveAll(p => drop.Contains(p.Name));
        var used = msb.Parts.GetEntries().Select(p => ((MSB_NR.Part)p).ModelName).ToHashSet();
        var dropModels = msb.Models.MapPieces.Where(m => !used.Contains(m.Name)).Select(m => m.Name).ToHashSet();
        foreach (var m in dropModels) report.WriteLine($"dropModel\t\t{m}\t");
        msb.Models.MapPieces.RemoveAll(m => dropModels.Contains(m.Name));

        // expected = original rows minus dropped parts / models; instance counts of kept models are rewritten on save
        var back = MSB_NR.Read(msbIn);
        back.Parts.MapPieces.RemoveAll(p => drop.Contains(p.Name));
        back.Models.MapPieces.RemoveAll(m => dropModels.Contains(m.Name));
        var expect = Dump(RoundTrip(back, msbOut + ".expect.tmp"));
        msb.Write(msbOut);
        var got = Dump(MSB_NR.Read(msbOut));
        bool same = got.SequenceEqual(expect);
        // the kept parts must match the original field for field; PartIndexN are positions recomputed from PartNameN on
        // save, so they shift when earlier parts go (names are compared instead)
        static string NoIndex(string r) => string.Join("\t", r.Split('\t').Where(c => !System.Text.RegularExpressions.Regex.IsMatch(c, @"^PartIndex\d=")));
        var origParts = before.Where(r => r.StartsWith("P|")).Select(NoIndex).ToHashSet();
        bool partsKept = got.Where(r => r.StartsWith("P|")).Select(NoIndex).All(origParts.Contains);
        Console.WriteLine($"TRIM|{tile}|min={F(minSize)}|pieces={piecesBefore}->{msb.Parts.MapPieces.Count}|models={msb.Models.MapPieces.Count + dropModels.Count}->{msb.Models.MapPieces.Count}|readback={(same ? "same" : "DIFF")}|partsUnchanged={partsKept}");
        return same && partsKept ? 0 : 1;
    }

    // SoulsFormats writes each vertex buffer's BufferIndex as its position in the mesh; the author's files carry other
    // values (e.g. 0,1,2,4,7,10). Put the original raw values back: buffer count and order are unchanged by face set
    // removal, only the table moves (it follows the face set headers).
    static int VbTable(byte[] f) =>
        0x80 + BitConverter.ToInt32(f, 0x14) * 0x40 + BitConverter.ToInt32(f, 0x18) * 0x20 + BitConverter.ToInt32(f, 0x1C) * 0x80 +
        BitConverter.ToInt32(f, 0x20) * 0x30 + BitConverter.ToInt32(f, 0x50) * 0x20;
    static bool RestoreBufferIndex(byte[] orig, byte[] written)
    {
        int count = BitConverter.ToInt32(orig, 0x24);
        if (BitConverter.ToInt32(written, 0x24) != count) return false;
        int a = VbTable(orig), b = VbTable(written);
        for (int i = 0; i < count; i++) Buffer.BlockCopy(orig, a + i * 0x20, written, b + i * 0x20, 4);
        return true;
    }

    // The author's far-view models store one triangle list three times (as LOD0, LOD1 and LOD2). Drops a mesh's LOD1/LOD2
    // face set when it is the same as its LOD0 (same indices, strip/cull settings, flags apart from the LOD bits); vanilla
    // far-view pieces carry LOD0 only. noop = write back unchanged, to check that FLVER and BND round trips are exact.
    // Per FLVER in each mapbnd: the face-set flag list of every mesh. MIXED = a LOD level that some mesh of the model has
    // and another lacks (e.g. one mesh still has LOD1/LOD2, another lost them); EMPTY = a face set with no indices.
    // One line per FLVER: file, flver, meshes, distinct signatures (signature x count), flags.
    // Every face set of every mesh: flags, strip, cull, unk06, index count, first/min/max index; plus mesh material,
    // vertex count, bone/node index and the mesh's buffer layout ids.
    static int FaceSetDump(IEnumerable<string> files)
    {
        foreach (var path in files)
        {
            var bnd = BND4.Read(File.ReadAllBytes(path));
            foreach (var bf in bnd.Files.Where(f => f.Name.EndsWith(".flver", StringComparison.OrdinalIgnoreCase)))
            {
                var fl = FLVER2.Read(bf.Bytes.ToArray());
                Console.WriteLine($"{Path.GetFileName(bf.Name)} meshes={fl.Meshes.Count} materials={fl.Materials.Count} bbox={fl.Header.BoundingBoxMin}..{fl.Header.BoundingBoxMax}");
                for (int i = 0; i < fl.Meshes.Count; i++)
                {
                    var m = fl.Meshes[i];
                    Console.WriteLine($"  mesh {i} mat={m.MaterialIndex}:{fl.Materials[m.MaterialIndex].Name} mtd={Path.GetFileName(fl.Materials[m.MaterialIndex].MTD)} verts={m.Vertices.Count} node={m.NodeIndex} dyn={m.Dynamic} bufs={m.VertexBuffers.Count}");
                    foreach (var fs in m.FaceSets)
                        Console.WriteLine($"    fs flags={(uint)fs.Flags:x8} strip={fs.TriangleStrip} cull={fs.CullBackfaces} unk06={fs.Unk06} idx={fs.Indices.Count} first={(fs.Indices.Count > 0 ? fs.Indices[0] : -1)} min={(fs.Indices.Count > 0 ? fs.Indices.Min() : -1)} max={(fs.Indices.Count > 0 ? fs.Indices.Max() : -1)}");
                }
            }
        }
        return 0;
    }

    static int LodCheck(IEnumerable<string> files)
    {
        int nf = 0, mixed = 0, empty = 0;
        var sigCount = new Dictionary<string, int>();
        foreach (var path in files.SelectMany(p => Directory.Exists(p) ? Directory.GetFiles(p, "*bnd.dcx").OrderBy(x => x).ToArray() : new[] { p }))
        {
            var bnd = BND4.Read(File.ReadAllBytes(path));
            foreach (var bf in bnd.Files.Where(f => f.Name.EndsWith(".flver", StringComparison.OrdinalIgnoreCase)))
            {
                var fl = FLVER2.Read(bf.Bytes.ToArray());
                nf++;
                var sigs = fl.Meshes.Select(m => string.Join(",", m.FaceSets.Select(fs => ((uint)fs.Flags).ToString("x")))).ToList();
                // a LOD level some mesh has and another lacks: that mesh draws 0 face sets there and the game's
                // DrawIndexed merge (nightreign.exe+0x1c60c32, first + count - 1) reads entry -1 (README section 18)
                var lodsOf = fl.Meshes.Select(m => m.FaceSets.Select(fs => (uint)fs.Flags & 0x03000000u).ToHashSet()).ToList();
                var allLods = lodsOf.SelectMany(s => s).ToHashSet();
                bool isMixed = lodsOf.Any(s => !s.SetEquals(allLods));
                bool isEmpty = fl.Meshes.Any(m => m.FaceSets.Count == 0 || m.FaceSets.Any(fs => fs.Indices.Count == 0));
                foreach (var s in sigs.Distinct()) sigCount[s] = sigCount.GetValueOrDefault(s) + 1;
                if (isMixed) mixed++;
                if (isEmpty) empty++;
                if (isMixed || isEmpty)
                    Console.WriteLine($"{Path.GetFileName(path)}\t{Path.GetFileName(bf.Name)}\t{fl.Meshes.Count}\t" +
                                      string.Join(" ", sigs.GroupBy(s => s).Select(g => $"[{g.Key}]x{g.Count()}")) +
                                      (isMixed ? "\tMIXED" : "") + (isEmpty ? "\tEMPTY" : ""));
            }
        }
        Console.WriteLine("SIGNATURES " + string.Join(" ", sigCount.OrderByDescending(p => p.Value).Take(12).Select(p => $"[{p.Key}]x{p.Value}")));
        Console.WriteLine($"LODCHECK|flvers={nf}|mixed={mixed}|empty={empty}");
        return 0;
    }

    static int StripLod(string outDir, IEnumerable<string> files, bool noop)
    {
        const FLVER2.FaceSet.FSFlags Lod = FLVER2.FaceSet.FSFlags.LodLevel1 | FLVER2.FaceSet.FSFlags.LodLevel2;
        Directory.CreateDirectory(outDir);
        long inBytes = 0, outBytes = 0; int n = 0, removedTotal = 0, bad = 0, flverSame = 0, bndSame = 0, skipped = 0, unchanged = 0;
        foreach (var path in files)
        {
            var raw = File.ReadAllBytes(path);
            var plainIn = DCX.Decompress(raw).ToArray();
            if (!noop)
            {
                // only files whose untouched round trip is byte-exact get edited; the rest stay the author's
                var probe = BND4.Read(raw);
                bool exact = true;
                foreach (var bf in probe.Files.Where(f => f.Name.EndsWith(".flver", StringComparison.OrdinalIgnoreCase)))
                {
                    var o = bf.Bytes.ToArray();
                    var w2 = FLVER2.Read(o).Write();
                    exact &= RestoreBufferIndex(o, w2) && w2.AsSpan().SequenceEqual(o);
                }
                exact &= exact && DCX.Decompress(probe.Write()).ToArray().AsSpan().SequenceEqual(plainIn);
                if (!exact) { skipped++; Console.WriteLine($"SKIP\t{Path.GetFileName(path)}"); continue; }
            }
            var bnd = BND4.Read(raw);
            int removedHere = 0;
            foreach (var bf in bnd.Files.Where(f => f.Name.EndsWith(".flver", StringComparison.OrdinalIgnoreCase)))
            {
                var orig = bf.Bytes.ToArray();
                var fl = FLVER2.Read(orig);
                var keep0 = fl.Meshes.Select(m => m.FaceSets.First(fs => (fs.Flags & (Lod | FLVER2.FaceSet.FSFlags.MotionBlur)) == 0).Indices.ToArray()).ToList();
                // A LOD level goes only as a whole: every face set of that level, in every mesh, must be an identical copy
                // of its mesh's LOD0. Dropping it from some meshes only leaves them with 0 face sets at a level the model
                // still has, and the game crashes drawing them (nightreign.exe+0x1c60c32, README section 18).
                var l0s = fl.Meshes.Select(m => m.FaceSets.First(fs => (fs.Flags & (Lod | FLVER2.FaceSet.FSFlags.MotionBlur)) == 0)).ToList();
                bool Copy(FLVER2.FaceSet fs, FLVER2.FaceSet l0) => fs != l0 && (fs.Flags & ~Lod) == l0.Flags && fs.TriangleStrip == l0.TriangleStrip &&
                                                                   fs.CullBackfaces == l0.CullBackfaces && fs.Unk06 == l0.Unk06 && fs.Indices.SequenceEqual(l0.Indices);
                var dropLevels = new[] { FLVER2.FaceSet.FSFlags.LodLevel1, FLVER2.FaceSet.FSFlags.LodLevel2 }
                    .Where(L => fl.Meshes.Select((m, i) => m.FaceSets.Where(fs => (fs.Flags & Lod) == L).All(fs => Copy(fs, l0s[i]))).All(x => x))
                    .ToHashSet();
                bool Drop(FLVER2.FaceSet fs) => dropLevels.Contains(fs.Flags & Lod);
                int removed = 0;
                if (!noop)
                    foreach (var m in fl.Meshes)
                        removed += m.FaceSets.RemoveAll(Drop);
                var bytes = fl.Write();
                if (!RestoreBufferIndex(orig, bytes)) { bad++; Console.WriteLine($"BAD buffers {path}"); continue; }
                if (bytes.AsSpan().SequenceEqual(orig)) flverSame++;
                else if (noop)
                {
                    string stem = Path.Combine(outDir, Path.GetFileNameWithoutExtension(bf.Name));
                    File.WriteAllBytes(stem + ".a", orig); File.WriteAllBytes(stem + ".b", bytes);
                    Console.WriteLine($"NOOP_DIFF\t{Path.GetFileName(path)}\t{orig.Length}\t{bytes.Length}");
                }
                // read back: same meshes, vertex counts, materials, bones, buffers; LOD0 untouched; only identical copies gone
                var back = FLVER2.Read(bytes);
                bool ok = back.Meshes.Count == fl.Meshes.Count && back.Materials.Count == fl.Materials.Count && back.Nodes.Count == fl.Nodes.Count &&
                          back.BufferLayouts.Count == fl.BufferLayouts.Count && back.Header.BoundingBoxMin == fl.Header.BoundingBoxMin &&
                          back.Header.BoundingBoxMax == fl.Header.BoundingBoxMax;
                var src = FLVER2.Read(orig);
                for (int i = 0; ok && i < back.Meshes.Count; i++)
                {
                    var bm = back.Meshes[i]; var om = src.Meshes[i];
                    ok = bm.Vertices.Count == om.Vertices.Count && bm.MaterialIndex == om.MaterialIndex &&
                         bm.Vertices.Select(v => v.Position).SequenceEqual(om.Vertices.Select(v => v.Position)) &&
                         bm.Vertices.Select(v => v.Normal).SequenceEqual(om.Vertices.Select(v => v.Normal)) &&
                         bm.FaceSets.First(fs => (fs.Flags & (Lod | FLVER2.FaceSet.FSFlags.MotionBlur)) == 0).Indices.SequenceEqual(keep0[i]) &&
                         bm.FaceSets.Count == om.FaceSets.Count - (noop ? 0 : om.FaceSets.Count(fs => dropLevels.Contains(fs.Flags & Lod)));
                }
                // the face sets left are the original ones minus the dropped levels, in order, and every mesh still has
                // the same set of LOD levels as every other mesh
                var levels = back.Meshes.Select(m => m.FaceSets.Select(fs => fs.Flags & Lod).ToHashSet()).ToList();
                ok &= levels.All(s => s.SetEquals(levels.SelectMany(x => x).ToHashSet())) ||
                      src.Meshes.Select(m => m.FaceSets.Select(fs => fs.Flags & Lod).ToHashSet()).Distinct(HashSet<FLVER2.FaceSet.FSFlags>.CreateSetComparer()).Count() > 1;
                for (int i = 0; ok && i < back.Meshes.Count; i++)
                {
                    var expect = src.Meshes[i].FaceSets.Where(fs => noop || !dropLevels.Contains(fs.Flags & Lod)).ToList();
                    var got = back.Meshes[i].FaceSets;
                    ok = got.Count == expect.Count && got.Zip(expect).All(p => p.First.Flags == p.Second.Flags && p.First.TriangleStrip == p.Second.TriangleStrip &&
                         p.First.CullBackfaces == p.Second.CullBackfaces && p.First.Unk06 == p.Second.Unk06 && p.First.Indices.SequenceEqual(p.Second.Indices));
                }
                if (!ok) { bad++; Console.WriteLine($"BAD {path} {bf.Name}"); continue; }
                bf.Bytes = bytes;
                removedHere += noop ? 0 : removed;
            }
            if (!noop && removedHere == 0) { unchanged++; continue; }
            removedTotal += removedHere;
            var written = bnd.Write();
            var plainOut = DCX.Decompress(written).ToArray();
            if (plainOut.AsSpan().SequenceEqual(plainIn)) bndSame++;
            if (BND4.Read(written).Files.Count != bnd.Files.Count) { bad++; Console.WriteLine($"BAD files {path}"); continue; }
            File.WriteAllBytes(Path.Combine(outDir, Path.GetFileName(path)), written);
            inBytes += plainIn.Length; outBytes += plainOut.Length; n++;
        }
        Console.WriteLine($"STRIPLOD|noop={noop}|written={n}|skippedInexact={skipped}|unchanged={unchanged}|bad={bad}|flverByteSame={flverSame}|bndByteSame={bndSame}|faceSetsRemoved={removedTotal}|MiB={inBytes / 1048576.0:0}->{outBytes / 1048576.0:0}");
        return bad == 0 ? 0 : 1;
    }

    // Every public field of map pieces and assets, one row per part.
    static float Fl(string s) => float.Parse(s, CultureInfo.InvariantCulture);

    // "Prop=value" or "Struct.Prop=value" on an MSB entry (names as in Dump); arrays are csv.
    static void SetPath(object target, string kv)
    {
        int eq = kv.IndexOf('=');
        string path = kv[..eq], val = kv[(eq + 1)..];
        var parts = path.Split('.');
        object obj = target;
        for (int i = 0; i < parts.Length - 1; i++)
            obj = obj.GetType().GetProperty(parts[i]).GetValue(obj);
        var pi = obj.GetType().GetProperty(parts[^1]) ?? throw new Exception("no property " + path);
        var t = pi.PropertyType;
        static object Parse(Type et, string s)
        {
            if (et == typeof(string)) return s == "null" ? null : s;
            if (et == typeof(bool)) return bool.Parse(s);
            if (et == typeof(float)) return float.Parse(s, CultureInfo.InvariantCulture);
            if (et == typeof(Vector3))
            {
                var f = s.Trim('<', '>', ' ').Split(',').Select(x => float.Parse(x, CultureInfo.InvariantCulture)).ToArray();
                return new Vector3(f[0], f[1], f[2]);
            }
            if (et.IsEnum) return Enum.ToObject(et, long.Parse(s, CultureInfo.InvariantCulture));
            return Convert.ChangeType(decimal.Parse(s, CultureInfo.InvariantCulture), et, CultureInfo.InvariantCulture);
        }
        object v;
        if (t.IsArray)
        {
            var items = val.Split(',');
            var arr = Array.CreateInstance(t.GetElementType(), items.Length);
            for (int i = 0; i < items.Length; i++) arr.SetValue(Parse(t.GetElementType(), items[i]), i);
            var cur = (Array)pi.GetValue(obj);
            if (cur != null && cur.Length != arr.Length) throw new Exception($"{path}: length {arr.Length} != {cur.Length}");
            v = arr;
        }
        else v = Parse(t, val);
        if (pi.CanWrite) pi.SetValue(obj, v);
        else if (t.IsArray) Array.Copy((Array)v, (Array)pi.GetValue(obj), ((Array)v).Length);
        else throw new Exception("read-only " + path);
    }

    // Small MSB edits from an ops TSV (tab separated, # comments):
    //   delpart   <tile> <part name>   (asset, map piece, collision or connect collision)
    //   delmodel  <tile> <collision model>   (after its parts are deleted; ops run in file order)
    //   delregion <tile> <BigJump region name>
    //   delobjact <tile> <ObjAct event name>
    //   addjump   <tile> <name> <template BigJump> <x> <y> <z> <yaw> <width> <depth> <height> <jumpHeight> <entityId>
    //   addasset  <tile> <name> <model> <template asset part> <x> <y> <z> <yaw>
    //   addhit    <tile> <name> <model> <template tile> <template collision>: collision part at the tile origin (copy of
    //             the template, which may sit in another MSB of msbIn) + its model entry if missing
    //   addconnect / set: see below
    // Positions are tile-local. Every entry not named in the ops must read back unchanged (index fields ignored).
    static int MsbEdit(string opsPath, string msbIn, string msbOut)
    {
        var ops = File.ReadAllLines(opsPath).Where(l => l.Trim().Length > 0 && !l.StartsWith('#')).Select(l => l.Split('\t')).ToList();
        int bad = 0;
        static string Strip(string row) => string.Join("\t", row.Split('\t').Where(c => !c.Split('=')[0].Contains("Index")));
        foreach (var g in ops.GroupBy(o => o[1]))
        {
            string tile = g.Key;
            var msb = MSB_NR.Read(Path.Combine(msbIn, tile + ".msb.dcx"));
            var touched = new HashSet<string>(g.Select(o => o[2]));
            string Key(string row) { var c = row.Split('\t'); return c.Select(x => x.Split('=', 2)).Where(x => x[0] == "Name").Select(x => x[1]).FirstOrDefault() ?? ""; }
            var before = Dump(msb).Where(r => !touched.Contains(Key(r))).Select(Strip).ToList();
            foreach (var o in g)
            {
                switch (o[0])
                {
                    case "delpart":
                        int n = msb.Parts.Assets.RemoveAll(p => p.Name == o[2]) + msb.Parts.MapPieces.RemoveAll(p => p.Name == o[2]) + msb.Parts.Collisions.RemoveAll(p => p.Name == o[2])
                                + msb.Parts.ConnectCollisions.RemoveAll(p => p.Name == o[2]) + msb.Parts.Enemies.RemoveAll(p => p.Name == o[2]);
                        if (n != 1) { Console.WriteLine($"BAD delpart {tile} {o[2]} removed {n}"); bad++; }
                        break;
                    case "delenemymodel":
                        // delenemymodel <tile> <chr model>: drop an enemy model entry no part uses any more
                        if (msb.Parts.Enemies.Any(p => p.ModelName == o[2]) || msb.Parts.DummyEnemies.Any(p => p.ModelName == o[2]))
                        { Console.WriteLine($"BAD delenemymodel {tile} {o[2]} still used"); bad++; break; }
                        int de = msb.Models.Enemies.RemoveAll(m => m.Name == o[2]);
                        if (de != 1) { Console.WriteLine($"BAD delenemymodel {tile} {o[2]} removed {de}"); bad++; }
                        break;
                    case "addenemy":
                    {
                        // addenemy <tile> <name> <srcTile> <srcPart> x y z ry entityId: full copy of an enemy part of srcTile (all fields kept,
                        // e.g. talk, NPC/think params, BackupEventAnimID, SpEffect sets), moved; collision / patrol refs cleared; the model
                        // entry is copied from srcTile when missing
                        var src = MSB_NR.Read(Path.Combine(msbIn, o[3] + ".msb.dcx"));
                        var tpl = src.Parts.Enemies.Single(x => x.Name == o[4]);
                        if (msb.Parts.GetEntries().Any(x => x.Name == o[2])) { Console.WriteLine($"BAD addenemy {tile} {o[2]} exists"); bad++; break; }
                        if (!msb.Models.Enemies.Any(m => m.Name == tpl.ModelName))
                            msb.Models.Enemies.Add((MSB_NR.Model.Enemy)src.Models.Enemies.Single(m => m.Name == tpl.ModelName).DeepCopy());
                        touched.Add(tpl.ModelName);
                        var en = (MSB_NR.Part.Enemy)tpl.DeepCopy();
                        en.Name = o[2];
                        en.HitPartName = null; en.PatrolRouteName = null;
                        en.Position = new Vector3(Fl(o[5]), Fl(o[6]), Fl(o[7]));
                        en.Rotation = new Vector3(0, Fl(o[8]), 0);
                        en.EntityData.EntityID = uint.Parse(o[9]);
                        msb.Parts.Enemies.Add(en);
                        break;
                    }
                    case "delmodel":
                        // delmodel <tile> <collision model> (v16: hits re-cut into new files; the old hkx leaves the binder)
                        if (msb.Parts.Collisions.Any(p => p.ModelName == o[2]) || msb.Parts.ConnectCollisions.Any(p => p.ModelName == o[2]))
                        { Console.WriteLine($"BAD delmodel {tile} {o[2]} still used"); bad++; break; }
                        int dm = msb.Models.Collisions.RemoveAll(m => m.Name == o[2]);
                        if (dm != 1) { Console.WriteLine($"BAD delmodel {tile} {o[2]} removed {dm}"); bad++; }
                        break;
                    case "delobjact":
                        int ev =msb.Events.ObjActs.RemoveAll(x => x.Name == o[2]);
                        if (ev != 1) { Console.WriteLine($"BAD delobjact {tile} {o[2]} removed {ev}"); bad++; }
                        break;
                    case "delregion":
                        int r = msb.Regions.BigJumps.RemoveAll(x => x.Name == o[2]);
                        if (r != 1) { Console.WriteLine($"BAD delregion {tile} {o[2]} removed {r}"); bad++; }
                        break;
                    case "addjump":
                    {
                        var tpl = msb.Regions.BigJumps.Single(x => x.Name == o[3]);
                        var j = (MSB_NR.Region.BigJump)tpl.DeepCopy();
                        j.Name = o[2];
                        j.Position = new Vector3(Fl(o[4]), Fl(o[5]), Fl(o[6]));
                        j.Rotation = new Vector3(0, Fl(o[7]), 0);
                        j.Shape = new MSB.Shape.Box(Fl(o[8]), Fl(o[9]), Fl(o[10]));
                        j.JumpHeight = Fl(o[11]);
                        j.Common_EntityID = uint.Parse(o[12]);
                        j.RegionID = msb.Regions.GetEntries().Select(x => ((MSB_NR.Region)x).RegionID).Max() + 1;
                        msb.Regions.BigJumps.Add(j);
                        break;
                    }
                    case "addasset":
                    {
                        string model = o[3];
                        if (!msb.Models.Assets.Any(m => m.Name == model))
                        {
                            var mt = msb.Models.Assets.First();
                            var m = (MSB_NR.Model.Asset)mt.DeepCopy();
                            m.Name = model;
                            m.SibPath = mt.SibPath.Replace(mt.Name, model, StringComparison.OrdinalIgnoreCase).Replace("\\" + mt.Name[..6] + "\\", "\\" + model[..6] + "\\", StringComparison.OrdinalIgnoreCase);
                            msb.Models.Assets.Add(m);
                        }
                        touched.Add(model);
                        var tpl = msb.Parts.Assets.Single(x => x.Name == o[4]);
                        var a = (MSB_NR.Part.Asset)tpl.DeepCopy();
                        a.Name = o[2];
                        a.ModelName = model;
                        a.Position = new Vector3(Fl(o[5]), Fl(o[6]), Fl(o[7]));
                        a.Rotation = o.Length >= 11 ? new Vector3(Fl(o[8]), Fl(o[9]), Fl(o[10])) : new Vector3(0, Fl(o[8]), 0);
                        a.Scale = o.Length >= 14 ? new Vector3(Fl(o[11]), Fl(o[12]), Fl(o[13])) : o.Length >= 12 ? new Vector3(Fl(o[11])) : Vector3.One;
                        a.EntityData.EntityID = 0;
                        a.InstanceID = int.Parse(o[2][(o[2].LastIndexOf('_') + 1)..]);
                        // self references (PartName4-6 name the part itself) follow the new name
                        foreach (var pi in typeof(MSB_NR.Part.Asset).GetProperties().Where(p => p.Name.StartsWith("PartName") && p.PropertyType == typeof(string)))
                            if ((string)pi.GetValue(a) == tpl.Name) pi.SetValue(a, a.Name);
                        msb.Parts.Assets.Add(a);
                        break;
                    }
                    case "addpiece":
                    {
                        // addpiece tile name templatePiece x y z rx ry rz [model [sx sy sz]]: copy of a map piece of this tile, moved;
                        // a model not in the MSB yet gets an entry copied from the first map piece model (SibPath renamed)
                        var tpl = msb.Parts.MapPieces.Single(x => x.Name == o[3]);
                        var mp = (MSB_NR.Part.MapPiece)tpl.DeepCopy();
                        mp.Name = o[2];
                        if (o.Length > 10) mp.ModelName = o[10];
                        if (!msb.Models.MapPieces.Any(m => m.Name == mp.ModelName))
                        {
                            var mt = msb.Models.MapPieces.First();
                            var m = (MSB_NR.Model.MapPiece)mt.DeepCopy();
                            m.Name = mp.ModelName;
                            m.SibPath = mt.SibPath.Replace(mt.Name[1..], mp.ModelName[1..], StringComparison.OrdinalIgnoreCase);
                            msb.Models.MapPieces.Add(m);
                            touched.Add(mp.ModelName);
                        }
                        mp.Position = new Vector3(Fl(o[4]), Fl(o[5]), Fl(o[6]));
                        mp.Rotation = new Vector3(Fl(o[7]), Fl(o[8]), Fl(o[9]));
                        if (o.Length > 13) mp.Scale = new Vector3(Fl(o[11]), Fl(o[12]), Fl(o[13]));
                        mp.EntityData.EntityID = 0;
                        mp.InstanceID = msb.Parts.MapPieces.Where(x => x.ModelName == mp.ModelName).Select(x => x.InstanceID).DefaultIfEmpty(-1).Max() + 1;
                        foreach (var pi in typeof(MSB_NR.Part.MapPiece).GetProperties().Where(q => q.Name.StartsWith("PartName") && q.PropertyType == typeof(string)))
                            if ((string)pi.GetValue(mp) == tpl.Name) pi.SetValue(mp, mp.Name);
                        msb.Parts.MapPieces.Add(mp);
                        break;
                    }
                    case "set":
                    {
                        // set tile partName path=value...  (path = property or Struct.Property as in Dump; arrays as csv)
                        var p = msb.Parts.GetEntries().Cast<MSB_NR.Part>().Where(x => x.Name == o[2]).ToList();
                        if (p.Count != 1) { Console.WriteLine($"BAD set {tile} {o[2]} matches {p.Count}"); bad++; break; }
                        foreach (var kv in o.Skip(3)) SetPath(p[0], kv);
                        break;
                    }
                    case "setregion":
                    {
                        // setregion tile regionName path=value... (v15: the shaft deck's updraft moves with the deck)
                        var rg = msb.Regions.GetEntries().Cast<MSB_NR.Region>().Where(x => x.Name == o[2]).ToList();
                        if (rg.Count != 1) { Console.WriteLine($"BAD setregion {tile} {o[2]} matches {rg.Count}"); bad++; break; }
                        foreach (var kv in o.Skip(3)) SetPath(rg[0], kv);
                        break;
                    }
                    case "addhit":
                    {
                        string model = o[3];
                        if (!msb.Models.Collisions.Any(m => m.Name == model))
                        {
                            var mt = msb.Models.Collisions.First();
                            var m = (MSB_NR.Model.Collision)mt.DeepCopy();
                            m.Name = model;
                            m.SibPath = mt.SibPath.Replace(mt.Name, model, StringComparison.OrdinalIgnoreCase);
                            msb.Models.Collisions.Add(m);
                        }
                        touched.Add(model);
                        var src = o[4] == tile ? msb : MSB_NR.Read(Path.Combine(msbIn, o[4] + ".msb.dcx"));
                        var tpl = src.Parts.Collisions.Single(x => x.Name == o[5]);
                        var h = (MSB_NR.Part.Collision)tpl.DeepCopy();
                        h.Name = o[2];
                        h.ModelName = model;
                        h.Position = Vector3.Zero; h.Rotation = Vector3.Zero; h.Scale = Vector3.One;
                        h.EntityData.EntityID = 0;
                        h.InstanceID = -1;
                        msb.Parts.Collisions.Add(h);
                        break;
                    }
                    case "addconnect":
                    {
                        // addconnect tile name parentCollision mapId(a,b,c,d) path=value...: ConnectCollision on a collision.
                        // Template = this tile's first connect, else the first one in the other MSBs of msbIn (a blank
                        // ConnectCollision has TileData.MapID 0,0,0,0); TileData.MapID -1 and InstanceID = the name's
                        // number after the last '_', as in vanilla connects.
                        var parent = msb.Parts.Collisions.Single(x => x.Name == o[3]);
                        var tpl = msb.Parts.ConnectCollisions.FirstOrDefault()
                                  ?? Directory.GetFiles(msbIn, "*.msb.dcx").OrderBy(f => f, StringComparer.Ordinal)
                                      .Select(f => MSB_NR.Read(f).Parts.ConnectCollisions.FirstOrDefault()).First(x => x != null);
                        var cc = (MSB_NR.Part.ConnectCollision)tpl!.DeepCopy();
                        cc.Name = o[2];
                        cc.ModelName = parent.ModelName;
                        cc.Position = parent.Position; cc.Rotation = parent.Rotation; cc.Scale = parent.Scale;
                        SetPath(cc, "ParentHitName=" + parent.Name);
                        SetPath(cc, "MapID=" + o[4]);
                        SetPath(cc, "EntityData.EntityID=0");
                        SetPath(cc, "DisplayGroupData.DispGroups=0,0,0,0,0,0,0,0");
                        SetPath(cc, "TileData.MapID=-1,-1,-1,-1");
                        SetPath(cc, "InstanceID=" + int.Parse(o[2][(o[2].LastIndexOf('_') + 1)..]));
                        foreach (var kv in o.Skip(5)) SetPath(cc, kv);
                        msb.Parts.ConnectCollisions.Add(cc);
                        break;
                    }
                    default: throw new Exception("unknown op " + o[0]);
                }
            }
            string outPath = Path.Combine(msbOut, tile + ".msb.dcx");
            Directory.CreateDirectory(msbOut);
            if (File.Exists(outPath)) File.Delete(outPath);
            msb.Write(outPath);
            var back = MSB_NR.Read(outPath);
            var after = Dump(back).Where(r => !touched.Contains(Key(r))).Select(Strip).ToList();
            bool same = before.SequenceEqual(after);
            if (!same)
            {
                bad++;
                foreach (var d in before.Except(after).Take(3)) Console.WriteLine("  -" + d[..Math.Min(300, d.Length)]);
                foreach (var d in after.Except(before).Take(3)) Console.WriteLine("  +" + d[..Math.Min(300, d.Length)]);
            }
            var backRows = Dump(back).GroupBy(Key).ToDictionary(x => x.Key, x => x.First());
            foreach (var name in touched.Take(20))
                Console.WriteLine($"  {name}: {(backRows.TryGetValue(name, out var hit) ? hit[..Math.Min(160, hit.Length)] : "gone")}");
            if (touched.Count > 20) Console.WriteLine($"  ... {touched.Count - 20} more touched");
            Console.WriteLine($"MSBEDIT|{tile}|ops={g.Count()}|othersUnchanged={same}");
        }
        return bad == 0 ? 0 : 1;
    }

    // Inserts "end event" as the first instruction of the given events (their initialisations stay, the events do
    // nothing), copying the arg layout of an existing 1000[04] instruction. Checks a no-op round trip first.
    static int EmevdEnd(string inPath, string outPath, IEnumerable<string> ids)
    {
        var raw = File.ReadAllBytes(inPath);
        var e = EMEVD.Read(raw);
        bool exact = DCX.Decompress(e.Write()).ToArray().AsSpan().SequenceEqual(DCX.Decompress(raw).ToArray());
        Console.WriteLine($"EMEVD no-op round trip byte-exact={exact}");
        var proto = e.Events.SelectMany(x => x.Instructions).First(i => i.Bank == 1000 && i.ID == 4);
        foreach (var id in ids.Select(Path.GetFileName).Select(long.Parse))
        {
            var ev = e.Events.Single(x => x.ID == id);
            var end = new EMEVD.Instruction(1000, 4, new byte[proto.ArgData.Length]);
            ev.Instructions.Insert(0, end);
            // parameters point at instruction indices: shift them
            foreach (var p in ev.Parameters) p.InstructionIndex += 1;
            Console.WriteLine($"  event {id}: end inserted, {ev.Instructions.Count} instructions, params {ev.Parameters.Count}");
        }
        var bytes = e.Write();
        var back = EMEVD.Read(bytes);
        bool ok = back.Events.Count == e.Events.Count;
        if (File.Exists(outPath)) File.Delete(outPath);
        Directory.CreateDirectory(Path.GetDirectoryName(outPath));
        File.WriteAllBytes(outPath, bytes);
        Console.WriteLine($"EMEVDEND|ok={ok && exact}");
        return ok && exact ? 0 : 1;
    }

    // Inserts bank[id] with the given int32 args as the first instruction of an event (event 0 = map init, no params).
    // Checks a no-op round trip first and the insert on read back.
    static int EmevdInit(string inPath, string outPath, long eventId, int bank, int id, IEnumerable<string> args)
    {
        var raw = File.ReadAllBytes(inPath);
        var e = EMEVD.Read(raw);
        bool exact = DCX.Decompress(e.Write()).ToArray().AsSpan().SequenceEqual(DCX.Decompress(raw).ToArray());
        Console.WriteLine($"EMEVD no-op round trip byte-exact={exact}");
        var data = args.SelectMany(x => BitConverter.GetBytes(int.Parse(x))).ToArray();
        var ev = e.Events.Single(x => x.ID == eventId);
        ev.Instructions.Insert(0, new EMEVD.Instruction(bank, id, data));
        foreach (var p in ev.Parameters) p.InstructionIndex += 1;
        var bytes = e.Write();
        var back = EMEVD.Read(bytes);
        var bi = back.Events.Single(x => x.ID == eventId).Instructions[0];
        bool ok = back.Events.Count == e.Events.Count && bi.Bank == bank && bi.ID == id && bi.ArgData.AsSpan().SequenceEqual(data);
        if (File.Exists(outPath)) File.Delete(outPath);
        Directory.CreateDirectory(Path.GetDirectoryName(outPath));
        File.WriteAllBytes(outPath, bytes);
        Console.WriteLine($"EMEVDINIT|event {eventId}: {bank}[{id:D2}] [{string.Join(", ", args)}], {ev.Instructions.Count} instructions|ok={ok && exact}");
        return ok && exact ? 0 : 1;
    }

    // Line-based EMEVD edits (v17, README §25), applied in order; args are int32 slots as emevd_dump.py prints them,
    // "3.0f" = float bits. Untouched events must come back byte-identical.
    //   del <event> <index>:<bank>.<id> ...     drop instructions (checked against bank/id); the event may hold no
    //                                           skips/gotos (only waits, END, END IF flag)
    //   ins <event> 0 <bank> <id> <args...>     insert as the first instruction (parameters shift)
    //   new <event> <rest>                      new event (0 default, 1 restart, 2 end)
    //   add <event> <bank> <id> <args...>       append an instruction
    //   par <event> <instr> <dst> <src> <len>   parameter: initializer bytes src.. -> instruction bytes dst..
    static int EmevdEdit(string inPath, string outPath, string specPath)
    {
        var raw = File.ReadAllBytes(inPath);
        var e = EMEVD.Read(raw);
        bool exact = DCX.Decompress(e.Write()).ToArray().AsSpan().SequenceEqual(DCX.Decompress(raw).ToArray());
        Console.WriteLine($"EMEVD no-op round trip byte-exact={exact}");
        static byte[] Args(IEnumerable<string> xs) => xs.SelectMany(x => x.EndsWith('f')
            ? BitConverter.GetBytes(float.Parse(x[..^1], CultureInfo.InvariantCulture)) : BitConverter.GetBytes(int.Parse(x))).ToArray();
        string Sig(EMEVD.Event ev) => string.Join(";", ev.Instructions.Select(i => $"{i.Bank}.{i.ID}:{Convert.ToHexString(i.ArgData)}")) +
            "|" + string.Join(";", ev.Parameters.Select(p => $"{p.InstructionIndex},{p.TargetStartByte},{p.SourceStartByte},{p.ByteCount}")) + $"|{ev.RestBehavior}";
        var before = e.Events.ToDictionary(x => x.ID, Sig);
        var touched = new HashSet<long>();
        int bad = 0;
        foreach (var line in File.ReadAllLines(specPath).Select(l => l.Split('#')[0].Trim()).Where(l => l.Length > 0))
        {
            var t = line.Split(' ', StringSplitOptions.RemoveEmptyEntries);
            long id = long.Parse(t[1]);
            touched.Add(id);
            var ev = e.Events.SingleOrDefault(x => x.ID == id);
            if (t[0] == "new")
            {
                if (ev != null) { Console.WriteLine($"  BAD event {id} exists"); bad++; continue; }
                e.Events.Add(new EMEVD.Event(id, (EMEVD.Event.RestBehaviorType)uint.Parse(t[2])));
                continue;
            }
            if (ev == null) { Console.WriteLine($"  BAD no event {id}"); bad++; continue; }
            switch (t[0])
            {
                case "del":
                    {
                        var flow = ev.Instructions.Where(i => (i.Bank is 1000 && i.ID is not (0 or 4)) || (i.Bank is 1003 && i.ID != 2) || i.Bank is 1014).ToList();
                        if (flow.Count > 0) { Console.WriteLine($"  BAD event {id} has skips/labels"); bad++; break; }
                        var idx = new List<int>();
                        foreach (var s in t.Skip(2))
                        {
                            var k = int.Parse(s.Split(':')[0]);
                            var bi = s.Split(':')[1].Split('.');
                            var ins = ev.Instructions[k];
                            if (ins.Bank != int.Parse(bi[0]) || ins.ID != int.Parse(bi[1])) { Console.WriteLine($"  BAD {id}[{k}] is {ins.Bank}[{ins.ID}]"); bad++; }
                            idx.Add(k);
                        }
                        foreach (var k in idx.OrderByDescending(x => x))
                        {
                            ev.Instructions.RemoveAt(k);
                            ev.Parameters.RemoveAll(p => p.InstructionIndex == k);
                            foreach (var p in ev.Parameters) if (p.InstructionIndex > k) p.InstructionIndex--;
                        }
                        break;
                    }
                case "ins":
                    if (t[2] != "0") { Console.WriteLine("  BAD ins only at 0"); bad++; break; }
                    ev.Instructions.Insert(0, new EMEVD.Instruction(int.Parse(t[3]), int.Parse(t[4]), Args(t.Skip(5))));
                    foreach (var p in ev.Parameters) p.InstructionIndex++;
                    break;
                case "add":
                    ev.Instructions.Add(new EMEVD.Instruction(int.Parse(t[2]), int.Parse(t[3]), Args(t.Skip(4))));
                    break;
                case "par":
                    ev.Parameters.Add(new EMEVD.Parameter(long.Parse(t[2]), long.Parse(t[3]), long.Parse(t[4]), int.Parse(t[5])));
                    break;
                case "set": // set <event> <k>:<bank>.<id> <old args> => <new args>
                    {
                        var k = int.Parse(t[2].Split(':')[0]);
                        var bi = t[2].Split(':')[1].Split('.');
                        var arrow = Array.IndexOf(t, "=>");
                        var ins = k < ev.Instructions.Count ? ev.Instructions[k] : null;
                        var old = Args(t.Skip(3).Take(arrow - 3));
                        if (arrow < 0 || ins == null || ins.Bank != int.Parse(bi[0]) || ins.ID != int.Parse(bi[1]) || !ins.ArgData.AsSpan().SequenceEqual(old))
                        { Console.WriteLine($"  BAD set {id}[{k}] is {(ins == null ? "-" : $"{ins.Bank}[{ins.ID}] {Ints(ins.ArgData)}")}"); bad++; break; }
                        var nu = Args(t.Skip(arrow + 1));
                        if (nu.Length != old.Length) { Console.WriteLine($"  BAD set {id}[{k}] length"); bad++; break; }
                        ins.ArgData = nu;
                        break;
                    }
                default: Console.WriteLine($"  BAD op {t[0]}"); bad++; break;
            }
        }
        var bytes = e.Write();
        var back = EMEVD.Read(bytes);
        foreach (var ev in back.Events)
        {
            bool known = before.TryGetValue(ev.ID, out var was);
            if (!touched.Contains(ev.ID)) { if (!known || was != Sig(ev)) { Console.WriteLine($"  BAD untouched event {ev.ID} changed"); bad++; } continue; }
            Console.WriteLine($"== event {ev.ID} rest={ev.RestBehavior} instrs={ev.Instructions.Count} params={ev.Parameters.Count}{(known ? "" : " (new)")}");
            if (ev.ID == 0) { foreach (var i in ev.Instructions.Take(4)) Console.WriteLine($"    {i.Bank}[{i.ID:D2}] {Ints(i.ArgData)}"); continue; }
            for (int k = 0; k < ev.Instructions.Count; k++) Console.WriteLine($"  {k,3} {ev.Instructions[k].Bank}[{ev.Instructions[k].ID:D2}] {Ints(ev.Instructions[k].ArgData)}");
            foreach (var p in ev.Parameters) Console.WriteLine($"    param {p.InstructionIndex},{p.TargetStartByte},{p.SourceStartByte},{p.ByteCount}");
        }
        if (back.Events.Count != before.Count + touched.Count(x => !before.ContainsKey(x))) { Console.WriteLine("  BAD event count"); bad++; }
        if (File.Exists(outPath)) File.Delete(outPath);
        Directory.CreateDirectory(Path.GetDirectoryName(outPath));
        File.WriteAllBytes(outPath, bytes);
        Console.WriteLine($"EMEVDEDIT|events={back.Events.Count}|bad={bad}|ok={bad == 0 && exact}");
        return bad == 0 && exact ? 0 : 1;
    }
    static string Ints(byte[] b) => "[" + string.Join(", ", Enumerable.Range(0, b.Length / 4).Select(k => BitConverter.ToInt32(b, k * 4))) + "]";

    // LOD0 triangles of map pieces and assets with a vertex within radius (XZ) of a global point, as OBJ in global
    // coordinates (tile origin = XX*256, ZZ*256); "o name|model|type" before each part.
    static int Geom(string msbDir, string mapRoot, string assetRoots, float cx, float cz, float radius, string outPath, IEnumerable<string> tiles)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        var roots = assetRoots.Split(';', StringSplitOptions.RemoveEmptyEntries);
        var cache = new Dictionary<string, List<(Vector3[] v, List<int> idx)>>();
        const FLVER2.FaceSet.FSFlags skip = FLVER2.FaceSet.FSFlags.LodLevel1 | FLVER2.FaceSet.FSFlags.LodLevel2 | FLVER2.FaceSet.FSFlags.MotionBlur;
        using var w = new StreamWriter(outPath) { NewLine = "\n" };
        int vbase = 1, parts = 0, missing = 0, tris = 0;
        var c2 = new Vector2(cx, cz);
        foreach (var tile in tiles.Select(Path.GetFileName))
        {
            var origin = new Vector3(int.Parse(tile[4..6]) * 256, 0, int.Parse(tile[7..9]) * 256);
            var msb = MSB_NR.Read(Path.Combine(msbDir, tile + ".msb.dcx"));
            foreach (var part in msb.Parts.GetEntries().Cast<MSB_NR.Part>())
            {
                if (part is not (MSB_NR.Part.MapPiece or MSB_NR.Part.Asset)) continue;
                var gp = part.Position + origin;
                if (Vector2.Distance(new Vector2(gp.X, gp.Z), c2) > radius + 80) continue;
                string file, want = null;
                if (part is MSB_NR.Part.MapPiece) file = mapRoot.Split(';', StringSplitOptions.RemoveEmptyEntries).Select(r => Path.Combine(r, tile, $"{tile}_{part.ModelName.TrimStart('m')}.mapbnd.dcx")).FirstOrDefault(File.Exists);
                else
                {
                    string a = part.ModelName.ToLowerInvariant();
                    want = a + ".flver";
                    file = roots.Select(r => Path.Combine(r, a[..6], a + ".geombnd.dcx")).FirstOrDefault(File.Exists);
                }
                if (file == null || !File.Exists(file)) { missing++; continue; }
                if (!cache.TryGetValue(file, out var meshes))
                {
                    meshes = new();
                    var fl = Flvers(file).ToList();
                    var f = (want != null ? fl.FirstOrDefault(x => x.name.Equals(want, StringComparison.OrdinalIgnoreCase)).f : null) ?? (fl.Count > 0 ? fl[0].f : null);
                    if (f != null)
                        foreach (var m in f.Meshes)
                        {
                            var fs = m.FaceSets.FirstOrDefault(x => (x.Flags & skip) == 0);
                            if (fs != null) meshes.Add((m.Vertices.Select(v => v.Position).ToArray(), fs.Triangulate(true)));
                        }
                    cache[file] = meshes;
                }
                var r = part.Rotation * (MathF.PI / 180);
                var M = Matrix4x4.CreateScale(part.Scale) * Matrix4x4.CreateRotationX(r.X) * Matrix4x4.CreateRotationZ(r.Z) *
                        Matrix4x4.CreateRotationY(r.Y) * Matrix4x4.CreateTranslation(gp);
                bool header = false;
                foreach (var (verts, idx) in meshes)
                {
                    var tv = verts.Select(v => Vector3.Transform(v, M)).ToArray();
                    bool In(int k) => Vector2.Distance(new Vector2(tv[k].X, tv[k].Z), c2) <= radius;
                    var keep = new List<int>();
                    for (int i = 0; i + 2 < idx.Count; i += 3)
                        if (In(idx[i]) || In(idx[i + 1]) || In(idx[i + 2])) keep.AddRange(new[] { idx[i], idx[i + 1], idx[i + 2] });
                    if (keep.Count == 0) continue;
                    if (!header) { w.WriteLine($"o {part.Name}|{part.ModelName}|{part.GetType().Name}"); header = true; parts++; }
                    var map = new Dictionary<int, int>();
                    foreach (int k in keep)
                        if (!map.ContainsKey(k)) { map[k] = vbase + map.Count; var p = tv[k]; w.WriteLine($"v {p.X:F3} {p.Y:F3} {p.Z:F3}"); }
                    vbase += map.Count;
                    for (int i = 0; i < keep.Count; i += 3) w.WriteLine($"f {map[keep[i]]} {map[keep[i + 1]]} {map[keep[i + 2]]}");
                    tris += keep.Count / 3;
                }
            }
        }
        Console.WriteLine($"GEOM|parts={parts}|missingModels={missing}|tris={tris}");
        return 0;
    }

    // Scene for the offline map preview: the map pieces and assets of the tiles whose position is within radius of
    // (cx, cz) (global XZ), each model's LOD0 meshes once (model space) and each placement's global matrix.
    // Out dir gets scene.json (parts, models with mesh ranges and material names) and scene.bin:
    // per mesh float32 xyz positions, int8 xyz(+pad) normals, float32 uv, uint32 indices, each block 4-byte aligned.
    // Roots are ';'-separated lists searched in order (first hit wins): map roots hold <tile>/<tile>_<id>.mapbnd.dcx,
    // asset roots hold aegXXX/aegXXX_YYY.geombnd.dcx. Tile args may be "msbDir|tile" to read one tile from another dir.
    static int Scene(string outDir, string msbDir, string mapRoots, string assetRoots, float cx, float cz, float radius, IEnumerable<string> tiles)
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        string[] Split(string s) => Path.GetFileName(s) == "-" ? Array.Empty<string>() : s.Split(';', StringSplitOptions.RemoveEmptyEntries);
        var mroots = Split(mapRoots); var aroots = Split(assetRoots);
        Directory.CreateDirectory(outDir);
        const FLVER2.FaceSet.FSFlags skip = FLVER2.FaceSet.FSFlags.LodLevel1 | FLVER2.FaceSet.FSFlags.LodLevel2 | FLVER2.FaceSet.FSFlags.MotionBlur;
        using var bin = new BinaryWriter(File.Create(Path.Combine(outDir, "scene.bin")));
        void Pad() { while (bin.BaseStream.Position % 4 != 0) bin.Write((byte)0); }
        var models = new Dictionary<string, object>();
        var parts = new List<object>();
        int missing = 0; long tris = 0;
        var c2 = new Vector2(cx, cz);
        float near = float.MaxValue;  // parts farther than this from (cx, cz) use the LOD1 face sets ("near=N" arg)
        var boxes = new Dictionary<string, (Vector3, Vector3)>();
        var clips = new Dictionary<string, Vector2[]>();   // part name -> XZ polygon (list= items)
        static bool Inside(Vector2[] poly, float x, float z)
        {
            bool inside = false;
            for (int i = 0, j = poly.Length - 1; i < poly.Length; j = i++)
                if ((poly[i].Y > z) != (poly[j].Y > z) && x < (poly[j].X - poly[i].X) * (z - poly[i].Y) / (poly[j].Y - poly[i].Y) + poly[i].X)
                    inside = !inside;
            return inside;
        }
        foreach (var targ in tiles)
        {
            if (Path.GetFileName(targ).StartsWith("near=")) { near = float.Parse(Path.GetFileName(targ)[5..], CultureInfo.InvariantCulture); continue; }
            // "list=<tsv>": loose parts, one per line "tile name model x y z [rx ry rz [s | sx sy sz]] [clip=x,z;x,z;...]"
            // (global position; model mXXXXXX = map piece of that tile, else asset). clip keeps the triangles whose
            // placed centroid lies inside the XZ polygon (crops big terrain pieces) - catalogues, layouts, source previews
            var items = new List<(string tile, string name, bool piece, string model, Vector3 gp, Vector3 rot, Vector3 scale)>();
            if (targ.Contains("list="))   // made absolute by Main: drop the marker
            {
                foreach (var line in File.ReadLines(targ.Remove(targ.IndexOf("list="), 5)))
                {
                    var all = line.Split('	', ' ').Where(x => x.Length > 0).ToArray();
                    if (all.Length < 6 || all[0].StartsWith("#")) continue;
                    var c = all.Where(x => !x.StartsWith("clip=")).ToArray();
                    float F(int i) => i < c.Length ? float.Parse(c[i], CultureInfo.InvariantCulture) : 0;
                    var cl = all.FirstOrDefault(x => x.StartsWith("clip="));
                    if (cl != null)
                        clips[c[1]] = cl[5..].Split(';', StringSplitOptions.RemoveEmptyEntries)
                            .Select(q => q.Split(',')).Select(q => new Vector2(float.Parse(q[0], CultureInfo.InvariantCulture), float.Parse(q[1], CultureInfo.InvariantCulture))).ToArray();
                    bool piece = c[2].Length > 1 && c[2][0] == 'm' && char.IsDigit(c[2][1]);
                    items.Add((c[0], c[1], piece, c[2], new Vector3(F(3), F(4), F(5)), new Vector3(F(6), F(7), F(8)),
                              c.Length >= 12 ? new Vector3(F(9), F(10), F(11)) : c.Length >= 10 ? new Vector3(F(9)) : Vector3.One));
                }
            }
            else
            {
                string dir = msbDir, tl = Path.GetFileName(targ);
                if (targ.Contains('|')) { dir = targ[..targ.LastIndexOf('|')]; tl = Path.GetFileName(targ[(targ.LastIndexOf('|') + 1)..]); }
                var origin = new Vector3(int.Parse(tl[4..6]) * 256, 0, int.Parse(tl[7..9]) * 256);
                var msb = MSB_NR.Read(Path.Combine(dir, tl + ".msb.dcx"));
                foreach (var part in msb.Parts.GetEntries().Cast<MSB_NR.Part>())
                    if (part is MSB_NR.Part.MapPiece or MSB_NR.Part.Asset)
                        items.Add((tl, part.Name, part is MSB_NR.Part.MapPiece, part.ModelName, part.Position + origin, part.Rotation, part.Scale));
            }
            foreach (var part in items)
            {
                string tile = part.tile;
                var gp = part.gp;
                string key, file, want = null;
                if (part.piece)
                {
                    key = tile + "_" + part.model.TrimStart('m');
                    file = mroots.Select(r => Path.Combine(r, tile, key + ".mapbnd.dcx")).FirstOrDefault(File.Exists);
                }
                else
                {
                    key = part.model.ToLowerInvariant();
                    want = key + ".flver";
                    file = aroots.Select(r => Path.Combine(r, key[..6], key + ".geombnd.dcx")).FirstOrDefault(File.Exists);
                }
                if (file == null) { missing++; Console.Error.WriteLine($"missing {tile} {part.name} {key}"); continue; }
                var r = part.rot * (MathF.PI / 180);
                var M = Matrix4x4.CreateScale(part.scale) * Matrix4x4.CreateRotationX(r.X) * Matrix4x4.CreateRotationZ(r.Z) *
                        Matrix4x4.CreateRotationY(r.Y) * Matrix4x4.CreateTranslation(gp);
                // distance from (cx, cz) to the placed model's XZ bounds (big terrain pieces sit at tile corners)
                if (!boxes.TryGetValue(file + "|" + want, out var bb))
                {
                    var fl0 = Flvers(file).ToList();
                    var f0 = (want != null ? fl0.FirstOrDefault(x => x.name.Equals(want, StringComparison.OrdinalIgnoreCase)).f : null) ?? (fl0.Count > 0 ? fl0[0].f : null);
                    bb = f0 == null ? (Vector3.Zero, Vector3.Zero) : (f0.Header.BoundingBoxMin, f0.Header.BoundingBoxMax);
                    boxes[file + "|" + want] = bb;
                }
                float x0 = float.MaxValue, x1 = float.MinValue, z0 = float.MaxValue, z1 = float.MinValue;
                for (int c = 0; c < 8; c++)
                {
                    var w = Vector3.Transform(new Vector3((c & 1) != 0 ? bb.Item2.X : bb.Item1.X, (c & 2) != 0 ? bb.Item2.Y : bb.Item1.Y, (c & 4) != 0 ? bb.Item2.Z : bb.Item1.Z), M);
                    x0 = MathF.Min(x0, w.X); x1 = MathF.Max(x1, w.X); z0 = MathF.Min(z0, w.Z); z1 = MathF.Max(z1, w.Z);
                }
                float dist = new Vector2(MathF.Max(MathF.Max(x0 - cx, cx - x1), 0), MathF.Max(MathF.Max(z0 - cz, cz - z1), 0)).Length();
                if (dist > radius) continue;
                bool far = dist > near;
                if (far) key += "@1";
                clips.TryGetValue(part.name, out var clip);
                if (clip != null) key += "#" + part.name;
                if (!models.ContainsKey(key))
                {
                    var fl = Flvers(file).ToList();
                    var f = (want != null ? fl.FirstOrDefault(x => x.name.Equals(want, StringComparison.OrdinalIgnoreCase)).f : null) ?? (fl.Count > 0 ? fl[0].f : null);
                    var meshes = new List<object>();
                    var lo = new Vector3(float.MaxValue); var hi = new Vector3(float.MinValue);
                    if (f != null)
                        foreach (var m in f.Meshes)
                        {
                            var fs = (far ? m.FaceSets.FirstOrDefault(x => (x.Flags & FLVER2.FaceSet.FSFlags.LodLevel1) != 0 && (x.Flags & FLVER2.FaceSet.FSFlags.MotionBlur) == 0) : null)
                                     ?? m.FaceSets.FirstOrDefault(x => (x.Flags & skip) == 0);
                            if (fs == null || m.Vertices.Count == 0) continue;
                            var idx = fs.Triangulate(true);
                            if (clip != null)
                            {
                                var kept = new List<int>();
                                for (int t = 0; t + 2 < idx.Count; t += 3)
                                {
                                    var ctr = Vector3.Transform((m.Vertices[idx[t]].Position + m.Vertices[idx[t + 1]].Position + m.Vertices[idx[t + 2]].Position) / 3, M);
                                    if (Inside(clip, ctr.X, ctr.Z)) kept.AddRange(new[] { idx[t], idx[t + 1], idx[t + 2] });
                                }
                                idx = kept;
                            }
                            if (idx.Count < 3) continue;
                            var mat = f.Materials[m.MaterialIndex];
                            long pOff = bin.BaseStream.Position;
                            foreach (var v in m.Vertices) { bin.Write(v.Position.X); bin.Write(v.Position.Y); bin.Write(v.Position.Z); lo = Vector3.Min(lo, v.Position); hi = Vector3.Max(hi, v.Position); }
                            long nOff = bin.BaseStream.Position;
                            foreach (var v in m.Vertices)
                            {
                                var n = v.Normal.Length() > 1e-6 ? Vector3.Normalize(new Vector3(v.Normal.X, v.Normal.Y, v.Normal.Z)) : Vector3.UnitY;
                                bin.Write((sbyte)Math.Round(n.X * 127)); bin.Write((sbyte)Math.Round(n.Y * 127)); bin.Write((sbyte)Math.Round(n.Z * 127)); bin.Write((sbyte)0);
                            }
                            long uOff = bin.BaseStream.Position;
                            foreach (var v in m.Vertices) { var uv = v.UVs.Count > 0 ? v.UVs[0] : Vector3.Zero; bin.Write(uv.X); bin.Write(uv.Y); }
                            long iOff = bin.BaseStream.Position;
                            foreach (int i in idx) bin.Write(i);
                            Pad();
                            tris += idx.Count / 3;
                            // winding: +1 when the right-handed face normal (B-A)x(C-A) agrees with the vertex normals
                            double agree = 0;
                            for (int t = 0; t + 2 < idx.Count; t += 3)
                            {
                                var A = m.Vertices[idx[t]]; var B = m.Vertices[idx[t + 1]]; var C = m.Vertices[idx[t + 2]];
                                var fn = Vector3.Cross(B.Position - A.Position, C.Position - A.Position);
                                var vn = new Vector3(A.Normal.X + B.Normal.X + C.Normal.X, A.Normal.Y + B.Normal.Y + C.Normal.Y, A.Normal.Z + B.Normal.Z + C.Normal.Z);
                                agree += Math.Sign(Vector3.Dot(fn, vn)) * fn.Length();
                            }
                            meshes.Add(new { mat = Path.GetFileNameWithoutExtension(mat.MTD ?? ""), matName = mat.Name, vc = m.Vertices.Count, ic = idx.Count, p = pOff, n = nOff, u = uOff, i = iOff,
                                             cull = fs.CullBackfaces, wind = agree >= 0 ? 1 : -1 });
                        }
                    models[key] = new { file = Path.GetFileName(file), meshes, lo = new[] { lo.X, lo.Y, lo.Z }, hi = new[] { hi.X, hi.Y, hi.Z } };
                }
                parts.Add(new
                {
                    name = part.name, model = key, tile, kind = part.piece ? "m" : "a",
                    pos = new[] { gp.X, gp.Y, gp.Z }, rot = new[] { part.rot.X, part.rot.Y, part.rot.Z }, scale = new[] { part.scale.X, part.scale.Y, part.scale.Z },
                    m = new[] { M.M11, M.M12, M.M13, M.M21, M.M22, M.M23, M.M31, M.M32, M.M33, M.M41, M.M42, M.M43 },
                });
            }
        }
        var json = System.Text.Json.JsonSerializer.Serialize(new { center = new[] { cx, cz }, radius, parts, models });
        File.WriteAllText(Path.Combine(outDir, "scene.json"), json);
        Console.WriteLine($"SCENE|parts={parts.Count}|models={models.Count}|missing={missing}|tris={tris}|bin={bin.BaseStream.Length}");
        return 0;
    }

    // Events whose instruction args (as int32 at any 4-byte offset) or parameter defaults hold one of the values:
    // prints the event, then every instruction of it as bank[id] + args hex. Values may be "a-b" ranges.
    static int EmevdGrep(string path, IEnumerable<string> values)
    {
        var ranges = values.Select(v => Path.GetFileName(v)).SelectMany(v => v.Split(',')).Select(v => v.Split('-')).Select(p => (lo: long.Parse(p[0]), hi: long.Parse(p[^1]))).ToList();
        var e = EMEVD.Read(path);
        bool Hit(byte[] a) { for (int i = 0; i + 4 <= a.Length; i += 4) { long x = BitConverter.ToInt32(a, i); if (ranges.Any(r => x >= r.lo && x <= r.hi)) return true; } return false; }
        foreach (var ev in e.Events)
        {
            var hits = ev.Instructions.Where(ins => Hit(ins.ArgData)).ToList();
            if (hits.Count == 0) continue;
            Console.WriteLine($"EVENT {ev.ID} rest={ev.RestBehavior} params={ev.Parameters.Count} hits={hits.Count}");
            for (int k = 0; k < ev.Instructions.Count; k++)
            {
                var ins = ev.Instructions[k];
                var ints = Enumerable.Range(0, ins.ArgData.Length / 4).Select(i => BitConverter.ToInt32(ins.ArgData, i * 4));
                Console.WriteLine($"  {(Hit(ins.ArgData) ? "*" : " ")}{k,3} {ins.Bank}[{ins.ID:00}] {string.Join(" ", ints)}");
            }
        }
        return 0;
    }

    // Moves ER Belurat's GI volumes into the m60_*_60 tiles. A volume = an EnvironmentMapPoint + EnvironmentMapEffectBox
    // pair named Env_Point/Env_BoxNNN, its ivInfo files (GIIV0NNN_tt, one per time slot) and its envmap textures (GIIV
    // W/X/Y/Z volumes + GILM cube map) per quality. Plan TSV: first row "T x y z yaw" (er_align.py), then "tile id" rows.
    // The tile's own EnvMapPoint/EffectBox regions are replaced; every other MSB entry must read back unchanged. The SH
    // direction textures are copied as they are (not rotated with the layout).
    static int ErLight(string erMsbPath, string erDir, string tplDir, string planPath, string msbIn, string outRoot)
    {
        var rows = File.ReadAllLines(planPath).Where(l => l.Length > 0 && !l.StartsWith('#')).Select(l => l.Split('\t')).ToList();
        var T = new Vector3(Fl(rows[0][1]), Fl(rows[0][2]), Fl(rows[0][3]));
        float yaw = Fl(rows[0][4]);
        var plan = rows.Skip(1).GroupBy(c => c[0]).ToDictionary(g => g.Key, g => g.Select(c => int.Parse(c[1])).ToList());
        var er = MSBE.Read(erMsbPath);
        double th = yaw * Math.PI / 180;
        float c = (float)Math.Round(Math.Cos(th), 7), s = (float)Math.Round(Math.Sin(th), 7);
        Vector3 Pos(Vector3 p) => new Vector3(p.X * c + p.Z * s, p.Y, -p.X * s + p.Z * c) + T;
        Vector3 Rot(Vector3 r)
        {
            if (Math.Abs(r.X) > 0.01 || Math.Abs(r.Z) > 0.01) throw new Exception($"non-yaw rotation {r}");
            float y = r.Y + yaw;
            while (y > 180) y -= 360;
            while (y <= -180) y += 360;
            return new Vector3(0, y, 0);
        }
        int bad = 0;
        foreach (var (tile, ids) in plan)
        {
            var origin = new Vector3(int.Parse(tile[4..6]) * 256, 0, int.Parse(tile[7..9]) * 256);
            string msbPath = Path.Combine(msbIn, tile + ".msb.dcx");
            var msb = MSB_NR.Read(msbPath);
            var before = Dump(msb).Where(r => !r.StartsWith("R|EnvMapPoint") && !r.StartsWith("R|EnvMapEffectBox")).ToList();
            var tplP = msb.Regions.EnvMapPoints.First();
            var tplB = msb.Regions.EnvMapEffectBoxs.First();
            int oldP = msb.Regions.EnvMapPoints.Count, oldB = msb.Regions.EnvMapEffectBoxs.Count;
            msb.Regions.EnvMapPoints.Clear();
            msb.Regions.EnvMapEffectBoxs.Clear();
            int rid = msb.Regions.GetEntries().Select(r => ((MSB_NR.Region)r).RegionID).DefaultIfEmpty(0).Max() + 1;
            foreach (int id in ids)
            {
                var ep = er.Regions.EnvironmentMapPoints.Single(r => r.Name == $"Env_Point{id:000}");
                var eb = er.Regions.EnvironmentMapEffectBoxes.Single(r => r.Name == $"Env_Box{id:000}");
                var p = (MSB_NR.Region.EnvMapPoint)tplP.DeepCopy();
                p.Name = ep.Name; p.Position = Pos(ep.Position) - origin; p.Rotation = Rot(ep.Rotation); p.RegionID = rid++;
                p.Shape = new MSB.Shape.Point();
                p.Unk00 = ep.UnkT00; p.Unk04 = ep.UnkT04; p.Unk08 = -1; p.Unk0C = 0;
                p.Unk0D = (byte)(ep.UnkT0D ? 1 : 0); p.Unk0E = (byte)(ep.UnkT0E ? 1 : 0); p.Unk0F = (byte)(ep.UnkT0F ? 1 : 0);
                p.Unk10 = ep.UnkT10; p.Unk14 = ep.UnkT14; p.Unk18 = BitConverter.ToInt32(ep.UnkMapID); p.Unk1C = 0;
                p.Unk20 = ep.UnkT20; p.Unk24 = ep.UnkT24; p.Unk28 = ep.UnkT28; p.Unk2C = ep.UnkT2C; p.Unk2D = ep.UnkT2D; p.Unk2E = 0;
                msb.Regions.EnvMapPoints.Add(p);
                var box = (MSB.Shape.Box)eb.Shape;
                var b = (MSB_NR.Region.EnvMapEffectBox)tplB.DeepCopy();
                b.Name = eb.Name; b.Position = Pos(eb.Position) - origin; b.Rotation = Rot(eb.Rotation); b.RegionID = rid++;
                b.Shape = new MSB.Shape.Box(box.Width, box.Depth, box.Height);
                b.DisplayDistance = eb.DisplayDistance; b.FadeDistance = eb.FadeDistance; b.ApplyParallaxCorrection = eb.ParallaxCorrection;
                b.Priority = eb.Priority; b.Unk0A = eb.UnkT0A; b.Unk0C = b.Unk10 = b.Unk14 = b.Unk18 = b.Unk1C = b.Unk20 = 0;
                b.AmbientDiffuseIntensity = eb.AmbientDiffuseIntensity; b.AmbientSpecularIntensity = eb.AmbientSpecularIntensity;
                b.Unk2C = eb.UnkT2C; b.Unk2E = (byte)(eb.IsModifyLight ? 1 : 0); b.Unk2F = (byte)(eb.UnkT2F ? 1 : 0); b.Unk30 = eb.UnkT30;
                b.Unk32 = (byte)(eb.UnkT32 ? 1 : 0); b.Unk33 = (byte)(eb.UnkT33 ? 1 : 0); b.Unk34 = eb.UnkT34; b.Unk36 = eb.UnkT36; b.Unk38 = 0;
                msb.Regions.EnvMapEffectBoxs.Add(b);
            }
            string msbOut = Path.Combine(outRoot, "map", "mapstudio", tile + ".msb.dcx");
            Directory.CreateDirectory(Path.GetDirectoryName(msbOut));
            if (File.Exists(msbOut)) File.Delete(msbOut);
            msb.Write(msbOut);
            var back = MSB_NR.Read(msbOut);
            var after = Dump(back).Where(r => !r.StartsWith("R|EnvMapPoint") && !r.StartsWith("R|EnvMapEffectBox")).ToList();
            bool same = before.SequenceEqual(after);
            bool envOk = back.Regions.EnvMapPoints.Count == ids.Count && back.Regions.EnvMapEffectBoxs.Count == ids.Count;
            if (!same || !envOk) bad++;
            Console.WriteLine($"MSB|{tile}|env {oldP}/{oldB} -> {back.Regions.EnvMapPoints.Count}/{back.Regions.EnvMapEffectBoxs.Count}|othersUnchanged={same}");

            string tdir = Path.Combine(outRoot, "map", "m60", tile);
            Directory.CreateDirectory(tdir);
            string prefix = @"W:\CL\data\Target\INTERROOT_win64\map\" + tile + @"\tex\Envmap\";
            var u16 = System.Text.Encoding.Unicode;
            byte[] from = u16.GetBytes("m20_00_00_00"), to = u16.GetBytes(tile);
            foreach (var q in new[] { "high", "middle", "low" })
            {
                var src = BND4.Read(Path.Combine(erDir, $"m20_00_00_00_{q}.ivinfobnd.dcx"));
                var bnd = BND4.Read(Directory.GetFiles(tplDir, $"*_{q}.ivinfobnd.dcx").Single());
                var flags = bnd.Files[0].Flags;
                bnd.Files.Clear();
                foreach (int id in ids)
                    for (int tt = 0; tt < 7; tt++)
                    {
                        string leaf = $"GIIV{id:0000}_{tt:00}";
                        var f = src.Files.Single(x => x.Name.EndsWith($"m20_00_00_00_{leaf}.ivInfo"));
                        bnd.Files.Add(new BinderFile(flags, bnd.Files.Count, prefix + q + @"\IvInfo\" + tile + "_" + leaf + ".ivInfo", f.Bytes.ToArray()));
                    }
                bad += WriteBinder(bnd, Path.Combine(tdir, $"{tile}_{q}.ivinfobnd.dcx"));
                for (int tt = 0; tt < 7; tt++)
                {
                    var es = BND4.Read(Path.Combine(erDir, $"m20_00_00_00_envmap_{tt:00}_{q}_00.tpfbnd.dcx"));
                    var env = BND4.Read(Directory.GetFiles(tplDir, $"*_envmap_{tt:00}_{q}_00.tpfbnd.dcx").Single());
                    var fl = env.Files[0].Flags;
                    env.Files.Clear();
                    var leaves = ids.SelectMany(id => new[] { "W", "X", "Y", "Z" }.Select(k => $"GIIV{id:0000}_{tt:00}_{k}"))
                                    .Concat(ids.Select(id => $"GILM{id:0000}_{tt:00}_rem")).ToList();
                    foreach (var leaf in leaves)
                    {
                        var f = es.Files.Single(x => x.Name.EndsWith($"m20_00_00_00_{leaf}.tpf"));
                        var data = f.Bytes.ToArray();
                        // texture name inside the TPF: same length (UTF-16), exactly one occurrence
                        int at = data.AsSpan().IndexOf(from), hits = 0;
                        for (int i = at; i >= 0; i = data.AsSpan(i + 1).IndexOf(from) is var j && j >= 0 ? i + 1 + j : -1) { to.CopyTo(data, i); hits++; }
                        if (hits != 1) { Console.WriteLine($"BAD tpf name hits={hits} {leaf}"); bad++; }
                        env.Files.Add(new BinderFile(fl, env.Files.Count, prefix + q + @"\" + $"{tt:00}" + @"\" + tile + "_" + leaf + ".tpf", data));
                    }
                    bad += WriteBinder(env, Path.Combine(tdir, $"{tile}_envmap_{tt:00}_{q}_00.tpfbnd.dcx"));
                }
            }
            Console.WriteLine($"LIGHT|{tile}|volumes={ids.Count}");
        }
        Console.WriteLine($"ERLIGHT|bad={bad}");
        return bad == 0 ? 0 : 1;
    }

    // Writes a binder (keeps the compression it was read with) and reads it back: same names and bytes.
    static int WriteBinder(BND4 bnd, string path)
    {
        var bytes = bnd.Write();
        var back = BND4.Read(bytes);
        bool ok = DCX.Is(bytes) && back.Files.Count == bnd.Files.Count &&
                  back.Files.Zip(bnd.Files).All(p => p.First.Name == p.Second.Name && p.First.ID == p.Second.ID && p.First.Bytes.Span.SequenceEqual(p.Second.Bytes.Span));
        if (!ok) { Console.WriteLine($"BAD binder {path}"); return 1; }
        if (File.Exists(path)) File.Delete(path);
        File.WriteAllBytes(path, bytes);
        return 0;
    }

    // Every model, event, region, route and part (P|/R|/E|/M|/T| prefixed rows); "er" reads ER's MSBE (DLC maps).
    // btlport <src.btl.dcx> <template.btl.dcx> <plan.tsv> <out.btl.dcx>
    // New light bank with the template's header (version / light size / DCX) holding clones of source lights.
    // plan rows: srcIndex \t newName \t x \t y \t z   (only name and position change; every other field is copied)
    static int BtlPort(string srcPath, string tplPath, string planPath, string outPath)
    {
        var src = BTL.Read(srcPath); var tpl = BTL.Read(tplPath);
        if (src.LightSize != tpl.LightSize || src.LongOffsets != tpl.LongOffsets) { Console.WriteLine("FAIL light layout differs"); return 1; }
        var plan = File.ReadAllLines(planPath).Where(l => l.Length > 0 && !l.StartsWith('#')).Select(l => l.Split('\t')).ToList();
        var outB = new BTL { Version = tpl.Version, LightSize = tpl.LightSize, LongOffsets = tpl.LongOffsets, Compression = tpl.Compression, Lights = new List<BTL.Light>() };
        foreach (var r in plan)
        {
            var l = src.Lights[int.Parse(r[0])].Clone();
            l.Name = r[1]; l.Position = new Vector3(Fl(r[2]), Fl(r[3]), Fl(r[4]));
            if (r.Length > 5) l.DiffusePower = Fl(r[5]);
            outB.Lights.Add(l);
        }
        if (File.Exists(outPath)) File.Delete(outPath);
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(outPath))!);
        outB.Write(outPath);
        var back = BTL.Read(outPath); int bad = 0;
        if (back.Version != tpl.Version || back.Compression != tpl.Compression || back.Lights.Count != plan.Count) bad++;
        string Strip(string row) => string.Join("\t", row.Split('\t').Where(c => !c.StartsWith("Name=") && !c.StartsWith("Position=") && !c.StartsWith("DiffusePower=")));
        for (int i = 0; i < plan.Count; i++)
        {
            var b = back.Lights[i]; var s = src.Lights[int.Parse(plan[i][0])];
            float dp = plan[i].Length > 5 ? Fl(plan[i][5]) : s.DiffusePower;
            if (b.Name != plan[i][1] || Vector3.Distance(b.Position, new Vector3(Fl(plan[i][2]), Fl(plan[i][3]), Fl(plan[i][4]))) > 1e-4f || b.DiffusePower != dp || Strip(Row(b)) != Strip(Row(s)))
            { Console.WriteLine($"  BAD light {i} {plan[i][1]}"); bad++; }
        }
        Console.WriteLine($"BTLPORT|lights={back.Lights.Count}|version={back.Version}|dcx={back.Compression}|bad={bad}");
        return bad == 0 ? 0 : 1;
    }

    static int AllProps(string msbPath, string outPath, bool er)
    {
        using var w = new StreamWriter(outPath) { NewLine = "\n" };
        if (er)
        {
            var m = MSBE.Read(msbPath);
            foreach (var e in m.Models.GetEntries()) w.WriteLine("M|" + Row(e));
            foreach (var e in m.Events.GetEntries()) w.WriteLine("E|" + Row(e));
            foreach (var e in m.Regions.GetEntries()) w.WriteLine("R|" + Row(e));
            foreach (var e in m.Parts.GetEntries()) w.WriteLine("P|" + Row(e));
        }
        else foreach (var row in Dump(MSB_NR.Read(msbPath))) w.WriteLine(row);
        return 0;
    }

    static int Props(string msbPath, string outPath)
    {
        var msb = MSB_NR.Read(msbPath);
        using var w = new StreamWriter(outPath) { NewLine = "\n" };
        foreach (var part in msb.Parts.GetEntries())
            if (part is MSB_NR.Part.MapPiece or MSB_NR.Part.Asset) w.WriteLine(Row(part));
        return 0;
    }

    // Rewrites non-KRAK DCX files as KRAK (the game's own format) with a read-back check. The old file is deleted
    // first, so hard links to it (staged packages) keep the old bytes.
    static int Krak(IEnumerable<string> paths)
    {
        int done = 0, kept = 0, bad = 0;
        foreach (var p in paths)
        {
            var raw = File.ReadAllBytes(p);
            if (System.Text.Encoding.ASCII.GetString(raw, 0x28, 4) == "KRAK") { kept++; continue; }
            // our DFLT writer put DCA at 0x40 (header says 0x44), so read the zlib body directly
            int usize = System.Buffers.Binary.BinaryPrimitives.ReadInt32BigEndian(raw.AsSpan(0x1C));
            int csize = System.Buffers.Binary.BinaryPrimitives.ReadInt32BigEndian(raw.AsSpan(0x20));
            int dca = raw.AsSpan(0, 0x60).IndexOf("DCA\0"u8);
            byte[] data;
            using (var z = new System.IO.Compression.ZLibStream(new MemoryStream(raw, dca + 8, csize), System.IO.Compression.CompressionMode.Decompress))
            using (var m = new MemoryStream()) { z.CopyTo(m); data = m.ToArray(); }
            if (data.Length != usize) { Console.WriteLine($"BAD size {p}"); bad++; continue; }
            var packed = DCX.Compress(data, DCX.Type.DCX_KRAK);
            var back = DCX.Decompress(packed, out var t2);
            if (t2 != DCX.Type.DCX_KRAK || !back.AsSpan().SequenceEqual(data)) { Console.WriteLine($"BAD {p}"); bad++; continue; }
            string tmp = p + ".krak.tmp";
            File.WriteAllBytes(tmp, packed);
            File.Delete(p);
            File.Move(tmp, p);
            done++;
        }
        Console.WriteLine($"KRAK|rewritten={done}|alreadyKrak={kept}|bad={bad}");
        return bad == 0 ? 0 : 1;
    }

    // assetRoots: ';'-separated dirs holding aegXXX/aegXXX_YYY.geombnd.dcx (first hit wins)
    static int Stats(string msbPath, string tileDir, string outPath, string assetRoots)
    {
        var msb = MSB_NR.Read(msbPath);
        string tile = Path.GetFileName(msbPath).Split('.')[0];
        var roots = (assetRoots ?? "").Split(';', StringSplitOptions.RemoveEmptyEntries);
        var types = new SortedDictionary<string, int>();
        var cache = new Dictionary<string, FStat>();
        var sum = new Dictionary<string, long[]>();   // kind -> placements, missing, meshes, tri0, tri1, verts, noLod
        using var w = new StreamWriter(outPath) { NewLine = "\n" };
        w.WriteLine("type\tname\tmodel\tx\ty\tz\tscale\tmeshes\ttri0\ttri1\ttri2\tverts\tnoLodMeshes\tsizeX\tsizeY\tsizeZ\tdrawGroups\ttile\ttile04\ttile0C\ttile14\tdisplayGroups");
        foreach (var part in msb.Parts.GetEntries())
        {
            string type = part.GetType().Name;
            types[type] = types.GetValueOrDefault(type) + 1;
            var p = (MSB_NR.Part)part;
            string row = $"{type}\t{p.Name}\t{p.ModelName}\t{F(p.Position.X)}\t{F(p.Position.Y)}\t{F(p.Position.Z)}\t{F(p.Scale.X)}";
            MSB_NR.Part.TileStruct t = p switch { MSB_NR.Part.MapPiece m => m.TileData, MSB_NR.Part.Asset x => x.TileData, _ => null };
            MSB_NR.Part.DisplayStruct d = p switch { MSB_NR.Part.MapPiece m => m.DisplayData, MSB_NR.Part.Asset x => x.DisplayData, _ => null };
            if (t != null)
            {
                string file = null, want = null;
                if (p is MSB_NR.Part.MapPiece && tileDir != "-")
                    file = Path.Combine(tileDir, $"{tile}_{p.ModelName.TrimStart('m')}.mapbnd.dcx");
                else if (p is MSB_NR.Part.Asset)
                {
                    string a = p.ModelName.ToLowerInvariant();
                    want = a + ".flver";
                    file = roots.Select(r => Path.Combine(r, a[..6], a + ".geombnd.dcx")).FirstOrDefault(File.Exists);
                }
                FStat s = null;
                if (file != null && !cache.TryGetValue(file, out s))
                {
                    if (File.Exists(file))
                    {
                        var fl = Flvers(file).ToList();
                        var pick = fl.FirstOrDefault(x => x.name.Equals(want, StringComparison.OrdinalIgnoreCase));
                        s = pick.f != null ? Stat(pick.f) : fl.Count > 0 ? Stat(fl[0].f) : null;
                    }
                    cache[file] = s;
                }
                if (!sum.TryGetValue(type, out var k)) sum[type] = k = new long[7];
                k[0]++;
                if (s == null) { k[1]++; row += "\t\t\t\t\t\t\t\t\t"; }
                else
                {
                    k[2] += s.Meshes; k[3] += s.Tri0; k[4] += s.Tri1; k[5] += s.Verts;
                    if (s.NoLodMeshes == s.Meshes) k[6]++;
                    row += $"\t{s.Meshes}\t{s.Tri0}\t{s.Tri1}\t{s.Tri2}\t{s.Verts}\t{s.NoLodMeshes}\t{F(s.Size.X)}\t{F(s.Size.Y)}\t{F(s.Size.Z)}";
                }
                row += "\t" + string.Join(",", d.DrawGroups.Select(x => x.ToString("X")));
                row += $"\t{string.Join("_", t.MapID)}\t{t.Unk04}\t{t.Unk0C}\t{t.Unk14}";
                row += "\t" + string.Join(",", d.DisplayGroups.Select(x => x.ToString("X")));
            }
            w.WriteLine(row);
        }
        Console.WriteLine($"{tile}\t{string.Join(" ", types.Select(kv => kv.Key + "=" + kv.Value))}");
        foreach (var (kind, k) in sum)
            Console.WriteLine($"{tile}\t{kind}\tplaced={k[0]}\tmissing={k[1]}\tmeshes={k[2]}\ttri0={k[3]}\ttri1={k[4]}\tverts={k[5]}\tnoLod={k[6]}");
        return 0;
    }
}
