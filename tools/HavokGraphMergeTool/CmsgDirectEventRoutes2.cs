using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Collections;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;
using static CmsgOffsetWrapper;

// the fixed clip is built inline from a named clip inside the source CMSG,
// so no pre-existing exact-route node or selector wrapper is required.
internal static class CmsgDirectEventRoutes2
{
    record Policy(string Schema,string ExpectedRegistrySha256,string ExpectedInputSha256,List<Route> Routes);
    record Route(string Machine,int TemplateStateId,string TemplateStateName,string TemplateEvent,string SourceCmsg,string? TemplateClipNode,string TemplateClip,int NewStateId,string NewStateName,string NewEvent,string LogicalAnimation,string PhysicalAnimation,string PhysicalPath,string PhysicalSha256,List<string> CollapsibleManualNames,int ExpectedSourceOffsetType=17,int? ExpectedSourceAnimId=null);
    static void Need(bool ok,string message){if(!ok)throw new InvalidDataException(message);}
    static string Hash(string path)=>Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant();
    static readonly JsonSerializerOptions Json=new(){WriteIndented=true,IncludeFields=true,PropertyNameCaseInsensitive=true};

    public static int DumpChains(string registryPath,string inputPath,string selectionPath,string reportPath){
        var names=JsonSerializer.Deserialize<List<string>>(File.ReadAllText(selectionPath))!.ToHashSet();
        var objects=new HavokBinarySerializer(HavokTypeRegistry.Load(registryPath)).ReadAllObjects(inputPath).ToList();
        var rows=new List<object>();
        var stateMachines=objects.OfType<hkbStateMachine>().ToList();
        foreach(var machine in stateMachines)foreach(var state in machine.m_states.Where(s=>s!=null&&names.Contains(s.m_name!))){
            var chain=new List<object>();
            void WalkNode(hkbGenerator? gen,string path){
                if(gen==null)return;
                var entry=new Dictionary<string,object?>{{"Name",gen.m_name},{"Type",gen.GetType().Name},{"Path",path}};
                if(gen is hkbScriptGenerator scriptFields){entry["Scripts"]=new{scriptFields.m_onActivateScript,scriptFields.m_onPreUpdateScript,scriptFields.m_onGenerateScript,scriptFields.m_onHandleEventScript,scriptFields.m_onDeactivateScript};}
                if(gen is CustomManualSelectorGenerator cmsg){entry["AnimId"]=cmsg.m_animId;entry["OffsetType"]=(int)cmsg.m_offsetType;entry["UserData"]=cmsg.m_userData;entry["EnableScript"]=cmsg.m_enableScript;entry["EnableTae"]=cmsg.m_enableTae;entry["AnimeEndEventType"]=(int)cmsg.m_animeEndEventType;entry["CheckAnimEndSlotNo"]=cmsg.m_checkAnimEndSlotNo;entry["Clips"]=cmsg.m_generators.Select(g=>(g as hkbClipGenerator)?.m_name).ToArray();}
                if(gen is hkbClipGenerator clip){entry["Playback"]=new{clip.m_animationName,clip.m_animationInternalId,clip.m_userData,clip.m_mode,ModeName=clip.m_mode.ToString(),clip.m_flags,clip.m_startTime,clip.m_playbackSpeed,clip.m_enforcedDuration,clip.m_cropStartAmountLocalTime,clip.m_cropEndAmountLocalTime,HasTriggers=clip.m_triggers!=null};}
                chain.Add(entry);
                if(gen is hkbScriptGenerator script)WalkNode(script.m_child,path+".child");
                else if(gen is CustomManualSelectorGenerator selected)for(int i=0;i<selected.m_generators.Count;i++)WalkNode(selected.m_generators[i],path+".generators["+i+"]");
                else if(gen is hkbManualSelectorGenerator manual)for(int i=0;i<manual.m_generators.Count;i++)WalkNode(manual.m_generators[i],path+".generators["+i+"]");
            }
            WalkNode(state!.m_generator,"generator");
            rows.Add(new{Machine=machine.m_name,MachineUserData=machine.m_userData,MachineObjectIndex=stateMachines.IndexOf(machine),StateArrayIndex=machine.m_states.IndexOf(state),state.m_stateId,StateName=state.m_name,Chain=chain});
        }
        var bindingRows=new List<object>();
        IEnumerable<CustomManualSelectorGenerator> Selectors(hkbGenerator? gen){
            if(gen is CustomManualSelectorGenerator selected){yield return selected;yield break;}
            if(gen is hkbScriptGenerator script)foreach(var c in Selectors(script.m_child))yield return c;
            else if(gen is hkbManualSelectorGenerator manual)foreach(var child in manual.m_generators)foreach(var c in Selectors(child))yield return c;
        }
        foreach(var machine in stateMachines.Where(m=>m.m_states.Any(s=>s!=null&&names.Contains(s.m_name!)))){
            for(int si=0;si<machine.m_states.Count;si++){
                var state=machine.m_states[si];if(state==null)continue;
                foreach(var cmsg in Selectors(state.m_generator))bindingRows.Add(new{Machine=machine.m_name,StateName=state.m_name,state.m_stateId,StateArrayIndex=si,Cmsg=cmsg.m_name,UserData=cmsg.m_userData,Low16=(ushort)(cmsg.m_userData&65535),HighBits=cmsg.m_userData&~65535UL,MatchesStateArrayIndex=(cmsg.m_userData&65535UL)==(ulong)si});
            }
        }
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{InputSha256=Hash(inputPath),Rows=rows,SelectedMachineUserDataCensus=bindingRows},Json));
        Console.WriteLine($"chains dumped: {rows.Count}");return 0;
    }

    static hkbGenerator DirectRoot(hkbGenerator root,CustomManualSelectorGenerator source,CustomManualSelectorGenerator fixedNode,Route route){
        if(ReferenceEquals(root,source))return fixedNode;
        if(root is hkbScriptGenerator script){
            Need(script.m_child!=null,"script child missing");
            var clone=Copy(script);clone.m_name=route.NewStateName+" Script";
            clone.m_child=DirectRoot(script.m_child!,source,fixedNode,route);return clone;
        }
        if(root is hkbManualSelectorGenerator manual){
            Need(route.CollapsibleManualNames.Contains(manual.m_name!),"undeclared manual collapse: "+manual.m_name);
            var children=manual.m_generators.Where(x=>x!=null&&CmsgEventRoutesContains(x,source)).Distinct<hkbGenerator?>(ReferenceEqualityComparer.Instance).ToArray();
            Need(children.Length==1,"ambiguous selected generator path");
            return DirectRoot(children[0]!,source,fixedNode,route);
        }
        throw new InvalidDataException("Unsupported generator shell: "+root.GetType().Name);
    }
    static bool CmsgEventRoutesContains(hkbGenerator gen,CustomManualSelectorGenerator target){
        if(ReferenceEquals(gen,target))return true;
        if(gen is hkbScriptGenerator s)return s.m_child!=null&&CmsgEventRoutesContains(s.m_child,target);
        if(gen is hkbManualSelectorGenerator m)return m.m_generators.Any(g=>g!=null&&CmsgEventRoutesContains(g,target));
        return false;
    }

    public static int Run(string registryPath,string inputPath,string policyPath,string outputPath,string reportPath){
        var p=JsonSerializer.Deserialize<Policy>(File.ReadAllText(policyPath),Json)!;
        Need(p.Schema=="EldenNR.CmsgDirectEventRoutes.v2","schema");
        Need(Hash(registryPath)==p.ExpectedRegistrySha256&&Hash(inputPath)==p.ExpectedInputSha256,"input identity changed");
        Need(!File.Exists(outputPath)&&!File.Exists(outputPath+".pending"),"output exists");
        Need(p.Routes.Count>0&&p.Routes.Select(r=>r.NewEvent).Distinct().Count()==p.Routes.Count,"route dimensions");
        Need(p.Routes.Select(r=>(r.Machine,r.NewStateId)).Distinct().Count()==p.Routes.Count,"state id collision");
        var registry=HavokTypeRegistry.Load(registryPath);var ser=new HavokBinarySerializer(registry);
        var objects=ser.ReadAllObjects(inputPath).ToList();var graph=objects.OfType<hkbBehaviorGraph>().Single();var data=graph.m_data!;var strings=data.m_stringData!;
        var machines=objects.OfType<hkbStateMachine>().ToLookup(x=>x.m_name);var cmsgs=objects.OfType<CustomManualSelectorGenerator>().ToLookup(x=>x.m_name);
        var evidence=new List<object>();var addedAnimations=new List<string>();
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
            Need(route.ExpectedSourceOffsetType is 11 or 13 or 16 or 17 or 18,"unsupported declared source offset");
            Need((int)original.m_offsetType==route.ExpectedSourceOffsetType,"source route contract");
            int logical=int.Parse(route.LogicalAnimation.AsSpan(1,3))*1000000+int.Parse(route.LogicalAnimation.AsSpan(5));
            int targetLocalAnimId=logical%1000000;
            if(route.ExpectedSourceAnimId.HasValue){
                Need(route.ExpectedSourceAnimId.Value>=0,"invalid declared source animation id");
                Need(original.m_animId==route.ExpectedSourceAnimId.Value,"source animation id contract");
            }else{
                Need(targetLocalAnimId==original.m_animId,"logical stage mismatch");
            }
            Need(Hash(route.PhysicalPath)==route.PhysicalSha256,"physical carrier identity");
            var clipHost=cmsgs[route.TemplateClipNode??route.SourceCmsg].Single();
            var templateClip=clipHost.m_generators.OfType<hkbClipGenerator>().Single(c=>c.m_name==route.TemplateClip);
            Need(templateClip.m_variableBindingSet==null&&templateClip.m_triggers==null,"bound/triggered clip requires another contract");
            var clip=Copy(templateClip);clip.m_name=route.LogicalAnimation+"_hkx_ExactRoute";clip.m_animationName=route.PhysicalAnimation;
            string table=@"..\..\..\..\..\Model\chr\c0000\hkx\"+route.PhysicalAnimation.Split('_')[0]+@"\"+route.PhysicalAnimation+".hkx";
            int ai=strings.m_animationNames.IndexOf(table);if(ai<0){ai=strings.m_animationNames.Count;strings.m_animationNames.Add(table);addedAnimations.Add(table);}
            clip.m_animationInternalId=checked((short)ai);
            var fixedNode=Copy(original);fixedNode.m_name=route.NewStateName+"_DirectCMSG";
            Need(!objects.OfType<hkbNode>().Any(x=>x.m_name==fixedNode.m_name),"direct node name collision");
            fixedNode.m_animId=logical;fixedNode.m_offsetType=(CustomManualSelectorGenerator.OffsetType)0;fixedNode.m_generators=[clip];
            var state=Copy(sourceState);state.m_name=route.NewStateName;state.m_stateId=route.NewStateId;
            state.m_generator=DirectRoot(sourceState.m_generator!,original,fixedNode,route);
            int eventIndex=strings.m_eventNames.Count;strings.m_eventNames.Add(route.NewEvent);data.m_eventInfos.Add(Copy(data.m_eventInfos[oldEvent]));
            var transition=Copy(sourceTransition);transition.m_triggerInterval=Copy(sourceTransition.m_triggerInterval);transition.m_initiateInterval=Copy(sourceTransition.m_initiateInterval);
            transition.m_eventId=eventIndex;transition.m_toStateId=route.NewStateId;
            machine.m_states.Add(state);machine.m_wildcardTransitions.m_transitions.Add(transition);
            evidence.Add(new{route.Machine,route.NewEvent,EventIndex=eventIndex,route.NewStateId,route.NewStateName,route.TemplateStateName,route.LogicalAnimation,route.PhysicalAnimation,route.PhysicalSha256,SourceOffset=route.ExpectedSourceOffsetType,SourceAnimId=original.m_animId,TargetLocalAnimId=targetLocalAnimId,FixedCmsg=fixedNode.m_name,Offset=0,AnimId=logical,OriginalScript=fixedNode.m_enableScript,OriginalTae=fixedNode.m_enableTae,Clip=clip.m_name});
        }
        ser.Write((IHavokObject)Root(objects),outputPath+".pending");
        var actual=new HavokBinarySerializer(registry).ReadAllObjects(outputPath+".pending").ToList();
        Compare(Root(objects),Root(actual),"root",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
        Need(Hash(inputPath)==p.ExpectedInputSha256,"input changed");File.Move(outputPath+".pending",outputPath);
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{Status="TYPED_DIRECT_EVENT_ROUTES_V2_READBACK_PASS",InputSha256=p.ExpectedInputSha256,OutputSha256=Hash(outputPath),Routes=evidence,AddedAnimations=addedAnimations,Gameplay="PENDING"},Json));
        Console.WriteLine($"Direct event/state/CMSG routes v2: {evidence.Count}; rooted typed readback PASS");return 0;
    }
}
