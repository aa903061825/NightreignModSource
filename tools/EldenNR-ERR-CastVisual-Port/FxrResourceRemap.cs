using SoulsFormats;
using System.Globalization;
using System.Security.Cryptography;
using System.Text.Json;
using System.Xml.Linq;
using System.Xml.Serialization;
using System.Xml.XPath;

internal static class FxrResourceRemap
{
    private sealed record Edit(string XPath, int ExpectedId, int TargetId, string Kind);
    private sealed record ChildWitness(string SourcePath, string ExpectedSha256, int ExpectedInternalId);
    private sealed record Policy(string ExpectedSourceSha256, int ExpectedSourceId, int TargetId,
        List<Edit> Edits, Dictionary<int, int> ReferenceMap,
        Dictionary<int, ChildWitness>? ChildReferenceWitnesses = null);
    private static XDocument Xml(FXR3 fx)
    {
        using var sw = new StringWriter(CultureInfo.InvariantCulture);
        new XmlSerializer(typeof(FXR3)).Serialize(sw, fx);
        return XDocument.Parse(sw.ToString());
    }
    public static int Run(string[] args)
    {
        if (args.Length != 5) throw new ArgumentException("remap-resources input.fxr policy.json output.fxr report.json");
        string source = Path.GetFullPath(args[1]), output = Path.GetFullPath(args[3]);
        if (source.Equals(output, StringComparison.OrdinalIgnoreCase) || File.Exists(output))
            throw new IOException("Resource remapping requires a new output.");
        byte[] bytes = File.ReadAllBytes(source);
        var p = JsonSerializer.Deserialize<Policy>(File.ReadAllText(args[2]), new JsonSerializerOptions { PropertyNameCaseInsensitive = true })!;
        string sha = Convert.ToHexString(SHA256.HashData(bytes));
        if (!sha.Equals(p.ExpectedSourceSha256, StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("Source hash mismatch.");
        FXR3 fx = FXR3.Read(bytes);
        if (fx.Id != p.ExpectedSourceId || p.TargetId < 0) throw new InvalidDataException("Root identity mismatch.");
        XDocument original = Xml(fx), desired = new(original);
        desired.Root!.Element("Id")!.Value = p.TargetId.ToString(CultureInfo.InvariantCulture);
        var paths = new HashSet<string>();
        foreach (Edit edit in p.Edits)
        {
            if (!paths.Add(edit.XPath) || edit.TargetId < 0 || edit.TargetId >= 16777216 || edit.ExpectedId < 0)
                throw new InvalidDataException("Invalid or duplicate resource edit.");
            XElement field = desired.XPathSelectElement(edit.XPath) ?? throw new InvalidDataException("Missing resource path.");
            XElement? action = field.Ancestors("Action").FirstOrDefault();
            int actionId = (int?)action?.Attribute("Id") ?? -1;
            bool scalar = field.Name == "Float" && field.Parent?.Name == "Fields"
                && (string?)field.Parent.Parent?.Attribute("PropertyType") == "Scalar"
                && (string?)field.Parent.Parent?.Attribute("InterpolationType") == "Constant"
                && field.Parent.Parent.Parent?.Name == "Properties1"
                && field.ElementsBeforeSelf().Count() == 0;
            int propertyIndex = field.Parent?.Parent?.ElementsBeforeSelf().Count() ?? -1;
            bool integer = field.Name == "Int" && field.Parent?.Name == "Fields1";
            int fieldIndex = field.ElementsBeforeSelf().Count();
            // ER layouts from EvenTorset/fxr: 604 has three layer textures, 10012 has a normal map.
            // Fields1[1] is not a universal shader field; interpret each action separately.
            bool valid = edit.Kind == "Model" && new[] { 605, 10015 }.Contains(actionId) && scalar && propertyIndex == 0
                || edit.Kind == "Texture" && scalar && propertyIndex == 0 && new[] { 600, 603, 607, 10012 }.Contains(actionId)
                || edit.Kind == "Texture" && scalar && propertyIndex == 1 && actionId == 608
                || edit.Kind == "Texture" && integer && (actionId == 607 && fieldIndex == 4
                    || actionId == 604 && fieldIndex >= 1 && fieldIndex <= 3
                    || actionId == 10012 && fieldIndex == 1);
            if (!valid || (double?)field.Attribute("Value") != edit.ExpectedId)
                throw new InvalidDataException("Resource slot/type/preimage mismatch: " + edit.XPath);
            field.SetAttributeValue("Value", edit.TargetId.ToString(CultureInfo.InvariantCulture));
        }
        // Action132 is the actual child-FXR consumer, not merely a preload list.
        // A source ReferenceList witness is required; numeric coincidence is not enough.
        var sourceReferences = (original.Root!.Element("ReferenceList")?.Elements()
            ?? Enumerable.Empty<XElement>()).Select(x => (int)x).ToHashSet();
        var childReferenceEdits = new List<object>();
        var verifiedChildFiles = new Dictionary<int, object>();
        foreach (var pair in p.ChildReferenceWitnesses ?? new Dictionary<int, ChildWitness>())
        {
            string childPath = Path.GetFullPath(pair.Value.SourcePath);
            string expectedName = $"f{pair.Key:D9}.fxr";
            if (pair.Key < 0 || !p.ReferenceMap.ContainsKey(pair.Key)
                || !Path.GetFileName(childPath).Equals(expectedName, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Child witness must identify the exact external FXR filename and mapping.");
            byte[] childBytes = File.ReadAllBytes(childPath);
            string childSha = Convert.ToHexString(SHA256.HashData(childBytes));
            if (!childSha.Equals(pair.Value.ExpectedSha256, StringComparison.OrdinalIgnoreCase)
                || FXR3.Read(childBytes).Id != pair.Value.ExpectedInternalId)
                throw new InvalidDataException("Child witness hash/internal identity mismatch.");
            verifiedChildFiles.Add(pair.Key, new { externalId = pair.Key, childPath, childSha,
                internalId = pair.Value.ExpectedInternalId });
        }
        var addedPreloadReferences = new HashSet<int>();
        foreach (XElement action in desired.Descendants("Action").Where(x => (int?)x.Attribute("Id") == 132))
        {
            XElement[] fields = action.Element("Fields1")?.Elements().ToArray() ?? Array.Empty<XElement>();
            if (fields.Length != 1 || fields[0].Name != "Int")
                throw new InvalidDataException("Unsupported Action132 child-FXR layout.");
            int childId = (int?)fields[0].Attribute("Value")
                ?? throw new InvalidDataException("Action132 child-FXR identity is missing.");
            if (!p.ReferenceMap.TryGetValue(childId, out int targetChildId) || childId == targetChildId) continue;
            if (targetChildId < 0 || (!sourceReferences.Contains(childId) && !verifiedChildFiles.ContainsKey(childId)))
                throw new InvalidDataException("Action132 mapping lacks an exact source ReferenceList or hash-locked child-file witness.");
            if (!sourceReferences.Contains(childId)) addedPreloadReferences.Add(targetChildId);
            fields[0].SetAttributeValue("Value", targetChildId.ToString(CultureInfo.InvariantCulture));
            childReferenceEdits.Add(new { sourceId = childId, targetId = targetChildId, actionId = 132 });
        }
        foreach (XElement reference in desired.Root.Element("ReferenceList")?.Elements() ?? Enumerable.Empty<XElement>())
            if (p.ReferenceMap.TryGetValue((int)reference, out int replacement)) reference.Value = replacement.ToString(CultureInfo.InvariantCulture);
        // Some authored graphs invoke a real child without listing it for preload.
        // Add only the target of the typed, source-file-verified Action132 call.
        if (addedPreloadReferences.Count != 0)
        {
            XElement refs = desired.Root.Element("ReferenceList")
                ?? throw new InvalidDataException("Serialized FXR is missing its ReferenceList container.");
            var present = refs.Elements().Select(x => (int)x).ToHashSet();
            foreach (int reference in addedPreloadReferences.Order())
                if (present.Add(reference)) refs.Add(new XElement("int", reference));
        }
        using var reader = desired.CreateReader();
        FXR3 changed = (FXR3)new XmlSerializer(typeof(FXR3)).Deserialize(reader)!;
        byte[] result = changed.Write();
        XDocument readback = Xml(FXR3.Read(result));
        if (!XNode.DeepEquals(desired.Root, readback.Root)) throw new InvalidDataException("Resource rewrite changed undeclared FXR semantics.");
        if (!sha.Equals(Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(source))), StringComparison.OrdinalIgnoreCase))
            throw new IOException("Source changed during rewrite.");
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);
        string temporary = output + ".tmp-" + Guid.NewGuid().ToString("N");
        try
        {
            File.WriteAllBytes(temporary, result);
            if (!XNode.DeepEquals(desired.Root, Xml(FXR3.Read(temporary)).Root))
                throw new InvalidDataException("Disk resource readback mismatch.");
            File.Move(temporary, output);
        }
        finally { if (File.Exists(temporary)) File.Delete(temporary); }
        File.WriteAllText(args[4], JsonSerializer.Serialize(new { status = "PASS", source, sourceSha256 = sha,
            output, outputSha256 = Convert.ToHexString(SHA256.HashData(result)), p.ExpectedSourceId, p.TargetId,
            edits = p.Edits, referenceMap = p.ReferenceMap, childReferenceEdits, verifiedChildFiles, addedPreloadReferences, completeSemanticReadback = true }, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"ResourceRemap|{p.ExpectedSourceId}->{p.TargetId}|Slots={p.Edits.Count}|Readback=PASS");
        return 0;
    }
}
