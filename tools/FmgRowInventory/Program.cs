using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using SoulsFormats;

if (args.Length != 2)
{
    Console.Error.WriteLine("Usage: FmgRowInventory <msgbnd.dcx> <report.json>");
    return 2;
}

string inputPath = Path.GetFullPath(args[0]);
string reportPath = Path.GetFullPath(args[1]);
if (!File.Exists(inputPath))
    throw new FileNotFoundException("Message binder does not exist.", inputPath);

BND4 binder = BND4.Read(inputPath);
var members = new List<object>();
foreach (BinderFile file in binder.Files.OrderBy(file => file.ID))
{
    string shortName = Path.GetFileName(file.Name);
    try
    {
        FMG fmg = FMG.Read(file.Bytes);
        var occurrences = new Dictionary<int, int>();
        var rows = fmg.Entries.Select(entry =>
        {
            int occurrence = occurrences.GetValueOrDefault(entry.ID);
            occurrences[entry.ID] = occurrence + 1;
            return new
            {
                RowId = entry.ID,
                Occurrence = occurrence,
                Text = entry.Text
            };
        }).ToArray();
        members.Add(new
        {
            MemberId = file.ID,
            MemberName = shortName,
            FullName = file.Name,
            Length = file.Bytes.Length,
            Sha256 = Convert.ToHexString(SHA256.HashData(file.Bytes)),
            IsFmg = true,
            RowCount = rows.Length,
            UniqueRowIds = rows.Select(row => row.RowId).Distinct().Count(),
            Rows = rows
        });
    }
    catch
    {
        members.Add(new
        {
            MemberId = file.ID,
            MemberName = shortName,
            FullName = file.Name,
            Length = file.Bytes.Length,
            Sha256 = Convert.ToHexString(SHA256.HashData(file.Bytes)),
            IsFmg = false,
            RowCount = 0,
            UniqueRowIds = 0,
            Rows = Array.Empty<object>()
        });
    }
}

var report = new
{
    Schema = "EldenNR.FmgRowInventory.v1",
    GeneratedAt = DateTimeOffset.Now,
    Input = new
    {
        Path = inputPath,
        Length = new FileInfo(inputPath).Length,
        Sha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(inputPath)))
    },
    Binder = new
    {
        Members = binder.Files.Count,
        FmgMembers = members.Count(member => (bool)member.GetType().GetProperty("IsFmg")!.GetValue(member)!)
    },
    Members = members
};
Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }), new UTF8Encoding(false));
Console.WriteLine($"FmgRowInventory|Members={binder.Files.Count}|FmgMembers={report.Binder.FmgMembers}");
Console.WriteLine($"Report|{reportPath}");
return 0;
