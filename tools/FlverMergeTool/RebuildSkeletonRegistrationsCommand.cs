using System.Buffers.Binary;
using System.Security.Cryptography;
using System.Text.Json;
using System.Xml.Linq;
using SoulsFormats;

// Repair an explicitly pinned malformed legacy registration table from its own
// nodes. No donor rig, node reorder, vertex serialization or format conversion.
public static class RebuildSkeletonRegistrationsCommand
{
    public sealed record Pin(string Path, string Sha256);
    public sealed record Plan(string Schema, Pin Flver, Pin SameVersionReferenceFlver, Pin HkaSkeletonHkx,
        Pin HkaSkeletonXml, string ExpectedHkaName, int ExpectedNodeCount,
        int ExpectedBaseCount, int ExpectedAllCount, string ExpectedBaseRawSha256,
        string ExpectedAllRawSha256, string RegistrationPolicy,
        string[] RequiredWeightedNodes, string[] UnanimatedRootLeafNames, string OutputFlver);

    static readonly JsonSerializerOptions Json = new() { PropertyNameCaseInsensitive = true, WriteIndented = true };
    static void Need(bool ok, string message) { if (!ok) throw new InvalidDataException(message); }
    static string Sha(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
    static byte[] Read(Pin pin)
    {
        Need(Path.IsPathFullyQualified(pin.Path), "Absolute pinned input paths required");
        byte[] bytes = File.ReadAllBytes(pin.Path);
        Need(Sha(bytes).Equals(pin.Sha256, StringComparison.OrdinalIgnoreCase), "Stale pinned input: " + pin.Path);
        return bytes;
    }
    static int[] Links(FLVER.Node n) => [n.ParentIndex, n.FirstChildIndex, n.NextSiblingIndex, n.PreviousSiblingIndex];
    static int[] Links(FLVER2.SkeletonSet.Bone n) => [n.ParentIndex, n.FirstChildIndex, n.NextSiblingIndex, n.PreviousSiblingIndex];
    static XElement Field(XElement record, string name) => record.Elements("field").Single(e => (string?)e.Attribute("name") == name);
    static string Text(XElement record, string name) => (string?)Field(record, name).Element("string")?.Attribute("value")
        ?? throw new InvalidDataException("Missing HKA string: " + name);

    static void ValidateTable(List<FLVER2.SkeletonSet.Bone> table, int nodeCount)
    {
        Need(table.Count == nodeCount && table.Select(b => b.NodeIndex).Order().SequenceEqual(Enumerable.Range(0, nodeCount)),
            "Reference/readback table must uniquely register every existing model node");
        for (int i = 0; i < table.Count; i++)
        {
            var b = table[i];
            Need(Links(b).All(x => x >= -1 && x < table.Count), "Skeleton table relation outside row range");
            Need(b.FirstChildIndex < 0 || table[b.FirstChildIndex].ParentIndex == i, "Nonreciprocal table first child");
            if (b.ParentIndex >= 0 && b.PreviousSiblingIndex < 0)
                Need(table[b.ParentIndex].FirstChildIndex == i, "Table parent does not select first child");
            if (b.NextSiblingIndex >= 0)
                Need(table[b.NextSiblingIndex].PreviousSiblingIndex == i && table[b.NextSiblingIndex].ParentIndex == b.ParentIndex,
                    "Nonreciprocal table next sibling");
            if (b.PreviousSiblingIndex >= 0)
                Need(table[b.PreviousSiblingIndex].NextSiblingIndex == i && table[b.PreviousSiblingIndex].ParentIndex == b.ParentIndex,
                    "Nonreciprocal table previous sibling");
            var seen = new HashSet<int> { i };
            for (int parent = b.ParentIndex; parent >= 0; parent = table[parent].ParentIndex)
                Need(seen.Add(parent), "Skeleton table parent cycle");
        }
    }

    public static int Run(string planPath, string reportPath)
    {
        var p = JsonSerializer.Deserialize<Plan>(File.ReadAllText(planPath), Json) ?? throw new InvalidDataException("Missing plan");
        Need(p.Schema == "EldenNR.RebuildSkeletonRegistrations.v1", "Wrong schema");
        Need(p.RegistrationPolicy == "all-existing-nodes-in-node-order", "Explicit full existing-node policy required");
        Need(Path.IsPathFullyQualified(p.OutputFlver) && Path.IsPathFullyQualified(reportPath), "Absolute output paths required");
        string[] allPaths = [planPath, p.Flver.Path, p.SameVersionReferenceFlver.Path, p.HkaSkeletonHkx.Path, p.HkaSkeletonXml.Path, p.OutputFlver, reportPath];
        Need(allPaths.Select(Path.GetFullPath).Distinct(StringComparer.OrdinalIgnoreCase).Count() == allPaths.Length, "Input/output paths must be distinct");
        Need(!File.Exists(p.OutputFlver) && !File.Exists(reportPath), "Fresh output and report required");
        byte[] original = Read(p.Flver), referenceBytes = Read(p.SameVersionReferenceFlver), hkx = Read(p.HkaSkeletonHkx), xml = Read(p.HkaSkeletonXml);
        var f = FLVER2.Read(original);
        Need(!f.Header.BigEndian && f.Header.Unicode && f.Header.Version == 0x2001A
            && original.AsSpan(0, 8).SequenceEqual("FLVER\0L\0"u8), "Only proven little-endian Unicode 0x2001A legacy registration layout supported");
        int n = f.Nodes.Count;
        Need(n == p.ExpectedNodeCount && n > 0 && n < short.MaxValue, "Exact node-count preimage required");
        Need(f.Skeletons != null && f.Skeletons.BaseSkeleton.Count == p.ExpectedBaseCount
            && f.Skeletons.AllSkeletons.Count == p.ExpectedAllCount, "Exact skeleton-count preimage required");
        Need(p.ExpectedBaseCount > n && p.ExpectedAllCount > n, "This command only repairs oversized malformed tables");
        var reference = FLVER2.Read(referenceBytes);
        Need(reference.Header.Version == f.Header.Version && !reference.Header.BigEndian && reference.Skeletons != null,
            "A pinned actual reference in the same FLVER version is required");
        ValidateTable(reference.Skeletons!.BaseSkeleton, reference.Nodes.Count);
        ValidateTable(reference.Skeletons.AllSkeletons, reference.Nodes.Count);
        Need(reference.Skeletons.BaseSkeleton.Select((b, i) => b.NodeIndex == i && Links(b).SequenceEqual(Links(reference.Nodes[i]))).All(x => x),
            "Reference BaseSkeleton does not establish the current-node hierarchy policy");
        Need(reference.Skeletons.AllSkeletons.Where((b, i) => b.NodeIndex != i).Any(),
            "Reference must distinguish table row indices from model NodeIndex through an actual permuted AllSkeletons table");
        Need(f.Nodes.All(x => !string.IsNullOrWhiteSpace(x.Name))
            && f.Nodes.Select(x => x.Name).Distinct(StringComparer.Ordinal).Count() == n, "Unique nonempty node names required");
        for (int i = 0; i < n; i++)
        {
            var node = f.Nodes[i];
            Need(Links(node).All(x => x >= -1 && x < n), "Out-of-range existing node relation");
            Need(node.FirstChildIndex < 0 || f.Nodes[node.FirstChildIndex].ParentIndex == i, "Existing first-child relation differs");
            if (node.ParentIndex >= 0 && node.PreviousSiblingIndex < 0)
                Need(f.Nodes[node.ParentIndex].FirstChildIndex == i, "Existing first child missing from parent");
            if (node.NextSiblingIndex >= 0)
                Need(f.Nodes[node.NextSiblingIndex].PreviousSiblingIndex == i
                    && f.Nodes[node.NextSiblingIndex].ParentIndex == node.ParentIndex, "Nonreciprocal existing next sibling");
            if (node.PreviousSiblingIndex >= 0)
                Need(f.Nodes[node.PreviousSiblingIndex].NextSiblingIndex == i
                    && f.Nodes[node.PreviousSiblingIndex].ParentIndex == node.ParentIndex, "Nonreciprocal existing previous sibling");
            var seen = new HashSet<int> { i };
            for (int parent = node.ParentIndex; parent >= 0; parent = f.Nodes[parent].ParentIndex)
                Need(seen.Add(parent), "Existing node-parent cycle");
        }
        int[] invalid = [f.Skeletons!.BaseSkeleton.Count(b => b.NodeIndex < 0 || b.NodeIndex >= n),
            f.Skeletons.AllSkeletons.Count(b => b.NodeIndex < 0 || b.NodeIndex >= n)];
        Need(invalid.All(x => x > 0), "Both source tables must have proven out-of-range node references");

        // HKLib.CLI XML is pinned alongside the unchanged source HKX. Match by
        // exact bone name and parent name; unweighted sound-dummy order may differ.
        using var xmlStream = new MemoryStream(xml, writable: false);
        var document = XDocument.Load(xmlStream);
        XElement skeleton = document.Descendants("record").Single(r => r.Elements("field").Any(e => (string?)e.Attribute("name") == "bones")
            && r.Elements("field").Any(e => (string?)e.Attribute("name") == "parentIndices"));
        Need(Text(skeleton, "name") == p.ExpectedHkaName, "Wrong HKA skeleton identity");
        string[] hkaNames = Field(skeleton, "bones").Element("array")!.Elements("record").Select(r => Text(r, "name")).ToArray();
        int[] hkaParents = Field(skeleton, "parentIndices").Element("array")!.Elements("integer").Select(e => int.Parse((string)e.Attribute("value")!)).ToArray();
        Need(hkaNames.Length > 0 && hkaNames.Length == hkaParents.Length && hkaNames.Distinct(StringComparer.Ordinal).Count() == hkaNames.Length, "Unambiguous HKA bones required");
        var nodeByName = f.Nodes.Select((node, i) => (node.Name, i)).ToDictionary(x => x.Name, x => x.i, StringComparer.Ordinal);
        var hkaByName = hkaNames.Select((name, i) => (name, i)).ToDictionary(x => x.name, x => x.i, StringComparer.Ordinal);
        for (int i = 0; i < hkaNames.Length; i++)
        {
            Need(hkaParents[i] >= -1 && hkaParents[i] < hkaNames.Length && nodeByName.ContainsKey(hkaNames[i]), "HKA bone/parent does not belong to the model");
            var node = f.Nodes[nodeByName[hkaNames[i]]];
            string? actualParent = node.ParentIndex < 0 ? null : f.Nodes[node.ParentIndex].Name;
            string? hkaParent = hkaParents[i] < 0 ? null : hkaNames[hkaParents[i]];
            Need(actualParent == hkaParent, "HKA/model named parent mismatch: " + hkaNames[i]);
        }
        var additional = f.Nodes.Where(node => !hkaByName.ContainsKey(node.Name)).ToArray();
        Need(p.UnanimatedRootLeafNames.Length == p.UnanimatedRootLeafNames.Distinct(StringComparer.Ordinal).Count()
            && additional.Select(node => node.Name).ToHashSet(StringComparer.Ordinal).SetEquals(p.UnanimatedRootLeafNames),
            "Exact declaration of all non-HKA root leaves required");
        foreach (var node in additional)
            Need((int)node.Flags is 0 or 2 or 4 && node.ParentIndex == -1 && node.FirstChildIndex == -1,
                "Declared non-HKA nodes must be unanimated non-Bone root leaves, not an unreviewed control hierarchy");
        var weighted = new HashSet<string>(StringComparer.Ordinal);
        foreach (var mesh in f.Meshes)
        {
            Need(mesh.UseBoneWeights && mesh.BoneIndices.Count == 0 && mesh.NodeIndex >= 0 && mesh.NodeIndex < n
                && ((int)f.Nodes[mesh.NodeIndex].Flags & 4) != 0, "Direct weighted meshes and existing mesh carriers required");
            foreach (var v in mesh.Vertices) for (int k = 0; k < 4; k++)
            {
                Need(float.IsFinite(v.BoneWeights[k]) && v.BoneWeights[k] >= 0 && v.BoneWeights[k] <= 1, "Invalid vertex weight");
                if (v.BoneWeights[k] == 0) continue;
                int ni = v.BoneIndices[k];
                Need(ni >= 0 && ni < n && ((int)f.Nodes[ni].Flags & 8) != 0, "Positive influence has no valid Bone node");
                string name = f.Nodes[ni].Name;
                Need(hkaByName.TryGetValue(name, out int hi) && hi == ni, "Positive influence is not in the matching HKA ordered visual rig");
                weighted.Add(name);
            }
        }
        Need(p.RequiredWeightedNodes.Length > 0 && p.RequiredWeightedNodes.Distinct(StringComparer.Ordinal).Count() == p.RequiredWeightedNodes.Length
            && weighted.SetEquals(p.RequiredWeightedNodes), "Exact declared weighted-node set differs");

        int I32(int at) => BinaryPrimitives.ReadInt32LittleEndian(original.AsSpan(at, 4));
        short I16(int at) => BinaryPrimitives.ReadInt16LittleEndian(original.AsSpan(at, 2));
        Need(I32(20) == f.Dummies.Count && I32(24) == f.Materials.Count && I32(28) == n && I32(32) == f.Meshes.Count, "Raw FLVER table counts differ");
        int meshStart = checked(128 + f.Dummies.Count * 64 + f.Materials.Count * 32 + n * 128);
        int headerAt = checked(meshStart + f.Meshes.Count * 48 + I32(80) * 32 + I32(36) * 32 + I32(84) * 16 + I32(88) * 32);
        int[] starts = [I32(headerAt + 4), I32(headerAt + 8)];
        var tables = new[] { f.Skeletons.BaseSkeleton, f.Skeletons.AllSkeletons };
        string[] expectedHashes = [p.ExpectedBaseRawSha256, p.ExpectedAllRawSha256];
        for (int ti = 0; ti < 2; ti++)
        {
            int length = checked(tables[ti].Count * 16);
            Need(I16(headerAt + ti * 2) == tables[ti].Count && starts[ti] >= headerAt + 32
                && (long)starts[ti] + length <= I32(12) && (long)starts[ti] + length <= original.Length, "Raw skeleton location differs");
            Need(Sha(original.AsSpan(starts[ti], length).ToArray()).Equals(expectedHashes[ti], StringComparison.OrdinalIgnoreCase), "Raw skeleton SHA preimage differs");
            for (int i = 0; i < tables[ti].Count; i++)
            {
                int at = starts[ti] + i * 16; var bone = tables[ti][i];
                Need(Links(bone).Select((value, k) => value == I16(at + k * 2)).All(x => x)
                    && I32(at + 8) == bone.NodeIndex && I32(at + 12) == 0, "Raw skeleton record differs from parser");
            }
        }
        Need(starts[0] + tables[0].Count * 16 <= starts[1] || starts[1] + tables[1].Count * 16 <= starts[0], "Source skeleton table regions overlap");
        byte[] output = (byte[])original.Clone();
        var spans = new List<(int At, int Length)> { (headerAt, 4), (starts[0], n * 16), (starts[1], n * 16) };
        for (int ti = 0; ti < 2; ti++)
        {
            BinaryPrimitives.WriteInt16LittleEndian(output.AsSpan(headerAt + ti * 2, 2), checked((short)n));
            for (int i = 0; i < n; i++)
            {
                int at = starts[ti] + i * 16; var links = Links(f.Nodes[i]);
                for (int k = 0; k < 4; k++) BinaryPrimitives.WriteInt16LittleEndian(output.AsSpan(at + k * 2, 2), checked((short)links[k]));
                BinaryPrimitives.WriteInt32LittleEndian(output.AsSpan(at + 8, 4), i);
                BinaryPrimitives.WriteInt32LittleEndian(output.AsSpan(at + 12, 4), 0);
            }
        }
        void Verify(byte[] bytes)
        {
            Need(bytes.Length == original.Length, "File size changed");
            var read = FLVER2.Read(bytes);
            Need(read.Skeletons != null && read.Nodes.Count == n, "Readback lost model/skeleton");
            foreach (var table in new[] { read.Skeletons!.BaseSkeleton, read.Skeletons.AllSkeletons })
            {
                ValidateTable(table, n);
                Need(table.Count == n, "Readback count differs");
                for (int i = 0; i < n; i++) Need(table[i].NodeIndex == i && Links(table[i]).SequenceEqual(Links(f.Nodes[i])), "Readback registration differs");
            }
            byte[] restored = (byte[])bytes.Clone();
            foreach (var (at, length) in spans) original.AsSpan(at, length).CopyTo(restored.AsSpan(at, length));
            Need(restored.SequenceEqual(original), "Unowned byte changed; complete inverse failed");
            Need(I32(headerAt + 4) == BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(headerAt + 4, 4))
                && I32(headerAt + 8) == BinaryPrimitives.ReadInt32LittleEndian(bytes.AsSpan(headerAt + 8, 4)), "Skeleton offsets changed");
        }
        Verify(output);
        Need(!output.SequenceEqual(original), "No-op repair rejected");
        Read(p.Flver); Read(p.SameVersionReferenceFlver); Read(p.HkaSkeletonHkx); Read(p.HkaSkeletonXml);
        Directory.CreateDirectory(Path.GetDirectoryName(p.OutputFlver)!);
        using (var stream = new FileStream(p.OutputFlver, FileMode.CreateNew, FileAccess.Write)) stream.Write(output);
        byte[] disk = File.ReadAllBytes(p.OutputFlver); Need(disk.SequenceEqual(output), "Disk output bytes differ"); Verify(disk);
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
        var report = new
        {
            schema = p.Schema, status = "RAW_REGISTRATION_REPAIR_READBACK_INVERSE_PASS", input = p.Flver,
            sameVersionReference = p.SameVersionReferenceFlver, referenceNodeCount = reference.Nodes.Count,
            referenceBaseHierarchyMatchesNodes = true, referencePermutedAllHierarchyValid = true,
            hkaSkeletonHkx = p.HkaSkeletonHkx, hkaSkeletonXml = p.HkaSkeletonXml, hkaSkeletonName = p.ExpectedHkaName,
            modelVersion = f.Header.Version, nodeCount = n, hkaBoneCount = hkaNames.Length,
            beforeCounts = new[] { p.ExpectedBaseCount, p.ExpectedAllCount }, beforeInvalidNodeReferences = invalid,
            beforeTableSha256 = expectedHashes, afterCounts = new[] { n, n }, afterInvalidNodeReferences = new[] { 0, 0 },
            afterRows = f.Nodes.Select((node, i) => new { nodeIndex = i, name = node.Name, links = Links(node) }),
            weightedNodes = weighted.Order().ToArray(), meshCarriers = f.Meshes.Select(m => m.NodeIndex).ToArray(),
            preservedUnanimatedRootLeaves = additional.Select(node => new { node.Name, flags = (int)node.Flags, node.Translation, node.Rotation, node.Scale }),
            allowedSpans = spans.Select(s => new { offset = s.At, length = s.Length }), allowedByteCount = spans.Sum(s => s.Length),
            actualChangedBytes = original.Zip(output).Count(pair => pair.First != pair.Second),
            originalFileLength = original.Length, outputFileLength = disk.Length,
            outputFlver = p.OutputFlver, outputSha256 = Sha(disk), completeRawInverse = true,
            unreferencedOriginalTableTailsPreserved = true, allNonRegistrationBytesPreserved = true,
            sourceHkxAndXmlPreserved = Sha(Read(p.HkaSkeletonHkx)) == Sha(hkx) && Sha(Read(p.HkaSkeletonXml)) == Sha(xml),
            sourceReferencePreserved = Sha(Read(p.SameVersionReferenceFlver)) == Sha(referenceBytes),
            sourceFlverPreserved = Sha(Read(p.Flver)) == Sha(original),
            gameplay = "NOT_RUN", boundary = "Corrects malformed registration metadata; distance-flicker causality and visual acceptance remain unproven."
        };
        using (var stream = new FileStream(reportPath, FileMode.CreateNew, FileAccess.Write)) JsonSerializer.Serialize(stream, report, Json);
        Console.WriteLine("SKELETON_REGISTRATIONS_READBACK_PASS " + reportPath);
        return 0;
    }
}
