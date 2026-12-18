using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Security.Cryptography;
using System.Text.Json;

// A small real HKX fixture for the maintained semantic-union regression. This
// never reads/writes a gameplay package and refuses every occupied output.
internal static class BehaviorConflictFixture
{
    static hkbBehaviorGraph SelectorGraph(bool ambiguous)
    {
        var graph=Graph(1);var data=graph.m_data!;var strings=data.m_stringData!;
        foreach(var name in ambiguous?new[]{"unrelated","speed"}:new[]{"speed"}) {
            strings.m_variableNames.Add(name);
            data.m_variableInfos.Add(new hkbVariableInfo { m_type=hkbVariableInfo.VariableType.VARIABLE_TYPE_REAL });
            data.m_variableBounds.Add(new hkbVariableBounds());
            data.m_variableInitialValues!.m_wordVariableValues.Add(new hkbVariableValue { m_value=1065353216 });
        }
        var binding=new hkbVariableBindingSet { m_indexOfBindingToEnable=-1 };
        binding.m_bindings.Add(new hkbVariableBindingSet.Binding { m_memberPath="playbackSpeed",
            m_variableIndex=ambiguous?1:0,m_bitIndex=-1,
            m_bindingType=hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE });
        var clip=new hkbClipGenerator { m_name="boundClip",m_animationName="boundClip",
            m_animationInternalId=0,m_playbackSpeed=1,m_variableBindingSet=binding };
        CustomManualSelectorGenerator Selector() {
            var node=new CustomManualSelectorGenerator { m_name="ambiguousRoute",
                m_offsetType=CustomManualSelectorGenerator.OffsetType.MagicCategory,m_animId=100 };
            node.m_generators.Add(clip);return node;
        }
        var root=new hkbManualSelectorGenerator { m_name="FixtureSelectorRoot",m_selectedGeneratorIndex=0,
            m_endOfClipEventId=-1 };
        root.m_generators.Add(Selector());
        if(ambiguous)root.m_generators.Add(Selector());
        graph.m_rootGenerator=root;
        return graph;
    }
    static hkbBehaviorGraph Graph(int transitionTarget)
    {
        var strings = new hkbBehaviorGraphStringData();
        strings.m_animationNames.Add("fixture.hkx");
        var clip = new hkbClipGenerator { m_name="FixtureClip", m_animationName="FixtureClip",
            m_animationInternalId=0, m_playbackSpeed=1 };
        var transition = new hkbStateMachine.TransitionInfo { m_eventId=-1,
            m_toStateId=transitionTarget, m_fromNestedStateId=-1, m_toNestedStateId=-1 };
        transition.m_triggerInterval.m_enterEventId=transition.m_triggerInterval.m_exitEventId=-1;
        transition.m_initiateInterval.m_enterEventId=transition.m_initiateInterval.m_exitEventId=-1;
        var transitions = new hkbStateMachine.TransitionInfoArray();
        transitions.m_transitions.Add(transition);
        var machine = new hkbStateMachine { m_name="FixtureMachine", m_startStateId=10,
            m_returnToPreviousStateEventId=-1,m_randomTransitionEventId=-1,
            m_transitionToNextHigherStateEventId=-1,m_transitionToNextLowerStateEventId=-1,
            m_syncVariableIndex=-1 };
        machine.m_eventToSendWhenStateOrTransitionChanges.m_id=-1;
        machine.m_states.Add(new hkbStateMachine.StateInfo { m_name="Idle",m_stateId=10,
            m_generator=clip,m_transitions=transitions,m_probability=1 });
        foreach (var pair in new[] { (1,"BaseTarget"), (2,"LeftTarget"), (3,"RightTarget") })
            machine.m_states.Add(new hkbStateMachine.StateInfo { m_name=pair.Item2,
                m_stateId=pair.Item1,m_generator=clip,m_probability=1 });
        return new hkbBehaviorGraph { m_name="FixtureGraph",m_rootGenerator=machine,
            m_data=new hkbBehaviorGraphData { m_stringData=strings,
                m_variableInitialValues=new hkbVariableValueSet() } };
    }
    public static int Run(string registryPath,string outputDirectory,string reportPath)
    {
        var output=Path.GetFullPath(outputDirectory);
        if (Directory.Exists(output) || File.Exists(reportPath))
            throw new IOException("Behavior fixture output already exists.");
        Directory.CreateDirectory(output);
        var serializer=new HavokBinarySerializer(HavokTypeRegistry.Load(registryPath));
        var rows=new List<object>();
        foreach(var pair in new[] { ("base",1), ("left",2), ("right",3), ("merged",2) })
        {
            string path=Path.Combine(output,pair.Item1+".hkx");
            using(var stream=File.Create(path))serializer.Write(Graph(pair.Item2),stream);
            var again=serializer.ReadAllObjects(path).ToList();
            var machine=again.OfType<hkbStateMachine>().Single();
            var idle=machine.m_states.Single(s=>s!.m_name=="Idle")!;
            int actual=idle.m_transitions!.m_transitions.Single().m_toStateId;
            if(actual!=pair.Item2 || machine.m_states.Count!=4)
                throw new InvalidDataException("Typed transition fixture readback differs.");
            rows.Add(new { graph=pair.Item1,path,sha256=Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant(),
                state="STATE:FixtureMachine:Idle",field="m_transitions.m_transitions[0].m_toStateId",target=actual });
        }
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new { schema="EldenNR.BehaviorConflictFixture.v1",
            status="TYPED_SERIALIZED_READBACK_PASS",graphs=rows },new JsonSerializerOptions { WriteIndented=true }));
        Console.WriteLine("BEHAVIOR_TRANSITION_CONFLICT_FIXTURE_READBACK_PASS");
        return 0;
    }
    public static int Ambiguity(string registryPath,string outputDirectory,string reportPath)
    {
        var output=Path.GetFullPath(outputDirectory);
        if(Directory.Exists(output)||File.Exists(reportPath))throw new IOException("Selector fixture output already exists.");
        Directory.CreateDirectory(output);
        var serializer=new HavokBinarySerializer(HavokTypeRegistry.Load(registryPath));
        var rows=new List<object>();
        foreach(var pair in new[]{("source",false),("target",true)}) {
            string path=Path.Combine(output,pair.Item1+".hkx");
            using(var stream=File.Create(path))serializer.Write(SelectorGraph(pair.Item2),stream);
            var objects=serializer.ReadAllObjects(path).ToList();
            int count=objects.OfType<CustomManualSelectorGenerator>().Count(n=>n.m_name=="ambiguousRoute");
            if(count!=(pair.Item2?2:1))throw new InvalidDataException("Ambiguity fixture CMSG readback differs.");
            rows.Add(new { graph=pair.Item1,path,count,sha256=Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant() });
        }
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new { schema="EldenNR.ExactAmbiguityFixture.v1",
            status="TYPED_SERIALIZED_READBACK_PASS",graphs=rows },new JsonSerializerOptions { WriteIndented=true }));
        Console.WriteLine("EXACT_AMBIGUITY_FIXTURE_READBACK_PASS");return 0;
    }
}
