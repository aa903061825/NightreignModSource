using System.Security.Cryptography;
using System.Text.Json;
using SoulsFormats;
using SoulsFormats.Cryptography;

static string ShortName(BinderFile file) => Path.GetFileName(
    (file.Name ?? "").Replace('\\', Path.DirectorySeparatorChar).Replace('/', Path.DirectorySeparatorChar));

static List<PARAMDEF> LoadDefs(string directory) => Directory
    .GetFiles(directory, "*.xml", SearchOption.AllDirectories)
    .Select(path => PARAMDEF.XmlDeserialize(path, true, false))
    .ToList();

static void ApplyDef(PARAM param, List<PARAMDEF> defs)
{
    if (param.ApplyRegulationVersionedParamdefCarefully(defs, ulong.MaxValue)) return;
    if (param.ApplyParamdefCarefully(defs)) return;
    foreach (var def in defs)
    {
        if (param.ParamType == def.ParamType &&
            (param.DetectedSize == -1 || param.DetectedSize == def.GetRowSize(ulong.MaxValue)))
        {
            if (def.VersionAware) param.ApplyRegulationVersionedParamdef(def, ulong.MaxValue);
            else param.ApplyParamdef(def);
            return;
        }
    }
    if (param.ApplyRegulationVersionedParamdefSomewhatCarefully(defs, ulong.MaxValue)) return;
    if (param.ApplyParamdefSomewhatCarefully(defs)) return;
    throw new InvalidOperationException($"No compatible PARAMDEF for {param.ParamType}");
}

if (args.Length is < 6 or > 7)
{
    Console.Error.WriteLine("Usage: InspectParamRows <er|nr> <regulation.bin> <paramdef-dir> <param-name> <row-id-csv|*> <output.json> [field-csv]");
    return 2;
}

var key = args[0].ToLowerInvariant() switch
{
    "er" => RegulationDecryptor.RegulationKey.EldenRing,
    "nr" => RegulationDecryptor.RegulationKey.EldenRingNightreign,
    _ => throw new ArgumentException("Game must be er or nr")
};
var regulationPath = Path.GetFullPath(args[1]);
var defsPath = Path.GetFullPath(args[2]);
var paramName = args[3];
var allRows = args[4].Trim() == "*";
var rowIds = allRows ? Array.Empty<long>() : args[4].Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries)
    .Select(long.Parse).ToArray();
var outputPath = Path.GetFullPath(args[5]);
HashSet<string>? selectedFields = args.Length == 7
    ? args[6].Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries)
        .ToHashSet(StringComparer.Ordinal)
    : null;

var regulation = RegulationDecryptor.DecryptBndWithKey(regulationPath, key);
var binderFile = regulation.Files.Single(file =>
    ShortName(file).Equals(paramName + ".param", StringComparison.OrdinalIgnoreCase));
var param = PARAM.Read(binderFile.Bytes);
ApplyDef(param, LoadDefs(defsPath));

var rows = new List<object>();
var selectedRows = allRows ? param.Rows : rowIds.Select(rowId => param.Rows.Single(row => row.ID == rowId)).ToList();
if (selectedFields is not null)
{
    if (selectedFields.Count == 0)
    {
        Console.Error.WriteLine($"ERROR|Param={paramName}|EmptyFieldSelection|Omit the optional field argument to inspect all fields.");
        return 3;
    }

    // Read the applied row layout, not every field in a version-aware XML file:
    // a declared field can be absent from this regulation's physical schema.
    var layoutRow = selectedRows.FirstOrDefault() ?? param.Rows.FirstOrDefault();
    if (layoutRow is null)
    {
        Console.Error.WriteLine($"ERROR|Param={paramName}|CannotVerifyFieldSelection|The table contains no physical rows.");
        return 3;
    }
    var availableFields = layoutRow.Cells.Select(cell => cell.Def.InternalName).ToHashSet(StringComparer.Ordinal);
    var unknownFields = selectedFields.Except(availableFields, StringComparer.Ordinal).OrderBy(field => field, StringComparer.Ordinal).ToArray();
    if (unknownFields.Length != 0)
    {
        Console.Error.WriteLine($"ERROR|Param={paramName}|UnknownRequestedFields={string.Join(',', unknownFields)}|ReportNotWritten={outputPath}");
        return 3;
    }
}
foreach (var row in selectedRows)
{
    rows.Add(new
    {
        id = row.ID,
        name = row.Name,
        cells = row.Cells
            .Where(cell => selectedFields is null || selectedFields.Contains(cell.Def.InternalName))
            .Select(cell => new
            {
                internalName = cell.Def.InternalName,
                displayName = cell.Def.DisplayName,
                value = cell.Value
            }).ToArray()
    });
}

var report = new
{
    schema = "EldenNR.ParamRowInspection.v1",
    game = args[0].ToLowerInvariant(),
    regulation = regulationPath,
    regulationSha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(regulationPath))),
    param = paramName,
    paramType = param.ParamType,
    rows
};
Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
File.WriteAllText(outputPath, JsonSerializer.Serialize(report, new JsonSerializerOptions
{
    WriteIndented = true,
    NumberHandling = System.Text.Json.Serialization.JsonNumberHandling.AllowNamedFloatingPointLiterals
}));
Console.WriteLine($"PASS|Game={args[0]}|Param={paramName}|Rows={rows.Count}|Report={outputPath}");
return 0;
