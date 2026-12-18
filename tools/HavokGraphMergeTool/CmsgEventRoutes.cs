using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Collections;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;
using static CmsgOffsetWrapper;

internal static class CmsgEventRoutes
{
    record Policy(string Schema,string ExpectedRegistrySha256,string ExpectedInputSha256,List<Route> Routes);
    record Route(string Machine,int TemplateStateId,string TemplateStateName,string TemplateEvent,string SourceCmsg,string TemplateClipCmsg,int NewStateId,string NewStateName,string NewEvent,string LogicalAnimation,string PhysicalAnimation,string PhysicalPath,string PhysicalSha256,List<string> CollapsibleManualNames);
    static void Need(bool ok,string message){if(!ok)throw new InvalidDataException(message);}
    static string Hash(string path)=>Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant();
    static readonly JsonSerializerOptions Json=new(){WriteIndented=true,IncludeFields=true,PropertyNameCaseInsensitive=true};
    static IEnumerable<(CustomManualSelectorGenerator Node,string Path)> Walk(object? obj,string path,HashSet<object> seen){
        if(obj is null||obj is string||obj.GetType().IsValueType||!seen.Add(obj))yield break;
        if(obj is CustomManualSelectorGenerator c){yield return(c,path);yield break;}
        if(obj is hkbStateMachine||obj is hkbStateMachine.StateInfo)yield break;
        if(obj is IList list){for(int i=0;i<list.Count;i++)foreach(var item in Walk(list[i],path+"["+i+"]",seen))yield return item;yield break;}
        foreach(var f in obj.GetType().GetFields(BindingFlags.Public|BindingFlags.Instance))foreach(var item in Walk(f.GetValue(obj),path+"."+f.Name,seen))yield return item;
    }
    public static int Inspect(string registryPath,string inputPath,string selectionPath,string reportPath){
        var names=JsonSerializer.Deserialize<List<string>>(File.ReadAllText(selectionPath))!.ToHashSet();
        var objects=new HavokBinarySerializer(HavokTypeRegistry.Load(registryPath)).ReadAllObjects(inputPath).ToList();
        var graph=objects.OfType<hkbBehaviorGraph>().Single();var strings=graph.m_data!.m_stringData!;
        var rows=new List<object>();
        foreach(var machine in objects.OfType<hkbStateMachine>())foreach(var state in machine.m_states.Where(s=>s!=null)){
            var found=Walk(state!.m_generator,"generator",new(ReferenceEqualityComparer.Instance)).Where(x=>names.Contains(x.Node.m_name!)).ToList();
            if(found.Count==0)continue;
            rows.Add(new{Machine=machine.m_name,StateId=state.m_stateId,StateName=state.m_name,Generator=state.m_generator?.m_name,GeneratorType=state.m_generator?.GetType().Name,
                State=state.GetType().GetFields(BindingFlags.Public|BindingFlags.Instance).Where(f=>f.FieldType.IsPrimitive||f.FieldType.IsEnum||f.FieldType==typeof(string)).ToDictionary(f=>f.Name,f=>f.GetValue(state)),
                Cmsg=found.Select(x=>new{Name=x.Node.m_name,x.Path,x.Node.m_animId,Offset=(int)x.Node.m_offsetType}).ToArray(),
                Wildcards=machine.m_wildcardTransitions?.m_transitions.Where(t=>t.m_toStateId==state.m_stateId).Select(t=>new{Event=strings.m_eventNames[t.m_eventId],t.m_eventId,t.m_toStateId,t.m_priority,t.m_flags,Effect=t.m_transition?.GetType().Name,Condition=t.m_condition?.GetType().Name}).ToArray(),
                StateTransitionCount=state.m_transitions?.m_transitions.Count??0,
                StateIds=machine.m_states.Where(s=>s!=null).Select(s=>s!.m_stateId).ToArray()});
        }
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{InputSha256=Hash(inputPath),RegistrySha256=Hash(registryPath),EventNames=strings.m_eventNames,Rows=rows},Json));
        Console.WriteLine($"Event CMSG owners: {rows.Count}");return 0;
    }
    // Clone script shells on the declared path; manual selectors on that path are
    // deliberately collapsed because the incoming event already selects the route.
    static hkbGenerator DirectRoot(hkbGenerator root,CustomManualSelectorGenerator source,CustomManualSelectorGenerator fixedNode,Route route){
        if(ReferenceEquals(root,source))return fixedNode;
        if(root is hkbScriptGenerator script){
            Need(script.m_child!=null,"script child missing");
            var clone=Copy(script);clone.m_name=route.NewStateName+" Script";
            clone.m_child=DirectRoot(script.m_child!,source,fixedNode,route);return clone;
        }
        if(root is hkbManualSelectorGenerator manual){
            Need(route.CollapsibleManualNames.Contains(manual.m_name!),"undeclared manual collapse: "+manual.m_name);
            var children=manual.m_generators.Where(x=>x!=null&&Walk(x,"",new(ReferenceEqualityComparer.Instance)).Any(y=>ReferenceEquals(y.Node,source))).Distinct<hkbGenerator?>(ReferenceEqualityComparer.Instance).ToArray();
            Need(children.Length==1,"ambiguous selected generator path");
            return DirectRoot(children[0]!,source,fixedNode,route);
        }
        throw new InvalidDataException("Unsupported generator shell: "+root.GetType().Name);
    }
    public static int Run(string registryPath,string inputPath,string policyPath,string outputPath,string reportPath){
        var p=JsonSerializer.Deserialize<Policy>(File.ReadAllText(policyPath),Json)!;
        Need(p.Schema=="EldenNR.CmsgDirectEventRoutes.v1","schema");
        Need(Hash(registryPath)==p.ExpectedRegistrySha256&&Hash(inputPath)==p.ExpectedInputSha256,"input identity changed");
        Need(!File.Exists(outputPath)&&!File.Exists(outputPath+".pending"),"output exists");
        Need(p.Routes.Count>0&&p.Routes.Select(r=>r.NewEvent).Distinct().Count()==p.Routes.Count,"route dimensions");
        var registry=HavokTypeRegistry.Load(registryPath);var ser=new HavokBinarySerializer(registry);
        var objects=ser.ReadAllObjects(inputPath).ToList();var graph=objects.OfType<hkbBehaviorGraph>().Single();var data=graph.m_data!;var strings=data.m_stringData!;
        var machines=objects.OfType<hkbStateMachine>().ToLookup(x=>x.m_name);var cmsgs=objects.OfType<CustomManualSelectorGenerator>().ToLookup(x=>x.m_name);
        var evidence=new List<object>();
        foreach(var route in p.Routes){
            var machine=machines[route.Machine].Single();
            var sourceState=machine.m_states.Single(s=>s?.m_stateId==route.TemplateStateId&&s.m_name==route.TemplateStateName)!;
            Need(sourceState.m_transitions==null||sourceState.m_transitions.m_transitions.Count==0,"source has outgoing state-specific transitions");
            Need(!machine.m_states.Any(s=>s?.m_stateId==route.NewStateId||s?.m_name==route.NewStateName),"new state collides");
            Need(!strings.m_eventNames.Contains(route.NewEvent),"new event collides");
            int oldEvent=strings.m_eventNames.IndexOf(route.TemplateEvent);Need(oldEvent>=0,"template event missing");
            var sourceTransition=machine.m_wildcardTransitions!.m_transitions.Single(t=>t.m_eventId==oldEvent&&t.m_toStateId==route.TemplateStateId);
            Need(((int)sourceTransition.m_flags&1024)!=0&&sourceTransition.m_condition==null,"requires unconditional global wildcard template");
            var original=cmsgs[route.SourceCmsg].Single();
            var exact=cmsgs[route.TemplateClipCmsg].Single();
            Need((int)original.m_offsetType==17&&(int)exact.m_offsetType==0,"source route contract");
            int logical=int.Parse(route.LogicalAnimation.AsSpan(1,3))*1000000+int.Parse(route.LogicalAnimation.AsSpan(5));
            Need(logical%1000000==original.m_animId&&logical==exact.m_animId,"logical stage mismatch");
            Need(Hash(route.PhysicalPath)==route.PhysicalSha256,"physical carrier identity");
            var templateClip=exact.m_generators.OfType<hkbClipGenerator>().Single();
            Need(exact.m_generators.Count==1&&templateClip.m_animationName==route.PhysicalAnimation&&templateClip.m_name!.StartsWith(route.LogicalAnimation+"_"),"exact clip mismatch");
            Need(templateClip.m_variableBindingSet==null&&templateClip.m_triggers==null,"bound/triggered clip requires another contract");
            var clip=Copy(templateClip);clip.m_name=route.LogicalAnimation+"_hkx_DirectEvent_"+route.NewStateName;
            var fixedNode=Copy(original);fixedNode.m_name=route.NewStateName+"_DirectCMSG";
            fixedNode.m_animId=logical;fixedNode.m_offsetType=(CustomManualSelectorGenerator.OffsetType)0;fixedNode.m_generators=[clip];
            var state=Copy(sourceState);state.m_name=route.NewStateName;state.m_stateId=route.NewStateId;
            state.m_generator=DirectRoot(sourceState.m_generator!,original,fixedNode,route);
            int eventIndex=strings.m_eventNames.Count;strings.m_eventNames.Add(route.NewEvent);data.m_eventInfos.Add(Copy(data.m_eventInfos[oldEvent]));
            var transition=Copy(sourceTransition);transition.m_triggerInterval=Copy(sourceTransition.m_triggerInterval);transition.m_initiateInterval=Copy(sourceTransition.m_initiateInterval);
            transition.m_eventId=eventIndex;transition.m_toStateId=route.NewStateId;
            machine.m_states.Add(state);machine.m_wildcardTransitions.m_transitions.Add(transition);
            evidence.Add(new{route.Machine,route.NewEvent,EventIndex=eventIndex,route.NewStateId,route.NewStateName,route.TemplateStateName,route.LogicalAnimation,route.PhysicalAnimation,route.PhysicalSha256,FixedCmsg=fixedNode.m_name,Offset=0,AnimId=logical,OriginalScript=fixedNode.m_enableScript,OriginalTae=fixedNode.m_enableTae,Clip=clip.m_name});
        }
        ser.Write((IHavokObject)Root(objects),outputPath+".pending");
        var actual=new HavokBinarySerializer(registry).ReadAllObjects(outputPath+".pending").ToList();
        Compare(Root(objects),Root(actual),"root",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
        Need(Hash(inputPath)==p.ExpectedInputSha256,"input changed");File.Move(outputPath+".pending",outputPath);
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{Status="TYPED_DIRECT_EVENT_ROUTES_READBACK_PASS",InputSha256=p.ExpectedInputSha256,OutputSha256=Hash(outputPath),Routes=evidence,Gameplay="PENDING"},Json));
        Console.WriteLine($"Direct event/state/CMSG routes: {evidence.Count}; rooted typed readback PASS");return 0;
    }
}
