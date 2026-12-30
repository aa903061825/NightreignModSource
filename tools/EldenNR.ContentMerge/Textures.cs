using System.IO.Compression;
using System.Text;
using SoulsFormats;
using static System.Buffers.Binary.BinaryPrimitives;

namespace EldenNR.ContentMerge;

public sealed partial class Engine
{
    const int Header=0x4c, Chunk=0x40000;
    static byte[] HeaderOf(string path)
    {
        var header=new byte[Header];
        using var f=File.OpenRead(path);
        f.ReadExactly(header);
        Check(header.AsSpan(0,4).SequenceEqual("DCX\0"u8) && header.AsSpan(0x44,4).SequenceEqual("DCA\0"u8) &&
            ReadInt32BigEndian(header.AsSpan(0x14))==Header && ReadInt32BigEndian(header.AsSpan(0x10))==0x44,"Invalid DCX header");
        return header;
    }
    static void WriteDflt(string input,string output,byte[] raw)
    {
        var header=HeaderOf(input);
        Check(header.AsSpan(40,4).SequenceEqual("DFLT"u8),"Expected DFLT");
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);
        using var f=new FileStream(output,FileMode.CreateNew,FileAccess.Write,FileShare.None);
        f.Position=Header;
        using(var zip=new ZLibStream(f,CompressionLevel.Optimal,true)) zip.Write(raw);
        EndDcx(f,header,raw.Length);
    }
    static void EndDcx(FileStream f,byte[] header,int length)
    {
        WriteInt32BigEndian(header.AsSpan(28),length);
        WriteInt32BigEndian(header.AsSpan(32),checked((int)f.Length-Header));
        f.Write(new byte[(16-f.Length%16)%16]);
        f.Position=0; f.Write(header); f.Flush(true);
    }
    static Dictionary<string,(int Offset,int Size)> TextureOffsets(byte[] t)
    {
        Check(t.AsSpan(0,4).SequenceEqual("TPF\0"u8) && t[12]==0 && t[14]==1,"Expected PC UTF-16 TPF");
        int count=ReadInt32LittleEndian(t.AsSpan(8)),pos=16;
        Check(count is >0 and <=65535,"Bad texture count");
        var offsets=new Dictionary<string,(int,int)>(StringComparer.Ordinal);
        for(int i=0;i<count;i++)
        {
            var entry=t.AsSpan(pos,20);
            int start=ReadInt32LittleEndian(entry),size=ReadInt32LittleEndian(entry[4..]);
            int name=ReadInt32LittleEndian(entry[12..]), floatFlag=ReadInt32LittleEndian(entry[16..]);
            Check(start>=16 && size>0 && start<=t.Length-size && floatFlag is 0 or 1,"Bad TPF entry");
            int len=0;
            while(len<1024 && ReadUInt16LittleEndian(t.AsSpan(name+len))!=0) len+=2;
            Check(len is >0 and <1024,"Texture name");
            offsets.Add(Encoding.Unicode.GetString(t,name,len),(start,size));
            pos+=20;
            if(floatFlag==1)
            {
                int bytes=ReadInt32LittleEndian(t.AsSpan(pos+4));
                Check(bytes>=0 && bytes%4==0,"Bad TPF float count"); pos=checked(pos+8+bytes);
            }
        }
        return offsets;
    }
    static void Textures(Work w,string[] changes,string input,string? dest)
    {
        var header=HeaderOf(input);
        bool krak=header.AsSpan(40,4).SequenceEqual("KRAK"u8);
        if(krak) w.Codec.RequireOodle();
        byte[] data=DCX.Decompress(input);
        var offsets=TextureOffsets(data);
        var touched=new HashSet<int>();
        foreach(string path in changes)
        {
            w.Unit=path;
            Check(path.StartsWith("icons/",StringComparison.Ordinal),"Unexpected TPF input");
            var (start,size)=offsets[Path.GetFileNameWithoutExtension(path)];
            Check(w.Guard(path+"/length",()=>size.ToString())==size.ToString(),"Texture length changed");
            byte[] edits=File.ReadAllBytes(w.Input(path));
            // The parallel block stream carries the original bytes, including offset and length.
            var old=w.Capture ? (byte[])edits.Clone() : Convert.FromBase64String(w.Guard(path,()=>""));
            Check(old.Length==edits.Length && old.Length>0,"Block stream length");
            int last=0;
            for(int p=0;p<edits.Length;)
            {
                int offset=ReadInt32LittleEndian(edits.AsSpan(p)),len=ReadUInt16LittleEndian(edits.AsSpan(p+4));
                w.Unit=$"{path}@{offset}+{len}";
                Check(len>0 && offset>=last && offset<=size-len && p+6<=edits.Length-len &&
                    edits.AsSpan(p,6).SequenceEqual(old.AsSpan(p,6)),"Out-of-range or overlapping block");
                p+=6;
                var now=data.AsSpan(start+offset,len);
                var before=old.AsSpan(p,len); var after=edits.AsSpan(p,len);
                if(w.Capture) now.CopyTo(before);
                else if(!now.SequenceEqual(after))
                {
                    Check(now.SequenceEqual(before),"Both changed texture block");
                    after.CopyTo(now);
                    touched.Add((start+offset)/Chunk); touched.Add((start+offset+len-1)/Chunk);
                }
                w.Add("blocks"); last=offset+len; p+=len;
            }
            if(w.Capture) w.Guard(path,()=>Convert.ToBase64String(old));
        }
        if(dest==null) return;
        w.Unit="TPF readback";
        if(krak) WriteKraken(input,dest,header,data,touched);
        else WriteDflt(input,dest,data);
        Check(DCX.Decompress(dest).AsSpan().SequenceEqual(data),"TPF readback");
    }

    // Preserve independent Kraken blocks. An unknown block layout is recompressed in full by SoulsFormats.
    static int BlockLength(ReadOnlySpan<byte> bytes,int rawLength)
    {
        if(bytes.Length<2 || (bytes[0]&0x8f)!=0x8c || (bytes[1]&127)!=6) return 0;
        if((bytes[0]&64)!=0) return 2+rawLength;
        if(bytes.Length<5) return 0;
        int v=bytes[2]<<16 | bytes[3]<<8 | bytes[4];
        if((v&0x3ffff)==0x3ffff) return v>>18==1?6:0;
        return 6+((bytes[1]&128)!=0?3:0)+(v&0x3ffff);
    }
    static void WriteKraken(string input,string dest,byte[] header,byte[] data,HashSet<int> changed)
    {
        byte[] source=File.ReadAllBytes(input);
        int pos=Header,limit=checked(Header+ReadInt32BigEndian(header.AsSpan(32)));
        var spans=new List<(int Position,int Length)>();
        for(int start=0;start<data.Length;start+=Chunk)
        {
            int size=BlockLength(source.AsSpan(pos,limit-pos),Math.Min(Chunk,data.Length-start));
            if(size<=0 || pos+size>limit)
            {
                Save(dest,DCX.Compress(data,new DCX.DcxKrakCompressionInfo(4)));
                return;
            }
            spans.Add((pos,size)); pos+=size;
        }
        Check(pos==limit,"Trailing Kraken data");
        Directory.CreateDirectory(Path.GetDirectoryName(dest)!);
        using var f=new FileStream(dest,FileMode.CreateNew,FileAccess.Write,FileShare.None);
        f.Position=Header;
        var codec=Oodle.GetOodleCompressor();
        for(int i=0;i<spans.Count;i++)
        {
            var (at,len)=spans[i];
            if(!changed.Contains(i)) f.Write(source,at,len);
            else
            {
                var part=data.AsSpan(i*Chunk,Math.Min(Chunk,data.Length-i*Chunk)).ToArray();
                var bytes=codec.Compress(part,Oodle.OodleLZ_Compressor.OodleLZ_Compressor_Kraken,(Oodle.OodleLZ_CompressionLevel)4);
                Check(BlockLength(bytes,part.Length)==bytes.Length,"Kraken reset");
                f.Write(bytes);
            }
        }
        EndDcx(f,header,data.Length);
    }
}
