using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Collections;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;

// Opt-in selector wrapper. Existing CMSG objects and their clips remain untouched.
internal static class CmsgOffsetWrapper
{
    record Policy(string Schema,string ExpectedRegistrySha256,string ExpectedInputSha256,
        string VariableName,string VariableTemplate,string ManualTemplate,int ExpectedOffset,
        int ReplacementOffset,List<string> Nodes,List<Alias> Aliases);
    record Alias(string TargetNode,string SourceNode,string SourceAnimation,string Animation,string ClipName,string PhysicalPath);
    static string Hash(string path)=>Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant();
    internal static T Copy<T>(T source) where T:class,new() {
        var value=new T(); foreach(var f in typeof(T).GetFields(BindingFlags.Public|BindingFlags.Instance)) f.SetValue(value,f.GetValue(source)); return value;
    }
    static void Need(bool ok,string message){if(!ok)throw new InvalidDataException(message);}
    public static int Inspect(string registryPath,string inputPath,string reportPath){
        var registry=HavokTypeRegistry.Load(registryPath);
        var objects=new HavokBinarySerializer(registry).ReadAllObjects(inputPath).ToList();
        var graph=objects.OfType<hkbBehaviorGraph>().Single();var data=graph.m_data!;
        var manuals=objects.OfType<hkbManualSelectorGenerator>().Where(n=>n.m_selectedGeneratorIndex==0&&n.m_indexSelector==null).Select(n=>new {n.m_name,n.m_endOfClipEventId,n.m_selectedGeneratorIndex,n.m_userData,Children=n.m_generators.Count}).ToArray();
        var variableDetails=data.m_stringData!.m_variableNames.Select((name,index)=>new{Name=name,Index=index,Info=data.m_variableInfos[index],Bounds=data.m_variableBounds[index],Initial=data.m_variableInitialValues!.m_wordVariableValues[index]}).ToArray();
        var manualDetails=objects.OfType<hkbManualSelectorGenerator>().Where(n=>n.m_name?.Contains("Magic")==true||n.m_name=="AddFookShotSelector").Select(n=>new{n.m_name,n.m_selectedGeneratorIndex,n.m_selectedIndexCanChangeAfterActivate,n.m_endOfClipEventId,n.m_variableBindingSet,Children=n.m_generators.Select(x=>x?.m_name).ToArray()}).ToArray();
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{InputSha256=Hash(inputPath),ManualTemplates=manuals,Variables=data.m_stringData!.m_variableNames,VariableDetails=variableDetails,ManualDetails=manualDetails},new JsonSerializerOptions{WriteIndented=true,IncludeFields=true}));return 0;
    }
    internal static object Root(IReadOnlyList<IHavokObject> objects)=>(object?)objects.OfType<hkRootLevelContainer>().SingleOrDefault()??objects.OfType<hkbBehaviorGraph>().Single();
    internal static void Compare(object? a,object? b,string path,Dictionary<object,object> seen,Dictionary<object,object> reverse) {
        if(a==null||b==null){Need(a==b,path+": null mismatch");return;}
        var type=a.GetType();Need(type==b.GetType(),path+": type mismatch");
        // HKLib's hkPropertyBag is an empty marker, serialized inline without pointer identity.
        if(type==typeof(hkPropertyBag))return;
        if(type.IsPrimitive||type.IsEnum||a is string||a is decimal){
            bool same=a is float x&&b is float y?BitConverter.SingleToInt32Bits(x)==BitConverter.SingleToInt32Bits(y):a.Equals(b);
            Need(same,path+": scalar mismatch");return;
        }
        if(!type.IsValueType && a is not IList){
            if(seen.TryGetValue(a,out var old)){Need(ReferenceEquals(old,b),path+": sharing mismatch");return;}
            Need(!reverse.ContainsKey(b),path+": collapsed sharing");seen[a]=b;reverse[b]=a;
        }
        if(a is IList al&&b is IList bl){Need(al.Count==bl.Count,path+": list count");for(int i=0;i<al.Count;i++)Compare(al[i],bl[i],path+"["+i+"]",seen,reverse);return;}
        foreach(var f in type.GetFields(BindingFlags.Public|BindingFlags.Instance))Compare(f.GetValue(a),f.GetValue(b),path+"."+f.Name,seen,reverse);
    }
    public static int Run(string registryPath,string inputPath,string policyPath,string outputPath,string reportPath) {
        var p=JsonSerializer.Deserialize<Policy>(File.ReadAllText(policyPath),new JsonSerializerOptions{PropertyNameCaseInsensitive=true})!;
        Need(p.Schema=="EldenNR.CmsgOffsetWrapper.v1","schema");
        Need(Hash(registryPath)==p.ExpectedRegistrySha256&&Hash(inputPath)==p.ExpectedInputSha256,"input hash mismatch");
        Need(!File.Exists(outputPath),"output already exists");
        Need(p.ExpectedOffset==17&&p.ReplacementOffset==15,"only MagicCategory to explicit AnimIdOffset is supported");
        Need(p.Nodes.Count>0&&p.Nodes.Distinct().Count()==p.Nodes.Count,"node names");
        var registry=HavokTypeRegistry.Load(registryPath);var serializer=new HavokBinarySerializer(registry);
        var objects=serializer.ReadAllObjects(inputPath).ToList();
        var graph=objects.OfType<hkbBehaviorGraph>().Single();var data=graph.m_data!;var strings=data.m_stringData!;
        Need(!strings.m_variableNames.Contains(p.VariableName),"variable already exists");
        int templateIndex=strings.m_variableNames.IndexOf(p.VariableTemplate),vi=strings.m_variableNames.Count;
        Need(templateIndex>=0,"variable template missing");
        var initials=data.m_variableInitialValues!;
        Need(data.m_variableInfos.Count==vi&&data.m_variableBounds.Count==vi&&initials.m_wordVariableValues.Count==vi,"variable metadata counts");
        var manual=objects.OfType<hkbManualSelectorGenerator>().Single(x=>x.m_name==p.ManualTemplate);
        Need(manual.m_selectedGeneratorIndex==0,"manual default must be zero");
        var originals=p.Nodes.ToDictionary(n=>n,n=>objects.OfType<CustomManualSelectorGenerator>().Single(x=>x.m_name==n));
        Need(originals.Values.All(x=>(int)x.m_offsetType==p.ExpectedOffset),"CMSG offset preimage");
        Need(p.Nodes.All(n=>!objects.OfType<hkbNode>().Any(x=>x.m_name==n+"_ExplicitOffset"||x.m_name==n+"_OffsetSwitch")),"name collision");
        // A zero-valued existing integer variable supplies target-native metadata, not a source index.
        Need(initials.m_wordVariableValues[templateIndex].m_value==0,"template initial value must be zero");
        strings.m_variableNames.Add(p.VariableName);
        var info=Copy(data.m_variableInfos[templateIndex]);info.m_role=Copy(info.m_role);data.m_variableInfos.Add(info);
        var bounds=Copy(data.m_variableBounds[templateIndex]);bounds.m_min=Copy(bounds.m_min);bounds.m_max=Copy(bounds.m_max);data.m_variableBounds.Add(bounds);
        initials.m_wordVariableValues.Add(Copy(initials.m_wordVariableValues[templateIndex]));
        var wrappers=new Dictionary<CustomManualSelectorGenerator,hkbManualSelectorGenerator>(ReferenceEqualityComparer.Instance);
        var clones=new Dictionary<string,CustomManualSelectorGenerator>();
        foreach(var (name,original) in originals){
            var clone=Copy(original);clone.m_name=name+"_ExplicitOffset";clone.m_offsetType=(CustomManualSelectorGenerator.OffsetType)p.ReplacementOffset;
            clone.m_generators=new(original.m_generators);clones[name]=clone;
            var binding=new hkbVariableBindingSet{m_indexOfBindingToEnable=-1,m_bindings=[new hkbVariableBindingSet.Binding{m_memberPath="selectedGeneratorIndex",m_variableIndex=vi,m_bitIndex=-1,m_bindingType=hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE}]};
            var wrapper=Copy(manual);wrapper.m_name=name+"_OffsetSwitch";wrapper.m_variableBindingSet=binding;
            wrapper.m_sentOnClipEnd=Copy(manual.m_sentOnClipEnd);
            wrapper.m_generators=[original,clone];wrapper.m_selectedGeneratorIndex=0;wrapper.m_selectedIndexCanChangeAfterActivate=false;
            wrapper.m_generatorPreDeleteIndex=[];wrappers[original]=wrapper;
        }
        var addedAnimations=new List<string>();
        foreach(var alias in p.Aliases){
            Need(File.Exists(alias.PhysicalPath),"alias physical file missing");
            var src=originals[alias.SourceNode].m_generators.OfType<hkbClipGenerator>().Single(c=>c.m_animationName==alias.SourceAnimation);
            var dst=clones[alias.TargetNode];Need(!dst.m_generators.OfType<hkbClipGenerator>().Any(c=>c.m_animationName==alias.Animation),"alias already exists");
            var clip=Copy(src);clip.m_name=alias.ClipName;clip.m_animationName=alias.Animation;
            string table=@"..\..\..\..\..\Model\chr\c0000\hkx\"+alias.Animation.Split('_')[0]+@"\"+alias.Animation+".hkx";
            int index=strings.m_animationNames.IndexOf(table);if(index<0){index=strings.m_animationNames.Count;strings.m_animationNames.Add(table);addedAnimations.Add(table);}
            clip.m_animationInternalId=checked((short)index);dst.m_generators.Add(clip);
        }
        // Rewrite only incoming references from original graph objects. The default branches retain originals.
        int refs=0;var edges=new List<string>();
        foreach(var obj in objects){foreach(var f in obj.GetType().GetFields(BindingFlags.Public|BindingFlags.Instance)){
            var value=f.GetValue(obj);
            if(value is CustomManualSelectorGenerator node&&wrappers.TryGetValue(node,out var wrapper)){
                Need(f.FieldType.IsAssignableFrom(typeof(hkbManualSelectorGenerator)),"typed parent cannot accept wrapper");
                f.SetValue(obj,wrapper);refs++;edges.Add(obj.GetType().Name+":"+(obj is hkbNode hn?hn.m_name:"")+"."+f.Name);
            } else if(value is IList list){for(int i=0;i<list.Count;i++){if(list[i] is CustomManualSelectorGenerator child&&wrappers.TryGetValue(child,out var wrap)){list[i]=wrap;refs++;edges.Add(obj.GetType().Name+":"+(obj is hkbNode hn?hn.m_name:"")+"."+f.Name+"["+i+"]");}}}
        }}
        Need(refs>=p.Nodes.Count,"unreachable selected nodes");
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(outputPath))!);
        string temp=outputPath+".pending";Need(!File.Exists(temp),"temporary output exists");
        serializer.Write((IHavokObject)Root(objects),temp);
        var actual=new HavokBinarySerializer(registry).ReadAllObjects(temp).ToList();
        Compare(Root(objects),Root(actual),"root",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
        Need(Hash(inputPath)==p.ExpectedInputSha256,"input mutated");
        File.Move(temp,outputPath);
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{Status="TYPED_PLANNED_GRAPH_READBACK_PASS",InputSha256=p.ExpectedInputSha256,OutputSha256=Hash(outputPath),Variable=p.VariableName,VariableIndex=vi,WrappedNodes=p.Nodes,IncomingReferences=refs,Edges=edges,AddedAnimations=addedAnimations,AliasCount=p.Aliases.Count,OriginalSelectorsRetained=true,Gameplay="PENDING"},new JsonSerializerOptions{WriteIndented=true}));
        Console.WriteLine($"Offset wrappers={p.Nodes.Count}, incoming references={refs}; full rooted typed readback PASS");return 0;
    }
}
