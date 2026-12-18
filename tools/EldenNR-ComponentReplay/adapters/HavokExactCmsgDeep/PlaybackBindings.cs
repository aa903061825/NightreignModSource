using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Text.Json;

namespace EldenNR.HavokExactCmsgRouteTool;
internal static partial class Program
{
    // Bind only exact declared clips to one private graph-local REAL variable.
    // The caller owns its HKS activation/cleanup and runtime NameID separately.
    // Existing playback constants must be 1; existing bindings must be empty.
    private static int PlaybackBindings(string registryPath,string targetPath,
        FieldPatchPolicy policy,string outputPath,string reportPath)
    {
        RequireHash(Sha256File(registryPath),policy.ExpectedRegistrySha256,"Registry");
        RequireHash(Sha256File(targetPath),policy.ExpectedTargetSha256,"Target");
        var registry=HavokTypeRegistry.Load(registryPath);
        var graph=LoadGraph(registry,targetPath,"Target");
        string name=policy.Operations[0].After.GetString()!;
        bool existing=graph.Strings.m_variableNames.Contains(name);
        bool reuse=policy.Operations.All(op=>op.Requires.TryGetProperty("reuseExistingVariable",out var r)&&r.ValueKind==JsonValueKind.True);
        if(string.IsNullOrWhiteSpace(name)||existing&&!reuse||!existing&&reuse)
            throw new InvalidDataException("Private variable presence must match the explicit reuse guard.");
        hkbClipGenerator Clip(GraphView g,FieldOperation op)
        {
            var nodes=g.Objects.OfType<CustomManualSelectorGenerator>().Where(n=>n.m_name==op.Node).ToArray();
            int i=op.Requires.GetProperty("childIndex").GetInt32();
            if(nodes.Length!=1||i<0||i>=nodes[0].m_generators.Count)
                throw new InvalidDataException("Exact clip consumer differs: "+op.Node);
            return nodes[0].m_generators[i] as hkbClipGenerator
                ??throw new InvalidDataException("Declared child is not a clip.");
        }
        void Arrays(GraphView g)
        {
            int n=g.Strings.m_variableNames.Count;var d=g.Graph.m_data!;
            if(d.m_variableInfos.Count!=n||d.m_variableBounds.Count!=n||d.m_variableInitialValues?.m_wordVariableValues.Count!=n)
                throw new InvalidDataException("Parallel variable arrays differ.");
        }
        Arrays(graph);
        var clips=new HashSet<hkbClipGenerator>();
        foreach(var op in policy.Operations)
        {
            if(op.Type!="clip-playback-variable"||op.Field!="playbackSpeed"||op.MatchCount!=1
                ||op.Before.GetSingle()!=1f||op.After.GetString()!=name)
                throw new InvalidDataException("Unsupported playback operation.");
            var c=Clip(graph,op);
            RequireHash(ChildSemanticFingerprint(graph,c),op.Requires.GetProperty("semanticFingerprint").GetString()!,"Clip semantic");
            if(c.m_playbackSpeed!=1f||c.m_variableBindingSet is not null
                &&(c.m_variableBindingSet.m_bindings.Count!=0||c.m_variableBindingSet.m_indexOfBindingToEnable!=-1))
                throw new InvalidDataException("Pre-existing playback/binding semantics cannot be replaced.");
            if(!clips.Add(c))throw new InvalidDataException("Duplicate clip object in policy.");
        }
        // Bindings are the declared owned reference edges. All other values and
        // edges, including all clip timing, triggers, and animation data, remain.
        var preserved=ReferenceClosureFingerprint(graph.Root,(o,f)=>o is hkbClipGenerator c&&clips.Contains(c)&&f=="m_variableBindingSet");
        int index=existing?graph.Strings.m_variableNames.IndexOf(name):graph.Strings.m_variableNames.Count;
        if(existing)
        {
            var d=graph.Graph.m_data!;
            if((int)d.m_variableInfos[index].m_type!=4||(int)d.m_variableInfos[index].m_role.m_role!=0
                ||(int)d.m_variableInfos[index].m_role.m_flags!=0
                ||d.m_variableInitialValues!.m_wordVariableValues[index].m_value!=BitConverter.SingleToInt32Bits(1f)
                ||d.m_variableBounds[index].m_min.m_value!=BitConverter.SingleToInt32Bits(0f)
                ||d.m_variableBounds[index].m_max.m_value!=BitConverter.SingleToInt32Bits(2f))
                throw new InvalidDataException("Existing private REAL variable metadata differs.");
        }
        if(policy.InspectOnly)
        {
            File.WriteAllText(reportPath,JsonSerializer.Serialize(new{status="CHECKED",variable=name,index,clips=clips.Count,preserved},new JsonSerializerOptions{WriteIndented=true}));return 0;
        }
        var data=graph.Graph.m_data!;
        // Use a guarded native REAL role; bounds and default are private values.
        int variableCount=graph.Strings.m_variableNames.Count;
        if(!existing)
        {
            var donor=data.m_variableInfos.First(i=>(int)i.m_type==4&&(int)i.m_role.m_role==0&&(int)i.m_role.m_flags==0);
            graph.Strings.m_variableNames.Add(name);
            data.m_variableInfos.Add(new hkbVariableInfo{m_type=donor.m_type,m_role=new hkbRoleAttribute{m_role=donor.m_role.m_role,m_flags=donor.m_role.m_flags}});
            data.m_variableBounds.Add(new hkbVariableBounds{m_min=new hkbVariableValue{m_value=BitConverter.SingleToInt32Bits(0f)},m_max=new hkbVariableValue{m_value=BitConverter.SingleToInt32Bits(2f)}});
            data.m_variableInitialValues!.m_wordVariableValues.Add(new hkbVariableValue{m_value=BitConverter.SingleToInt32Bits(1f)});
        }
        foreach(var clip in clips)
        {
            clip.m_variableBindingSet=new hkbVariableBindingSet{m_indexOfBindingToEnable=-1,m_propertyBag=clip.m_variableBindingSet?.m_propertyBag ?? new hkPropertyBag(),
                m_bindings=[new hkbVariableBindingSet.Binding{m_memberPath="playbackSpeed",m_variableIndex=index,m_bitIndex=-1,m_bindingType=(hkbVariableBindingSet.Binding.BindingType)0}]};
        }
        string temp=outputPath+".tmp-"+Guid.NewGuid().ToString("N");
        try
        {
            using(var stream=File.Create(temp))new HavokBinarySerializer(registry).Write(graph.Root,stream);
            var back=LoadGraph(registry,temp,"Readback");Arrays(back);
            var bd=back.Graph.m_data!;
            if(back.Strings.m_variableNames.Count!=variableCount+(existing?0:1)||back.Strings.m_variableNames[index]!=name
                ||(int)bd.m_variableInfos[index].m_type!=4||bd.m_variableInitialValues!.m_wordVariableValues[index].m_value!=BitConverter.SingleToInt32Bits(1f)
                ||bd.m_variableBounds[index].m_min.m_value!=BitConverter.SingleToInt32Bits(0f)||bd.m_variableBounds[index].m_max.m_value!=BitConverter.SingleToInt32Bits(2f))
                throw new InvalidDataException("Private variable readback differs.");
            var backClips=new HashSet<hkbClipGenerator>();
            foreach(var op in policy.Operations)
            {
                var c=Clip(back,op);var b=c.m_variableBindingSet;
                if(!backClips.Add(c)||c.m_playbackSpeed!=1f||b is null||b.m_indexOfBindingToEnable!=-1||b.m_bindings.Count!=1
                    ||b.m_bindings[0].m_memberPath!="playbackSpeed"||b.m_bindings[0].m_variableIndex!=index
                    ||b.m_bindings[0].m_bitIndex!=-1||(int)b.m_bindings[0].m_bindingType!=0)
                    throw new InvalidDataException("Exact playback binding readback differs.");
            }
            // Undo only the declared appended variable, and project out only
            // owned clip binding references; compare the complete rooted graph.
            if(!existing)
            {
                back.Strings.m_variableNames.RemoveAt(index);bd.m_variableInfos.RemoveAt(index);
                bd.m_variableBounds.RemoveAt(index);bd.m_variableInitialValues!.m_wordVariableValues.RemoveAt(index);
            }
            if(ReferenceClosureFingerprint(back.Root,(o,f)=>o is hkbClipGenerator c&&backClips.Contains(c)&&f=="m_variableBindingSet")!=preserved)
                throw new InvalidDataException("Playback binding changed non-owned fields or sharing.");
            RequireHash(Sha256File(targetPath),policy.ExpectedTargetSha256,"Target after patch");
            RequireHash(Sha256File(registryPath),policy.ExpectedRegistrySha256,"Registry after patch");
            File.WriteAllText(reportPath,JsonSerializer.Serialize(new{status="APPLIED",variable=name,index,clips=clips.Count,reusedVariable=existing,
                outputSha256=Sha256File(temp),Verification=new{TypedWriteReopen=true,PrivateInitialRate=1f,
                    CompleteNonOwnedFieldAndReferenceEquality=true,PreservedGraphFingerprint=preserved,InputsUnchanged=true},gameplayVerified=false},new JsonSerializerOptions{WriteIndented=true}));
            File.Move(temp,outputPath);Console.WriteLine("HavokPlaybackBindings|clips="+clips.Count+"|variable="+name+"|typed_complete_readback=PASS");return 0;
        }
        finally{if(File.Exists(temp))File.Delete(temp);}
    }
}
