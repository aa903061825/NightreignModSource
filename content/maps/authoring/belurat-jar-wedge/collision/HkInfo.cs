using HKLib.hk2018;
using HKLib.Serialization.hk2018.Binary;
using SoulsFormats;

static class HkInfo
{
    // hkinfo <hkxbhd> [id...]: per hit file of the binder (all, or the given ids): shape type, triangles, material /
    // shape-tag histogram. Compressed mesh: also prints the section / tree field names once (for working out tags).
    public static int Run(string[] a)
    {
        string bhd = Path.GetFullPath(a[0]);
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        var bxf = BXF4.Read(bhd, Path.ChangeExtension(bhd, ".hkxbdt"));
        var ser = new HavokBinarySerializer();
        var comp = bxf.Files.FirstOrDefault(f => f.Name.EndsWith(".compendium.dcx"));
        if (comp != null) ser.LoadCompendium(new MemoryStream(DCX.Decompress(comp.Bytes).ToArray()));
        var want = a.Skip(1).ToHashSet();
        bool shown = false;
        foreach (var f in bxf.Files.Where(f => f.Name.EndsWith(".hkx.dcx")))
        {
            string id = Path.GetFileName(f.Name).Split('_').Last().Split('.')[0];
            if (want.Count > 0 && !want.Contains(id)) continue;
            var objs = ser.ReadAllObjects(new MemoryStream(DCX.Decompress(f.Bytes).ToArray())).ToList();
            foreach (var sys in objs.OfType<hknpPhysicsSystemData>())
                foreach (var b in sys.m_bodyCinfos)
                {
                    string info = "";
                    if (b.m_shape is hknpExternMeshShape ems && ems.m_geometry is hknpDefaultExternMeshShapeGeometry g)
                        info = $"EXTERN tris={g.m_geometry.m_triangles.Count} mats=" + string.Join(",", g.m_geometry.m_triangles.GroupBy(t => t.m_material).OrderBy(x => x.Key).Select(x => $"{x.Key}:{x.Count()}"));
                    else if (b.m_shape is hknpCompressedMeshShape cms)
                    {
                        var t = ((hknpCompressedMeshShapeData)cms.m_data).m_meshTree;
                        if (!shown)
                        {
                            shown = true;
                            Console.WriteLine("TREEFIELDS " + string.Join(",", t.GetType().GetFields().Select(x => x.Name + ":" + x.FieldType.Name)));
                            Console.WriteLine("SECFIELDS " + string.Join(",", t.m_sections[0].GetType().GetFields().Select(x => x.Name + ":" + x.FieldType.Name)));
                            Console.WriteLine("SHAPEFIELDS " + string.Join(",", cms.GetType().GetFields().Select(x => x.Name + ":" + x.FieldType.Name)));
                        }
                        var runs = t.m_primitiveDataRuns;
                        var rf = runs.Count > 0 ? string.Join(",", runs[0].GetType().GetFields().Select(x => x.Name)) : "";
                        var hist = runs.GroupBy(r => Fld(r, "m_value")).OrderBy(x => x.Key).Select(x => $"{x.Key}:{x.Sum(r => Convert.ToInt64(Fld(r, "m_count")))}");
                        var pv = cms.GetType().GetField("m_pParam")?.GetValue(cms);
                        string pp = pv == null ? "null" : pv.GetType().Name + "{" + string.Join(",", pv.GetType().GetFields().Select(x => x.Name + "=" + Show(x.GetValue(pv)))) + "}";
                        string mt = cms.m_materialTable == null ? "null" : cms.m_materialTable.GetType().Name;
                        info = $"COMPRESSED sections={t.m_sections.Count} prims={t.m_primitives.Count} runfields={rf} runs={string.Join(",", hist)} codec={cms.m_shapeTagCodecInfo:X} pParam={pp} matTable={mt} userData={cms.m_userData}";
                    }
                    else info = b.m_shape?.GetType().Name ?? "null";
                    Console.WriteLine($"HK|{id}|{b.m_name}|mat={b.m_materialId}|filter={b.m_collisionFilterInfo}|{info}");
                }
        }
        return 0;
    }

    static string Fld(object o, string n) => o.GetType().GetField(n)?.GetValue(o)?.ToString() ?? "?";

    static string Show(object? v) => v switch
    {
        null => "null",
        System.Collections.IList l => $"list[{l.Count}]" + (l.Count > 0 ? "<" + l[0]!.GetType().Name + ":" + string.Join(";", l[0]!.GetType().GetFields().Select(x => x.Name + "=" + x.GetValue(l[0]))) + ">" : ""),
        _ => v.ToString() ?? ""
    };
}
