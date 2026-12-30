using System.Numerics;
using SoulsFormats;

static class Mats
{
    // mats <mapbnd.dcx>...: per mesh of the LOD0 face set: material name, MTD, triangles, share facing up (|n.y| >= 0.3)
    public static int Run(string[] a)
    {
        a = a.Select(Path.GetFullPath).ToArray();
        Directory.SetCurrentDirectory(AppContext.BaseDirectory);
        const FLVER2.FaceSet.FSFlags skip = FLVER2.FaceSet.FSFlags.LodLevel1 | FLVER2.FaceSet.FSFlags.LodLevel2 | FLVER2.FaceSet.FSFlags.MotionBlur;
        foreach (var p in a)
        {
            var bnd = BND4.Read(p);
            var fl = FLVER2.Read(bnd.Files.First(f => f.Name.EndsWith(".flver", StringComparison.OrdinalIgnoreCase)).Bytes);
            foreach (var m in fl.Meshes)
            {
                var fs = m.FaceSets.FirstOrDefault(x => (x.Flags & skip) == 0);
                if (fs == null) continue;
                var idx = fs.Triangulate(true);
                int n = 0, up = 0;
                for (int i = 0; i + 2 < idx.Count; i += 3)
                {
                    var A = m.Vertices[idx[i]].Position; var B = m.Vertices[idx[i + 1]].Position; var C = m.Vertices[idx[i + 2]].Position;
                    var nn = Vector3.Cross(B - A, C - A); float l = nn.Length(); if (l < 1e-9f) continue;
                    n++; if (MathF.Abs(nn.Y / l) >= 0.3f) up++;
                }
                var mat = fl.Materials[m.MaterialIndex];
                Console.WriteLine($"{Path.GetFileName(p)}\t{mat.Name}\t{Path.GetFileName(mat.MTD)}\ttris={n}\tup={up}");
            }
        }
        return 0;
    }
}
