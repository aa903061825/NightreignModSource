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

static object ConvertValue(JsonElement value, Type targetType)
{
    if (targetType == typeof(sbyte)) return value.GetSByte();
    if (targetType == typeof(byte)) return value.GetByte();
    if (targetType == typeof(short)) return value.GetInt16();
    if (targetType == typeof(ushort)) return value.GetUInt16();
    if (targetType == typeof(int)) return value.GetInt32();
    if (targetType == typeof(uint)) return value.GetUInt32();
    if (targetType == typeof(long)) return value.GetInt64();
    if (targetType == typeof(ulong)) return value.GetUInt64();
    if (targetType == typeof(float)) return value.GetSingle();
    if (targetType == typeof(double)) return value.GetDouble();
    if (targetType == typeof(bool)) return value.GetBoolean();
    if (targetType == typeof(string)) return value.GetString() ?? "";
    if (targetType == typeof(byte[])) return Convert.FromBase64String(value.GetString() ?? "");
    throw new NotSupportedException($"Unsupported cell value type: {targetType.FullName}");
}

static string Sha256(string path) => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path)));

if (args.Length != 2)
{
    Console.Error.WriteLine("Usage: PatchParamCells <config.json> <report.json>");
    return 2;
}

var configPath = Path.GetFullPath(args[0]);
var reportPath = Path.GetFullPath(args[1]);
using var config = JsonDocument.Parse(File.ReadAllText(configPath));
var root = config.RootElement;
var game = root.GetProperty("game").GetString()!.ToLowerInvariant();
var key = game switch
{
    "er" => RegulationDecryptor.RegulationKey.EldenRing,
    "nr" => RegulationDecryptor.RegulationKey.EldenRingNightreign,
    _ => throw new ArgumentException("game must be er or nr")
};
var input = Path.GetFullPath(root.GetProperty("input").GetString()!);
var output = Path.GetFullPath(root.GetProperty("output").GetString()!);
var defsPath = Path.GetFullPath(root.GetProperty("paramdefDir").GetString()!);
var inputHashBefore = Sha256(input);
var defs = LoadDefs(defsPath);
var regulation = RegulationDecryptor.DecryptBndWithKey(input, key);
var applied = new List<Dictionary<string, object?>>();

foreach (var group in root.GetProperty("patches").EnumerateArray().GroupBy(
    patch => patch.GetProperty("param").GetString()!, StringComparer.OrdinalIgnoreCase))
{
    var binderFile = regulation.Files.Single(file =>
        ShortName(file).Equals(group.Key + ".param", StringComparison.OrdinalIgnoreCase));
    var param = PARAM.Read(binderFile.Bytes);
    ApplyDef(param, defs);
    foreach (var patch in group)
    {
        var rowId = patch.GetProperty("rowId").GetInt64();
        var field = patch.GetProperty("field").GetString()!;
        var matchingRows = param.Rows.Where(candidate => candidate.ID == rowId).ToList();
        int occurrence;
        if (patch.TryGetProperty("occurrence", out var occurrenceElement))
        {
            occurrence = occurrenceElement.GetInt32();
            if (occurrence < 0 || occurrence >= matchingRows.Count)
                throw new InvalidOperationException(
                    $"Occurrence out of range: {group.Key} {rowId} occurrence {occurrence}; found {matchingRows.Count} rows");
        }
        else
        {
            if (matchingRows.Count != 1)
                throw new InvalidOperationException(
                    $"Expected a unique row: {group.Key} {rowId}; found {matchingRows.Count}. Supply zero-based occurrence for duplicate IDs.");
            occurrence = 0;
        }
        var row = matchingRows[occurrence];
        var cell = row.Cells.Single(candidate =>
            candidate.Def.InternalName.Equals(field, StringComparison.Ordinal));
        var expected = ConvertValue(patch.GetProperty("expected"), cell.Value.GetType());
        var replacement = ConvertValue(patch.GetProperty("value"), cell.Value.GetType());
        if (!Equals(cell.Value, expected))
            throw new InvalidOperationException(
                $"Expected value mismatch: {group.Key} {rowId} {field}; expected {expected}, found {cell.Value}");
        cell.Value = replacement;
        applied.Add(new Dictionary<string, object?>
        {
            ["param"] = group.Key,
            ["rowId"] = rowId,
            ["occurrence"] = occurrence,
            ["field"] = field,
            ["before"] = expected,
            ["after"] = replacement
        });
    }
    binderFile.Bytes = param.Write();
}

Directory.CreateDirectory(Path.GetDirectoryName(output)!);
RegulationDecryptor.EncryptRegulationWithKey(output, regulation, key);
if (Sha256(input) != inputHashBefore) throw new InvalidOperationException("Input regulation changed");

var readback = RegulationDecryptor.DecryptBndWithKey(output, key);
foreach (var group in applied.GroupBy(
    item => (string)item["param"]!, StringComparer.OrdinalIgnoreCase))
{
    var paramName = group.Key;
    var binderFile = readback.Files.Single(file =>
        ShortName(file).Equals(paramName + ".param", StringComparison.OrdinalIgnoreCase));
    var param = PARAM.Read(binderFile.Bytes);
    ApplyDef(param, defs);

    foreach (var item in group)
    {
        var rowId = checked((int)(long)item["rowId"]!);
        var occurrence = (int)item["occurrence"]!;
        var field = (string)item["field"]!;
        var matchingRows = param.Rows.Where(candidate => candidate.ID == rowId).ToList();
        if (occurrence < 0 || occurrence >= matchingRows.Count)
            throw new InvalidOperationException(
                $"Readback occurrence missing: {paramName} {rowId} occurrence {occurrence}; found {matchingRows.Count} rows");
        var row = matchingRows[occurrence];
        var cell = row.Cells.Single(candidate =>
            candidate.Def.InternalName.Equals(field, StringComparison.Ordinal));
        if (!Equals(cell.Value, item["after"]))
            throw new InvalidOperationException(
                $"Readback mismatch: {paramName} {rowId} occurrence {occurrence} {field}");
    }
}

var report = new
{
    schema = "EldenNR.ParamCellPatch.v1",
    game,
    config = configPath,
    input,
    inputSha256 = inputHashBefore,
    inputUnchanged = Sha256(input) == inputHashBefore,
    output,
    outputSha256 = Sha256(output),
    patches = applied,
    readbackVerified = true,
    pass = true
};
Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
Console.WriteLine($"PASS|Patches={applied.Count}|Report={reportPath}");
return 0;
