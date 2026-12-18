using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Security.Cryptography;
using System.Text.Json;
using static CmsgOffsetWrapper;

// An opt-in correction for newly cloned state owners. A native CMSG's low
// userdata word identifies its state's array position, not its stateId.
internal static class CmsgStateBindingRepair
{
    record Policy(string Schema,string ExpectedRegistrySha256,string ExpectedInputSha256,List<Binding> Bindings);
    record Binding(string Machine,string State,string Cmsg,int ExpectedStateArrayIndex,ulong ExpectedUserData);
    static readonly JsonSerializerOptions Json=new(){WriteIndented=true,IncludeFields=true,PropertyNameCaseInsensitive=true};
    static void Need(bool ok,string message){if(!ok)throw new InvalidDataException(message);}
    static string Hash(string p)=>Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(p))).ToLowerInvariant();
    static IEnumerable<CustomManualSelectorGenerator> Selectors(hkbGenerator? gen){
        if(gen is CustomManualSelectorGenerator selected){yield return selected;yield break;}
        if(gen is hkbScriptGenerator script)foreach(var c in Selectors(script.m_child))yield return c;
        else if(gen is hkbManualSelectorGenerator manual)foreach(var child in manual.m_generators)foreach(var c in Selectors(child))yield return c;
    }
    public static int Run(string registryPath,string inputPath,string policyPath,string outputPath,string reportPath){
        var p=JsonSerializer.Deserialize<Policy>(File.ReadAllText(policyPath),Json)!;
        Need(p.Schema=="EldenNR.CmsgStateBindingRepair.v1","schema");
        Need(Hash(inputPath)==p.ExpectedInputSha256&&Hash(registryPath)==p.ExpectedRegistrySha256,"input identity changed");
        Need(!File.Exists(outputPath)&&!File.Exists(outputPath+".pending"),"fresh output required");
        Need(p.Bindings.Count>0&&p.Bindings.Select(b=>(b.Machine,b.State,b.Cmsg)).Distinct().Count()==p.Bindings.Count,"binding selectors");
        var registry=HavokTypeRegistry.Load(registryPath);var ser=new HavokBinarySerializer(registry);
        var before=ser.ReadAllObjects(inputPath).ToList();var machines=before.OfType<hkbStateMachine>().ToLookup(m=>m.m_name);
        var targets=new List<(CustomManualSelectorGenerator Cmsg,Binding Plan,ulong After)>();
        foreach(var b in p.Bindings){
            var machine=machines[b.Machine].Single();var state=machine.m_states.Single(s=>s?.m_name==b.State)!;
            int index=machine.m_states.IndexOf(state);
            Need(index==b.ExpectedStateArrayIndex&&index>=0&&index<=65535,"state-array preimage changed");
            var cmsg=Selectors(state.m_generator).Single(c=>c.m_name==b.Cmsg);
            Need(cmsg.m_userData==b.ExpectedUserData,"userdata preimage changed");
            Need(!targets.Any(t=>ReferenceEquals(t.Cmsg,cmsg)),"shared target binding");
            ulong after=(cmsg.m_userData&~65535UL)|(uint)index;
            Need(after!=cmsg.m_userData,"binding already correct");
            targets.Add((cmsg,b,after));
        }
        var evidence=new List<object>();int nativeOwners=0;
        foreach(var machine in p.Bindings.Select(b=>machines[b.Machine].Single()).Distinct()){
            for(int si=0;si<machine.m_states.Count;si++){
                var state=machine.m_states[si];if(state==null)continue;
                foreach(var cmsg in Selectors(state.m_generator)){
                    if(targets.Any(t=>ReferenceEquals(t.Cmsg,cmsg)))continue;
                    Need((cmsg.m_userData&65535UL)==(uint)si,"unproven native userdata index convention: "+cmsg.m_name);
                    nativeOwners++;
                }
            }
        }
        Need(nativeOwners>0,"native binding comparison required");
        foreach(var t in targets){
            evidence.Add(new{t.Plan.Machine,t.Plan.State,t.Plan.Cmsg,StateArrayIndex=t.Plan.ExpectedStateArrayIndex,Before=t.Plan.ExpectedUserData,After=t.After,HighBitsPreserved=(t.Plan.ExpectedUserData&~65535UL)==(t.After&~65535UL),t.Cmsg.m_enableScript,t.Cmsg.m_enableTae,t.Cmsg.m_checkAnimEndSlotNo});
            t.Cmsg.m_userData=t.After;
        }
        ser.Write((IHavokObject)Root(before),outputPath+".pending");
        var actual=new HavokBinarySerializer(registry).ReadAllObjects(outputPath+".pending").ToList();
        Compare(Root(before),Root(actual),"expected-root",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
        foreach(var t in targets){
            var cmsg=actual.OfType<CustomManualSelectorGenerator>().Single(c=>c.m_name==t.Plan.Cmsg);
            Need(cmsg.m_userData==t.After,"actual userdata differs");
            cmsg.m_userData=t.Plan.ExpectedUserData;t.Cmsg.m_userData=t.Plan.ExpectedUserData;
        }
        Compare(Root(before),Root(actual),"protected-root",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
        Need(Hash(inputPath)==p.ExpectedInputSha256,"source mutated");File.Move(outputPath+".pending",outputPath);
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{Status="TYPED_CMSG_STATE_BINDING_READBACK_PASS",InputSha256=p.ExpectedInputSha256,OutputSha256=Hash(outputPath),NativeOwnersCompared=nativeOwners,Changes=evidence,ProtectedGraphExactAfterRestoringOnlyUserData=true,FullRootedGraphReadbackVerified=true,GameplayVerified=false},Json));
        Console.WriteLine($"CMSG state binding repair: {targets.Count}; native comparisons {nativeOwners}; protected rooted readback PASS");return 0;
    }
}
