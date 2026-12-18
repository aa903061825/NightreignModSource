using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Security.Cryptography;
using System.Text.Json;
using static CmsgOffsetWrapper;

// Bounded transition target edits. Every other typed field and object is retained.
internal static class TransitionTarget
{
    static readonly JsonSerializerOptions Json = new(){WriteIndented=true,IncludeFields=true,PropertyNameCaseInsensitive=true};
    record Policy(string Schema,string ExpectedRegistrySha256,string ExpectedInputSha256,
        string Machine,string State,int TransitionIndex,string ExpectedTransitionCoreSha256,
        int BeforeToStateId,int AfterToStateId,string AfterStateName);
    static string Hash(string path)=>Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant();
    static (hkbStateMachine Machine,hkbStateMachine.StateInfo State,hkbStateMachine.TransitionInfo Transition)
        Selected(IReadOnlyList<IHavokObject> objects,string machine,string state,int index)
    {
        var sm=objects.OfType<hkbStateMachine>().Single(n=>n.m_name==machine);
        var st=sm.m_states.Single(n=>n!.m_name==state)!;
        var transitions=st.m_transitions?.m_transitions??throw new InvalidDataException("Transition array missing.");
        if(index<0||index>=transitions.Count)throw new InvalidDataException("Transition index outside declared state.");
        return (sm,st,transitions[index]);
    }
    static string Core(hkbStateMachine.TransitionInfo value,hkbBehaviorGraph graph)
    {
        var core=Copy(value);core.m_toStateId=-1;return RouteContract.Digest(core,graph);
    }
    public static int Inspect(string registry,string input,string machine,string state,string index,string report)
    {
        var objects=new HavokBinarySerializer(HavokTypeRegistry.Load(registry)).ReadAllObjects(input).ToList();
        var selected=Selected(objects,machine,state,int.Parse(index));
        File.WriteAllText(report,JsonSerializer.Serialize(new{schema="EldenNR.TransitionTargetInspection.v1",
            graphSha256=Hash(input),machine,state,transitionIndex=int.Parse(index),
            beforeToStateId=selected.Transition.m_toStateId,
            transitionCoreSha256=Core(selected.Transition,objects.OfType<hkbBehaviorGraph>().Single())},Json));return 0;
    }
    public static int Run(string registry,string input,string policy,string output,string report)
    {
        var p=JsonSerializer.Deserialize<Policy>(File.ReadAllText(policy),Json)!;
        if(p.Schema!="EldenNR.TransitionTarget.v1"||Hash(registry)!=p.ExpectedRegistrySha256||Hash(input)!=p.ExpectedInputSha256)
            throw new InvalidDataException("Transition constructor identity differs.");
        if(File.Exists(output)||File.Exists(output+".pending"))throw new IOException("Transition output exists.");
        var ser=new HavokBinarySerializer(HavokTypeRegistry.Load(registry));var objects=ser.ReadAllObjects(input).ToList();
        var selected=Selected(objects,p.Machine,p.State,p.TransitionIndex);
        if(Core(selected.Transition,objects.OfType<hkbBehaviorGraph>().Single())!=p.ExpectedTransitionCoreSha256)
            throw new InvalidDataException("Transition core semantic preimage changed.");
        if(selected.Transition.m_toStateId!=p.BeforeToStateId)
            throw new InvalidDataException("Transition target semantic preimage changed.");
        if(selected.Machine.m_states.Count(n=>n!.m_name==p.AfterStateName&&n.m_stateId==p.AfterToStateId)!=1)
            throw new InvalidDataException("Transition destination must resolve uniquely by name and state ID.");
        selected.Transition.m_toStateId=p.AfterToStateId;
        ser.Write((IHavokObject)Root(objects),output+".pending");
        var actual=ser.ReadAllObjects(output+".pending").ToList();
        Compare(Root(objects),Root(actual),"root",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
        File.Move(output+".pending",output);
        File.WriteAllText(report,JsonSerializer.Serialize(new{status="TYPED_TRANSITION_TARGET_READBACK_PASS",
            node="STATE:"+p.Machine+":"+p.State,field=$"m_transitions.m_transitions[{p.TransitionIndex}].m_toStateId",
            before=p.BeforeToStateId,after=p.AfterToStateId,outputSha256=Hash(output)},Json));return 0;
    }
}
