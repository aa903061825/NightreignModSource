using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using SoulsFormats;
using ESDLang.EzSemble;

internal static class Program
{
    static readonly JsonSerializerOptions Json = new() { WriteIndented = true, PropertyNameCaseInsensitive = true };
    static readonly EzSembleContext Context = new();
    static string Hash(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
    static string FileHash(string path) => Hash(File.ReadAllBytes(path));
    static string Hex(byte[] bytes) => Convert.ToHexString(bytes);
    static void Save(string path, object value) { Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(path))!); File.WriteAllText(path, JsonSerializer.Serialize(value, Json), new UTF8Encoding(false)); }
    static string Expr(byte[] bytes) { try { return EzSembler.DissembleExpression(Context, bytes).ToString(); } catch(Exception ex) { return "[decode-error] " + ex.Message; } }
    static object RawCommand(ESD.CommandCall c) => new { bank = c.CommandBank, id = c.CommandID, args = c.Arguments.Select(Hex).ToArray() };
    static object RawCondition(ESD.Condition c) => new { target = c.TargetState, eval = Hex(c.Evaluator), pass = c.PassCommands.Select(RawCommand).ToArray(), sub = c.Subconditions.Select(RawCondition).ToArray() };
    static object RawState(ESD.State s) => new { entry = s.EntryCommands.Select(RawCommand).ToArray(), exit = s.ExitCommands.Select(RawCommand).ToArray(), ongoing = s.WhileCommands.Select(RawCommand).ToArray(), conditions = s.Conditions.Select(RawCondition).ToArray() };
    static string StateHash(ESD.State s) => Hash(Encoding.UTF8.GetBytes(JsonSerializer.Serialize(RawState(s))));
    static object RawEsd(ESD e) => new { e.LongFormat, e.DarkSoulsCount, e.Name, e.Unk70, e.Unk74, e.Unk78, e.Unk7C, groups = e.StateGroups.OrderBy(g=>g.Key).Select(g=>new { id=g.Key, states=g.Value.OrderBy(s=>s.Key).Select(s=>new {id=s.Key, data=RawState(s.Value)}).ToArray() }).ToArray() };
    static object PrettyCommand(ESD.CommandCall c) => new { bank=c.CommandBank, id=c.CommandID, args=c.Arguments.Select(Expr).ToArray(), bytes=c.Arguments.Select(Hex).ToArray() };
    static object PrettyCondition(ESD.Condition c) => new { target=c.TargetState, eval=Expr(c.Evaluator), bytes=Hex(c.Evaluator), pass=c.PassCommands.Select(PrettyCommand).ToArray(), sub=c.Subconditions.Select(PrettyCondition).ToArray() };
    static object PrettyState(long id, ESD.State s) => new { id, sha256=StateHash(s), entry=s.EntryCommands.Select(PrettyCommand).ToArray(), exit=s.ExitCommands.Select(PrettyCommand).ToArray(), ongoing=s.WhileCommands.Select(PrettyCommand).ToArray(), conditions=s.Conditions.Select(PrettyCondition).ToArray() };
    static object Describe(string input, BinderFile member, ESD e) => new { input, inputSha256=FileHash(input), memberId=member.ID, memberName=member.Name, memberSha256=Hash(member.Bytes), groups=e.StateGroups.OrderBy(g=>g.Key).Select(g=>new {id=g.Key, states=g.Value.OrderBy(s=>s.Key).Select(s=>PrettyState(s.Key,s.Value)).ToArray()}).ToArray() };
    sealed class CommandSpec { public int Bank {get;set;} public int Id {get;set;} public string[] Args {get;set;} = []; }
    sealed class ConditionSpec { public long? Target {get;set;} public string Eval {get;set;} = "1"; public CommandSpec[] Pass {get;set;} = []; public ConditionSpec[] Sub {get;set;} = []; }
    sealed class StateSpec { public long Id {get;set;} public string ExpectedSha256 {get;set;} public bool ExpectedAbsent {get;set;} public CommandSpec[] Entry {get;set;} = []; public CommandSpec[] Exit {get;set;} = []; public CommandSpec[] Ongoing {get;set;} = []; public ConditionSpec[] Conditions {get;set;} = []; }
    sealed class PatchSpec { public string Input {get;set;} public string ExpectedInputSha256 {get;set;} public int MemberId {get;set;} public string MemberName {get;set;} public long GroupId {get;set;} public StateSpec[] States {get;set;} = []; }
    sealed class AuthorSpec { public string Input {get;set;} public string ExpectedInputSha256 {get;set;} public int TemplateMemberId {get;set;} public string TemplateMemberName {get;set;} public int NewMemberId {get;set;} public string NewMemberName {get;set;} public string Name {get;set;} public long GroupId {get;set;} = 1; public StateSpec[] States {get;set;} = []; }
    static ESD.CommandCall BuildCommand(CommandSpec c) => new() { CommandBank=c.Bank, CommandID=c.Id, Arguments=c.Args.Select(a=>EzSembler.AssembleExpression(Context,a)).ToList() };
    static ESD.Condition BuildCondition(ConditionSpec c) => new() { TargetState=c.Target, Evaluator=EzSembler.AssembleExpression(Context,c.Eval), PassCommands=c.Pass.Select(BuildCommand).ToList(), Subconditions=c.Sub.Select(BuildCondition).ToList() };
    static ESD.State BuildState(StateSpec s) => new() { EntryCommands=s.Entry.Select(BuildCommand).ToList(), ExitCommands=s.Exit.Select(BuildCommand).ToList(), WhileCommands=s.Ongoing.Select(BuildCommand).ToList(), Conditions=s.Conditions.Select(BuildCondition).ToList() };
    static void CheckConditions(IEnumerable<ESD.Condition> conditions, Dictionary<long,ESD.State> states) { foreach(var c in conditions) { if(c.TargetState.HasValue && !states.ContainsKey(c.TargetState.Value)) throw new InvalidDataException("Missing target state "+c.TargetState); CheckConditions(c.Subconditions,states); } }
    static void Patch(string config, string output, string report)
    {
        var p=JsonSerializer.Deserialize<PatchSpec>(File.ReadAllText(config),Json) ?? throw new InvalidDataException("Empty patch");
        string input=Path.GetFullPath(p.Input); output=Path.GetFullPath(output);
        if(input.Equals(output,StringComparison.OrdinalIgnoreCase)||File.Exists(output)) throw new IOException("Output must be new and distinct");
        if(!FileHash(input).Equals(p.ExpectedInputSha256,StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("Stale input hash");
        var b=BND4.Read(input); var member=b.Files.Single(f=>f.ID==p.MemberId && f.Name==p.MemberName); var esd=ESD.Read(member.Bytes);
        if(!esd.StateGroups.TryGetValue(p.GroupId,out var states)) throw new InvalidDataException("Missing group");
        if(p.States.Length==0||p.States.Select(s=>s.Id).Distinct().Count()!=p.States.Length) throw new InvalidDataException("Empty/duplicate state selection");
        var before=b.Files.ToDictionary(f=>f.ID,f=>new { f.Name, f.Flags, hash=Hash(f.Bytes) });
        var originalStates=esd.StateGroups.SelectMany(g=>g.Value.Select(s=>(g.Key,s.Key,hash:StateHash(s.Value)))).ToArray();
        foreach(var s in p.States) {
            if(s.ExpectedAbsent) { if(states.ContainsKey(s.Id)) throw new InvalidDataException("Occupied new state "+s.Id); }
            else if(!states.TryGetValue(s.Id,out var old)||!StateHash(old).Equals(s.ExpectedSha256,StringComparison.OrdinalIgnoreCase)) throw new InvalidDataException("Stale state "+s.Id);
        }
        foreach(var s in p.States) states[s.Id]=BuildState(s);
        foreach(var state in states.Values) CheckConditions(state.Conditions,states);
        var selected=p.States.Select(s=>s.Id).ToHashSet();
        foreach(var old in originalStates) if((old.Item1!=p.GroupId||!selected.Contains(old.Item2)) && StateHash(esd.StateGroups[old.Item1][old.Item2])!=old.hash) throw new InvalidDataException("Unselected state changed");
        member.Bytes=esd.Write(); string expected=JsonSerializer.Serialize(RawEsd(esd));
        Directory.CreateDirectory(Path.GetDirectoryName(output)!); string temporary=output+".esdcli-tmp";
        if(File.Exists(temporary)) throw new IOException("Temporary path already exists");
        try {
            b.Write(temporary); var readback=BND4.Read(temporary);
            if(readback.Files.Count!=b.Files.Count) throw new InvalidDataException("Binder member count changed");
            foreach(var f in readback.Files) {var old=before[f.ID];if(f.Name!=old.Name||f.Flags!=old.Flags||(f.ID!=p.MemberId&&Hash(f.Bytes)!=old.hash)) throw new InvalidDataException("Unselected binder member changed");}
            var checkedEsd=ESD.Read(readback.Files.Single(f=>f.ID==p.MemberId).Bytes);
            if(JsonSerializer.Serialize(RawEsd(checkedEsd))!=expected) throw new InvalidDataException("ESD semantic roundtrip mismatch");
            if(FileHash(input)!=p.ExpectedInputSha256.ToLowerInvariant()) throw new InvalidDataException("Input changed during operation");
            File.Move(temporary,output);
            Save(report,new {status="PASS",input,output,inputSha256=p.ExpectedInputSha256,outputSha256=FileHash(output),memberId=p.MemberId,group=p.GroupId,changedStates=p.States.Select(s=>s.Id),esdSemanticRoundtrip=true,unselectedStatesPreserved=true,untouchedBinderMembers=before.Count-1});
        } finally { if(File.Exists(temporary)) File.Delete(temporary); }
    }
    static void Author(string config, string output, string report)
    {
        var p=JsonSerializer.Deserialize<AuthorSpec>(File.ReadAllText(config),Json) ?? throw new InvalidDataException("Empty author plan");
        string input=Path.GetFullPath(p.Input);output=Path.GetFullPath(output);
        if(input.Equals(output,StringComparison.OrdinalIgnoreCase)||File.Exists(output)||File.Exists(report))throw new IOException("Fresh distinct output and report required");
        if(!FileHash(input).Equals(p.ExpectedInputSha256,StringComparison.OrdinalIgnoreCase))throw new InvalidDataException("Stale input hash");
        var b=BND4.Read(input);var template=b.Files.Single(f=>f.ID==p.TemplateMemberId&&f.Name==p.TemplateMemberName);
        if(p.NewMemberId<0||string.IsNullOrWhiteSpace(p.NewMemberName)||!p.NewMemberName.EndsWith(".esd",StringComparison.OrdinalIgnoreCase)||b.Files.Any(f=>f.ID==p.NewMemberId||f.Name.Equals(p.NewMemberName,StringComparison.OrdinalIgnoreCase)))throw new InvalidDataException("New ESD member identity occupied or invalid");
        if(p.GroupId<0||p.States.Length==0||p.States.Any(s=>!s.ExpectedAbsent||s.ExpectedSha256 is not null)||p.States.Select(s=>s.Id).Distinct().Count()!=p.States.Length||!p.States.Any(s=>s.Id==0))throw new InvalidDataException("Explicit fresh states and entry state 0 required");
        var before=b.Files.Select(f=>new{f.ID,f.Name,f.Flags,hash=Hash(f.Bytes)}).ToArray();
        var esd=ESD.Read(template.Bytes);esd.StateGroups.Clear();
        var states=p.States.ToDictionary(s=>s.Id,BuildState);foreach(var state in states.Values)CheckConditions(state.Conditions,states);
        esd.StateGroups.Add(p.GroupId,states);if(p.Name is not null)esd.Name=p.Name;
        var member=new BinderFile(template.Flags,p.NewMemberId,p.NewMemberName,esd.Write());
        string expected=JsonSerializer.Serialize(RawEsd(esd));b.Files.Add(member);b.Files=b.Files.OrderBy(f=>f.ID).ToList();
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);string temporary=output+".esdcli-tmp";
        if(File.Exists(temporary))throw new IOException("Temporary path already exists");
        try {
            b.Write(temporary);var rb=BND4.Read(temporary);
            if(rb.Files.Count!=before.Length+1)throw new InvalidDataException("Unexpected member count");
            foreach(var old in before){var actual=rb.Files.Single(f=>f.ID==old.ID&&f.Name==old.Name);if(actual.Flags!=old.Flags||Hash(actual.Bytes)!=old.hash)throw new InvalidDataException("Existing ESD member changed");}
            var added=rb.Files.Single(f=>f.ID==p.NewMemberId&&f.Name==p.NewMemberName);
            if(added.Flags!=template.Flags||JsonSerializer.Serialize(RawEsd(ESD.Read(added.Bytes)))!=expected)throw new InvalidDataException("New ESD semantic readback differs");
            if(FileHash(input)!=p.ExpectedInputSha256.ToLowerInvariant())throw new InvalidDataException("Input changed during authoring");
            File.Move(temporary,output);
            Save(report,new{status="PASS",input,output,inputSha256=p.ExpectedInputSha256,outputSha256=FileHash(output),memberId=p.NewMemberId,memberName=p.NewMemberName,memberSha256=Hash(added.Bytes),group=p.GroupId,states=states.Count,esdSemanticRoundtrip=true,untouchedBinderMembers=before.Length,templateSuppliesFormatOnly=true,gameplayAccepted=false});
        } finally {if(File.Exists(temporary))File.Delete(temporary);}
    }
    static int Main(string[] args)
    {
        EzSembleContext.UseNew=false;
        try {
            if(args.Length==4 && args[0]=="inspect") {var b=BND4.Read(args[1]);var f=b.Files.Single(f=>f.ID==int.Parse(args[2]));var description=Describe(args[1],f,ESD.Read(f.Bytes));if(args[3]=="-")Console.WriteLine(JsonSerializer.Serialize(description,Json));else Save(args[3],description);}
            else if(args.Length==4 && args[0]=="patch") Patch(args[1],args[2],args[3]);
            else if(args.Length==4 && args[0]=="author") Author(args[1],args[2],args[3]);
            else if(args.Length==2 && args[0]=="expression") {var b=EzSembler.AssembleExpression(Context,args[1]);Console.WriteLine(Hex(b));Console.WriteLine(Expr(b));}
            else throw new ArgumentException("inspect <binder> <member-id> <report> | patch/author <config> <new-output-binder> <report> | expression <expression>");
            return 0;
        } catch(Exception ex) {Console.Error.WriteLine(ex);return 1;}
    }
}
