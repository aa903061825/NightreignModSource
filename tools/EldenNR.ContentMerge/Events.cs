using System.Text.Json;
using SoulsFormats;
using static System.Buffers.Binary.BinaryPrimitives;

namespace EldenNR.ContentMerge;

public sealed partial class Engine
{
    sealed record EventChange(long Id,JsonElement[] Ops,string? BeforeSha256,byte Rest=0);
    sealed record EventChanges(EventChange[] Events,JsonElement[] Init);
    static EMEVD.Instruction Op(JsonElement el)
    {
        Check(el.GetArrayLength()==3,"Expected [bank,id,hex]");
        return new(el[0].GetInt32(),el[1].GetInt32(),Convert.FromHexString(el[2].GetString()!));
    }
    static bool SameOp(EMEVD.Instruction a,EMEVD.Instruction b) =>
        a.Bank==b.Bank && a.ID==b.ID && a.Layer==b.Layer && a.ArgData.AsSpan().SequenceEqual(b.ArgData);
    static string EventHash(EMEVD.Event e) => Sha(JsonSerializer.SerializeToUtf8Bytes(new
    {
        e.ID,e.RestBehavior,
        Ops=e.Instructions.Select(x=>new { x.Bank,x.ID,x.Layer,x.ArgData }),
        Params=e.Parameters.Select(x=>new { x.InstructionIndex,x.TargetStartByte,x.SourceStartByte,x.ByteCount,x.UnkID })
    }));
    static (int Bank,int Op,int Slot,int Event)? InitKey(EMEVD.Instruction op)
    {
        if(op.Bank!=2000 || op.ID is not (0 or 6) || op.ArgData.Length<8) return null;
        return(op.Bank,op.ID,ReadInt32LittleEndian(op.ArgData),ReadInt32LittleEndian(op.ArgData.AsSpan(4)));
    }
    EMEVD ReadEvents(string input)
    {
        if(HeaderOf(input).AsSpan(40,4).SequenceEqual("KRAK"u8)) RequireOodle();
        return EMEVD.Read(input);
    }
    public string OriginalEventHash(string baseline,long eventId) =>
        EventHash(ReadEvents(Safe(baseline,Common)).Events.Single(e=>e.ID==eventId));
    static void Events(Work w,string input,string? dest)
    {
        var doc=Read<EventChanges>(w.Input("events.json"));
        var file=w.Codec.ReadEvents(input);
        var index=file.Events.ToLookup(x=>x.ID);
        var seen=new HashSet<long>();
        foreach(var row in doc.Events)
        {
            w.Unit="event "+row.Id;
            Check(row.Id>0 && seen.Add(row.Id) && row.Rest<=2,"Invalid or repeated event");
            var e=new EMEVD.Event(row.Id,(EMEVD.Event.RestBehaviorType)row.Rest) { Instructions=row.Ops.Select(Op).ToList() };
            var matches=index[row.Id].ToList();
            if(matches.Count==0)
            {
                Check(row.BeforeSha256==null,"Missing original event");
                file.Events.Add(e);
            }
            else
            {
                Check(matches.Count==1,"Ambiguous event ID");
                var current=matches[0]; string hash=EventHash(current);
                if(hash!=EventHash(e) && hash!=row.BeforeSha256)
                {
                    if(row.BeforeSha256==null) { w.Fail(w.Unit,"Event ID taken"); continue; }
                    if(w.Capture) { w.Fail(w.Unit,"The original event is different"); continue; }
                    if(!w.Keep(w.Unit,w.Unit,"Both changed this event",Utf8.GetBytes(hash),()=>"the whole event")) continue;
                }
                file.Events[file.Events.IndexOf(current)]=e;
            }
            w.Add("events");
        }
        w.Unit="event 0";
        var zero=index[0].Single();
        var slots=new HashSet<(int,int,int,int)>();
        foreach(var node in doc.Init)
        {
            bool replace=node.ValueKind==JsonValueKind.Object;
            var op=Op(replace?node.GetProperty("op"):node);
            var key=InitKey(op)??throw new InvalidDataException("Unsupported initializer");
            w.Unit=$"event 0 -> {key.Event} slot {key.Slot}";
            var before=replace?Op(node.GetProperty("before")):null;
            Check(before==null || InitKey(before)==key,"Invalid original init key");
            Check(slots.Add(key),"Repeated init key");
            var matches=zero.Instructions.Where(x=>InitKey(x)==key).ToList();
            if(matches.Count==0)
            {
                Check(!replace,"Missing original init");
                zero.Instructions.Add(op);
            }
            else
            {
                Check(matches.Count==1,"Ambiguous init");
                var cur=matches[0];
                if(!SameOp(cur,op))
                {
                    if(before==null) { w.Fail(w.Unit,"Event slot taken"); continue; }
                    if(!SameOp(cur,before))
                    {
                        if(w.Capture) { w.Fail(w.Unit,"The original init is different"); continue; }
                        if(!w.Keep(w.Unit,w.Unit,"Both changed this init",cur.ArgData,()=>Convert.ToHexString(cur.ArgData))) continue;
                    }
                    zero.Instructions[zero.Instructions.IndexOf(cur)]=op;
                }
            }
            w.Add("init");
        }
        if(dest==null) return;
        var expected=file.Events.Select(EventHash).ToArray();
        if(file.Compression.Type==DCX.Type.DCX_DFLT) WriteDflt(input,dest,file.Write(new DCX.NoCompressionInfo()));
        else Save(dest,file.Write());
        var back=EMEVD.Read(dest);
        Check(back.Format==file.Format && file.LinkedFileOffsets.SequenceEqual(back.LinkedFileOffsets) &&
            file.StringData.AsSpan().SequenceEqual(back.StringData) && expected.SequenceEqual(back.Events.Select(EventHash)),"EMEVD readback");
    }
}
