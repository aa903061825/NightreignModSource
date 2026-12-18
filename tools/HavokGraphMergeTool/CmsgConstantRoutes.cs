using HKLib.hk2018;
using HKLib.Reflection.hk2018;
using HKLib.Serialization.hk2018.Binary;
using System.Collections;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;
using static CmsgOffsetWrapper;

internal static partial class CmsgConstantRoutes
{
    record Route(int Selector,string LogicalAnimation,string PhysicalAnimation,string TemplateNode,string TemplateClip,string PhysicalPath,string PhysicalSha256,string CharacterId="c0000",string? PlaybackSpeedVariable=null,bool? ExpectedOriginalBasePoseAnim=null,bool? BasePoseAnim=null,int? ExpectedStartTimeBits=null,int? StartTimeBits=null);
    static void BindStartTime(hkbClipGenerator clip,Route route) {
        Need(route.ExpectedStartTimeBits.HasValue==route.StartTimeBits.HasValue,"start-time contract requires paired preimage/output");
        if(!route.StartTimeBits.HasValue)return;
        Need(BitConverter.SingleToInt32Bits(clip.m_startTime)==route.ExpectedStartTimeBits!.Value,"clip start-time preimage differs");
        float time=BitConverter.Int32BitsToSingle(route.StartTimeBits.Value);
        Need(float.IsFinite(time)&&time>=0&&time<=30&&route.StartTimeBits!=route.ExpectedStartTimeBits,"invalid private clip start time");
        Need(clip.m_variableBindingSet==null||clip.m_variableBindingSet.m_bindings.All(b=>b.m_memberPath!="startTime"),"clip start time is already bound");
        clip.m_startTime=time;
    }
    // Only the newly constructed private branch may override this NR-only field.
    // The original/shared branch is checked and remains completely unchanged.
    static bool ResolveBasePose(Route route,CustomManualSelectorGenerator original) {
        Need(route.ExpectedOriginalBasePoseAnim.HasValue==route.BasePoseAnim.HasValue,"base-pose contract requires paired preimage/output");
        if(route.BasePoseAnim.HasValue){
            Need(original.m_isBasePoseAnim==route.ExpectedOriginalBasePoseAnim!.Value,"base-pose original preimage mismatch");
            return route.BasePoseAnim.Value;
        }
        return original.m_isBasePoseAnim;
    }
    record SpeedVariable(string Name,string Template,float Initial=1.0f);
    record Node(string Name,List<Route> Routes,int ExpectedOffsetType=17,int? ExpectedAnimationId=null,bool PermitStageRemap=false,string? SpeedCopyVariable=null,int? DynamicAnimationId=null,List<int>? PreserveTaePrefixClasses=null,string? DynamicLogicalNameSuffix=null);
    record Policy(string Schema,string ExpectedRegistrySha256,string ExpectedInputSha256,string VariableName,string VariableTemplate,string ManualTemplate,int SelectorCount,List<Node> Nodes,string NameSuffix="",List<SpeedVariable>? PlaybackSpeedVariables=null,bool ReuseExistingVariable=false);
    static Dictionary<string,int> SpeedIndices(Policy p,hkbBehaviorGraphData data,bool create) {
        var strings=data.m_stringData!;var initials=data.m_variableInitialValues!;
        var defs=p.PlaybackSpeedVariables??[];
        Need(defs.Select(x=>x.Name).Distinct().Count()==defs.Count,"duplicate speed variable");
        var result=new Dictionary<string,int>();
        foreach(var spec in defs){
            Need(System.Text.RegularExpressions.Regex.IsMatch(spec.Name,@"^[A-Za-z][A-Za-z0-9_]{1,63}$")&&float.IsFinite(spec.Initial)&&spec.Initial>0&&spec.Initial<=4,"speed variable contract");
            int ti=strings.m_variableNames.IndexOf(spec.Template);Need(ti>=0&&data.m_variableInfos[ti].m_type==hkbVariableInfo.VariableType.VARIABLE_TYPE_REAL,"speed template must be native REAL");
            int index=strings.m_variableNames.IndexOf(spec.Name);
            if(index<0&&create){
                index=strings.m_variableNames.Count;strings.m_variableNames.Add(spec.Name);
                var info=Copy(data.m_variableInfos[ti]);info.m_role=Copy(info.m_role);data.m_variableInfos.Add(info);
                var bounds=Copy(data.m_variableBounds[ti]);bounds.m_min=Copy(bounds.m_min);bounds.m_max=Copy(bounds.m_max);data.m_variableBounds.Add(bounds);
                bounds.m_min.m_value=BitConverter.SingleToInt32Bits(0.0f);bounds.m_max.m_value=BitConverter.SingleToInt32Bits(4.0f);
                var initial=Copy(initials.m_wordVariableValues[ti]);initial.m_value=BitConverter.SingleToInt32Bits(spec.Initial);initials.m_wordVariableValues.Add(initial);
            }
            if(index>=0){
                Need(strings.m_variableNames.Count(x=>x==spec.Name)==1,"speed variable identity");
                Compare(data.m_variableInfos[ti],data.m_variableInfos[index],"speed-variable-info",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
                Need(data.m_variableBounds[index].m_min.m_value==BitConverter.SingleToInt32Bits(0.0f)&&data.m_variableBounds[index].m_max.m_value==BitConverter.SingleToInt32Bits(4.0f),"speed-variable bounds");
                Need(initials.m_wordVariableValues[index].m_value==BitConverter.SingleToInt32Bits(spec.Initial),"speed variable initial");
            }
            result.Add(spec.Name,index);
        }
        Need(p.Nodes.SelectMany(x=>x.Routes).All(r=>r.PlaybackSpeedVariable==null||result.ContainsKey(r.PlaybackSpeedVariable)),"undeclared playback speed consumer");
        Need(p.Nodes.All(n=>n.SpeedCopyVariable==null||result.ContainsKey(n.SpeedCopyVariable)),"undeclared original speed consumer");
        return result;
    }
    // Native CMSG selects a child and derives argTaeId from hkbNode.name (+0x48),
    // not hkbClipGenerator.animationName (+0x98). Private logical clip copies are
    // required even when every physical animation and playback binding is reused.
    static int NativeArgTaeIdFromName(string name){
        Need(name.Length>=11,"native logical clip name too short");
        int value=0;unchecked{foreach(int at in new[]{1,2,3,5,6,7,8,9,10})value=value*10+name[at];return value+(int)0xC21BCAB0;}
    }
    static List<hkbGenerator> DynamicLogicalClips(CustomManualSelectorGenerator original,int privateLocal,string suffix,List<int>? preserveTaePrefixClasses=null){
        Need(original.m_animId>0&&original.m_animId<1000000&&privateLocal>0&&privateLocal<1000000&&privateLocal!=original.m_animId,"dynamic logical action identity");
        Need(original.m_generators.Count>0&&original.m_generators.All(g=>g is hkbClipGenerator),"dynamic logical clips require direct clips");
        var result=new List<hkbGenerator>();var classes=new HashSet<int>();
        var preserve=(preserveTaePrefixClasses??[]).ToHashSet();
        Need(preserve.Count==(preserveTaePrefixClasses?.Count??0)&&preserve.All(c=>c>=0&&c<=999),"dynamic passthrough class declaration");
        foreach(var child in original.m_generators.Cast<hkbClipGenerator>()){
            var matches=System.Text.RegularExpressions.Regex.Matches(child.m_name??"",@"(?<![A-Za-z0-9])a(?<class>[0-9]{3})_(?<local>[0-9]{6})(?![0-9])");
            Need(matches.Count==1,"dynamic logical clip requires one unambiguous native action name: "+child.m_name);
            int cls=int.Parse(matches[0].Groups["class"].Value),oldLocal=int.Parse(matches[0].Groups["local"].Value);
            Need(oldLocal==original.m_animId&&classes.Add(cls),"dynamic logical clip stage/class differs: "+child.m_name);
            var lookup=$"a{cls:D3}_{privateLocal:D6}";var clip=Copy(child);
            clip.m_name=preserve.Contains(cls)
                ?child.m_name+suffix+"_"+original.m_name+"_LogicalCopy_Lookup_"+lookup
                :lookup+"_hkx"+suffix+"_"+original.m_name+"_LogicalCopy";
            if(preserve.Contains(cls))Need(clip.m_name!.AsSpan(0,11).SequenceEqual(child.m_name!.AsSpan(0,11))&&NativeArgTaeIdFromName(clip.m_name)==NativeArgTaeIdFromName(child.m_name),"passthrough TAE prefix changed");
            result.Add(clip);
        }
        Need(preserve.IsSubsetOf(classes),"dynamic passthrough class not present in original clips");
        return result;
    }
    static void VerifyDynamicClipIdentity(CustomManualSelectorGenerator original,CustomManualSelectorGenerator copy){
        Need(copy.m_generators.Count==original.m_generators.Count&&copy.m_generators.Zip(original.m_generators).All(pair=>!ReferenceEquals(pair.First,pair.Second)),"dynamic logical clips must be independent objects");
    }
    static CustomManualSelectorGenerator DynamicCopy(CustomManualSelectorGenerator original,Node spec,Policy p){
        Need(spec.DynamicAnimationId.HasValue&&spec.SpeedCopyVariable==null&&spec.Routes.Count==0&&p.SelectorCount==1,"dynamic-copy dimensions");
        Need(spec.ExpectedAnimationId.HasValue&&spec.ExpectedOffsetType is 11 or 13 or 14 or 16,"dynamic-copy requires exact native idle/weapon-class offset");
        int animationId=spec.DynamicAnimationId.GetValueOrDefault();
        Need(animationId>0&&animationId<1000000&&animationId!=original.m_animId,"dynamic-copy requires a different positive local action");
        Need(original.m_generators.Count>0&&original.m_generators.All(g=>g is hkbClipGenerator),"dynamic-copy requires direct native clip branches");
        Need(!string.IsNullOrEmpty(p.NameSuffix),"dynamic-copy requires private name suffix");
        var copy=Copy(original);copy.m_name=spec.Name+p.NameSuffix+"_ExactRoute_1";copy.m_animId=animationId;
        string logicalSuffix=spec.DynamicLogicalNameSuffix??p.NameSuffix;
        Need(!string.IsNullOrEmpty(logicalSuffix),"dynamic-copy requires private logical name suffix");
        copy.m_generators=DynamicLogicalClips(original,animationId,logicalSuffix,spec.PreserveTaePrefixClasses);
        return copy;
    }
    static bool VerifyDynamicInverse(Policy p,string registryPath,string inputPath,string outputPath){
        if(!p.Nodes.All(n=>n.DynamicAnimationId.HasValue)||(p.PlaybackSpeedVariables?.Count??0)!=0)return false;
        var ser=new HavokBinarySerializer(HavokTypeRegistry.Load(registryPath));
        var inverse=ser.ReadAllObjects(outputPath).ToList();
        var originals=inverse.OfType<CustomManualSelectorGenerator>().ToLookup(n=>n.m_name);
        var restore=new Dictionary<hkbManualSelectorGenerator,CustomManualSelectorGenerator>(ReferenceEqualityComparer.Instance);
        foreach(var spec in p.Nodes){
            var original=originals[spec.Name].Where(n=>(int)n.m_offsetType==spec.ExpectedOffsetType&&n.m_animId==spec.ExpectedAnimationId).Single();
            var wrapper=inverse.OfType<hkbManualSelectorGenerator>().Single(n=>n.m_name==spec.Name+p.NameSuffix+"_ExactRouteSwitch");
            Need(wrapper.m_generators.Count==2&&ReferenceEquals(wrapper.m_generators[0],original),"inverse original branch identity");
            var privateNode=wrapper.m_generators[1] as CustomManualSelectorGenerator??throw new InvalidDataException("inverse private CMSG missing");
            Compare(DynamicCopy(original,spec,p),privateNode,"inverse-dynamic-copy:"+spec.Name,new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
            VerifyDynamicClipIdentity(original,privateNode);
            restore.Add(wrapper,original);
        }
        foreach(var obj in inverse)foreach(var field in obj.GetType().GetFields(BindingFlags.Public|BindingFlags.Instance)){
            var value=field.GetValue(obj);
            if(value is hkbManualSelectorGenerator node&&restore.TryGetValue(node,out var original))field.SetValue(obj,original);
            else if(value is IList list)for(int i=0;i<list.Count;i++)if(list[i] is hkbManualSelectorGenerator child&&restore.TryGetValue(child,out var replacement))list[i]=replacement;
        }
        var data=inverse.OfType<hkbBehaviorGraph>().Single().m_data!;
        if(!p.ReuseExistingVariable){
            int last=data.m_stringData!.m_variableNames.Count-1;Need(data.m_stringData.m_variableNames[last]==p.VariableName,"inverse appended variable identity");
            data.m_stringData.m_variableNames.RemoveAt(last);data.m_variableInfos.RemoveAt(last);data.m_variableBounds.RemoveAt(last);data.m_variableInitialValues!.m_wordVariableValues.RemoveAt(last);
        }
        var before=ser.ReadAllObjects(inputPath).ToList();
        Compare(Root(before),Root(inverse),"original-root-after-removing-declared-dynamic-routes",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
        return true;
    }
    // NR derives the clip's argTaeId from name characters [1..3,5..10]. The legacy
    // name (node name first) overflowed it, so the engine disabled the copied clip's
    // TAE: no damage, cancels or sounds. New copies start with
    // the child's own aCLASS_LOCAL prefix; inspection still accepts legacy copies so
    // graphs that already contain them replay unchanged.
    static string SpeedCopyName(string child,Node spec,Policy p,bool legacy)=>legacy?spec.Name+"_"+child+p.NameSuffix+"_SpeedCopy":child+p.NameSuffix+"_"+spec.Name+"_SpeedCopy";
    static bool IsLegacySpeedCopy(CustomManualSelectorGenerator original,hkbGenerator actual,Node spec,Policy p)=>
        actual is CustomManualSelectorGenerator c&&c.m_generators.Count>0&&original.m_generators.Count>0&&c.m_generators[0].m_name==SpeedCopyName(original.m_generators[0].m_name??"",spec,p,true);
    static CustomManualSelectorGenerator SpeedCopy(CustomManualSelectorGenerator original,Node spec,Policy p,Dictionary<string,int> indices,bool legacyNames=false){
        Need(spec.SpeedCopyVariable!=null&&spec.Routes.Count==0&&p.SelectorCount==1,"speed-copy dimensions");
        Need(original.m_generators.Count>0&&original.m_generators.All(g=>g is hkbClipGenerator),"speed-copy requires direct clip branches");
        var copy=Copy(original);copy.m_name=spec.Name+p.NameSuffix+"_ExactRoute_1";copy.m_generators=[];
        foreach(var child in original.m_generators.Cast<hkbClipGenerator>()){
            var clip=Copy(child);clip.m_name=SpeedCopyName(child.m_name??"",spec,p,legacyNames);
            if(!legacyNames){
                Need(System.Text.RegularExpressions.Regex.IsMatch(child.m_name??"",@"^a[0-9]{3}_[0-9]{6}"),"speed-copy clip needs a native aCLASS_LOCAL name prefix: "+child.m_name);
                const string token=@"(?<![A-Za-z0-9])a[0-9]{3}_[0-9]{6}(?![0-9])";
                Need(System.Text.RegularExpressions.Regex.Matches(clip.m_name,token).Count==System.Text.RegularExpressions.Regex.Matches(child.m_name!,token).Count,"speed-copy node/suffix must not add a native action token: "+clip.m_name);
                Need(clip.m_name.AsSpan(0,11).SequenceEqual(child.m_name!.AsSpan(0,11))&&NativeArgTaeIdFromName(clip.m_name)==NativeArgTaeIdFromName(child.m_name),"speed-copy TAE prefix changed: "+child.m_name);
            }
            Need(child.m_variableBindingSet==null||child.m_variableBindingSet.m_bindings.All(b=>b.m_memberPath!="playbackSpeed"),"speed-copy already owns playbackSpeed: "+spec.Name+"/"+child.m_name);
            var binding=child.m_variableBindingSet==null?new hkbVariableBindingSet{m_indexOfBindingToEnable=-1,m_bindings=[]}:Copy(child.m_variableBindingSet);
            binding.m_bindings=child.m_variableBindingSet?.m_bindings.Select(b=>Copy(b)).ToList()??[];
            binding.m_bindings.Add(new hkbVariableBindingSet.Binding{m_memberPath="playbackSpeed",m_variableIndex=indices[spec.SpeedCopyVariable],m_bitIndex=-1,m_bindingType=hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE});clip.m_variableBindingSet=binding;
            copy.m_generators.Add(clip);
        }
        return copy;
    }
    static void BindSpeed(hkbClipGenerator clip,Route route,Dictionary<string,int> indices){
        if(route.PlaybackSpeedVariable==null)return;
        Need(clip.m_variableBindingSet==null,"speed route requires an unbound native clip template");
        Need(indices[route.PlaybackSpeedVariable]>=0,"speed variable missing");
        clip.m_variableBindingSet=new hkbVariableBindingSet{m_indexOfBindingToEnable=-1,m_bindings=[new hkbVariableBindingSet.Binding{m_memberPath="playbackSpeed",m_variableIndex=indices[route.PlaybackSpeedVariable],m_bitIndex=-1,m_bindingType=hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE}]};
    }
    static string Hash(string path)=>Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path))).ToLowerInvariant();
    static void Need(bool ok,string message){if(!ok)throw new InvalidDataException(message);}
    public static int Run(string registryPath,string inputPath,string policyPath,string outputPath,string reportPath){
        var p=JsonSerializer.Deserialize<Policy>(File.ReadAllText(policyPath),new JsonSerializerOptions{PropertyNameCaseInsensitive=true})!;
        Need(p.Schema=="EldenNR.CmsgConstantRoutes.v1","schema");
        Need(p.NameSuffix is not null && System.Text.RegularExpressions.Regex.IsMatch(p.NameSuffix,@"^(?:_[A-Za-z0-9_]{1,64})?$"),"generated name suffix");
        Need(Hash(registryPath)==p.ExpectedRegistrySha256&&Hash(inputPath)==p.ExpectedInputSha256,"input hash mismatch");
        Need(!File.Exists(outputPath)&&!File.Exists(outputPath+".pending"),"output already exists");
        Need(p.SelectorCount>0&&p.SelectorCount<=32&&p.Nodes.Count>0&&p.Nodes.Select(x=>x.Name).Distinct().Count()==p.Nodes.Count,"policy dimensions");
        var registry=HavokTypeRegistry.Load(registryPath);var ser=new HavokBinarySerializer(registry);
        var objects=ser.ReadAllObjects(inputPath).ToList();var graph=objects.OfType<hkbBehaviorGraph>().Single();var data=graph.m_data!;var strings=data.m_stringData!;
        var initials=data.m_variableInitialValues!;int vi=strings.m_variableNames.Count,ti=strings.m_variableNames.IndexOf(p.VariableTemplate);
        Need(ti>=0,"variable template missing");
        if(p.Nodes.Any(n=>n.DynamicAnimationId.HasValue))Need(data.m_variableInfos[ti].m_type is hkbVariableInfo.VariableType.VARIABLE_TYPE_INT8 or hkbVariableInfo.VariableType.VARIABLE_TYPE_INT16 or hkbVariableInfo.VariableType.VARIABLE_TYPE_INT32,"dynamic-copy selector template must be a signed integer");
        if(p.Nodes.Any(n=>n.DynamicAnimationId.HasValue))Need(data.m_variableBounds[ti].m_min.m_value<=0&&data.m_variableBounds[ti].m_max.m_value>=1,"dynamic-copy selector template excludes branches zero/one");
        int existing=strings.m_variableNames.IndexOf(p.VariableName);
        Need(p.ReuseExistingVariable ? existing>=0 && strings.m_variableNames.Count(n=>n==p.VariableName)==1 : existing<0,"variable preimage");
        Need(data.m_variableInfos.Count==vi&&data.m_variableBounds.Count==vi&&initials.m_wordVariableValues.Count==vi&&initials.m_wordVariableValues[ti].m_value==0,"variable metadata");
        var manual=objects.OfType<hkbManualSelectorGenerator>().Single(x=>x.m_name==p.ManualTemplate);
        Need(manual.m_selectedGeneratorIndex==0&&manual.m_indexSelector==null,"manual template");
        if(p.ReuseExistingVariable){
            Need(data.m_variableInfos[existing].m_type is hkbVariableInfo.VariableType.VARIABLE_TYPE_INT8 or hkbVariableInfo.VariableType.VARIABLE_TYPE_INT16 or hkbVariableInfo.VariableType.VARIABLE_TYPE_INT32,"existing route variable must be a signed integer");
            Need(data.m_variableBounds[existing].m_min.m_value<=0 && data.m_variableBounds[existing].m_max.m_value>=p.SelectorCount,"existing variable bounds exclude route domain");
            Compare(data.m_variableInfos[ti],data.m_variableInfos[existing],"existing-variable-info",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
            Compare(data.m_variableBounds[ti],data.m_variableBounds[existing],"existing-variable-bounds",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
            Compare(initials.m_wordVariableValues[ti],initials.m_wordVariableValues[existing],"existing-variable-initial",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
            vi=existing;
        }else{
            strings.m_variableNames.Add(p.VariableName);
            var info=Copy(data.m_variableInfos[ti]);info.m_role=Copy(info.m_role);data.m_variableInfos.Add(info);
            var bounds=Copy(data.m_variableBounds[ti]);bounds.m_min=Copy(bounds.m_min);bounds.m_max=Copy(bounds.m_max);data.m_variableBounds.Add(bounds);
            initials.m_wordVariableValues.Add(Copy(initials.m_wordVariableValues[ti]));
        }
        var speedIndices=SpeedIndices(p,data,true);
        var nodes=objects.OfType<CustomManualSelectorGenerator>().ToLookup(x=>x.m_name);
        var wrappers=new Dictionary<CustomManualSelectorGenerator,hkbManualSelectorGenerator>(ReferenceEqualityComparer.Instance);
        var evidence=new List<object>();
        foreach(var spec in p.Nodes){
            var original=nodes[spec.Name].Where(x=>(int)x.m_offsetType==spec.ExpectedOffsetType && (spec.ExpectedAnimationId==null || x.m_animId==spec.ExpectedAnimationId)).Single();
            Need((spec.DynamicAnimationId.HasValue||spec.SpeedCopyVariable!=null||spec.Routes.Count>0)&&spec.Routes.Select(x=>x.Selector).Distinct().Count()==spec.Routes.Count,"duplicate route");
            var wrapper=Copy(manual);wrapper.m_name=spec.Name+p.NameSuffix+"_ExactRouteSwitch";
            Need(!objects.OfType<hkbNode>().Any(x=>x.m_name==wrapper.m_name),"wrapper name collision");
            wrapper.m_sentOnClipEnd=Copy(manual.m_sentOnClipEnd);wrapper.m_generatorPreDeleteIndex=[];
            wrapper.m_selectedGeneratorIndex=0;wrapper.m_selectedIndexCanChangeAfterActivate=false;
            wrapper.m_variableBindingSet=new hkbVariableBindingSet{m_indexOfBindingToEnable=-1,m_bindings=[new hkbVariableBindingSet.Binding{m_memberPath="selectedGeneratorIndex",m_variableIndex=vi,m_bitIndex=-1,m_bindingType=hkbVariableBindingSet.Binding.BindingType.BINDING_TYPE_VARIABLE}]};
            wrapper.m_generators=Enumerable.Repeat<hkbGenerator>(original,p.SelectorCount+1).ToList();
            if(spec.DynamicAnimationId.HasValue){var dynamicCopy=DynamicCopy(original,spec,p);Need(!objects.OfType<hkbNode>().Any(x=>x.m_name==dynamicCopy.m_name||dynamicCopy.m_generators.Any(g=>g.m_name==x.m_name)),"dynamic-copy name collision");wrapper.m_generators[1]=dynamicCopy;evidence.Add(new{Node=spec.Name,Selector=1,AnimationId=spec.DynamicAnimationId.Value,UnchangedOffset=spec.ExpectedOffsetType,IndependentLogicalClipNames=true,PhysicalClipsAndBindingsPreserved=true});}
            if(spec.SpeedCopyVariable!=null){wrapper.m_generators[1]=SpeedCopy(original,spec,p,speedIndices);evidence.Add(new{Node=spec.Name,Selector=1,PlaybackSpeedVariable=spec.SpeedCopyVariable,UnchangedOffset=spec.ExpectedOffsetType,OriginalAnimationsAndEventsPreserved=true});}
            foreach(var route in spec.Routes){
                Need(route.Selector>0&&route.Selector<=p.SelectorCount,"selector range");
                Need(System.Text.RegularExpressions.Regex.IsMatch(route.LogicalAnimation,@"^a\d{3,4}_\d{6}$")&&System.Text.RegularExpressions.Regex.IsMatch(route.PhysicalAnimation,@"^a\d{3,4}_\d{6}$"),"animation format");
                int delimiter=route.LogicalAnimation.IndexOf('_'); int logical=checked(int.Parse(route.LogicalAnimation.AsSpan(1,delimiter-1))*1000000+int.Parse(route.LogicalAnimation.AsSpan(delimiter+1)));
                Need(spec.PermitStageRemap || logical%1000000==original.m_animId,"stage mismatch");
                Need(Hash(route.PhysicalPath)==route.PhysicalSha256,"physical carrier hash");
                var template=route.TemplateNode==spec.Name ? original : nodes[route.TemplateNode].Single();
                var source=template.m_generators.OfType<hkbClipGenerator>().Single(c=>c.m_name==route.TemplateClip);
                var clip=Copy(source);clip.m_name=route.LogicalAnimation+"_hkx"+p.NameSuffix+"_ExactRoute";clip.m_animationName=route.PhysicalAnimation;
                BindSpeed(clip,route,speedIndices);
                BindStartTime(clip,route);
                string table=@"..\..\..\..\..\Model\chr\"+route.CharacterId+@"\hkx\"+route.PhysicalAnimation.Split('_')[0]+@"\"+route.PhysicalAnimation+".hkx";
                int ai=strings.m_animationNames.IndexOf(table);if(ai<0){ai=strings.m_animationNames.Count;strings.m_animationNames.Add(table);}
                clip.m_animationInternalId=checked((short)ai);
                var fixedNode=Copy(original);fixedNode.m_name=spec.Name+p.NameSuffix+"_ExactRoute_"+route.Selector;
                fixedNode.m_offsetType=(CustomManualSelectorGenerator.OffsetType)0;fixedNode.m_animId=logical;fixedNode.m_generators=[clip];fixedNode.m_isBasePoseAnim=ResolveBasePose(route,original);
                wrapper.m_generators[route.Selector]=fixedNode;
                evidence.Add(new{Node=spec.Name,route.Selector,route.LogicalAnimation,route.PhysicalAnimation,AnimId=logical,OffsetType=0,route.PhysicalSha256});
            }
            wrappers.Add(original,wrapper);
        }
        int edges=0;
        foreach(var obj in objects)foreach(var field in obj.GetType().GetFields(BindingFlags.Public|BindingFlags.Instance)){
            var value=field.GetValue(obj);
            if(value is CustomManualSelectorGenerator n&&wrappers.TryGetValue(n,out var wrap)){Need(field.FieldType.IsAssignableFrom(typeof(hkbManualSelectorGenerator)),"typed parent");field.SetValue(obj,wrap);edges++;}
            else if(value is IList list)for(int i=0;i<list.Count;i++)if(list[i] is CustomManualSelectorGenerator child&&wrappers.TryGetValue(child,out var w)){list[i]=w;edges++;}
        }
        Need(edges>=p.Nodes.Count,"unreachable nodes");
        ser.Write((IHavokObject)Root(objects),outputPath+".pending");
        var actual=new HavokBinarySerializer(registry).ReadAllObjects(outputPath+".pending").ToList();
        Compare(Root(objects),Root(actual),"root",new(ReferenceEqualityComparer.Instance),new(ReferenceEqualityComparer.Instance));
        bool dynamicInverse=VerifyDynamicInverse(p,registryPath,inputPath,outputPath+".pending");
        Need(Hash(inputPath)==p.ExpectedInputSha256,"input changed");File.Move(outputPath+".pending",outputPath);
        File.WriteAllText(reportPath,JsonSerializer.Serialize(new{Status="TYPED_PLANNED_GRAPH_READBACK_PASS",InputSha256=p.ExpectedInputSha256,OutputSha256=Hash(outputPath),Variable=p.VariableName,VariableIndex=vi,WrappedNodes=p.Nodes.Count,IncomingReferences=edges,Routes=evidence,OriginalGraphRestoredAfterRemovingDeclaredDynamicRoutes=dynamicInverse,Gameplay="PENDING"},new JsonSerializerOptions{WriteIndented=true}));
        Console.WriteLine($"Constant animation routes={evidence.Count}, wrappers={p.Nodes.Count}; typed graph readback PASS");return 0;
    }
}
