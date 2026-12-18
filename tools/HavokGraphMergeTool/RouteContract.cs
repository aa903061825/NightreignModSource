using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Collections;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;
using static CmsgOffsetWrapper;

// Named, bounded route preimages, independent of unrelated graph objects.
internal static class RouteContract
{
    static readonly JsonSerializerOptions Json = new(){WriteIndented=true,IncludeFields=true,PropertyNameCaseInsensitive=true};
    record Selection(List<string> Nodes,List<string> Variables,List<State> States,List<string> IncomingNodes,List<string>? CmsgDetails=null,List<string>? NodeGroups=null,List<string>? IncomingNodeGroups=null);
    record State(string Machine,string Name);
    static object? Value(object? value, Dictionary<object,int> seen, hkbBehaviorGraph graph)
    {
        if(value is null || value is string || value is bool || value is char) return value;
        var type=value.GetType();
        if(value is float f)return new{FloatBits=BitConverter.SingleToInt32Bits(f)};
        if(value is double d)return new{DoubleBits=BitConverter.DoubleToInt64Bits(d)};
        if(type.IsEnum)return Convert.ToInt64(value);
        if(type.IsPrimitive)return value;
        if(seen.TryGetValue(value,out var id))return new{Reference=id};
        seen.Add(value,seen.Count);
        if(value is IList list)return list.Cast<object?>().Select(x=>Value(x,seen,graph)).ToArray();
        var result=new SortedDictionary<string,object?>{{"$type",type.FullName}};
        foreach(var field in type.GetFields(BindingFlags.Instance|BindingFlags.Public).OrderBy(x=>x.Name)){
            var current=field.GetValue(value);
            if(value is hkbClipGenerator clip && field.Name=="m_animationInternalId")
                current=clip.m_animationInternalId<0 ? null : graph.m_data!.m_stringData!.m_animationNames[clip.m_animationInternalId];
            if(value is hkbVariableBindingSet.Binding binding && field.Name=="m_variableIndex" && binding.m_bindingType==hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE)
                current=graph.m_data!.m_stringData!.m_variableNames[binding.m_variableIndex];
            result[field.Name]=Value(current,seen,graph);
        }
        return result;
    }
    internal static string Digest(object? value,hkbBehaviorGraph graph)=>Convert.ToHexString(SHA256.HashData(JsonSerializer.SerializeToUtf8Bytes(Value(value,new(ReferenceEqualityComparer.Instance),graph),Json))).ToLowerInvariant();
    static string[] IncomingEdges(hkbNode node,IEnumerable<IHavokObject> objects)
    {
        var edges=new List<string>();
        foreach(var obj in objects)foreach(var field in obj.GetType().GetFields(BindingFlags.Instance|BindingFlags.Public)){
            var value=field.GetValue(obj);var parentName=obj.GetType().GetField("m_name")?.GetValue(obj) as string;
            string key=obj.GetType().FullName+":"+parentName+":"+field.Name;
            if(ReferenceEquals(value,node))edges.Add(key);
            else if(value is IList list)for(int i=0;i<list.Count;i++)if(ReferenceEquals(list[i],node))edges.Add(key+"["+i+"]");
        }
        return edges.Order().ToArray();
    }
    public static int Inspect(string registry,string input,string selection,string output)
    {
        var p=JsonSerializer.Deserialize<Selection>(File.ReadAllText(selection),Json)!;
        var objects=new HavokBinarySerializer(HavokTypeRegistry.Load(registry)).ReadAllObjects(input).ToList();
        var graph=objects.OfType<hkbBehaviorGraph>().Single();var data=graph.m_data!;var strings=data.m_stringData!;
        var result=new SortedDictionary<string,object?>();
        foreach(var name in p.Nodes){var nodes=objects.OfType<hkbNode>().Where(x=>x.m_name==name).ToList();if(nodes.Count>1)throw new InvalidDataException("Ambiguous node: "+name);result["NODE:"+name]=nodes.Count==0?null:Digest(nodes[0],graph);}
        foreach(var name in p.NodeGroups??[]){
            if(p.Nodes.Contains(name))throw new InvalidDataException("Overlapping node selectors: "+name);
            result["NODE_GROUP:"+name]=objects.OfType<hkbNode>().Where(x=>x.m_name==name).Select(x=>Digest(x,graph)).Order(StringComparer.Ordinal).ToArray();
        }
        foreach(var name in p.CmsgDetails??[]){
            var node=objects.OfType<CustomManualSelectorGenerator>().Single(x=>x.m_name==name);
            var core=Copy(node);core.m_generators=[];
            result["CMSG_DETAIL:"+name]=new{Core=Digest(core,graph),Children=node.m_generators.Select(x=>new{Name=x.m_name,Type=x.GetType().FullName,Sha256=Digest(x,graph),AnimationName=x is hkbClipGenerator clip?clip.m_animationName:null,AnimationTableValue=x is hkbClipGenerator c&&c.m_animationInternalId>=0&&c.m_animationInternalId<strings.m_animationNames.Count?strings.m_animationNames[c.m_animationInternalId]:null}).ToArray()};
        }
        foreach(var name in p.Variables){int i=strings.m_variableNames.IndexOf(name);result["VARIABLE:"+name]=i<0?null:new{Info=Digest(data.m_variableInfos[i],graph),Bounds=Digest(data.m_variableBounds[i],graph),Initial=Digest(data.m_variableInitialValues!.m_wordVariableValues[i],graph)};}
        foreach(var row in p.States){var machine=objects.OfType<hkbStateMachine>().Single(x=>x.m_name==row.Machine);var state=machine.m_states.SingleOrDefault(s=>s?.m_name==row.Name);result["STATE:"+row.Machine+":"+row.Name]=state==null?null:Digest(state,graph);
            result["WILDCARD:"+row.Machine+":"+row.Name]=state==null?null:machine.m_wildcardTransitions?.m_transitions.Where(t=>t.m_toStateId==state.m_stateId).Select(t=>new{Event=strings.m_eventNames[t.m_eventId],Fingerprint=Digest(t,graph)}).ToArray();}
        foreach(var name in p.IncomingNodes){
            var nodes=objects.OfType<hkbNode>().Where(x=>x.m_name==name).ToList();
            if(nodes.Count>1)throw new InvalidDataException("Ambiguous incoming node: "+name);
            result["INCOMING:"+name]=nodes.Count==0?Array.Empty<string>():IncomingEdges(nodes[0],objects);
        }
        foreach(var name in p.IncomingNodeGroups??[]){
            if(p.IncomingNodes.Contains(name))throw new InvalidDataException("Overlapping incoming selectors: "+name);
            // Preserve every occurrence and its own edges. Never collapse nodes
            // by display name or select an arbitrary first match.
            result["INCOMING_GROUP:"+name]=objects.OfType<hkbNode>().Where(x=>x.m_name==name)
                .Select(node=>new{NodeSha256=Digest(node,graph),Edges=IncomingEdges(node,objects)})
                .OrderBy(row=>JsonSerializer.Serialize(row,Json),StringComparer.Ordinal).ToArray();
        }
        File.WriteAllText(output,JsonSerializer.Serialize(result,Json));return 0;
    }
    public static int AppendClips(string registry,string input,string policy,string output,string report)
    {
        var rows=JsonSerializer.Deserialize<List<Dictionary<string,string>>>(File.ReadAllText(policy),Json)!;
        var ser=new HavokBinarySerializer(HavokTypeRegistry.Load(registry));var objects=ser.ReadAllObjects(input).ToList();
        foreach(var row in rows){var target=objects.OfType<CustomManualSelectorGenerator>().Single(x=>x.m_name==row["target"]);var source=objects.OfType<CustomManualSelectorGenerator>().Single(x=>x.m_name==row["source"]);
            if(source.m_generators.Count!=1 || source.m_generators[0] is not hkbClipGenerator clip)throw new InvalidDataException("Exact source clip required");
            if(target.m_generators.OfType<hkbClipGenerator>().Any(x=>x.m_name==row["name"]))throw new InvalidDataException("Native clip collision");
            var added=Copy(clip);added.m_name=row["name"];target.m_generators.Add(added);
        }
        if(File.Exists(output))throw new InvalidDataException("Output exists");
        ser.Write((IHavokObject)Root(objects),output+".pending");var actual=new HavokBinarySerializer(HavokTypeRegistry.Load(registry)).ReadAllObjects(output+".pending").ToList();
        Compare(Root(objects),Root(actual),"root",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));File.Move(output+".pending",output);
        File.WriteAllText(report,JsonSerializer.Serialize(new{status="TYPED_NATIVE_CLIP_APPEND_READBACK_PASS",count=rows.Count},Json));return 0;
    }
}
