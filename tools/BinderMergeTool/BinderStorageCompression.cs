using SoulsFormats;
using System.Security.Cryptography;
using System.Text.Json;

// Storage-only change. Runtime consumer compatibility needs a separate game test.
internal static class BinderStorageCompression
{
    private sealed record Member(int Index,int Id,string Name,int Length,byte Flags,string Hash);
    private static string Hash(byte[] b)=>Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
    private static string HashFile(string p) { using var f=File.OpenRead(p);return Convert.ToHexString(SHA256.HashData(f)).ToLowerInvariant(); }
    private static object Header(BND4 b)=>new{b.Unk04,b.Unk05,b.BigEndian,b.BitBigEndian,b.Unicode,b.Version,Format=(int)b.Format,b.Extended,Compression=b.Compression.Type.ToString()};
    private static List<Member> Members(BND4 b)=>b.Files.Select((f,i)=>new Member(i,f.ID,f.Name,f.Bytes.Length,(byte)f.Flags,Hash(f.Bytes))).ToList();
    public static int Run(string input,string output,string report,Func<string,BND4> read)
    {
        input=Path.GetFullPath(input);output=Path.GetFullPath(output);report=Path.GetFullPath(report);
        if(input.Equals(output,StringComparison.OrdinalIgnoreCase)||input.Equals(report,StringComparison.OrdinalIgnoreCase)||output.Equals(report,StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Input, output and report must be distinct.");
        if(File.Exists(output)||File.Exists(report))throw new IOException("Refusing existing output/report.");
        string inputHash=HashFile(input);BND4 binder=read(input);
        if(!Binder.HasCompression(binder.Format))throw new InvalidDataException("Format does not support member compression.");
        string header=JsonSerializer.Serialize(Header(binder));var before=Members(binder);var changed=new List<int>();
        for(int i=0;i<binder.Files.Count;i++)
        {
            BinderFile f=binder.Files[i];
            if(f.Bytes.Length<4096||Binder.IsCompressed(f.Flags))continue;
            f.Flags|=Binder.FileFlags.Compressed;f.CompressionInfo=new DCX.ZlibCompressionInfo();changed.Add(i);
        }
        Directory.CreateDirectory(Path.GetDirectoryName(output)!);Directory.CreateDirectory(Path.GetDirectoryName(report)!);
        string temp=output+".writing";if(File.Exists(temp))throw new IOException("Partial output exists.");
        binder.Write(temp);binder=null!;GC.Collect();GC.WaitForPendingFinalizers();
        BND4 verified=read(temp);var after=Members(verified);var changedSet=changed.ToHashSet();
        if(JsonSerializer.Serialize(Header(verified))!=header||after.Count!=before.Count)throw new InvalidDataException("Container header/count changed.");
        for(int i=0;i<before.Count;i++)
        {
            Member a=before[i],b=after[i];byte expected=(byte)(a.Flags|(changedSet.Contains(i)?1:0));
            if(a.Id!=b.Id||a.Name!=b.Name||a.Length!=b.Length||a.Hash!=b.Hash||b.Flags!=expected)
                throw new InvalidDataException($"Member identity/data/flags changed at index {i}.");
            if(changedSet.Contains(i)&&verified.Files[i].CompressionInfo.Type!=DCX.Type.Zlib)
                throw new InvalidDataException($"Wrong inner codec at member {i}.");
        }
        if(HashFile(input)!=inputHash)throw new InvalidDataException("Source changed during operation.");
        File.Move(temp,output);
        File.WriteAllText(report,JsonSerializer.Serialize(new{
            Schema="EldenNR.BinderStorageCompression.v1",Status="PASS",Input=input,InputSha256=inputHash,
            Output=output,OutputSha256=HashFile(output),OutputBytes=new FileInfo(output).Length,
            MemberCount=before.Count,CompressedMembers=changed,AllDecodedPayloadsEqual=true,
            NamesIdsOrderPreserved=true,HeaderPreserved=true,SourceUnchanged=true,
            RuntimeCompatibility="NOT_ESTABLISHED_BY_FILE_ROUNDTRIP",Members=before
        },new JsonSerializerOptions{WriteIndented=true}));
        Console.WriteLine($"StorageCompression|PASS|Members={before.Count}|Compressed={changed.Count}|Bytes={new FileInfo(output).Length}|{output}");return 0;
    }
}
