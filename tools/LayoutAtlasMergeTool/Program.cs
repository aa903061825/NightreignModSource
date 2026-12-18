using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Xml;
using System.Xml.Linq;

if (args.Length != 6 || !args[0].Equals("merge", StringComparison.OrdinalIgnoreCase))
{
    Console.Error.WriteLine("Usage: LayoutAtlasMergeTool merge <base.layout> <mod.layout> <current.layout> <output.layout> <report.json>");
    return 2;
}

string basePath = Path.GetFullPath(args[1]);
string modPath = Path.GetFullPath(args[2]);
string currentPath = Path.GetFullPath(args[3]);
string outputPath = Path.GetFullPath(args[4]);
string reportPath = Path.GetFullPath(args[5]);
if (new[] { basePath, modPath, currentPath }.Contains(outputPath, StringComparer.OrdinalIgnoreCase))
    throw new InvalidDataException("Layout atlas merge output must not overwrite an input.");

XDocument baseline = Load(basePath);
XDocument mod = Load(modPath);
XDocument current = Load(currentPath);
XElement baseRoot = RequireRoot(baseline, basePath);
XElement modRoot = RequireRoot(mod, modPath);
XElement currentRoot = RequireRoot(current, currentPath);
RequireCompatibleRoot(baseRoot, modRoot, currentRoot);

Dictionary<string, XElement> baseEntries = Index(baseRoot, "base");
Dictionary<string, XElement> modEntries = Index(modRoot, "mod");
Dictionary<string, XElement> currentEntries = Index(currentRoot, "current");
var protectedCurrent = currentEntries.ToDictionary(pair => pair.Key, pair => Canonical(pair.Value), StringComparer.OrdinalIgnoreCase);
var changes = new List<object>();
var conflicts = new List<object>();
var appliedNames = new HashSet<string>(StringComparer.OrdinalIgnoreCase);

foreach (string name in baseEntries.Keys.Union(modEntries.Keys, StringComparer.OrdinalIgnoreCase))
{
    baseEntries.TryGetValue(name, out XElement? before);
    modEntries.TryGetValue(name, out XElement? after);
    currentEntries.TryGetValue(name, out XElement? now);
    if (SemanticEqual(before, after)) continue;

    string kind = before is null ? "Added" : after is null ? "Removed" : "Changed";
    if (after is null)
    {
        conflicts.Add(new { Kind = "SourceRemovalUnsupported", Name = name, Current = now is null ? null : Canonical(now) });
        continue;
    }
    if (SemanticEqual(now, after))
    {
        changes.Add(new { Kind = kind, Name = name, Resolution = "AlreadyApplied" });
        appliedNames.Add(name);
        continue;
    }
    if (!SemanticEqual(now, before))
    {
        conflicts.Add(new
        {
            Kind = kind + "Conflict",
            Name = name,
            Base = before is null ? null : Canonical(before),
            Mod = Canonical(after),
            Current = now is null ? null : Canonical(now)
        });
        continue;
    }

    XElement replacement = new(after);
    if (now is null)
    {
        currentRoot.Add(replacement);
        currentEntries.Add(name, replacement);
    }
    else
    {
        now.ReplaceWith(replacement);
        currentEntries[name] = replacement;
    }
    changes.Add(new { Kind = kind, Name = name, Resolution = "ApplyMod" });
    appliedNames.Add(name);
}

var report = new Dictionary<string, object?>
{
    ["Schema"] = "EldenNR.LayoutAtlasMergeTool.v1",
    ["Base"] = FileRecord(basePath, baseEntries.Count),
    ["Mod"] = FileRecord(modPath, modEntries.Count),
    ["Current"] = FileRecord(currentPath, protectedCurrent.Count),
    ["Output"] = new { Path = outputPath },
    ["SourceDelta"] = new
    {
        Added = modEntries.Keys.Count(name => !baseEntries.ContainsKey(name)),
        Removed = baseEntries.Keys.Count(name => !modEntries.ContainsKey(name)),
        Changed = modEntries.Keys.Count(name => baseEntries.TryGetValue(name, out XElement? before) && !SemanticEqual(before, modEntries[name]))
    },
    ["Changes"] = changes,
    ["Conflicts"] = conflicts
};

if (conflicts.Count != 0)
{
    WriteJson(reportPath, report);
    Console.WriteLine($"LayoutAtlasMerge|Changes={changes.Count}|Conflicts={conflicts.Count}|Wrote=False");
    Console.WriteLine($"Report|{reportPath}");
    return 3;
}

Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
var settings = new XmlWriterSettings
{
    Encoding = new UTF8Encoding(false),
    OmitXmlDeclaration = true,
    Indent = true,
    IndentChars = "\t",
    NewLineChars = "\r\n",
    NewLineHandling = NewLineHandling.Replace
};
// The newline after an XML declaration is a document-level node. With the declaration
// omitted it would be written before the root, and the game drops every sprite of a
// layout that does not start with '<' (blank icons, ).
foreach (XText leading in currentRoot.NodesBeforeSelf().OfType<XText>().ToList()) leading.Remove();
using (XmlWriter writer = XmlWriter.Create(outputPath, settings)) current.Save(writer);
byte[] written = File.ReadAllBytes(outputPath);
if (written.Length == 0 || written[0] != (byte)'<')
    throw new InvalidDataException("Merged layout must start with '<' (no BOM, declaration gap or leading whitespace).");

XDocument readback = Load(outputPath);
XElement readbackRoot = RequireRoot(readback, outputPath);
Dictionary<string, XElement> readbackEntries = Index(readbackRoot, "readback");
foreach (string name in appliedNames)
    if (!readbackEntries.TryGetValue(name, out XElement? actual) || !SemanticEqual(actual, modEntries[name]))
        throw new InvalidDataException($"Merged layout readback mismatch for applied entry {name}.");
foreach (var pair in protectedCurrent.Where(pair => !appliedNames.Contains(pair.Key)))
    if (!readbackEntries.TryGetValue(pair.Key, out XElement? actual) || Canonical(actual) != pair.Value)
        throw new InvalidDataException($"Merged layout changed protected current entry {pair.Key}.");
if (CanonicalRootAttributes(readbackRoot) != CanonicalRootAttributes(currentRoot))
    throw new InvalidDataException("Merged layout changed current atlas root attributes.");

report["Output"] = new
{
    Path = outputPath,
    Sha256 = Sha(outputPath),
    Entries = readbackEntries.Count,
    UniqueNames = true,
    AppliedEntriesExact = true,
    ProtectedCurrentEntriesExact = true,
    CurrentRootAttributesExact = true
};
WriteJson(reportPath, report);
Console.WriteLine($"LayoutAtlasMerge|Changes={changes.Count}|Conflicts=0|Entries={readbackEntries.Count}|Readback=True");
Console.WriteLine($"Report|{reportPath}");
Console.WriteLine($"Wrote|{outputPath}");
return 0;

static XDocument Load(string path) => XDocument.Load(path, LoadOptions.PreserveWhitespace);

static XElement RequireRoot(XDocument document, string path)
{
    XElement root = document.Root ?? throw new InvalidDataException($"Layout has no root element: {path}");
    if (!root.Name.LocalName.Equals("TextureAtlas", StringComparison.Ordinal))
        throw new InvalidDataException($"Unsupported layout root {root.Name} in {path}.");
    return root;
}

static void RequireCompatibleRoot(params XElement[] roots)
{
    foreach (string attribute in new[] { "width", "height" })
    {
        string[] values = roots.Select(root => (string?)root.Attribute(attribute) ?? string.Empty).Distinct(StringComparer.Ordinal).ToArray();
        if (values.Length != 1) throw new InvalidDataException($"Layout atlas root attribute {attribute} differs across inputs.");
    }
}

static Dictionary<string, XElement> Index(XElement root, string label)
{
    var result = new Dictionary<string, XElement>(StringComparer.OrdinalIgnoreCase);
    foreach (XElement entry in root.Elements())
    {
        if (!entry.Name.LocalName.Equals("SubTexture", StringComparison.Ordinal))
            throw new InvalidDataException($"Unsupported child element {entry.Name} in {label} layout.");
        string name = (string?)entry.Attribute("name") ?? throw new InvalidDataException($"SubTexture without name in {label} layout.");
        if (!result.TryAdd(name, entry)) throw new InvalidDataException($"Duplicate SubTexture name {name} in {label} layout.");
    }
    return result;
}

static string Canonical(XElement element) => string.Join("|", element.Attributes()
    .OrderBy(attribute => attribute.Name.LocalName, StringComparer.Ordinal)
    .Select(attribute => attribute.Name.LocalName + "=" + attribute.Value));

static string CanonicalRootAttributes(XElement root) => string.Join("|", root.Attributes()
    .OrderBy(attribute => attribute.Name.LocalName, StringComparer.Ordinal)
    .Select(attribute => attribute.Name.LocalName + "=" + attribute.Value));

static bool SemanticEqual(XElement? left, XElement? right) => left is null ? right is null : right is not null && Canonical(left) == Canonical(right);
static string Sha(string path) => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path)));
static object FileRecord(string path, int entries) => new { Path = path, Sha256 = Sha(path), Entries = entries };

static void WriteJson(string path, object value)
{
    Directory.CreateDirectory(Path.GetDirectoryName(path)!);
    File.WriteAllText(path, JsonSerializer.Serialize(value, new JsonSerializerOptions { WriteIndented = true }), new UTF8Encoding(false));
}
