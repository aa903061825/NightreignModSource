using SoulsFormats;

static class MatTex
{
    // mattex <in bnd.dcx> <out bnd.dcx> <allmaterial.matbinbnd.dcx>: FLVER materials brought in line with vanilla NR map
    // pieces and the author's other 950 pieces (v14, README 第 21 节): Index = first slot of the same material (the stair
    // set had 0 on all four distinct materials -> every mesh on the brick-blend material 0, whose shader wants vertex
    // colour + a second UV the rail meshes don't have; in game only the brick mesh was drawn, author's file and ours);
    // Name = the matbin's own name (MTD stem; was lower-cased); when a material lists no textures, one entry per matbin
    // sampler (ParamName = sampler type, empty path, tiling 1). Other members, meshes and the DCX stay as they were;
    // readback checks geometry is untouched. 4th arg "idx": only the Index fix (the author's other pieces with two
    // distinct materials on one slot: vanilla NR never has that, 115 files in v13).
    public static int Run(string[] a)
    {
        string inPath = Path.GetFullPath(a[0]), outPath = Path.GetFullPath(a[1]), matPath = Path.GetFullPath(a[2]);
        bool idxOnly = a.Length > 3 && a[3] == "idx";
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        var mats = BND4.Read(DCX.Decompress(File.ReadAllBytes(matPath)).ToArray()).Files
            .GroupBy(f => Path.GetFileNameWithoutExtension(f.Name).ToLowerInvariant())
            .ToDictionary(g => g.Key, g => MATBIN.Read(g.First().Bytes));
        var b = BND4.Read(DCX.Decompress(File.ReadAllBytes(inPath), out DCX.Type dcxType).ToArray());
        int renamed = 0, filled = 0, reindexed = 0, bad = 0;
        foreach (var f in b.Files.Where(x => x.Name.EndsWith(".flver", StringComparison.OrdinalIgnoreCase)))
        {
            var src = f.Bytes.ToArray();
            var fl = FLVER2.Read(src);
            foreach (var m in fl.Materials.Where(_ => !idxOnly))
            {
                string stem = Path.GetFileNameWithoutExtension(m.MTD);
                if (!mats.TryGetValue(stem.ToLowerInvariant(), out var mb)) { Console.WriteLine($"MATTEX NOMATBIN {stem}"); bad++; continue; }
                if (m.Name != stem) { m.Name = stem; renamed++; }
                if (m.Textures.Count == 0)
                {
                    foreach (var s in mb.Samplers)
                        m.Textures.Add(new FLVER2.Texture { ParamName = s.Type, Path = "", TilingScale = new System.Numerics.Vector2(1, 1) });
                    filled++;
                }
            }
            // Index = position of the first material with the same name and MTD (vanilla: a repeated material points
            // back to its first slot). The stair set had 0 everywhere, i.e. every mesh on material 0 (the brick blend).
            for (int i = 0; i < fl.Materials.Count; i++)
            {
                var m = fl.Materials[i];
                int first = fl.Materials.FindIndex(x => x.Name == m.Name && x.MTD == m.MTD);
                if (m.Index != first) { m.Index = first; reindexed++; }
            }
            var bytes = fl.Write();
            var o = FLVER2.Read(src); var r = FLVER2.Read(bytes);
            if (o.Meshes.Count != r.Meshes.Count) bad++;
            for (int i = 0; i < o.Meshes.Count && i < r.Meshes.Count; i++)
            {
                var om = o.Meshes[i]; var rm = r.Meshes[i];
                if (om.Vertices.Count != rm.Vertices.Count || om.FaceSets.Count != rm.FaceSets.Count || om.MaterialIndex != rm.MaterialIndex
                    || (om.BoundingBox == null) != (rm.BoundingBox == null)) { bad++; continue; }
                for (int j = 0; j < om.Vertices.Count; j++) if ((om.Vertices[j].Position - rm.Vertices[j].Position).Length() > 1e-5) { bad++; break; }
                for (int k = 0; k < om.FaceSets.Count; k++) if (!om.FaceSets[k].Indices.SequenceEqual(rm.FaceSets[k].Indices) || om.FaceSets[k].Flags != rm.FaceSets[k].Flags) bad++;
            }
            if ((!idxOnly && r.Materials.Any(m => m.Textures.Count == 0)) || r.Materials.Select((m, i) => m.Index != r.Materials.FindIndex(x => x.Name == m.Name && x.MTD == m.MTD)).Any(x => x)) bad++;
            f.Bytes = bytes;
        }
        if (bad > 0) { Console.WriteLine($"MATTEX BAD {bad} {inPath}"); return 1; }
        Directory.CreateDirectory(Path.GetDirectoryName(outPath)!);
        File.WriteAllBytes(outPath, DCX.Compress(b.Write(), dcxType).ToArray());
        Console.WriteLine($"MATTEX|{Path.GetFileName(outPath)}|{dcxType}|renamed={renamed}|filled={filled}|reindexed={reindexed}");
        return 0;
    }
}
