using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Security.Cryptography;
using System.Text.Json;

static string Sha256File(string path)
{
    using FileStream stream = File.OpenRead(path);
    return Convert.ToHexString(SHA256.HashData(stream)).ToLowerInvariant();
}

static int Usage()
{
    Console.Error.WriteLine("Usage: EldenNR-HavokCmsgInspector <registry.xml> <graph.hkx> <query> <report.json>");
    return 2;
}

if (args.Length != 4) return Usage();
string registryPath = Path.GetFullPath(args[0]);
string graphPath = Path.GetFullPath(args[1]);
string query = args[2];
string reportPath = Path.GetFullPath(args[3]);

try
{
    HavokTypeRegistry registry = HavokTypeRegistry.Load(registryPath);
    HavokBinarySerializer serializer = new(registry);
    IReadOnlyList<IHavokObject> objects = serializer.ReadAllObjects(graphPath).ToList();
    hkbBehaviorGraph graph = objects.OfType<hkbBehaviorGraph>().Single();
    hkbBehaviorGraphStringData strings = graph.m_data?.m_stringData
        ?? throw new InvalidDataException("Graph has no string table.");

    string Resolve(hkbClipGenerator clip)
    {
        int id = clip.m_animationInternalId;
        if (id >= 0 && id < strings.m_animationNames.Count)
            return strings.m_animationNames[id] ?? "<null>";
        return "<invalid:" + id + ">";
    }

    if (query.StartsWith("tree:", StringComparison.Ordinal))
    {
        // Read-only: the generator tree under states named exactly <name>, down to the CMSGs, with every variable
        // binding (which variable picks a selector's child).  恶兵锁镰: AttackLeftHeavy1 holds a00/a02/a03 CMSGs.
        string term=query[5..];
        var vars=strings.m_variableNames;
        IEnumerable<(string,IHavokObject)> Kids(IHavokObject node)
        {
            var type=node.GetType();
            foreach(var f in type.GetFields())
            {
                if(f.Name=="m_variableBindingSet")continue;
                var value=f.GetValue(node);
                if(value is IHavokObject child)yield return (f.Name,child);
                else if(value is System.Collections.IEnumerable list && value is not string)
                {int i=0;foreach(var v in list){if(v is IHavokObject item)yield return ($"{f.Name}[{i}]",item);i++;}}
            }
        }
        object? Bind(IHavokObject node)
        {
            var set=node.GetType().GetField("m_variableBindingSet")?.GetValue(node) as hkbVariableBindingSet;
            return set is null?null:set.m_bindings.Select(b=>new{b.m_memberPath,variable=b.m_variableIndex>=0&&b.m_variableIndex<vars.Count?vars[b.m_variableIndex]:"#"+b.m_variableIndex,BindingType=(int)b.m_bindingType}).ToArray();
        }
        object Walk(IHavokObject node,string via,int depth,HashSet<IHavokObject> seen)
        {
            string name=(node as hkbNode)?.m_name??"";
            if(!seen.Add(node))return new{via,type=node.GetType().Name,name,repeat=true};
            if(node is CustomManualSelectorGenerator c)return new{via,type="CMSG",name,c.m_animId,offsetType=(int)c.m_offsetType,bindings=Bind(node)};
            if(node is hkbClipGenerator clip)return new{via,type="Clip",name,animation=Resolve(clip)};
            var kids=depth>60?[]:Kids(node).Where(k=>k.Item2 is hkbGenerator||k.Item2 is hkbBlenderGeneratorChild||k.Item2 is hkbStateMachine.StateInfo)
                .Select(k=>Walk(k.Item2,k.Item1,depth+1,seen)).ToArray();
            object? extra=node switch{hkbManualSelectorGenerator m=>new{m.m_selectedGeneratorIndex,selector=m.m_indexSelector?.GetType().Name,m.m_generatorPreDeleteIndex,m.m_selectedIndexCanChangeAfterActivate},_=>null};
            return new{via,type=node.GetType().Name,name,extra,bindings=Bind(node),kids};
        }
        var rows=objects.OfType<hkbStateMachine.StateInfo>().Where(s=>s.m_name==term)
            .Select(s=>new{s.m_name,s.m_stateId,tree=Walk(s.m_generator!,"m_generator",0,new HashSet<IHavokObject>(ReferenceEqualityComparer.Instance))}).ToArray();
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{query,graphPath,inputSha256=Sha256File(graphPath),states=rows},new JsonSerializerOptions{WriteIndented=true}));
        Console.WriteLine("TREE_QUERY_READBACK "+rows.Length);return 0;
    }

    if (query.StartsWith("states:", StringComparison.Ordinal))
    {
        string term=query[7..];
        var selected=objects.OfType<hkbStateMachine.StateInfo>()
            .Where(s=>(s.m_name??"").Contains(term,StringComparison.OrdinalIgnoreCase)).ToArray();
        if(term.StartsWith("event=",StringComparison.Ordinal))
        {
            string eventName=term[6..];var ids=strings.m_eventNames.Select((n,i)=>(n,i)).Where(p=>p.n==eventName).Select(p=>p.i).ToHashSet();
            var targets=new HashSet<hkbStateMachine.StateInfo>(ReferenceEqualityComparer.Instance);
            foreach(var machine in objects.OfType<hkbStateMachine>())
            {
                var transitions=machine.m_states.Where(s=>s?.m_transitions is not null).SelectMany(s=>s!.m_transitions!.m_transitions)
                    .Concat(machine.m_wildcardTransitions?.m_transitions??[]);
                foreach(var t in transitions.Where(t=>ids.Contains(t.m_eventId)))
                    foreach(var s in machine.m_states.Where(s=>s is not null&&s.m_stateId==t.m_toStateId))targets.Add(s!);
            }
            selected=targets.ToArray();
        }
        IEnumerable<IHavokObject> Children(IHavokObject node)
        {
            var type=node.GetType();
            var values=type.GetFields().Select(f=>f.GetValue(node))
                .Concat(type.GetProperties().Where(p=>p.CanRead&&p.GetIndexParameters().Length==0).Select(p=>p.GetValue(node)));
            foreach(var value in values)
                if(value is IHavokObject child)yield return child;
                else if(value is System.Collections.IEnumerable list && value is not string)
                    foreach(var v in list)if(v is IHavokObject item)yield return item;
        }
        var rows=new List<object>();
        foreach(var state in selected)
        {
            var seen=new HashSet<IHavokObject>(ReferenceEqualityComparer.Instance);var queue=new Queue<IHavokObject>();queue.Enqueue(state.m_generator!);var found=new List<object>();
            while(queue.TryDequeue(out var node))
            {
                if(node is null||!seen.Add(node))continue;
                if(node is hkbClipGenerator clip)found.Add(new{clip.m_name,animation=Resolve(clip),clip.m_playbackSpeed});
                foreach(var c in Children(node))queue.Enqueue(c);
            }
            rows.Add(new{state.m_name,clips=found});
        }
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{query,graphPath,inputSha256=Sha256File(graphPath),states=rows},new JsonSerializerOptions{WriteIndented=true}));
        Console.WriteLine("STATE_QUERY_READBACK "+rows.Count);return 0;
    }

    object? BindingSnapshot(hkbClipGenerator clip) => clip.m_variableBindingSet is null ? null : new
    {
        clip.m_variableBindingSet.m_indexOfBindingToEnable,
        Bindings = clip.m_variableBindingSet.m_bindings.Select(binding => new
        {
            binding.m_memberPath,
            binding.m_variableIndex,
            binding.m_bitIndex,
            BindingType = (int)binding.m_bindingType
        }).ToArray()
    };

    object? TriggerSnapshot(hkbClipGenerator clip) => clip.m_triggers is null ? null : new
    {
        Triggers = clip.m_triggers.m_triggers.Select(trigger => new
        {
            trigger.m_localTime,
            trigger.m_relativeToEndOfClip,
            trigger.m_acyclic,
            trigger.m_isAnnotation,
            trigger.m_event.m_id,
            trigger.m_event.m_payload
        }).ToArray()
    };

    var all = new List<object>();
    foreach (CustomManualSelectorGenerator node in objects.OfType<CustomManualSelectorGenerator>())
    {
        var children = node.m_generators.Select((child, index) => child switch
        {
            hkbClipGenerator clip => (object)new
            {
                Index = index,
                Type = child.GetType().Name,
                Name = clip.m_name,
                AnimationName = clip.m_animationName,
                clip.m_animationInternalId,
                ResolvedAnimationTableValue = Resolve(clip),
                PlaybackSpeed = clip.m_playbackSpeed,
                Mode = (int)clip.m_mode,
                clip.m_flags,
                clip.m_enforcedDuration,
                clip.m_cropStartAmountLocalTime,
                clip.m_cropEndAmountLocalTime,
                clip.m_startTime,
                clip.m_userControlledTimeFraction,
                VariableBindings = BindingSnapshot(clip),
                Triggers = TriggerSnapshot(clip)
            },
            null => new { Index = index, Type = "<null>", Name = "<null>" },
            _ => new { Index = index, Type = child.GetType().Name, Name = child.m_name ?? string.Empty }
        }).ToArray();

        string serialized = JsonSerializer.Serialize(new { node.m_name, node.m_animId, Children = children });
        if (serialized.Contains(query, StringComparison.OrdinalIgnoreCase))
        {
            all.Add(new
            {
                node.m_name,
                node.m_animId,
                OffsetType = (int)node.m_offsetType,
                AnimeEndEventType = (int)node.m_animeEndEventType,
                node.m_enableScript,
                node.m_enableTae,
                ChangeType = (int)node.m_changeTypeOfSelectedIndexAfterActivate,
                node.m_checkAnimEndSlotNo,
                ReplanningAI = (int)node.m_replanningAI,
                RideSync = (int)node.m_rideSync,
                node.m_isBasePoseAnim,
                ChildCount = children.Length,
                Children = children
            });
        }
    }

    var clips = objects.OfType<hkbClipGenerator>()
        .Where(clip => (clip.m_name ?? string.Empty).Contains(query, StringComparison.OrdinalIgnoreCase)
            || (clip.m_animationName ?? string.Empty).Contains(query, StringComparison.OrdinalIgnoreCase)
            || Resolve(clip).Contains(query, StringComparison.OrdinalIgnoreCase))
        .Select(clip => new
        {
            clip.m_name,
            clip.m_animationName,
            clip.m_animationInternalId,
            ResolvedAnimationTableValue = Resolve(clip),
            PlaybackSpeed = clip.m_playbackSpeed,
            Mode = (int)clip.m_mode,
            clip.m_flags,
            clip.m_enforcedDuration,
            clip.m_cropStartAmountLocalTime,
            clip.m_cropEndAmountLocalTime,
            clip.m_startTime,
            clip.m_userControlledTimeFraction,
            VariableBindings = BindingSnapshot(clip),
            Triggers = TriggerSnapshot(clip)
        }).ToArray();

    var report = new
    {
        Schema = "EldenNR.HavokCmsgInspector.v1",
        Registry = new { Path = registryPath, Sha256 = Sha256File(registryPath) },
        Graph = new { Path = graphPath, Sha256 = Sha256File(graphPath), Objects = objects.Count, AnimationNames = strings.m_animationNames.Count, TypeCounts = objects.GroupBy(value => value.GetType().FullName ?? value.GetType().Name, StringComparer.Ordinal).ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal) },
        Query = query,
        // Referenced behavior graphs may own all real clips (for example the
        // native Nightreign c0010 beast wrapper). Report exact declared paths
        // instead of inferring them from the wrapper's character number.
        BehaviorReferences = objects.OfType<hkbBehaviorReferenceGenerator>()
            .Select(reference => new { reference.m_name, reference.m_behaviorName }).ToArray(),
        VariableNames = strings.m_variableNames.ToArray(),
        VariableTemplates = strings.m_variableNames.Select((name, index) => new {
            Name = name, Index = index,
            InitialValue = graph.m_data!.m_variableInitialValues!.m_wordVariableValues[index].m_value,
            Type = (int)graph.m_data.m_variableInfos[index].m_type
        }).ToArray(),
        ManualSelectorTemplates = objects.OfType<hkbManualSelectorGenerator>()
            .Where(node => node.m_selectedGeneratorIndex == 0 && node.m_indexSelector == null)
            .Select(node => new { Name = node.m_name, Children = node.m_generators.Count,
                node.m_selectedIndexCanChangeAfterActivate }).ToArray(),
        CmsgOccurrences = all,
        Clips = clips,
        StaticStatus = "STATIC_PASS"
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"Inspect|Query={query}|CMSG={all.Count}|Clips={clips.Length}|Report={reportPath}");
    return 0;
}
catch (Exception ex)
{
    Console.Error.WriteLine(ex);
    return 1;
}
