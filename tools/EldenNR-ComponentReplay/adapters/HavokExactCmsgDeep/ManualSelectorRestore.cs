using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Reflection;
using System.Text.Json;

namespace EldenNR.HavokExactCmsgRouteTool;

internal static partial class Program
{
    private sealed record ManualChild(string Name, string Type, int Alias);
    private sealed record ManualLayout(string Variable, int SelectedIndex, List<ManualChild> Children);

    private static T CloneManualValue<T>(T source) where T : class
    {
        var copy = (T)Activator.CreateInstance(source.GetType())!;
        foreach (var field in InstanceFields(source.GetType())) field.SetValue(copy, field.GetValue(source));
        return copy;
    }

    private static ManualLayout ReadManualLayout(GraphView graph, hkbManualSelectorGenerator node)
    {
        var set = node.m_variableBindingSet ?? throw new InvalidDataException("Manual selector has no binding.");
        if (set.m_bindings.Count != 1 || set.m_indexOfBindingToEnable != -1)
            throw new InvalidDataException("Manual selector has extra/enabled bindings.");
        var binding = set.m_bindings[0];
        if (binding.m_memberPath != "selectedGeneratorIndex" || binding.m_bitIndex != -1 || (int)binding.m_bindingType != 0
            || binding.m_variableIndex < 0 || binding.m_variableIndex >= graph.Strings.m_variableNames.Count)
            throw new InvalidDataException("Manual selector does not use a plain named index binding.");
        var aliases = new Dictionary<object,int>(ReferenceEqualityComparer.Instance);
        var children = new List<ManualChild>();
        foreach (var child in node.m_generators)
        {
            if (child is null || string.IsNullOrWhiteSpace(child.m_name))
                throw new InvalidDataException("Manual selector has an unnamed or null child.");
            if (!aliases.TryGetValue(child, out int alias)) { alias=aliases.Count; aliases.Add(child,alias); }
            children.Add(new ManualChild(child.m_name,child.GetType().Name,alias));
        }
        return new ManualLayout(graph.Strings.m_variableNames[binding.m_variableIndex] ?? throw new InvalidDataException("Null source variable name."),
            Convert.ToInt32(node.m_selectedGeneratorIndex),children);
    }

    private static bool SameManualLayout(ManualLayout a, ManualLayout b) =>
        a.Variable == b.Variable && a.SelectedIndex == b.SelectedIndex && a.Children.SequenceEqual(b.Children);

    private static void GuardManualSelector(hkbManualSelectorGenerator node)
    {
        if (node.m_selectedIndexCanChangeAfterActivate || node.m_indexSelector is not null
            || node.m_generatorPreDeleteIndex.Count != 0 || node.m_endOfClipEventId != -1
            || (node.m_sentOnClipEnd is not null && (node.m_sentOnClipEnd.m_id != -1 || node.m_sentOnClipEnd.m_payload is not null)))
            throw new InvalidDataException("Live/indexed/custom manual selector requires a separate adapter.");
    }

    private static int RestoreManualSelectors(string registryPath, string targetPath,
        FieldPatchPolicy policy, string outputPath, string reportPath)
    {
        RequireHash(Sha256File(registryPath),policy.ExpectedRegistrySha256,"Registry");
        RequireHash(Sha256File(targetPath),policy.ExpectedTargetSha256,"Target");
        if (policy.Operations.Any(o=>o.Type!="manual-selector-restore" || o.Field!="selectedGeneratorLayout" || o.MatchCount!=1)
            || policy.Operations.Select(o=>o.Node).Distinct(StringComparer.Ordinal).Count()!=policy.Operations.Count)
            throw new InvalidDataException("Manual restore requires unique, explicitly typed selector layouts.");
        var registry=HavokTypeRegistry.Load(registryPath);
        var graph=LoadGraph(registry,targetPath,"Target");
        var options=new JsonSerializerOptions { PropertyNameCaseInsensitive=true, UnmappedMemberHandling=System.Text.Json.Serialization.JsonUnmappedMemberHandling.Disallow };
        var plans=new List<(hkbManualSelectorGenerator Node,ManualLayout After,int[] Map,int Variable)>();
        var changes=new List<object>();int applied=0,reused=0;
        foreach (var operation in policy.Operations)
        {
            var before=operation.Before.Deserialize<ManualLayout>(options) ?? throw new InvalidDataException("Missing before layout.");
            var after=operation.After.Deserialize<ManualLayout>(options) ?? throw new InvalidDataException("Missing after layout.");
            if (!before.Variable.StartsWith("NRCompact_",StringComparison.Ordinal) || after.Variable.StartsWith("NRCompact_",StringComparison.Ordinal)
                || before.Children.Count<1 || after.Children.Count<=before.Children.Count || after.Children.Count>16384
                || after.SelectedIndex<0 || after.SelectedIndex>=after.Children.Count)
                throw new InvalidDataException("Only bounded restoration from a private compact mirror is supported.");
            if (operation.Requires.ValueKind!=JsonValueKind.Object
                || operation.Requires.EnumerateObject().Any(p=>p.Name is not ("expandFromIndices" or "sourceVariableType" or "sourceInitialValue")))
                throw new InvalidDataException("Unknown manual restore guard.");
            var map=operation.Requires.GetProperty("expandFromIndices").EnumerateArray().Select(v=>v.GetInt32()).ToArray();
            if (map.Length!=after.Children.Count || map.Any(i=>i<0 || i>=before.Children.Count)
                || map[0]!=0 || map[^1]!=before.Children.Count-1 || map.Distinct().Count()!=before.Children.Count)
                throw new InvalidDataException("Restoration must preserve every existing generator and both endpoints.");
            var remappedAliases=new Dictionary<int,int>();var expanded=new List<ManualChild>();
            foreach (int i in map)
            {
                var child=before.Children[i];
                if (!remappedAliases.TryGetValue(child.Alias,out int alias)) { alias=remappedAliases.Count;remappedAliases.Add(child.Alias,alias); }
                expanded.Add(child with { Alias=alias });
            }
            if (!expanded.SequenceEqual(after.Children)) throw new InvalidDataException("After layout does not match the exact object-identity expansion.");
            var variableIndices=graph.Strings.m_variableNames.Select((name,index)=>(name,index)).Where(v=>v.name==after.Variable).ToArray();
            if (variableIndices.Length!=1) throw new InvalidDataException("Original source variable is missing or ambiguous.");
            int vi=variableIndices[0].index;var data=graph.Graph.m_data!;
            int type=Convert.ToInt32(data.m_variableInfos[vi].m_type);
            if (type is not (1 or 2 or 3) || type!=operation.Requires.GetProperty("sourceVariableType").GetInt32()
                || data.m_variableInitialValues!.m_wordVariableValues[vi].m_value!=operation.Requires.GetProperty("sourceInitialValue").GetInt32())
                throw new InvalidDataException("Original source variable type or initial value changed.");
            var matches=graph.Objects.OfType<hkbManualSelectorGenerator>().Where(n=>n.m_name==operation.Node).ToArray();
            if (matches.Length!=1) throw new InvalidDataException("Manual selector is missing or ambiguous: "+operation.Node);
            var node=matches[0];GuardManualSelector(node);var current=ReadManualLayout(graph,node);
            if (SameManualLayout(current,after)) { reused++;changes.Add(new { operation.Node,status="REUSED" });continue; }
            if (!SameManualLayout(current,before)) throw new InvalidDataException("Manual selector preimage changed: "+operation.Node);
            plans.Add((node,after,map,vi));applied++;changes.Add(new { operation.Node,status="APPLIED",before,after });
        }
        bool write=applied>0 && !policy.InspectOnly;
        string temp=outputPath+".tmp-"+Guid.NewGuid().ToString("N");string? outputSha=null;
        string completeBefore=ReferenceClosureFingerprint(graph.Root,(_,_)=>false);
        bool inverse=false,roundtrip=false;
        try
        {
            if (write)
            {
                var undo=new List<(hkbManualSelectorGenerator Node,hkbManualSelectorGenerator Snapshot)>();
                foreach (var plan in plans)
                {
                    var node=plan.Node;undo.Add((node,CloneManualValue(node)));
                    node.m_generators=plan.Map.Select(i=>node.m_generators[i]).ToList();
                    var field=typeof(hkbManualSelectorGenerator).GetField("m_selectedGeneratorIndex")!;
                    field.SetValue(node,Convert.ChangeType(plan.After.SelectedIndex,field.FieldType));
                    var binding=CloneManualValue(node.m_variableBindingSet!);
                    var entry=CloneManualValue(binding.m_bindings[0]);entry.m_variableIndex=plan.Variable;
                    binding.m_bindings=new(){entry};node.m_variableBindingSet=binding;
                }
                string completeAfter=ReferenceClosureFingerprint(graph.Root,(_,_)=>false);
                Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
                using(var stream=File.Create(temp))new HavokBinarySerializer(registry).Write(graph.Root,stream);
                var reopened=LoadGraph(registry,temp,"Readback");
                if (ReferenceClosureFingerprint(reopened.Root,(_,_)=>false)!=completeAfter)
                    throw new InvalidDataException("Full typed graph fields or alias sharing changed on serialization.");
                foreach(var plan in plans)
                {
                    var node=reopened.Objects.OfType<hkbManualSelectorGenerator>().Single(n=>n.m_name==plan.Node.m_name);
                    if(!SameManualLayout(ReadManualLayout(reopened,node),plan.After))throw new InvalidDataException("Restored layout readback differs.");
                }
                roundtrip=true;
                foreach(var saved in undo)
                    foreach(var field in InstanceFields(saved.Node.GetType()))field.SetValue(saved.Node,field.GetValue(saved.Snapshot));
                if(ReferenceClosureFingerprint(graph.Root,(_,_)=>false)!=completeBefore)
                    throw new InvalidDataException("Restoration inverse changed non-owned fields or sharing.");
                inverse=true;outputSha=Sha256File(temp);
            }
            RequireHash(Sha256File(targetPath),policy.ExpectedTargetSha256,"Target after restore");
            RequireHash(Sha256File(registryPath),policy.ExpectedRegistrySha256,"Registry after restore");
            var report=new { Schema="EldenNR.HavokCmsgFields.Report.v1",status=write?"APPLIED":"REUSED",applied,reused,writes=write?1:0,
                outputGraph=write?outputPath:null,outputSha256=outputSha,
                Registry=new { Path=registryPath,Sha256=policy.ExpectedRegistrySha256 },Input=new { Path=targetPath,Sha256=policy.ExpectedTargetSha256 },
                Changes=changes,Verification=new { TypedBeforeAfterAndRequiresChecked=true,InputsUnchanged=true,
                    ReadbackParsed=roundtrip,AllNonOwnedFieldsAndReferencesPreserved=inverse,WholeGraphAndSharingReadback=roundtrip,
                    OriginalVariableTablesUnchanged=true,UnusedMirrorDefinitionsRetained=true,NoGeneratorSubtreeCopied=true },
                StaticStatus="STATIC_PASS",GameplayVerified=false };
            if(write)File.Move(temp,outputPath);
            Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
            File.WriteAllText(reportPath,JsonSerializer.Serialize(report,new JsonSerializerOptions { WriteIndented=true }));
            Console.WriteLine($"MANUAL_SELECTOR_RESTORE_PASS applied={applied} reused={reused} roundtrip={roundtrip} inverse={inverse}");
            return 0;
        }
        finally { if(File.Exists(temp))File.Delete(temp); }
    }
}
