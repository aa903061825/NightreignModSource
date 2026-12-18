using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization;

// Opt-in, identity-pinned compaction. Does not remove an action, change a CMSG,
// or infer equivalence from names. Slot mappings compare object identity.
internal static class SelectorCompaction
{
    public sealed record Mirror(string SourceVariable, string NewVariable, int[] OldToNew, int OldCount, int NewCount);
    public sealed record NodePlan(string Name, string SourceVariable, string NewVariable,
        int[] ExpectedChildObjectIndices, int[] NewChildOldIndices, int[] OldToNew);
    public sealed record Policy(string Schema, string ExpectedInputSha256, string ExpectedRegistrySha256,
        List<Mirror> Mirrors, List<NodePlan> Nodes, string ProducerContractPath, string ProducerContractSha256);
    static readonly JsonSerializerOptions Json = new() { WriteIndented = true,
        PropertyNameCaseInsensitive = false, UnmappedMemberHandling = JsonUnmappedMemberHandling.Disallow };
    static void Need(bool ok, string message) { if (!ok) throw new InvalidDataException("SELECTOR_COMPACTION: " + message); }
    static string Hash(string path) { using var f = File.OpenRead(path); return Convert.ToHexString(SHA256.HashData(f)).ToLowerInvariant(); }
    static void SetInteger(object value, string fieldName, int number)
    {
        var f = value.GetType().GetField(fieldName)!;
        f.SetValue(value, Convert.ChangeType(number, f.FieldType));
    }
    static int Compare(IReadOnlyList<IHavokObject> a, IReadOnlyList<IHavokObject> b)
    {
        var seen = new Dictionary<object,object>(ReferenceEqualityComparer.Instance);
        var reverse = new Dictionary<object,object>(ReferenceEqualityComparer.Instance);
        CmsgOffsetWrapper.Compare(CmsgOffsetWrapper.Root(a), CmsgOffsetWrapper.Root(b), "graph", seen, reverse);
        return seen.Count;
    }
    public static int Run(string registryPath, string input, string policyPath, string output, string reportPath)
    {
        var p = JsonSerializer.Deserialize<Policy>(File.ReadAllText(policyPath), Json)!;
        Need(p.Schema == "EldenNR.SelectorCompaction.v1", "schema");
        Need(Hash(input) == p.ExpectedInputSha256 && Hash(registryPath) == p.ExpectedRegistrySha256, "input identity");
        Need(!File.Exists(output) && !File.Exists(reportPath), "output exists");
        Need(Path.GetFullPath(input) != Path.GetFullPath(output), "source is protected");
        Need(p.Nodes.Count > 0 && p.Mirrors.Count > 0, "empty plan");
        Need(!string.IsNullOrWhiteSpace(p.ProducerContractPath) && File.Exists(p.ProducerContractPath), "producer contract required");
        Need(Hash(p.ProducerContractPath) == p.ProducerContractSha256, "producer contract identity");
        using var producerDocument = JsonDocument.Parse(File.ReadAllText(p.ProducerContractPath));
        var producer = producerDocument.RootElement;
        Need(producer.GetProperty("schema").GetString() == "EldenNR.SelectorProducerDomains.v1"
            && producer.GetProperty("status").GetString() == "reviewed-integer-domains"
            && producer.GetProperty("sourceGraphSha256").GetString() == p.ExpectedInputSha256, "producer contract metadata");
        Need(Hash(producer.GetProperty("sourceHks").GetString()!) == producer.GetProperty("sourceHksSha256").GetString(), "producer HKS identity");
        var producerSources = producer.GetProperty("sources");
        Need(p.Nodes.Select(n => n.Name).Distinct(StringComparer.Ordinal).Count() == p.Nodes.Count, "duplicate node request");
        Need(p.Mirrors.Select(n => n.NewVariable).Distinct(StringComparer.Ordinal).Count() == p.Mirrors.Count, "duplicate private variable");
        var serializer = new HavokBinarySerializer(HavokTypeRegistry.Load(registryPath));
        var objects = serializer.ReadAllObjects(input).ToList();
        var graph = objects.OfType<hkbBehaviorGraph>().Single();
        var data = graph.m_data!; var strings = data.m_stringData!; var initials = data.m_variableInitialValues!;
        int originalVariables = strings.m_variableNames.Count;
        Need(data.m_variableInfos.Count == originalVariables && data.m_variableBounds.Count == originalVariables
            && initials.m_wordVariableValues.Count == originalVariables, "variable tables disagree");
        var ids = new Dictionary<object,int>(ReferenceEqualityComparer.Instance);
        for (int i=0; i<objects.Count; ++i) ids.Add(objects[i], i);
        var mirrors = p.Mirrors.ToDictionary(m=>m.NewVariable, StringComparer.Ordinal);
        var mirrorIndices = new Dictionary<string,int>(StringComparer.Ordinal);
        foreach (var m in p.Mirrors)
        {
            Need(!string.IsNullOrWhiteSpace(m.NewVariable) && m.NewVariable.StartsWith("NRCompact_", StringComparison.Ordinal), "private namespace");
            Need(!strings.m_variableNames.Contains(m.NewVariable), "private name exists");
            int vi = strings.m_variableNames.IndexOf(m.SourceVariable);
            Need(vi >= 0 && vi < originalVariables, "source variable missing");
            Need(producerSources.TryGetProperty(m.SourceVariable, out var sourceProof), "missing producer domain");
            var produced = sourceProof.GetProperty("values").EnumerateArray().Select(v => v.GetInt32()).ToArray();
            int sourceType = Convert.ToInt32(data.m_variableInfos[vi].m_type);
            Need(sourceType is 1 or 2 or 3, "noninteger producer");
            long sourceMaximum = (1L << ((sourceType == 1 ? 8 : sourceType == 2 ? 16 : 32) - 1)) - 1;
            Need(produced.Length > 0 && produced.All(v => v >= 0 && v <= sourceMaximum && v < m.OldCount),
                "producer domain outside proven selector/type range: " + m.SourceVariable);
            Need(m.OldCount == m.OldToNew.Length && m.NewCount > 0 && m.NewCount < m.OldCount, "mirror counts");
            Need(m.OldToNew.All(v => v >= 0 && v < m.NewCount), "mirror outside compact range");
            Need(m.OldToNew[0] == 0 && m.OldToNew[^1] == m.NewCount-1, "endpoint mapping");
            Need(new[]{"VARIABLE_TYPE_INT8", "VARIABLE_TYPE_INT16", "VARIABLE_TYPE_INT32"}.Contains(data.m_variableInfos[vi].m_type.ToString()), "non-integer route");
            int initial = initials.m_wordVariableValues[vi].m_value;
            Need(initial >= 0 && initial < m.OldCount, "source initial outside plan");
            int ni = strings.m_variableNames.Count;
            var info = CmsgOffsetWrapper.Copy(data.m_variableInfos[vi]);
            info.m_role = CmsgOffsetWrapper.Copy(info.m_role);
            var bounds = CmsgOffsetWrapper.Copy(data.m_variableBounds[vi]);
            bounds.m_min = CmsgOffsetWrapper.Copy(bounds.m_min); bounds.m_max = CmsgOffsetWrapper.Copy(bounds.m_max);
            var iv = CmsgOffsetWrapper.Copy(initials.m_wordVariableValues[vi]); iv.m_value = m.OldToNew[initial];
            strings.m_variableNames.Add(m.NewVariable); data.m_variableInfos.Add(info); data.m_variableBounds.Add(bounds);
            initials.m_wordVariableValues.Add(iv); mirrorIndices.Add(m.NewVariable, ni);
        }
        var undo = new List<(hkbManualSelectorGenerator Node, hkbManualSelectorGenerator Snapshot)>();
        var results = new List<object>(); long inputProofs = 0, pairProofs = 0; int slotsBefore=0, slotsAfter=0;
        foreach (var q in p.Nodes)
        {
            var matches = objects.OfType<hkbManualSelectorGenerator>().Where(n=>n.m_name==q.Name).ToArray();
            Need(matches.Length == 1, "ambiguous/missing selector " + q.Name); var n=matches[0];
            Need(!n.m_selectedIndexCanChangeAfterActivate && n.m_indexSelector == null, "live/custom selector " + q.Name);
            Need(n.m_generatorPreDeleteIndex.Count == 0, "predelete indices " + q.Name);
            Need(n.m_sentOnClipEnd == null || (n.m_sentOnClipEnd.m_id == -1 && n.m_sentOnClipEnd.m_payload == null), "clip event " + q.Name);
            Need(n.m_endOfClipEventId == -1, "indexed clip event " + q.Name);
            var binding = n.m_variableBindingSet;
            Need(binding != null && binding.m_bindings.Count == 1 && binding.m_indexOfBindingToEnable == -1, "binding shape " + q.Name);
            var b = binding!.m_bindings[0];
            Need(b.m_memberPath == "selectedGeneratorIndex" && b.m_bitIndex == -1 && (int)b.m_bindingType == 0, "nonplain index binding");
            Need(strings.m_variableNames[b.m_variableIndex] == q.SourceVariable, "binding preimage " + q.Name);
            Need(n.m_generators.All(c=>c != null && ids.ContainsKey(c)), "missing child");
            Need(n.m_generators.Select(c=>ids[c!]).SequenceEqual(q.ExpectedChildObjectIndices), "child identity preimage " + q.Name);
            Need(mirrors.TryGetValue(q.NewVariable,out var m) && m.SourceVariable==q.SourceVariable && m.OldToNew.SequenceEqual(q.OldToNew), "mirror contract");
            Need(q.OldToNew.Length==n.m_generators.Count && q.NewChildOldIndices.Length==m!.NewCount, "node counts");
            Need(q.NewChildOldIndices.All(i=>i>=0 && i<n.m_generators.Count), "new child range");
            var compact=q.NewChildOldIndices.Select(i=>n.m_generators[i]).ToList();
            Need(ReferenceEquals(compact[0], n.m_generators[0]) && ReferenceEquals(compact[^1], n.m_generators[^1]), "endpoint identity");
            for(int i=0;i<q.OldToNew.Length;i++) {
                Need(ReferenceEquals(n.m_generators[i],compact[q.OldToNew[i]]), "action changed at " + q.Name + ":" + i); inputProofs++;
                // Activation-time selectors retain the selected object. Check all old input pairs
                // preserve both child identities; live-switch selectors were rejected above.
                for(int j=0;j<q.OldToNew.Length;j++) {
                    Need(ReferenceEquals(n.m_generators[j],compact[q.OldToNew[j]]), "pair outcome changed"); pairProofs++;
                }
            }
            var saved=CmsgOffsetWrapper.Copy(n); undo.Add((n,saved));
            int defaultIndex=Convert.ToInt32(n.m_selectedGeneratorIndex);
            Need(defaultIndex>=0 && defaultIndex<q.OldToNew.Length, "initial selector range");
            n.m_generators=compact; SetInteger(n,"m_selectedGeneratorIndex",q.OldToNew[defaultIndex]);
            var newBinding=CmsgOffsetWrapper.Copy(binding); var newLeaf=CmsgOffsetWrapper.Copy(b);
            newLeaf.m_variableIndex=mirrorIndices[q.NewVariable]; newBinding.m_bindings=new(){newLeaf}; n.m_variableBindingSet=newBinding;
            slotsBefore+=q.OldToNew.Length; slotsAfter+=compact.Count;
            results.Add(new { q.Name, q.SourceVariable, q.NewVariable, Before=q.OldToNew.Length, After=compact.Count,
                q.OldToNew, q.NewChildOldIndices, AllLegalInputsSameGenerator=true, ActivationTimeOnly=true });
        }
        Need(mirrors.Keys.All(k=>p.Nodes.Any(n=>n.NewVariable==k)), "unused private mirror");
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);
        string temp=output+".compaction.pending"; Need(!File.Exists(temp), "stale pending output");
        try {
            serializer.Write((IHavokObject)CmsgOffsetWrapper.Root(objects),temp);
            var readback=serializer.ReadAllObjects(temp).ToList();
            int compared=Compare(objects,readback);
            // Reverse the complete declared edit on the exact planned graph. The independent
            // disk graph was already proven equal, including non-inline object sharing.
            foreach(var (node,snapshot) in undo)
                foreach(var field in typeof(hkbManualSelectorGenerator).GetFields(BindingFlags.Instance|BindingFlags.Public))
                    field.SetValue(node,field.GetValue(snapshot));
            strings.m_variableNames.RemoveRange(originalVariables,p.Mirrors.Count);
            data.m_variableInfos.RemoveRange(originalVariables,p.Mirrors.Count);
            data.m_variableBounds.RemoveRange(originalVariables,p.Mirrors.Count);
            initials.m_wordVariableValues.RemoveRange(originalVariables,p.Mirrors.Count);
            int reversed=Compare(objects,serializer.ReadAllObjects(input).ToList());
            Need(Hash(input)==p.ExpectedInputSha256 && Hash(registryPath)==p.ExpectedRegistrySha256, "input changed during build");
            File.Move(temp,output);
            var report=new { Schema="EldenNR.SelectorCompaction.Result.v1", Status="PASS", Input=input, InputSha256=p.ExpectedInputSha256,
                Output=output, OutputSha256=Hash(output), RegistrySha256=p.ExpectedRegistrySha256,
                Selectors=results, SelectorCount=results.Count, PrivateMirrors=p.Mirrors, SlotsBefore=slotsBefore, SlotsAfter=slotsAfter,
                LegalInputProofs=inputProofs, OrderedInputPairProofs=pairProofs, WholeGraphRoundtripObjects=compared,
                ReverseDeltaObjects=reversed, AllUnchangedFieldsAndSharingPreserved=true, GameplayVerified=false,
                Limits=new[]{"Compaction is not proof that every crash had this cause.","Static graph expansion is not measured runtime allocation.","HKS mirror writer integration is required; never deploy this HKX alone.","Endpoint-preserving compaction retains clamp/reject/default behavior classes for invalid indices; no new valid action is substituted for invalid input."} };
            Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
            File.WriteAllText(reportPath,JsonSerializer.Serialize(report,Json));
            Console.WriteLine($"SELECTOR_COMPACTION_PASS selectors={results.Count} slots={slotsBefore}->{slotsAfter} mirrors={p.Mirrors.Count} inputs={inputProofs} pairs={pairProofs}");return 0;
        } finally { if(File.Exists(temp))File.Delete(temp); }
    }
}
