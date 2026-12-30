using SoulsFormats;

static class FlvPort
{
    // flvport <src geombnd> <member file name> <template mapbnd> <out mapbnd> <member stem> <material prefix>
    // An ER map asset FLVER rebuilt as an NR map piece the way the Belurat author ported aeg050_628 (their m760877,
    // the template): NR header (Version 0x20021, Unk68 1, Unk74 16), one buffer per layout member with
    // BoneIndices/UShort2 added after Tangent (rigid: all 0), one GX00 list per material, materials named
    // <prefix><ER matxml stem> with no texture list (the NR matbin carries the samplers), every mesh on node 0,
    // face sets Unk06 0. Mesh bounding boxes in NR's form (Min = half extents, Max = rotation 0, Unk = centre, from the
    // vertices the face sets use): without them the game skips the mesh (v12: the stone rails of m760877 were
    // invisible in game, the author's file has none either; every vanilla NR map mesh has one). Member <stem>/Model/<stem>.flver, ID 200, binder header and DCX
    // from the template. Readback compares every vertex and index against the source.
    public static int Run(string[] a)
    {
        string srcPath = Path.GetFullPath(a[0]), tplPath = Path.GetFullPath(a[2]), outPath = Path.GetFullPath(a[3]);
        string member = a[1], stem = a[4], prefix = a[5];
        // optional 7th arg: material names by source material index, ',' separated (e.g. the template's own names, so
        // its matbins are reused); empty entries fall back to <prefix><ER matxml stem>
        var names = a.Length > 6 ? a[6].Split(',') : Array.Empty<string>();
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        var srcB = BND4.Read(DCX.Decompress(File.ReadAllBytes(srcPath)).ToArray());
        var srcBytes = srcB.Files.Single(f => Path.GetFileName(f.Name.Replace('\\', '/')).Equals(member, StringComparison.OrdinalIgnoreCase)).Bytes;
        var src = FLVER2.Read(srcBytes);
        var tplB = BND4.Read(DCX.Decompress(File.ReadAllBytes(tplPath), out DCX.Type dcxType).ToArray());
        if (tplB.Files.Count != 1) throw new Exception("template binder must hold one flver");
        var tpl = FLVER2.Read(tplB.Files[0].Bytes);
        var tplMembers = tpl.BufferLayouts.Where(l => l.Count == 1).Select(l => l[0]).ToList();

        // every mesh gets its own one-member layouts (as in the template); stream: Position 0, Normal 1, Tangent 2,
        // BoneIndices 4, then the remaining members from 7 in order (template mesh0: color 7, UV 8, UV 9; others: UV 7)
        var layouts = new List<FLVER2.BufferLayout>();
        var bi = tplMembers.First(x => x.Semantic == FLVER.LayoutSemantic.BoneIndices);

        var outF = FLVER2.Read(tplB.Files[0].Bytes);  // carries the template's header and extras
        outF.Header.BoundingBoxMin = src.Header.BoundingBoxMin;
        outF.Header.BoundingBoxMax = src.Header.BoundingBoxMax;
        outF.Nodes = src.Nodes;
        outF.Dummies = src.Dummies;
        outF.Materials = new List<FLVER2.Material>();
        outF.GXLists = new List<FLVER2.GXList>();
        for (int i = 0; i < src.Materials.Count; i++)
        {
            var sm = src.Materials[i];
            var mstem = Path.GetFileNameWithoutExtension(sm.MTD.Replace('\\', '/'));
            var gx = new FLVER2.GXList { TerminatorID = tpl.GXLists[0].TerminatorID, TerminatorLength = tpl.GXLists[0].TerminatorLength };
            foreach (var it in tpl.GXLists[0]) gx.Add(new FLVER2.GXItem(it.ID, it.Unk04, (byte[])it.Data.Clone()));
            outF.GXLists.Add(gx);
            var tm = tpl.Materials[0];
            var mname = i < names.Length && names[i] != "" ? names[i] : prefix + mstem;
            outF.Materials.Add(new FLVER2.Material(mname.ToLowerInvariant(), mname + ".matxml", tm.Index) { GXIndex = i, Textures = new List<FLVER2.Texture>() });
            Console.WriteLine($"material {i}: {sm.MTD} -> {mname}.matxml");
        }
        outF.Meshes = new List<FLVER2.Mesh>();
        var keptColors = new List<int>();
        // env FLVPORT_KEEP=<source mesh indices, ','>: only those meshes (debug: what a partly drawn model looks like)
        var keep = Environment.GetEnvironmentVariable("FLVPORT_KEEP")?.Split(',').Select(int.Parse).ToHashSet();
        foreach (var sm in src.Meshes.Where((m, i) => keep == null || keep.Contains(i)))
        {
            if (sm.UseBoneWeights || sm.Dynamic != 0) throw new Exception("weighted/dynamic mesh");
            var members = sm.VertexBuffers.SelectMany(vb => src.BufferLayouts[vb.LayoutIndex]).ToList();
            // ER vertex color index 1 (the red channel set) is dropped, index 0 kept: aeg050_628 -> m760877
            var colorKeep = members.Where(m => m.Semantic == FLVER.LayoutSemantic.VertexColor).Select(m => m.Index == 0).ToList();
            var want = new List<FLVER.LayoutMember>();
            int extra = 7;
            foreach (var m in members)
            {
                if (m.Semantic is FLVER.LayoutSemantic.BoneIndices or FLVER.LayoutSemantic.BoneWeights) continue;
                if (m.Semantic == FLVER.LayoutSemantic.VertexColor && m.Index != 0) continue;
                int stream = m.Semantic switch
                {
                    FLVER.LayoutSemantic.Position => 0, FLVER.LayoutSemantic.Normal => 1, FLVER.LayoutSemantic.Tangent => 2,
                    _ => extra++,
                };
                if (m.Semantic is FLVER.LayoutSemantic.Bitangent) throw new Exception("bitangent stream unknown");
                want.Add(new FLVER.LayoutMember(m.Type, m.Semantic, m.Index, stream, 0));
                if (m.Semantic == FLVER.LayoutSemantic.Tangent) want.Add(new FLVER.LayoutMember(bi.Type, bi.Semantic, bi.Index, 4, 0));
            }
            if (want.Count(x => x.Semantic == FLVER.LayoutSemantic.BoneIndices) != 1) throw new Exception("bone indices placement");
            var nm = new FLVER2.Mesh { MaterialIndex = sm.MaterialIndex, NodeIndex = 0, Dynamic = 0, BoundingBox = null, Vertices = sm.Vertices, BoneIndices = new List<int>() };
            int k = 0;
            nm.VertexBuffers = new List<FLVER2.VertexBuffer>();
            foreach (var m in want)
            {
                layouts.Add(new FLVER2.BufferLayout { m });
                nm.VertexBuffers.Add(new FLVER2.VertexBuffer(layouts.Count - 1) { BufferIndex = k++ });
            }
            foreach (var v in nm.Vertices)
            {
                if (v.Colors.Count != colorKeep.Count) throw new Exception("vertex color count");
                v.Colors = v.Colors.Where((c, i) => colorKeep[i]).ToList();
            }
            keptColors.Add(colorKeep.Count(x => x));
            foreach (var v in nm.Vertices) { v.BoneIndices[0] = v.BoneIndices[1] = v.BoneIndices[2] = v.BoneIndices[3] = 0; v.NormalW = 0; }
            nm.FaceSets = sm.FaceSets.Select(fs => new FLVER2.FaceSet(fs.Flags, fs.TriangleStrip, fs.CullBackfaces, 0, new List<int>(fs.Indices))).ToList();
            var used = nm.FaceSets.SelectMany(fs => fs.Indices).Distinct().Select(i => nm.Vertices[i].Position).ToList();
            var lo = used.Aggregate(System.Numerics.Vector3.Min); var hi = used.Aggregate(System.Numerics.Vector3.Max);
            nm.BoundingBox = new FLVER2.Mesh.BoundingBoxes { Min = (hi - lo) / 2, Max = System.Numerics.Vector3.Zero, Unk = (hi + lo) / 2 };
            outF.Meshes.Add(nm);
            Console.WriteLine($"mesh mat={nm.MaterialIndex} verts={nm.Vertices.Count} buffers={string.Join(",", want.Select(m => m.Semantic + ":" + m.Type + ":i" + m.Index + ":s" + m.Stream))} facesets={string.Join(",", nm.FaceSets.Select(f => f.Flags + ":" + f.Indices.Count))}");
        }
        outF.BufferLayouts = layouts;
        var bytes = outF.Write();

        // readback against a fresh read of the source
        var back = FLVER2.Read(bytes);
        var orig = FLVER2.Read(srcBytes);
        int bad = 0;
        var origMeshes = orig.Meshes.Where((m, i) => keep == null || keep.Contains(i)).ToList();
        for (int i = 0; i < origMeshes.Count; i++)
        {
            var o = origMeshes[i]; var b = back.Meshes[i];
            if (b.BoundingBox == null) bad++;
            if (o.Vertices.Count != b.Vertices.Count) { bad++; continue; }
            for (int j = 0; j < o.Vertices.Count; j++)
            {
                var ov = o.Vertices[j]; var bv = b.Vertices[j];
                if ((ov.Position - bv.Position).Length() > 1e-5 || (ov.Normal - bv.Normal).Length() > 1e-2 || ov.UVs.Count != bv.UVs.Count || bv.Colors.Count != keptColors[i]) { bad++; continue; }
                for (int u = 0; u < ov.UVs.Count; u++) if ((ov.UVs[u] - bv.UVs[u]).Length() > 1e-3) bad++;
            }
            for (int f = 0; f < o.FaceSets.Count; f++) if (!o.FaceSets[f].Indices.SequenceEqual(b.FaceSets[f].Indices)) bad++;
        }
        if (bad > 0) { Console.WriteLine($"READBACK BAD {bad}"); return 1; }

        var outB = BND4.Read(DCX.Decompress(File.ReadAllBytes(tplPath)).ToArray());
        outB.Files[0].Bytes = bytes;
        outB.Files[0].Name = $"{stem}/Model/{stem}.flver";
        Directory.CreateDirectory(Path.GetDirectoryName(outPath)!);
        File.WriteAllBytes(outPath, DCX.Compress(outB.Write(), dcxType).ToArray());
        var chk = BND4.Read(DCX.Decompress(File.ReadAllBytes(outPath)).ToArray());
        if (!chk.Files[0].Bytes.Span.SequenceEqual(bytes)) { Console.WriteLine("BINDER READBACK BAD"); return 1; }
        Console.WriteLine($"OK {outPath} {bytes.Length} bytes, {dcxType}, member {chk.Files[0].ID} {chk.Files[0].Name}");
        return 0;
    }
}
