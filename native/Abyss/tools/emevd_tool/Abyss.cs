// Selected author beacon/progress/solo event bodies adapted for the reserved phase-1 protocol.
// Chain, hero/relic, carrier and stat-allocation events are intentionally not imported.
using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using System.Text.Json;
using SoulsFormats;

static class Abyss
{
    static byte[] Bytes(params object[] parts)
    {
        using var ms=new MemoryStream();using var w=new BinaryWriter(ms);
        foreach(var p in parts)switch(p){case sbyte v:w.Write(v);break;case byte v:w.Write(v);break;case int v:w.Write(v);break;case uint v:w.Write(v);break;case float v:w.Write(v);break;default:throw new ArgumentException(p.GetType().Name);}
        return ms.ToArray();
    }
    static EMEVD.Instruction I(int bank,int id,params object[] args)=>new(bank,id,Bytes(args));
    static EMEVD.Instruction Local()=>I(2000,2,0);
    static EMEVD.Instruction Flag(int f,bool on,bool net=false)=>I(2003,net?69:66,0,(uint)f,(byte)(on?1:0),(byte)0,(byte)0,(byte)0);
    static EMEVD.Instruction SkipFlag(int f,bool on)=>I(1003,1,(byte)1,(byte)(on?1:0),(byte)0,(byte)0,(uint)f);
    static EMEVD.Instruction SkipGroup(sbyte g,bool on)=>I(1000,1,(byte)1,(byte)(on?1:0),g,(byte)0);
    static EMEVD.Instruction Wait(sbyte g)=>I(0,0,(sbyte)0,(byte)1,g,(byte)0);
    static EMEVD.Instruction Seconds(float s)=>I(1001,0,s);
    static EMEVD.Instruction Restart()=>I(1000,4,1);
    static EMEVD.Instruction Single(sbyte g)=>I(3,6,g,(byte)4,(byte)0,(byte)0);
    static EMEVD.Instruction Multi(sbyte g)=>I(3,6,g,(byte)2,(byte)0,(byte)0);
    static EMEVD.Instruction Own(sbyte g)=>I(3,26,g,(byte)0,(byte)0,(byte)0);
    static EMEVD.Instruction Hub(sbyte g,bool inside)=>I(3,8,g,(byte)(inside?1:0),(sbyte)10,(sbyte)0,(sbyte)0,(sbyte)0,(byte)0,(byte)0);
    static EMEVD.Event Event(long id)=>new(id,EMEVD.Event.RestBehaviorType.Restart);
    static void Copy(EMEVD.Event e,int from,int to,bool net=false){e.Instructions.Add(SkipFlag(from,false));e.Instructions.Add(Flag(to,true,net));e.Instructions.Add(SkipFlag(from,true));e.Instructions.Add(Flag(to,false,net));}
    static void MirrorCondition(EMEVD.Event e,sbyte group,int flag){e.Instructions.Add(SkipGroup(group,false));e.Instructions.Add(Flag(flag,true));e.Instructions.Add(SkipGroup(group,true));e.Instructions.Add(Flag(flag,false));}
    static int[] Expand(JsonElement ranges)=>ranges.EnumerateArray().SelectMany(r=>Enumerable.Range(r[0].GetInt32(),r[1].GetInt32()-r[0].GetInt32()+1)).ToArray();
    public static List<EMEVD.Event> Build(JsonElement a)
    {
        int[] l=Expand(a.GetProperty("local")),n=Expand(a.GetProperty("network"));
        int version=a.GetProperty("version").GetInt32(),cap=a.GetProperty("capacityPerBank").GetInt32();
        if(l.Length!=cap||n.Length!=cap||cap!=157)throw new Exception("Unexpected committed protocol capacity");
        var all=l.Concat(n).Append(version).ToArray();if(all.Distinct().Count()!=all.Length||all.Any(f=>f<7000||f>7999))throw new Exception("Protocol overlap or bounds failure");
        long[] ids=a.GetProperty("events").EnumerateArray().Select(x=>x.GetInt64()).ToArray();if(ids.Length!=6)throw new Exception("Expected six reserved events");
        var mirrors=a.GetProperty("mirrors");int host=mirrors.GetProperty("host").GetInt32(),hub=mirrors.GetProperty("hub").GetInt32();
        var result=new List<EMEVD.Event>();
        var beacon=Event(ids[0]);beacon.Instructions.Add(Local());
        int first=a.GetProperty("beacon").GetProperty("range")[0].GetInt32();
        ulong pattern=Convert.ToUInt64(a.GetProperty("beacon").GetProperty("pattern").GetString()!.Substring(2),16);
        for(int phase=0;phase<2;++phase){for(int i=0;i<40;++i)beacon.Instructions.Add(Flag(first+i,(((pattern>>(39-i))&1)!=0)^(phase==1)));beacon.Instructions.Add(Seconds(1.0f));}
        beacon.Instructions.Add(Restart());result.Add(beacon);
        var progress=Event(ids[1]);progress.Instructions.Add(Local());
        int[] native={7500,7505,7510,7512,7516};string[] names={"day1","day2","day3","won","lost"};
        for(int i=0;i<native.Length;++i)Copy(progress,native[i],mirrors.GetProperty(names[i]).GetInt32());
        // The author's extra 7513 -> chain-down flag is omitted: chain is outside phase 1.
        // The five requested progress mirror bodies and 0.5 s cadence remain unchanged.
        progress.Instructions.Add(Seconds(0.5f));progress.Instructions.Add(Restart());result.Add(progress);
        var solo=Event(ids[2]);solo.Instructions.Add(Local());solo.Instructions.Add(Single(-1));solo.Instructions.Add(Wait(-1));solo.Instructions.Add(Flag(mirrors.GetProperty("solo").GetInt32(),true));solo.Instructions.Add(Multi(-2));solo.Instructions.Add(Wait(-2));solo.Instructions.Add(Flag(mirrors.GetProperty("solo").GetInt32(),false));solo.Instructions.Add(Restart());result.Add(solo);
        var authority=Event(ids[3]);authority.Instructions.Add(Local());authority.Instructions.Add(Own(-1));authority.Instructions.Add(Single(-1));MirrorCondition(authority,-1,host);authority.Instructions.Add(Hub(1,true));MirrorCondition(authority,1,hub);authority.Instructions.Add(Seconds(0.25f));authority.Instructions.Add(Restart());result.Add(authority);
        var bridge=Event(ids[4]);bridge.Instructions.Add(Local());bridge.Instructions.Add(Own(-1));bridge.Instructions.Add(Single(-1));bridge.Instructions.Add(Wait(-1));
        bridge.Instructions.Add(Flag(version,false,true));bridge.Instructions.Add(Flag(n[0],false,true));
        // Publish all reserved bits without changing their stable positions. Mode is copied last.
        for(int bit=1;bit<cap;++bit)Copy(bridge,l[bit],n[bit],true);
        Copy(bridge,l[0],n[0],true);bridge.Instructions.Add(Flag(version,true,true));bridge.Instructions.Add(Seconds(1.0f));bridge.Instructions.Add(Restart());result.Add(bridge);
        var reset=Event(ids[5]);reset.Instructions.Add(Local());
        // Edge-triggered return, not a repeating "in hub" reset: arming at the hub must survive.
        reset.Instructions.Add(Hub(1,false));reset.Instructions.Add(Wait(1));reset.Instructions.Add(Hub(2,true));reset.Instructions.Add(Wait(2));reset.Instructions.Add(Own(-1));reset.Instructions.Add(Single(-1));reset.Instructions.Add(Wait(-1));
        reset.Instructions.Add(Flag(l[0],false));reset.Instructions.Add(Flag(n[0],false,true));reset.Instructions.Add(Flag(version,false,true));
        for(int bit=1;bit<cap;++bit){reset.Instructions.Add(Flag(l[bit],false));reset.Instructions.Add(Flag(n[bit],false,true));}
        reset.Instructions.Add(Restart());result.Add(reset);
        return result;
    }
    public static void Append(EMEVD ev,List<EMEVD.Event> added)
    {
        if(ev.Events.GroupBy(e=>e.ID).Any(g=>g.Count()!=1))throw new Exception("Duplicate source event IDs");
        if(added.Any(a=>ev.Events.Any(e=>e.ID==a.ID)))throw new Exception("Reserved event ID already present in effective source");
        var init=ev.Events.Single(e=>e.ID==0);
        foreach(var e in added){ev.Events.Add(e);init.Instructions.Add(I(2000,0,0,(uint)e.ID,0u));}
    }
}
