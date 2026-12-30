using SoulsFormats;

static class FlvCmp
{
    // flvcmp <bnd.dcx>...: first flver's header, bones, dummies, materials (name/MTD/textures), meshes (layout sizes,
    // vertex/face set counts) — to see what a port changed
    public static int Run(string[] a)
    {
        a = a.Select(Path.GetFullPath).ToArray();
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        foreach (var p in a)
        {
            var b = BND4.Read(DCX.Decompress(File.ReadAllBytes(p)).ToArray());
            var f = FLVER2.Read(b.Files.First(x => x.Name.EndsWith(".flver", StringComparison.OrdinalIgnoreCase)).Bytes);
            var h = f.Header;
            Console.WriteLine($"{Path.GetFileName(p)} ver={h.Version:X} unicode={h.Unicode} bigEndian={h.BigEndian} bbMin={h.BoundingBoxMin} bbMax={h.BoundingBoxMax} unk5C={h.Unk5C} unk5D={h.Unk5D} unk68={h.Unk68} bones={f.Nodes.Count} dummies={f.Dummies.Count} mats={f.Materials.Count} meshes={f.Meshes.Count} layouts={string.Join("/", f.BufferLayouts.Select(l => string.Join(",", l.Select(m => m.Semantic + ":" + m.Type + ":i" + m.Index + ":s" + m.Stream + ":sm" + m.SpecialModifier))))}");
            foreach (var m in f.Materials)
            {
                Console.WriteLine($"   mat {m.Name} | {m.MTD} | tex={m.Textures.Count} gx={m.GXIndex} idx={m.Index}");
                foreach (var t in m.Textures) Console.WriteLine("      tex " + string.Join(" ", t.GetType().GetProperties().Select(pp => pp.Name + "=" + pp.GetValue(t))));
            }
            foreach (var m in f.Meshes) Console.WriteLine($"   mesh mat={m.MaterialIndex} node={m.NodeIndex} dyn={m.Dynamic} verts={m.Vertices.Count} fs={m.FaceSets.Count} vb={string.Join(",", m.VertexBuffers.Select(v => v.LayoutIndex))} bones={m.BoneIndices.Count}");
            foreach (var d in f.Dummies) Console.WriteLine($"   dummy ref={d.ReferenceID} pos={d.Position} fwd={d.Forward} up={d.Upward} parent={d.ParentBoneIndex} attach={d.AttachBoneIndex}");
            foreach (var n in f.Nodes.Take(4)) Console.WriteLine($"   node {n.Name} parent={n.ParentIndex} flags={n.Flags}");
            if (f.GXLists.Count > 0) Console.WriteLine($"   gxlists={f.GXLists.Count}");
            foreach (var pr in h.GetType().GetProperties()) Console.Write($" {pr.Name}={pr.GetValue(h)}");
            Console.WriteLine();
            for (int g = 0; g < f.GXLists.Count; g++) Console.WriteLine($"   gx{g}: " + string.Join(" ", f.GXLists[g].Select(x => $"{x.ID}/{x.Unk04}/{x.Data.Length}")) + $" term={f.GXLists[g].TerminatorID}/{f.GXLists[g].TerminatorLength}");
            foreach (var m in f.Meshes)
            {
                var v = m.Vertices[0];
                Console.WriteLine($"   v0 bi=[{string.Join(",", v.BoneIndices[0], v.BoneIndices[1], v.BoneIndices[2], v.BoneIndices[3])}] nw={v.NormalW} cols={string.Join(";", v.Colors.Select(c => $"{c.R:F2},{c.G:F2},{c.B:F2},{c.A:F2}"))} uvs={string.Join(";", v.UVs)} tan={v.Tangents.Count} bt={v.Bitangent}");
                var distinctBi = m.Vertices.Select(x => x.BoneIndices[0]).Distinct().Take(5);
                var distinctNw = m.Vertices.Select(x => x.NormalW).Distinct().Take(5);
                Console.WriteLine($"      bi0 values={string.Join(",", distinctBi)} nw values={string.Join(",", distinctNw)} colsets={string.Join(",", m.Vertices.Select(x => x.Colors.Count).Distinct())}");
                foreach (var fs in m.FaceSets) Console.WriteLine($"      fs flags={fs.Flags} tristrip={fs.TriangleStrip} cull={fs.CullBackfaces} unk06={fs.Unk06} idx={fs.Indices.Count}");
                var used = m.FaceSets.SelectMany(fs => fs.Indices).Distinct().Select(i => m.Vertices[i].Position).ToList();
                var lo = used.Aggregate(System.Numerics.Vector3.Min); var hi = used.Aggregate(System.Numerics.Vector3.Max);
                Console.WriteLine($"      bbox={m.BoundingBox?.Min}..{m.BoundingBox?.Max} unk={m.BoundingBox?.Unk} | verts half={(hi - lo) / 2} center={(hi + lo) / 2}");
            }
        }
        return 0;
    }
}
