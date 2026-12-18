using SoulsFormats;

namespace Nightreign.Regulation.Cli;

internal sealed class SchemaCatalog
{
    private readonly Dictionary<string, (PARAMDEF Def, string Path)> _byParamType;

    private SchemaCatalog(Dictionary<string, (PARAMDEF Def, string Path)> byParamType)
    {
        _byParamType = byParamType;
    }

    public static SchemaCatalog Load(string directory)
    {
        string full = Path.GetFullPath(directory);
        if (!Directory.Exists(full))
            throw new UsageException($"Schema directory does not exist: {full}");

        string[] files = Directory.GetFiles(full, "*.xml", SearchOption.TopDirectoryOnly);
        if (files.Length == 0)
            throw new UsageException($"Schema directory has no XML definitions: {full}");

        Dictionary<string, (PARAMDEF, string)> defs = new(StringComparer.Ordinal);
        foreach (string file in files.OrderBy(path => path, StringComparer.Ordinal))
        {
            PARAMDEF def = PARAMDEF.XmlDeserialize(file, versionAware: true);
            if (string.IsNullOrWhiteSpace(def.ParamType))
                throw new ValidationException($"Schema has no ParamType: {file}");
            if (!defs.TryAdd(def.ParamType, (def, Path.GetFullPath(file))))
                throw new ValidationException($"Duplicate schema ParamType '{def.ParamType}' in {file}");
        }
        return new SchemaCatalog(defs);
    }

    public PARAMDEF Get(string? paramType)
    {
        if (string.IsNullOrWhiteSpace(paramType) || !_byParamType.TryGetValue(paramType, out var value))
            throw new ValidationException($"No Smithbox NR PARAMDEF found for ParamType '{paramType ?? "<null>"}'.");
        return value.Def;
    }

    public string GetPath(string? paramType)
    {
        if (string.IsNullOrWhiteSpace(paramType) || !_byParamType.TryGetValue(paramType, out var value))
            throw new ValidationException($"No Smithbox NR PARAMDEF found for ParamType '{paramType ?? "<null>"}'.");
        return value.Path;
    }
}
