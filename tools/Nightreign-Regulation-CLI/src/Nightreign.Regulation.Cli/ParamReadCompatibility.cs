using Andre.Formats;
using SoulsFormats;

namespace Nightreign.Regulation.Cli;

internal static class ParamReadCompatibility
{
    public static Param Read(Memory<byte> bytes, SchemaCatalog? schemas, ulong version, string paramName)
    {
        Param parsed = Param.ReadIgnoreCompression(bytes);
        if (parsed.Rows.Count != 0)
            return parsed;

        // Andre 2.2.4 derives the offset-type location from the first row's data
        // start. An empty table has no first row, so use the other shipped
        // Smithbox PARAM reader to validate the physical header and type string.
        PARAM physical = PARAM.ReadIgnoreCompression(bytes);
        if (physical.Rows.Count != 0
            || physical.BigEndian != parsed.BigEndian
            || (byte)physical.Format2D != (byte)parsed.Format2D
            || (byte)physical.Format2E != (byte)parsed.Format2E
            || physical.ParamdefDataVersion != parsed.ParamdefDataVersion
            || physical.ParamdefFormatVersion != parsed.ParamdefFormatVersion
            || physical.Unk06 != parsed.Unk06
            || string.IsNullOrWhiteSpace(physical.ParamType))
            throw new ValidationException($"Empty PARAM '{paramName}' has an invalid or inconsistent physical header.");
        if (!string.IsNullOrEmpty(parsed.ParamType)
            && !string.Equals(parsed.ParamType, physical.ParamType, StringComparison.Ordinal))
            throw new ValidationException($"Empty PARAM '{paramName}' type readers disagree: {parsed.ParamType} / {physical.ParamType}.");

        parsed.ParamType = physical.ParamType;
        if (schemas is null)
            return parsed;

        // No row bytes exist to infer a stride. Build the empty typed view from
        // the matching PARAMDEF while preserving every original format field.
        // Saving still uses the unchanged Smithbox writer and fresh-file audit.
        return new Param(schemas.Get(physical.ParamType), physical.BigEndian, version)
        {
            Format2D = parsed.Format2D,
            Format2E = parsed.Format2E,
            ParamdefDataVersion = parsed.ParamdefDataVersion,
            ParamdefFormatVersion = parsed.ParamdefFormatVersion,
            Unk06 = parsed.Unk06,
            ParamType = physical.ParamType
        };
    }
}
