using Andre.Formats;
using SoulsFormats;

namespace Nightreign.Regulation.Cli;

internal static class ParamRowsInspector
{
    public static ParamRowsReport Inspect(RegulationDocument document, string paramName, string schemaDir, int? rowId, bool includeFields = false)
    {
        if (!ulong.TryParse(document.Binder.Version, out ulong version))
            throw new ValidationException($"Binder version '{document.Binder.Version}' is not an unsigned integer.");
        SchemaCatalog schemas = SchemaCatalog.Load(schemaDir);
        BinderFile member = document.GetParamMember(paramName);
        Param param = ParamReadCompatibility.Read(member.Bytes, schemas, version, paramName);
        if (param.AppliedParamdef is null)
            param.ApplyParamdef(schemas.Get(param.ParamType), version, paramName);
        IEnumerable<Param.Row> selected = rowId is null ? param.Rows : param.Rows.Where(row => row.ID == rowId.Value);
        List<Param.Row> rows = selected.ToList();
        if (rowId is not null && rows.Count == 0)
            throw new ValidationException($"Row {rowId.Value} does not exist in {paramName}.");

        return new ParamRowsReport
        {
            Tool = VersionInfo.Current,
            Command = "rows",
            InputPath = document.PathValue,
            InputSha256 = document.FileSha256,
            MemberName = member.Name ?? string.Empty,
            MemberId = member.ID,
            ParamName = paramName,
            ParamType = param.ParamType,
            RowSize = param.RowSize,
            TotalRowCount = param.Rows.Count,
            Rows = rows.Select(row => new ParamRowSnapshot
            {
                Id = row.ID,
                Name = row.Name,
                Fields = rowId is null && !includeFields ? null : param.Columns.ToDictionary(
                    column => column.Def.InternalName,
                    column => (object?)Normalize(column.GetValue(row)),
                    StringComparer.Ordinal)
            }).ToList()
        };
    }

    private static object Normalize(object value)
    {
        if (value is not byte[] bytes)
            return value;
        return new
        {
            length = bytes.Length,
            sha256 = Hashing.BytesSha256(bytes),
            hex = bytes.Length <= 64 ? Convert.ToHexString(bytes).ToLowerInvariant() : null
        };
    }
}
