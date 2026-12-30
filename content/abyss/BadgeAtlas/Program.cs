using System.Text;
using System.Text.RegularExpressions;
using NativeLibrary = System.Runtime.InteropServices.NativeLibrary;
using SoulsFormats;

if (args.Length != 4)
    throw new ArgumentException("BadgeAtlas <menu> <atlas.dds> <oodle.dll> <output>");
NativeLibrary.Load(Path.GetFullPath(args[2]));
Directory.CreateDirectory(args[3]);
foreach (var quality in new[] { "h", "l" }) {
    var stem = "01_common_" + quality;
    var name = "SB_Shenyuan_r4_" + quality;
    var texture = stem + ".tpf.dcx";
    var layout = stem + ".sblytbnd.dcx";
    var outputTpf = Path.Combine(args[3], texture);
    var outputBnd = Path.Combine(args[3], layout);
    if (File.Exists(outputTpf) || File.Exists(outputBnd))
        throw new IOException("Output files already exist");
    var t = TPF.Read(Path.Combine(args[0], texture));
    var b = BND4.Read(Path.Combine(args[0], layout));
    var previous = "SB_Shenyuan_r3_" + quality;
    var template = b.Files.Single(f => Path.GetFileName(f.Name) == previous + ".layout");
    var text = Encoding.UTF8.GetString(template.Bytes);
    var image = Regex.Match(text, "imagePath=\"([^\"]+)\"").Groups[1].Value;
    if (!image.EndsWith(previous + ".tif"))
        throw new InvalidDataException("Unexpected atlas template");
    var newline = text.Contains("\r\n") ? "\r\n" : "\n";
    var rows = new List<string> {
        $"<TextureAtlas imagePath=\"{image.Replace(previous, name)}\" width=\"2048\" height=\"2688\">"
    };
    for (int i = 0; i < 44; i++) {
        rows.Add($"  <SubTexture name=\"MENU_MenuIcon_{7800180 + i}.png\" x=\"{i % 6 * 336}\" y=\"{i / 6 * 336}\" width=\"330\" height=\"330\" originalWidth=\"330\" originalHeight=\"330\" half=\"0\" />");
    }
    rows.Add("</TextureAtlas>");
    var bytes = Encoding.UTF8.GetBytes(string.Join(newline, rows) + (text.EndsWith("\n") ? newline : ""));
    if (t.Textures.Any(x => x.Name == name) || b.Files.Any(f => Path.GetFileName(f.Name) == name + ".layout")) throw new Exception("member exists: " + name);
    var oldT = t.Textures.Select(x => Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(x.Bytes))).ToList();
    var oldB = b.Files.Select(f => (f.ID, f.Name, Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(f.Bytes)))).ToList();
    t.Textures.Add(new TPF.Texture(name, 102, 0, File.ReadAllBytes(args[1]), t.Platform));
    var anchor = b.Files.First(f => f.Name.EndsWith("SB_MenuIcon_0.layout"));
    var dir = anchor.Name.Substring(0, anchor.Name.LastIndexOf('\\') + 1);
    b.Files.Add(new BinderFile(Binder.FileFlags.Flag1, b.Files.Max(f => f.ID) + 1, dir + name + ".layout", bytes));
    t.Write(outputTpf); b.Write(outputBnd);
    var rt = TPF.Read(outputTpf); var rb = BND4.Read(outputBnd);
    if (rt.Textures.Count != oldT.Count + 1 || rb.Files.Count != oldB.Count + 1) throw new Exception("count mismatch");
    for (int i = 0; i < oldT.Count; i++) if (Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(rt.Textures[i].Bytes)) != oldT[i]) throw new Exception("texture changed " + i);
    for (int i = 0; i < oldB.Count; i++) if (rb.Files[i].ID != oldB[i].ID || rb.Files[i].Name != oldB[i].Name || Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(rb.Files[i].Bytes)) != oldB[i].Item3) throw new Exception("layout changed " + i);
    Console.WriteLine($"ADDATLAS_OK {name} textures={rt.Textures.Count} layouts={rb.Files.Count} id={rb.Files[^1].ID} {rb.Files[^1].Name}");
}
