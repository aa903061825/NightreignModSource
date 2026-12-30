using SoulsFormats;

static class MeshBB
{
    // meshbb <in bnd.dcx> <out bnd.dcx>: every FLVER member's meshes without a bounding box get one in NR's form
    // (Min = half extents, Max = rotation 0, Unk = centre, from the vertices the face sets use); meshes that have one
    // are left alone, other members untouched, same DCX. v13: NR skips such meshes in game (README 第 20 节).
    // Readback: every mesh has a box, vertex/index data unchanged.
    public static int Run(string[] a)
    {
        string inPath = Path.GetFullPath(a[0]), outPath = Path.GetFullPath(a[1]);
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        var b = BND4.Read(DCX.Decompress(File.ReadAllBytes(inPath), out DCX.Type dcxType).ToArray());
        int added = 0, meshes = 0, bad = 0;
        foreach (var f in b.Files.Where(x => x.Name.EndsWith(".flver", StringComparison.OrdinalIgnoreCase)))
        {
            var src = f.Bytes.ToArray();
            var fl = FLVER2.Read(src);
            foreach (var m in fl.Meshes)
            {
                meshes++;
                if (m.BoundingBox != null) continue;
                var used = m.FaceSets.SelectMany(fs => fs.Indices).Distinct().Select(i => m.Vertices[i].Position).ToList();
                if (used.Count == 0) used = m.Vertices.Select(v => v.Position).ToList();
                var lo = used.Aggregate(System.Numerics.Vector3.Min); var hi = used.Aggregate(System.Numerics.Vector3.Max);
                m.BoundingBox = new FLVER2.Mesh.BoundingBoxes { Min = (hi - lo) / 2, Max = System.Numerics.Vector3.Zero, Unk = (hi + lo) / 2 };
                added++;
            }
            var bytes = fl.Write();
            var o = FLVER2.Read(src); var r = FLVER2.Read(bytes);
            for (int i = 0; i < o.Meshes.Count; i++)
            {
                var om = o.Meshes[i]; var rm = r.Meshes[i];
                if (rm.BoundingBox == null || om.Vertices.Count != rm.Vertices.Count || om.FaceSets.Count != rm.FaceSets.Count) { bad++; continue; }
                for (int j = 0; j < om.Vertices.Count; j++) if ((om.Vertices[j].Position - rm.Vertices[j].Position).Length() > 1e-5) { bad++; break; }
                for (int k = 0; k < om.FaceSets.Count; k++) if (!om.FaceSets[k].Indices.SequenceEqual(rm.FaceSets[k].Indices)) bad++;
            }
            f.Bytes = bytes;
        }
        if (bad > 0) { Console.WriteLine($"MESHBB BAD {bad} {inPath}"); return 1; }
        Directory.CreateDirectory(Path.GetDirectoryName(outPath)!);
        File.WriteAllBytes(outPath, DCX.Compress(b.Write(), dcxType).ToArray());
        var chk = BND4.Read(DCX.Decompress(File.ReadAllBytes(outPath)).ToArray());
        int still = chk.Files.Where(x => x.Name.EndsWith(".flver", StringComparison.OrdinalIgnoreCase)).Sum(x => FLVER2.Read(x.Bytes).Meshes.Count(m => m.BoundingBox == null));
        Console.WriteLine($"MESHBB|{Path.GetFileName(outPath)}|{dcxType}|meshes={meshes}|added={added}|still={still}");
        return still == 0 ? 0 : 1;
    }
}
