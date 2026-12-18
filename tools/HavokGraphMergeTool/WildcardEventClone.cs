using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Security.Cryptography;
using System.Text.Json;
using static CmsgOffsetWrapper;

// Adds one caller-declared event to an existing unconditional wildcard target.
// All source transitions and effects remain intact, including selector bindings.
internal static class WildcardEventClone
{
    record Policy(string Schema,string ExpectedRegistrySha256,string ExpectedInputSha256,
        string Machine,string TemplateEvent,int ExpectedTargetStateId,int ExpectedFlags,
        string NewEvent,string FixedEffectName,int ExpectedDurationBits,int ExpectedEffectFlags,
        string? PrivateEffectName=null,float? PrivateDuration=null,List<EntryOverride>? PrivateEntries=null);
    record EntryOverride(string Machine,string Event,int ExpectedTargetStateId,string ExpectedStateName,
        string ExpectedEffectName,string ExpectedEffectType,int ExpectedEffectDurationBits,int ExpectedEffectFlags,
        string PrivateEffectName,float Duration);
    static readonly JsonSerializerOptions Json=new(){WriteIndented=true,IncludeFields=true,PropertyNameCaseInsensitive=true};
    static void Need(bool yes,string message){if(!yes)throw new InvalidDataException(message);}
    static string Hash(string p)=>Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(p))).ToLowerInvariant();
    public static int Run(string registryPath,string inputPath,string policyPath,string outputPath,string reportPath)
    {
        var p=JsonSerializer.Deserialize<Policy>(File.ReadAllText(policyPath),Json)!;
        Need(p.Schema=="EldenNR.WildcardEventClone.v1","unsupported schema");
        Need(Hash(registryPath)==p.ExpectedRegistrySha256&&Hash(inputPath)==p.ExpectedInputSha256,"stale input identity");
        Need(Path.GetFullPath(inputPath)!=Path.GetFullPath(outputPath)&&!File.Exists(outputPath)&&!File.Exists(outputPath+".pending"),"output exists or in-place");
        var registry=HavokTypeRegistry.Load(registryPath);var ser=new HavokBinarySerializer(registry);
        var objects=ser.ReadAllObjects(inputPath).ToList();var graph=objects.OfType<hkbBehaviorGraph>().Single();
        var data=graph.m_data!;var strings=data.m_stringData!;
        var machine=objects.OfType<hkbStateMachine>().Single(x=>x.m_name==p.Machine);
        int oldEvent=strings.m_eventNames.IndexOf(p.TemplateEvent);
        Need(oldEvent>=0&&!strings.m_eventNames.Contains(p.NewEvent),"missing template or new event collision");
        var transition=machine.m_wildcardTransitions!.m_transitions.Single(t=>t.m_eventId==oldEvent&&t.m_toStateId==p.ExpectedTargetStateId);
        Need((int)transition.m_flags==p.ExpectedFlags&&((int)transition.m_flags&1024)!=0&&transition.m_condition==null,"requires declared unconditional global wildcard");
        Need(machine.m_states.Any(s=>s?.m_stateId==p.ExpectedTargetStateId),"target state missing");
        var effect=objects.OfType<hkbBlendingTransitionEffect>().Single(e=>e.m_name==p.FixedEffectName);
        Need(effect.m_variableBindingSet==null&&BitConverter.SingleToInt32Bits(effect.m_duration)==p.ExpectedDurationBits&&(int)effect.m_flags==p.ExpectedEffectFlags,"fixed effect preimage differs");
        Need(effect.m_duration>0&&effect.m_duration<=1&&((int)effect.m_flags&1)==0,"requires finite blend retaining source generator");
        var sourceNames=objects.OfType<hkbNode>().Select(n=>n.m_name).ToHashSet(StringComparer.Ordinal);
        Need((p.PrivateEffectName==null)==(p.PrivateDuration==null),"Private effect name/duration must be paired");
        var changedEntries=new List<(hkbStateMachine.TransitionInfo Transition,hkbTransitionEffect? Original,object Proof)>();
        var root=(IHavokObject)Root(objects);
        byte[] Canonical(){using var stream=new MemoryStream();ser.Write(root,stream);return stream.ToArray();}
        var sourceCanonical=p.PrivateEffectName==null&&p.PrivateEntries==null?null:Canonical();
        hkbBlendingTransitionEffect Owned(string name,float duration)
        {
            Need(!string.IsNullOrWhiteSpace(name)&&sourceNames.Add(name),"Private effect name occupied");
            Need(float.IsFinite(duration)&&duration>0&&duration<=1,"Private finite duration must lie in(0,1]");
            var owned=Copy(effect);owned.m_name=name;owned.m_duration=duration;return owned;
        }
        var returnEffect=p.PrivateEffectName==null?effect:Owned(p.PrivateEffectName,p.PrivateDuration!.Value);
        foreach(var entry in p.PrivateEntries??[])
        {
            var owner=objects.OfType<hkbStateMachine>().Single(m=>m.m_name==entry.Machine);
            var state=owner.m_states.Single(s=>s?.m_stateId==entry.ExpectedTargetStateId);
            Need(state!.m_name==entry.ExpectedStateName,"Private entry state identity differs");
            int ev=strings.m_eventNames.IndexOf(entry.Event);Need(ev>=0,"Private entry event missing");
            var target=owner.m_wildcardTransitions!.m_transitions.Single(t=>t.m_eventId==ev&&t.m_toStateId==entry.ExpectedTargetStateId);
            Need((int)target.m_flags==p.ExpectedFlags&&target.m_condition==null,"Private entry transition preimage differs");
            var original=target.m_transition??throw new InvalidDataException("Private entry effect missing");
            var type=original.GetType();
            Need(type.Name==entry.ExpectedEffectType&&type.GetField("m_name")?.GetValue(original)as string==entry.ExpectedEffectName,"Private entry effect identity differs");
            Need(type.GetField("m_duration")?.GetValue(original)is float duration&&BitConverter.SingleToInt32Bits(duration)==entry.ExpectedEffectDurationBits
                &&Convert.ToInt32(type.GetField("m_flags")!.GetValue(original))==entry.ExpectedEffectFlags,"Private entry effect fields differ");
            Need(changedEntries.All(x=>!ReferenceEquals(x.Transition,target)),"Duplicate private entry owner");
            var owned=Owned(entry.PrivateEffectName,entry.Duration);target.m_transition=owned;
            changedEntries.Add((target,original,new{entry.Machine,entry.Event,entry.ExpectedTargetStateId,entry.ExpectedStateName,
                BeforeEffect=entry.ExpectedEffectName,AfterEffect=entry.PrivateEffectName,entry.Duration,EffectFlags=(int)owned.m_flags}));
        }
        int eventIndex=strings.m_eventNames.Count;
        strings.m_eventNames.Add(p.NewEvent);data.m_eventInfos.Add(Copy(data.m_eventInfos[oldEvent]));
        var added=Copy(transition);added.m_triggerInterval=Copy(transition.m_triggerInterval);added.m_initiateInterval=Copy(transition.m_initiateInterval);
        added.m_eventId=eventIndex;added.m_transition=returnEffect;
        machine.m_wildcardTransitions.m_transitions.Add(added);
        ser.Write((IHavokObject)Root(objects),outputPath+".pending");
        var actual=new HavokBinarySerializer(registry).ReadAllObjects(outputPath+".pending").ToList();
        Compare(Root(objects),Root(actual),"root",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
        bool? sourceInverseExact=null;
        if(sourceCanonical!=null)
        {
            foreach(var entry in changedEntries)entry.Transition.m_transition=entry.Original;
            Need(machine.m_wildcardTransitions.m_transitions.Remove(added),"Return owner not found for inverse");
            strings.m_eventNames.RemoveAt(eventIndex);data.m_eventInfos.RemoveAt(eventIndex);
            sourceInverseExact=Canonical().SequenceEqual(sourceCanonical);
            Need(sourceInverseExact.Value,"Protected source graph changed outside declared entry/event owners");
        }
        Need(Hash(inputPath)==p.ExpectedInputSha256&&Hash(registryPath)==p.ExpectedRegistrySha256,"input changed during write");
        File.Move(outputPath+".pending",outputPath);
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{Status="TYPED_WILDCARD_EVENT_CLONE_READBACK_PASS",InputSha256=p.ExpectedInputSha256,OutputSha256=Hash(outputPath),p.Machine,p.TemplateEvent,p.NewEvent,EventIndex=eventIndex,p.ExpectedTargetStateId,Effect=returnEffect.m_name,Duration=returnEffect.m_duration,EffectFlags=(int)returnEffect.m_flags,PrivateEntries=changedEntries.Select(x=>x.Proof).ToArray(),ProtectedSourceCanonicalInverseExact=sourceInverseExact,SourceCanonicalMatchesInputBytes=sourceCanonical==null?(bool?)null:sourceCanonical.SequenceEqual(File.ReadAllBytes(inputPath)),OriginalTransitionsRetained=true,Gameplay="PENDING"},Json));
        Console.WriteLine("Wildcard event clone: rooted typed readback PASS");return 0;
    }
}
