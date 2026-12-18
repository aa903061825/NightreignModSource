using SoulsFormats;
using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Xml.Linq;
using FxrAction = SoulsFormats.FXR3.Action;
using FxrContainer = SoulsFormats.FXR3.Container;
using FxrEffect = SoulsFormats.FXR3.Effect;
using FxrField = SoulsFormats.FXR3.Field;
using FxrProperty = SoulsFormats.FXR3.Property;
using FxrModifier = SoulsFormats.FXR3.PropertyModifier;

internal static class FxrCommands
{
    private sealed record PropertyRef(string Path, FxrProperty Property);
    private sealed record RawInt32Edit(int Offset, int Expected, int Value, string Meaning);

    private sealed record LoadedFxr(
        string Path,
        string Sha256,
        byte[] RawBytes,
        byte[] NormalizedBytes,
        FXR3 Fxr,
        string HeaderVariant,
        bool NormalizedNoOpByteExact);

    private sealed class StructureTotals
    {
        public int Containers { get; set; }
        public int Effects { get; set; }
        public int Actions { get; set; }
        public int Properties { get; set; }
        public int ColorProperties { get; set; }
        public int Modifiers { get; set; }
        public int Fields { get; set; }
        public int StateConditions { get; set; }
    }

    private static string Sha256File(string path)
    {
        using FileStream stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
    }

    private static string Sha256Text(string text) =>
        Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(text))).ToLowerInvariant();

    private static LoadedFxr LoadFxr(string path)
    {
        path = Path.GetFullPath(path);
        byte[] raw = File.ReadAllBytes(path);
        byte[] normalized = raw.ToArray();
        string variant;
        if (normalized.Length >= 16
            && normalized[0] == (byte)'F' && normalized[1] == (byte)'X'
            && normalized[2] == (byte)'R' && normalized[3] == 0
            && BitConverter.ToInt16(normalized, 4) == 1
            && (BitConverter.ToUInt16(normalized, 6) == 4 || BitConverter.ToUInt16(normalized, 6) == 5)
            && BitConverter.ToInt32(normalized, 8) == 1)
        {
            normalized[4] = 0;
            normalized[5] = 0;
            if (!FXR3.Is(normalized))
                throw new InvalidDataException($"Nightreign marker-1 FXR did not normalize to a supported FXR3 header: {path}");
            variant = "NightreignMarker1";
        }
        else if (FXR3.Is(normalized))
        {
            variant = "StandardMarker0";
        }
        else
        {
            throw new InvalidDataException($"Input is not a supported FXR3 or proven Nightreign marker-1 FXR: {path}");
        }

        FXR3 fxr = FXR3.Read(normalized);
        byte[] noOp = fxr.Write();
        bool byteExact = noOp.SequenceEqual(normalized);

        return new LoadedFxr(
            path,
            Convert.ToHexString(SHA256.HashData(raw)).ToLowerInvariant(),
            raw,
            normalized,
            fxr,
            variant,
            byteExact);
    }

    private static void WriteFxr(FXR3 fxr, string headerVariant, string path)
    {
        byte[] bytes = fxr.Write();
        if (headerVariant == "NightreignMarker1")
        {
            if (bytes.Length < 16 || BitConverter.ToInt16(bytes, 4) != 0)
                throw new InvalidDataException("Serialized FXR did not contain the expected standard marker before Nightreign marker restoration.");
            bytes[4] = 1;
            bytes[5] = 0;
        }
        else if (headerVariant != "StandardMarker0")
        {
            throw new InvalidDataException($"Unsupported FXR header variant '{headerVariant}'.");
        }
        File.WriteAllBytes(path, bytes);
    }

    private static string FieldToken(FxrField field) => field switch
    {
        FxrField.FieldInt value => "I:" + value.Value.ToString(CultureInfo.InvariantCulture),
        FxrField.FieldFloat value => "F:" + unchecked((uint)BitConverter.SingleToInt32Bits(value.Value)).ToString("X8", CultureInfo.InvariantCulture),
        _ => throw new InvalidDataException($"Unsupported FXR field type {field.GetType().FullName}.")
    };

    private static FxrField ParseFieldToken(string token)
    {
        if (token.StartsWith("I:", StringComparison.Ordinal))
        {
            if (!int.TryParse(token.AsSpan(2), NumberStyles.Integer, CultureInfo.InvariantCulture, out int value))
                throw new InvalidDataException($"Invalid integer field token '{token}'.");
            return new FxrField.FieldInt(value);
        }
        if (token.StartsWith("F:", StringComparison.Ordinal))
        {
            string hex = token[2..];
            if (hex.Length != 8 || !uint.TryParse(hex, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out uint bits))
                throw new InvalidDataException($"Invalid float-bits field token '{token}'. Expected F:XXXXXXXX.");
            return new FxrField.FieldFloat(BitConverter.Int32BitsToSingle(unchecked((int)bits)));
        }
        throw new InvalidDataException($"Unsupported field token '{token}'. Expected I:<int> or F:<8 hex bits>.");
    }

    private static void VisitProperty(
        FxrProperty property,
        string path,
        List<PropertyRef> properties,
        StructureTotals totals)
    {
        properties.Add(new PropertyRef(path, property));
        totals.Properties++;
        if (property.PropertyType == FXR3.PropertyType.Color) totals.ColorProperties++;
        totals.Fields += property.Fields?.Count ?? 0;

        IReadOnlyList<FxrModifier> modifiers = property.Modifiers ?? [];
        totals.Modifiers += modifiers.Count;
        for (int modifierIndex = 0; modifierIndex < modifiers.Count; modifierIndex++)
        {
            FxrModifier modifier = modifiers[modifierIndex];
            totals.Fields += modifier.Fields?.Count ?? 0;
            IReadOnlyList<FxrProperty> conditional = modifier.Properties ?? [];
            for (int propertyIndex = 0; propertyIndex < conditional.Count; propertyIndex++)
            {
                VisitProperty(
                    conditional[propertyIndex],
                    $"{path}/Modifiers[{modifierIndex}]/Properties[{propertyIndex}]",
                    properties,
                    totals);
            }
        }
    }

    private static void VisitAction(
        FxrAction action,
        string path,
        List<PropertyRef> properties,
        StructureTotals totals)
    {
        totals.Actions++;
        totals.Fields += (action.Fields1?.Count ?? 0) + (action.Fields2?.Count ?? 0);
        if (action.UnkFieldLists is not null)
            totals.Fields += action.UnkFieldLists.Sum(list => list.Fields?.Count ?? 0);

        IReadOnlyList<FxrProperty> properties1 = action.Properties1 ?? [];
        for (int index = 0; index < properties1.Count; index++)
            VisitProperty(properties1[index], $"{path}/Properties1[{index}]", properties, totals);

        IReadOnlyList<FxrProperty> properties2 = action.Properties2 ?? [];
        for (int index = 0; index < properties2.Count; index++)
            VisitProperty(properties2[index], $"{path}/Properties2[{index}]", properties, totals);
    }

    private static void VisitEffect(
        FxrEffect effect,
        string path,
        List<PropertyRef> properties,
        StructureTotals totals)
    {
        totals.Effects++;
        IReadOnlyList<FxrAction> actions = effect.Actions ?? [];
        for (int index = 0; index < actions.Count; index++)
            VisitAction(actions[index], $"{path}/Actions[{index}]", properties, totals);
    }

    private static void VisitContainer(
        FxrContainer container,
        string path,
        List<PropertyRef> properties,
        StructureTotals totals)
    {
        totals.Containers++;

        IReadOnlyList<FxrAction> actions = container.Actions ?? [];
        for (int index = 0; index < actions.Count; index++)
            VisitAction(actions[index], $"{path}/Actions[{index}]", properties, totals);

        IReadOnlyList<FxrEffect> effects = container.Effects ?? [];
        for (int index = 0; index < effects.Count; index++)
            VisitEffect(effects[index], $"{path}/Effects[{index}]", properties, totals);

        IReadOnlyList<FxrContainer> children = container.Containers ?? [];
        for (int index = 0; index < children.Count; index++)
            VisitContainer(children[index], $"{path}/Containers[{index}]", properties, totals);
    }

    private static (List<PropertyRef> Properties, StructureTotals Totals) Inspect(FXR3 fxr)
    {
        var properties = new List<PropertyRef>();
        var totals = new StructureTotals
        {
            StateConditions = fxr.RootStateMap?.States?.Sum(state => state.Conditions?.Count ?? 0) ?? 0
        };
        VisitContainer(fxr.RootContainer, "RootContainer", properties, totals);
        return (properties, totals);
    }

    private static XDocument CanonicalDocument(FXR3 fxr, bool normalizeId, bool normalizeColorValues)
    {
        XDocument document = FXR3EnhancedSerialization.FXR3ToXML(fxr);
        XElement root = document.Root ?? throw new InvalidDataException("FXR XML serialization produced no root element.");

        if (normalizeId)
        {
            XElement? id = root.Elements().FirstOrDefault(element => element.Name.LocalName == "Id");
            if (id is null) throw new InvalidDataException("FXR XML serialization produced no Id element.");
            id.Value = "0";
        }

        foreach (string setName in new[] { "ReferenceList", "ExternalValueList" })
        {
            foreach (XElement set in root.Descendants().Where(element => element.Name.LocalName == setName))
            {
                XElement[] ordered = set.Elements()
                    .OrderBy(element => element.Value, StringComparer.Ordinal)
                    .Select(element => new XElement(element))
                    .ToArray();
                set.ReplaceNodes(ordered);
            }
        }

        if (normalizeColorValues)
        {
            foreach (XElement property in root.Descendants().Where(element =>
                element.Name.LocalName == "Property"
                && string.Equals((string?)element.Attribute("PropertyType"), "Color", StringComparison.Ordinal)))
            {
                XElement? fields = property.Elements().FirstOrDefault(element => element.Name.LocalName == "Fields");
                if (fields is null) continue;
                foreach (XElement field in fields.Elements())
                {
                    XAttribute? value = field.Attribute("Value");
                    if (value is not null) value.Value = field.Name.LocalName == "Int" ? "<INT>" : "<FLOAT>";
                }
            }
        }

        return document;
    }

    private static string SemanticHash(FXR3 fxr, bool normalizeId, bool normalizeColorValues) =>
        Sha256Text(CanonicalDocument(fxr, normalizeId, normalizeColorValues).ToString(SaveOptions.DisableFormatting));

    private static object DescribeProperty(PropertyRef propertyRef) => new
    {
        propertyRef.Path,
        PropertyType = propertyRef.Property.PropertyType.ToString(),
        InterpolationType = propertyRef.Property.InterpolationType.ToString(),
        propertyRef.Property.IsLoop,
        Fields = (propertyRef.Property.Fields ?? []).Select(FieldToken).ToArray(),
        ModifierCount = propertyRef.Property.Modifiers?.Count ?? 0
    };

    public static int Audit(string[] args)
    {
        if (args.Length != 3)
            throw new ArgumentException("audit-fxr requires <input.fxr> <report.json>.");

        string inputPath = Path.GetFullPath(args[1]);
        string reportPath = Path.GetFullPath(args[2]);
        if (File.Exists(reportPath)) throw new IOException($"Report already exists: {reportPath}");

        LoadedFxr loaded = LoadFxr(inputPath);
        FXR3 source = loaded.Fxr;
        var inspection = Inspect(source);
        PropertyRef[] colors = inspection.Properties
            .Where(item => item.Property.PropertyType == FXR3.PropertyType.Color)
            .ToArray();

        var report = new
        {
            Schema = "EldenNR.ERRCastVisualPort.FxrAudit.v1",
            Source = new
            {
                Path = inputPath,
                Sha256 = loaded.Sha256,
                Length = loaded.RawBytes.Length,
                source.Id,
                Version = source.Version.ToString(),
                Compression = source.Compression.ToString(),
                loaded.HeaderVariant,
                loaded.NormalizedNoOpByteExact,
                SemanticSha256 = SemanticHash(source, false, false),
                NonIdNonColorSemanticSha256 = SemanticHash(source, true, true)
            },
            Structure = new
            {
                inspection.Totals.Containers,
                inspection.Totals.Effects,
                inspection.Totals.Actions,
                inspection.Totals.Properties,
                inspection.Totals.ColorProperties,
                inspection.Totals.Modifiers,
                inspection.Totals.Fields,
                inspection.Totals.StateConditions,
                References = source.ReferenceList?.Count ?? 0,
                ExternalValues = source.ExternalValueList?.Count ?? 0,
                BloodEnablers = source.UnkBloodEnabler?.Count ?? 0
            },
            ReferencedFxrIds = source.ReferenceList?.Order().ToArray() ?? [],
            ExternalValueIds = source.ExternalValueList?.Order().ToArray() ?? [],
            BloodEnablerValues = source.UnkBloodEnabler?.ToArray() ?? [],
            ColorProperties = colors.Select(DescribeProperty).ToArray(),
            StaticStatus = "STATIC_PASS"
        };

        Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"AuditFxr|Id={source.Id}|Colors={colors.Length}|Properties={inspection.Totals.Properties}|Report={reportPath}");
        return 0;
    }

    public static int Clone(string[] args, bool keepId = false)
    {
        if (args.Length != 5)
            throw new ArgumentException("clone-fxr requires <input.fxr> <config.json> <output.fxr> <report.json>.");

        string inputPath = Path.GetFullPath(args[1]);
        string configPath = Path.GetFullPath(args[2]);
        string outputPath = Path.GetFullPath(args[3]);
        string reportPath = Path.GetFullPath(args[4]);
        if (string.Equals(inputPath, outputPath, StringComparison.OrdinalIgnoreCase))
            throw new InvalidOperationException("clone-fxr refuses in-place writes.");
        if (File.Exists(outputPath)) throw new IOException($"Output already exists: {outputPath}");
        if (File.Exists(reportPath)) throw new IOException($"Report already exists: {reportPath}");

        using JsonDocument configDocument = JsonDocument.Parse(File.ReadAllText(configPath));
        JsonElement config = configDocument.RootElement;
        string schema = config.GetProperty("Schema").GetString() ?? string.Empty;
        if (!string.Equals(schema, "EldenNR.ERRCastVisualPort.FxrClone.v1", StringComparison.Ordinal))
            throw new InvalidDataException($"Unsupported FXR clone schema '{schema}'.");

        string expectedSourceSha256 = config.GetProperty("ExpectedSourceSha256").GetString() ?? string.Empty;
        LoadedFxr loadedSource = LoadFxr(inputPath);
        string sourceSha256 = loadedSource.Sha256;
        if (!string.Equals(expectedSourceSha256, sourceSha256, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"Source hash mismatch. Expected {expectedSourceSha256}, got {sourceSha256}.");

        int expectedSourceId = config.GetProperty("ExpectedSourceId").GetInt32();
        int targetId = config.GetProperty("TargetId").GetInt32();
        int expectedColorPropertyCount = config.GetProperty("ExpectedColorPropertyCount").GetInt32();
        if (targetId < 0 || (keepId ? targetId != expectedSourceId : targetId == expectedSourceId))
            throw new InvalidDataException(keepId
                ? "edit-fxr requires TargetId to equal ExpectedSourceId."
                : $"TargetId must be nonnegative and differ from ExpectedSourceId; got {targetId}.");
        if (keepId && !(config.TryGetProperty("RawInt32Edits", out var keptRaw) && keptRaw.GetArrayLength() > 0)
            && !(config.TryGetProperty("ColorEdits", out var keptColors) && keptColors.GetArrayLength() > 0))
            throw new InvalidDataException("edit-fxr requires explicit nonempty raw or color edits.");

        bool allowMarker1StructuredRewrite = false;
        string outputHeaderVariant = loadedSource.HeaderVariant;
        var structuredRewriteEvidence = new List<object>();
        if (config.TryGetProperty("Marker1StructuredRewrite", out JsonElement rewritePolicy))
        {
            allowMarker1StructuredRewrite = rewritePolicy.GetProperty("Allow").GetBoolean();
            if (!allowMarker1StructuredRewrite)
                throw new InvalidDataException("Marker1StructuredRewrite is present but Allow is false; remove the unused policy instead of relying on a silent default.");
            if (loadedSource.HeaderVariant != "NightreignMarker1" || loadedSource.NormalizedNoOpByteExact)
                throw new InvalidDataException("Marker1StructuredRewrite policy is unused because the source is not a non-byte-exact Nightreign marker-1 FXR.");
            outputHeaderVariant = rewritePolicy.GetProperty("OutputHeaderVariant").GetString() ?? string.Empty;
            if (outputHeaderVariant != "StandardMarker0")
                throw new InvalidDataException("The only proven marker-1 structured rewrite output is StandardMarker0.");
            string reason = rewritePolicy.GetProperty("Reason").GetString() ?? string.Empty;
            if (string.IsNullOrWhiteSpace(reason))
                throw new InvalidDataException("Marker1StructuredRewrite.Reason is required.");
            JsonElement[] evidence = rewritePolicy.GetProperty("Evidence").EnumerateArray().ToArray();
            if (evidence.Length == 0)
                throw new InvalidDataException("Marker1StructuredRewrite requires at least one hash-locked accepted precedent.");
            string configDirectory = Path.GetDirectoryName(configPath)!;
            foreach (JsonElement item in evidence)
            {
                string value = item.GetProperty("Path").GetString() ?? throw new InvalidDataException("Structured rewrite evidence path cannot be null.");
                string evidencePath = Path.IsPathFullyQualified(value) ? Path.GetFullPath(value) : Path.GetFullPath(Path.Combine(configDirectory, value));
                string expectedHash = item.GetProperty("ExpectedSha256").GetString() ?? string.Empty;
                if (!File.Exists(evidencePath)) throw new FileNotFoundException("Structured rewrite evidence does not exist.", evidencePath);
                string actualHash = Sha256File(evidencePath);
                if (!string.Equals(expectedHash, actualHash, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException($"Structured rewrite evidence hash mismatch for {evidencePath}. Expected {expectedHash}, got {actualHash}.");
                structuredRewriteEvidence.Add(new { Path = evidencePath, Sha256 = actualHash, Reason = reason });
            }
        }

        FXR3 source = loadedSource.Fxr;
        if (source.Id != expectedSourceId)
            throw new InvalidDataException($"Source internal ID mismatch. Expected {expectedSourceId}, got {source.Id}.");
        string sourceSemanticSha256 = SemanticHash(source, false, false);
        string sourceNonTargetSha256 = SemanticHash(source, true, true);
        var sourceInspection = Inspect(source);
        PropertyRef[] sourceColors = sourceInspection.Properties
            .Where(item => item.Property.PropertyType == FXR3.PropertyType.Color)
            .ToArray();
        if (sourceColors.Length != expectedColorPropertyCount)
            throw new InvalidDataException($"Color property count mismatch. Expected {expectedColorPropertyCount}, got {sourceColors.Length}.");

        FXR3 desired = FXR3.Read(source.Write());
        desired.Id = targetId;
        var desiredInspection = Inspect(desired);
        Dictionary<string, PropertyRef> desiredColorByPath = desiredInspection.Properties
            .Where(item => item.Property.PropertyType == FXR3.PropertyType.Color)
            .ToDictionary(item => item.Path, StringComparer.Ordinal);

        JsonElement[] edits = config.TryGetProperty("ColorEdits", out JsonElement editArray)
            ? editArray.EnumerateArray().ToArray()
            : [];
        RawInt32Edit[] rawInt32Edits = config.TryGetProperty("RawInt32Edits", out JsonElement rawEditArray)
            ? rawEditArray.EnumerateArray().Select(item => new RawInt32Edit(
                item.GetProperty("Offset").GetInt32(),
                item.GetProperty("Expected").GetInt32(),
                item.GetProperty("Value").GetInt32(),
                item.GetProperty("Meaning").GetString() ?? string.Empty)).ToArray()
            : [];
        int[]? expectedTargetReferenceIds = config.TryGetProperty("ExpectedTargetReferenceIds", out JsonElement targetReferences)
            ? targetReferences.EnumerateArray().Select(item => item.GetInt32()).Order().ToArray()
            : null;
        var usedPaths = new HashSet<string>(StringComparer.Ordinal);
        var appliedEdits = new List<object>();
        foreach (JsonElement edit in edits)
        {
            string path = edit.GetProperty("Path").GetString() ?? throw new InvalidDataException("ColorEdits.Path cannot be null.");
            if (!usedPaths.Add(path)) throw new InvalidDataException($"Duplicate ColorEdits path '{path}'.");
            if (!desiredColorByPath.TryGetValue(path, out PropertyRef? propertyRef))
                throw new KeyNotFoundException($"Color property path does not exist: {path}");

            string[] expectedFields = edit.GetProperty("ExpectedFields").EnumerateArray()
                .Select(item => item.GetString() ?? string.Empty).ToArray();
            string[] outputFields = edit.GetProperty("OutputFields").EnumerateArray()
                .Select(item => item.GetString() ?? string.Empty).ToArray();
            string[] actualFields = (propertyRef.Property.Fields ?? []).Select(FieldToken).ToArray();
            if (!actualFields.SequenceEqual(expectedFields, StringComparer.Ordinal))
                throw new InvalidDataException($"Color field lock mismatch at {path}. Expected [{string.Join(',', expectedFields)}], got [{string.Join(',', actualFields)}].");
            if (outputFields.Length != expectedFields.Length)
                throw new InvalidDataException($"Color edit at {path} changes the field count ({expectedFields.Length}->{outputFields.Length}).");
            for (int index = 0; index < outputFields.Length; index++)
            {
                if (outputFields[index].Length < 2 || expectedFields[index].Length < 2 || outputFields[index][0] != expectedFields[index][0])
                    throw new InvalidDataException($"Color edit at {path}, field {index}, changes the field type ({expectedFields[index]}->{outputFields[index]}).");
            }

            propertyRef.Property.Fields = outputFields.Select(ParseFieldToken).ToList();
            appliedEdits.Add(new { Path = path, Before = expectedFields, After = outputFields });
        }

        bool sourceNeedsExplicitMarkerPolicy = loadedSource.HeaderVariant == "NightreignMarker1" && !loadedSource.NormalizedNoOpByteExact;
        bool rawExactMode = sourceNeedsExplicitMarkerPolicy && !allowMarker1StructuredRewrite;
        if (rawExactMode && edits.Length != 0)
            throw new InvalidDataException("A non-byte-exact Nightreign marker-1 FXR defaults to raw exact mode; ColorEdits require an explicit hash-locked Marker1StructuredRewrite policy.");
        if (!rawExactMode && rawInt32Edits.Length != 0)
            throw new InvalidDataException("RawInt32Edits are supported only in raw exact marker-1 mode.");
        if (rawInt32Edits.Select(edit => edit.Offset).Distinct().Count() != rawInt32Edits.Length)
            throw new InvalidDataException("RawInt32Edits contains duplicate offsets.");
        foreach (RawInt32Edit edit in rawInt32Edits)
        {
            if (edit.Offset < 0 || edit.Offset > loadedSource.RawBytes.Length - 4 || edit.Offset % 4 != 0)
                throw new InvalidDataException($"RawInt32 edit offset must be aligned and in range: {edit.Offset}.");
            if (edit.Offset is >= 12 and < 16)
                throw new InvalidDataException("RawInt32Edits must not overlap the reserved internal-ID field at 0x0C.");
            if (edit.Expected == edit.Value)
                throw new InvalidDataException($"RawInt32 edit at {edit.Offset} is a no-op.");
            if (string.IsNullOrWhiteSpace(edit.Meaning))
                throw new InvalidDataException($"RawInt32 edit at {edit.Offset} requires a Meaning.");
            int actual = BitConverter.ToInt32(loadedSource.RawBytes, edit.Offset);
            if (actual != edit.Expected)
                throw new InvalidDataException($"RawInt32 edit lock mismatch at 0x{edit.Offset:X}. Expected {edit.Expected}, got {actual}.");
        }
        if (rawInt32Edits.Length != 0 && expectedTargetReferenceIds is null)
            throw new InvalidDataException("RawInt32Edits requires ExpectedTargetReferenceIds so the changed raw references are semantically revalidated after parsing.");
        if (rawInt32Edits.Length == 0 && expectedTargetReferenceIds is not null)
            throw new InvalidDataException("ExpectedTargetReferenceIds is present but no RawInt32Edits are declared.");

        string writeMode = rawExactMode
            ? (rawInt32Edits.Length == 0 ? "RawExactInternalIdOnly" : "RawExactInternalIdAndDeclaredInt32")
            : (sourceNeedsExplicitMarkerPolicy ? "StructuredMarker1ToStandardPrivateClone" : "StructuredSemanticClone");

        string expectedOutputSemanticSha256 = SemanticHash(desired, false, false);
        string expectedOutputNonTargetSha256 = SemanticHash(desired, true, true);
        if (!string.Equals(sourceNonTargetSha256, expectedOutputNonTargetSha256, StringComparison.Ordinal))
            throw new InvalidDataException("In-memory clone changed non-ID/non-color FXR semantics.");

        Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
        Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
        string tempOutput = outputPath + ".tmp-" + Guid.NewGuid().ToString("N");
        string tempReport = reportPath + ".tmp-" + Guid.NewGuid().ToString("N");
        bool outputCommitted = false;
        bool? rawNonIdBytesExact = null;
        try
        {
            if (rawExactMode)
            {
                if (loadedSource.RawBytes.Length < 16 || BitConverter.ToInt32(loadedSource.RawBytes, 12) != expectedSourceId)
                    throw new InvalidDataException("Raw internal-ID relocation precondition failed at FXR header offset 0x0C.");
                byte[] relocated = loadedSource.RawBytes.ToArray();
                BitConverter.GetBytes(targetId).CopyTo(relocated, 12);
                foreach (RawInt32Edit edit in rawInt32Edits)
                    BitConverter.GetBytes(edit.Value).CopyTo(relocated, edit.Offset);
                File.WriteAllBytes(tempOutput, relocated);
            }
            else
            {
                WriteFxr(desired, outputHeaderVariant, tempOutput);
            }
            LoadedFxr loadedReadback = LoadFxr(tempOutput);
            string expectedReadbackHeaderVariant = rawExactMode ? loadedSource.HeaderVariant : outputHeaderVariant;
            if (!string.Equals(loadedReadback.HeaderVariant, expectedReadbackHeaderVariant, StringComparison.Ordinal))
                throw new InvalidDataException($"Readback header variant mismatch. Expected {expectedReadbackHeaderVariant}, got {loadedReadback.HeaderVariant}.");
            if (rawExactMode)
            {
                var allowedRawByteOffsets = new HashSet<int>(Enumerable.Range(12, 4));
                foreach (RawInt32Edit edit in rawInt32Edits)
                    foreach (int offset in Enumerable.Range(edit.Offset, 4)) allowedRawByteOffsets.Add(offset);
                rawNonIdBytesExact = loadedReadback.RawBytes.Length == loadedSource.RawBytes.Length
                    && Enumerable.Range(0, loadedSource.RawBytes.Length)
                        .All(index => allowedRawByteOffsets.Contains(index) || loadedReadback.RawBytes[index] == loadedSource.RawBytes[index]);
                if (rawNonIdBytesExact != true)
                    throw new InvalidDataException("Raw marker-1 clone changed bytes outside the internal ID and explicitly declared Int32 edit ranges.");
            }
            FXR3 readback = loadedReadback.Fxr;
            string readbackSemanticSha256 = SemanticHash(readback, false, false);
            string readbackNonTargetSha256 = SemanticHash(readback, true, true);
            if (readback.Id != targetId)
                throw new InvalidDataException($"Readback internal ID mismatch. Expected {targetId}, got {readback.Id}.");
            if (rawInt32Edits.Length == 0
                && !string.Equals(readbackSemanticSha256, expectedOutputSemanticSha256, StringComparison.Ordinal))
                throw new InvalidDataException("Readback full semantic fingerprint does not match the intended clone.");
            if (rawInt32Edits.Length == 0
                && !string.Equals(readbackNonTargetSha256, sourceNonTargetSha256, StringComparison.Ordinal))
                throw new InvalidDataException("Readback changed non-ID/non-color FXR semantics.");
            if (expectedTargetReferenceIds is not null)
            {
                int[] actualTargetReferenceIds = readback.ReferenceList?.Order().ToArray() ?? [];
                if (!actualTargetReferenceIds.SequenceEqual(expectedTargetReferenceIds))
                    throw new InvalidDataException($"Readback target reference list mismatch. Expected [{string.Join(',', expectedTargetReferenceIds)}], got [{string.Join(',', actualTargetReferenceIds)}].");
            }
            if (!string.Equals(Sha256File(inputPath), sourceSha256, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("Source FXR changed during clone operation.");

            var report = new
            {
                Schema = "EldenNR.ERRCastVisualPort.FxrCloneReport.v1",
                Config = new { Path = configPath, Sha256 = Sha256File(configPath) },
                Source = new
                {
                    Path = inputPath,
                    Sha256 = sourceSha256,
                    Length = loadedSource.RawBytes.Length,
                    Id = expectedSourceId,
                    loadedSource.HeaderVariant,
                    loadedSource.NormalizedNoOpByteExact,
                    SemanticSha256 = sourceSemanticSha256,
                    NonIdNonColorSemanticSha256 = sourceNonTargetSha256,
                    ColorPropertyCount = sourceColors.Length
                },
                Target = new
                {
                    Path = outputPath,
                    Sha256 = Sha256File(tempOutput),
                    Length = new FileInfo(tempOutput).Length,
                    Id = targetId,
                    loadedReadback.HeaderVariant,
                    loadedReadback.NormalizedNoOpByteExact,
                    SemanticSha256 = readbackSemanticSha256,
                    NonIdNonColorSemanticSha256 = readbackNonTargetSha256
                },
                WriteMode = writeMode,
                StructuredRewriteEvidence = structuredRewriteEvidence,
                AppliedColorEdits = appliedEdits,
                AppliedRawInt32Edits = rawInt32Edits,
                ExpectedTargetReferenceIds = expectedTargetReferenceIds,
                Verification = new
                {
                    SourceHashLocked = true,
                    SourceIdLocked = true,
                    SourceUnchanged = true,
                    ExplicitColorPathsOnly = true,
                    FieldCountsAndTypesPreserved = true,
                    RawNonIdBytesExact = rawNonIdBytesExact,
                    DeclaredRawInt32RangesOnly = rawExactMode ? rawNonIdBytesExact : (bool?)null,
                    TargetReferenceListReadback = expectedTargetReferenceIds is null ? (bool?)null : true,
                    NonIdNonColorSemanticsPreserved = rawInt32Edits.Length == 0,
                    IntendedSemanticFingerprintReadback = rawInt32Edits.Length == 0,
                    StructuredRewriteEvidenceVerified = allowMarker1StructuredRewrite ? true : (bool?)null,
                    ReadbackParsed = true
                },
                StaticStatus = "STATIC_PASS"
            };
            File.WriteAllText(tempReport, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
            File.Move(tempOutput, outputPath);
            outputCommitted = true;
            File.Move(tempReport, reportPath);
            Console.WriteLine($"CloneFxr|From={expectedSourceId}|To={targetId}|Colors={sourceColors.Length}|Edits={appliedEdits.Count}|Output={outputPath}|SHA256={report.Target.Sha256}|Report={reportPath}");
            return 0;
        }
        catch
        {
            if (outputCommitted && File.Exists(outputPath) && !File.Exists(reportPath)) File.Delete(outputPath);
            throw;
        }
        finally
        {
            if (File.Exists(tempOutput)) File.Delete(tempOutput);
            if (File.Exists(tempReport)) File.Delete(tempReport);
        }
    }
}
