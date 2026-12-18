using SoulsFormats;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;

static int Usage()
{
    Console.Error.WriteLine("Usage:");
    Console.Error.WriteLine("  BinderMergeTool storagecompress <input.bnd.dcx> <output.bnd.dcx> <report.json>");
    Console.Error.WriteLine("  BinderMergeTool threewayaudit <base.bnd> <mod.bnd> <current.bnd> <report.json>");
    Console.Error.WriteLine("  BinderMergeTool threewaymerge <base.bnd> <mod.bnd> <current.bnd> <out.bnd> <report.json> [policy.json]");
    Console.Error.WriteLine("  BinderMergeTool overlayaudit <mod.bnd> <current.bnd> <report.json>");
    Console.Error.WriteLine("  BinderMergeTool overlaymerge <mod.bnd> <current.bnd> <out.bnd> <report.json> [policy.json]");
    Console.Error.WriteLine("  BinderMergeTool namemerge <author.bnd> <current.bnd> <out.bnd> <report.json> [shortname|fullpath]");
    Console.Error.WriteLine("  BinderMergeTool threewaynameunion <base.bnd> <mod.bnd> <current.bnd> <out.bnd> <report.json> <Current|Mod|Block> [shortname|fullpath]");
    Console.Error.WriteLine("  BinderMergeTool anchornameunion <anchor.bnd> <current.bnd> <out.bnd> <report.json> [shortname|fullpath] [policy.json]");
    Console.Error.WriteLine("  BinderMergeTool upsertmembers <current.bnd> <manifest.json> <out.bnd> <report.json>");
    Console.Error.WriteLine("  BinderMergeTool extractmembers <binder.bnd> <out-dir> <report.json> <short-name> [short-name ...]");
    Console.Error.WriteLine("  BinderMergeTool extractmembersbyname <binder.bnd> <out-dir> <report.json> <shortname|fullpath> <logical-name> [logical-name ...]");
    Console.Error.WriteLine("  BinderMergeTool subsetmembers <binder.bnd> <out.bnd> <report.json> <short-name> [short-name ...]");
    Console.Error.WriteLine("  BinderMergeTool removemembers <binder.bnd> <out.bnd> <report.json> <short-name[@sha256]> [...]");
    Console.Error.WriteLine("  BinderMergeTool renamememberpaths <binder.bnd> <out.bnd> <report.json> <old-token> <new-token>");
    Console.Error.WriteLine("  BinderMergeTool sfxresourceclosure <config.json> <out.ffxbnd.dcx> <report.json>");
    Console.Error.WriteLine("  BinderMergeTool memberhash <binder.bnd> <report.json> <short-name> [short-name ...]");
    Console.Error.WriteLine("  BinderMergeTool memberlist <binder.bnd> <report.json> [shortname|fullpath]");
    Console.Error.WriteLine("  BinderMergeTool fmggrep <message.msgbnd.dcx> <report.json> <text> [text ...]");
    Console.Error.WriteLine("  BinderMergeTool binderinfo <binder.bnd> <report.json>");
    return 2;
}

static int InspectFmgText(string binderPath, string reportPath, IEnumerable<string> terms)
{
    string input = Path.GetFullPath(binderPath);
    string output = Path.GetFullPath(reportPath);
    if (input.Equals(output, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException("Report must differ from the input binder.");
    string[] queries = terms.Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
    if (queries.Length == 0 || queries.Any(string.IsNullOrWhiteSpace))
        throw new InvalidDataException("FMG search requires nonempty text terms.");
    string beforeSha = Sha256Bytes(File.ReadAllBytes(input));
    BND4 binder = ReadBnd4(input);
    var matches = new List<object>();
    int fmgMembers = 0;
    int entries = 0;
    foreach (BinderFile member in binder.Files.Where(file => ShortName(file).EndsWith(".fmg", StringComparison.OrdinalIgnoreCase)))
    {
        FMG fmg = FMG.Read(member.Bytes);
        fmgMembers++;
        var occurrences = new Dictionary<int, int>();
        foreach (FMG.Entry entry in fmg.Entries)
        {
            int occurrence = occurrences.GetValueOrDefault(entry.ID);
            occurrences[entry.ID] = occurrence + 1;
            entries++;
            if (entry.Text is null) continue;
            string[] matched = queries.Where(query => entry.Text.Contains(query, StringComparison.OrdinalIgnoreCase)).ToArray();
            if (matched.Length == 0) continue;
            matches.Add(new { MemberId = member.ID, MemberName = member.Name, EntryId = entry.ID, Occurrence = occurrence, entry.Text, MatchedTerms = matched });
        }
    }
    if (fmgMembers == 0) throw new InvalidDataException("Binder has no FMG members.");
    if (Sha256Bytes(File.ReadAllBytes(input)) != beforeSha)
        throw new InvalidDataException("Input binder changed during inspection.");
    Directory.CreateDirectory(Path.GetDirectoryName(output)!);
    File.WriteAllText(output, JsonSerializer.Serialize(new
    {
        Schema = "EldenNR.BinderMergeTool.FmgTextSearch.v1",
        Input = input, InputSha256 = beforeSha, InputUnchanged = true,
        Queries = queries, FmgMembers = fmgMembers, Entries = entries, Matches = matches
    }, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"FmgTextSearch|Members={fmgMembers}|Entries={entries}|Matches={matches.Count}|Report={output}");
    return 0;
}

static int InspectMembers(string binderPath, string reportPath, IEnumerable<string> requestedNames)
{
    BND4 binder = ReadBnd4(binderPath);
    var requested = requestedNames.ToHashSet(StringComparer.OrdinalIgnoreCase);
    var matches = binder.Files
        .Where(file => requested.Contains(ShortName(file)))
        .Select(file => new
        {
            file.ID,
            Name = ShortName(file),
            FullName = file.Name,
            Length = file.Bytes.Length,
            Sha256 = Sha256Bytes(file.Bytes),
            Flags = (int)file.Flags,
            Compression = file.CompressionInfo?.Type.ToString()
        })
        .OrderBy(file => file.ID)
        .ThenBy(file => file.Name, StringComparer.OrdinalIgnoreCase)
        .ToList();
    var found = matches.Select(match => match.Name).ToHashSet(StringComparer.OrdinalIgnoreCase);
    string[] missing = requested.Where(name => !found.Contains(name)).Order(StringComparer.OrdinalIgnoreCase).ToArray();
    int inversions = binder.Files.Zip(binder.Files.Skip(1), (left, right) => left.ID > right.ID ? 1 : 0).Sum();
    var report = new
    {
        Schema = "EldenNR.BinderMergeTool.MemberHash.v1",
        Binder = new { Path = Path.GetFullPath(binderPath), Sha256 = Sha256File(binderPath), Members = binder.Files.Count, MemberIdInversions = inversions },
        Requested = requested.Order(StringComparer.OrdinalIgnoreCase),
        Matches = matches,
        Missing = missing
    };
    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"MemberHash|Matches={matches.Count}|Missing={missing.Length}|Inversions={inversions}");
    Console.WriteLine($"Report|{reportPath}");
    return missing.Length == 0 ? 0 : 4;
}

static int InspectBinder(string binderPath, string reportPath)
{
    BND4 binder = ReadBnd4(binderPath);
    _ = Index(binder, binderPath);
    int inversions = binder.Files.Zip(binder.Files.Skip(1), (left, right) => left.ID > right.ID ? 1 : 0).Sum();
    var report = new
    {
        Schema = "EldenNR.BinderMergeTool.BinderInfo.v1",
        Binder = new { Path = Path.GetFullPath(binderPath), Sha256 = Sha256File(binderPath), Members = binder.Files.Count, MemberIdInversions = inversions }
    };
    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"BinderInfo|Members={binder.Files.Count}|Inversions={inversions}");
    Console.WriteLine($"Report|{reportPath}");
    return inversions == 0 ? 0 : 5;
}

static int InspectMemberList(string binderPath, string reportPath, string identityMode)
{
    BND4 binder = ReadBnd4(binderPath);
    Func<BinderFile, string> identity = ResolveNameIdentity(identityMode);
    int inversions = binder.Files.Zip(binder.Files.Skip(1), (left, right) => left.ID > right.ID ? 1 : 0).Sum();
    var members = binder.Files
        .Select(file => new
        {
            file.ID,
            Name = ShortName(file),
            FullName = NormalizedFullName(file),
            LogicalIdentity = identity(file),
            Length = file.Bytes.Length,
            Sha256 = Sha256Bytes(file.Bytes),
            Flags = (int)file.Flags,
            Compression = file.CompressionInfo?.Type.ToString()
        })
        .OrderBy(file => file.ID)
        .ThenBy(file => file.FullName, StringComparer.OrdinalIgnoreCase)
        .ToList();
    var duplicateLogicalIdentities = members
        .GroupBy(file => file.LogicalIdentity, StringComparer.OrdinalIgnoreCase)
        .Where(group => group.Count() > 1)
        .Select(group => new
        {
            LogicalIdentity = group.Key,
            Count = group.Count(),
            DistinctHashes = group.Select(file => file.Sha256).Distinct(StringComparer.OrdinalIgnoreCase).Order().ToArray(),
            Members = group.Select(file => new { file.ID, file.FullName, file.Sha256 }).ToArray()
        })
        .OrderBy(group => group.LogicalIdentity, StringComparer.OrdinalIgnoreCase)
        .ToList();
    var report = new
    {
        Schema = "EldenNR.BinderMergeTool.MemberList.v1",
        LogicalIdentityMode = identityMode.ToLowerInvariant(),
        Binder = new
        {
            Path = Path.GetFullPath(binderPath),
            Sha256 = Sha256File(binderPath),
            Members = members.Count,
            LogicalIdentities = members.Select(file => file.LogicalIdentity).Distinct(StringComparer.OrdinalIgnoreCase).Count(),
            MemberIdInversions = inversions
        },
        Members = members,
        DuplicateLogicalIdentities = duplicateLogicalIdentities
    };
    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"MemberList|Members={members.Count}|LogicalIdentities={report.Binder.LogicalIdentities}|DuplicateLogicalIdentities={duplicateLogicalIdentities.Count}|Inversions={inversions}");
    Console.WriteLine($"Report|{reportPath}");
    return inversions == 0 ? 0 : 5;
}

static string ShortName(BinderFile file)
{
    return Path.GetFileName((file.Name ?? string.Empty)
        .Replace('\\', Path.DirectorySeparatorChar)
        .Replace('/', Path.DirectorySeparatorChar));
}

static string NormalizedFullName(BinderFile file)
{
    return (file.Name ?? string.Empty).Replace('/', '\\');
}

static int RenameMemberPaths(string inputPath, string outputPath, string reportPath, string oldToken, string newToken)
{
    inputPath = Path.GetFullPath(inputPath);
    outputPath = Path.GetFullPath(outputPath);
    reportPath = Path.GetFullPath(reportPath);
    if (string.Equals(inputPath, outputPath, StringComparison.OrdinalIgnoreCase))
    {
        throw new InvalidOperationException("Input and output paths must be different.");
    }
    if (string.IsNullOrWhiteSpace(oldToken) || string.IsNullOrWhiteSpace(newToken)
        || oldToken.Equals(newToken, StringComparison.OrdinalIgnoreCase))
    {
        throw new ArgumentException("renamememberpaths requires distinct nonempty old/new tokens.");
    }

    BND4 binder = ReadBnd4(inputPath);
    var before = binder.Files.Select(CloneFile).ToArray();
    var changes = new List<object>();
    foreach (BinderFile file in binder.Files)
    {
        string oldName = file.Name ?? string.Empty;
        string newName = Regex.Replace(oldName, Regex.Escape(oldToken), newToken, RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        if (newName.Equals(oldName, StringComparison.Ordinal))
        {
            continue;
        }
        file.Name = newName;
        changes.Add(new
        {
            file.ID,
            OldFullName = oldName,
            NewFullName = newName,
            Sha256 = Sha256Bytes(file.Bytes),
        });
    }
    if (changes.Count == 0)
    {
        throw new KeyNotFoundException($"No binder member path contained token '{oldToken}'.");
    }
    var duplicateNames = binder.Files
        .GroupBy(NormalizedFullName, StringComparer.OrdinalIgnoreCase)
        .Where(group => group.Count() > 1)
        .Select(group => group.Key)
        .ToArray();
    if (duplicateNames.Length != 0)
    {
        throw new InvalidDataException($"Renamed member paths would create duplicate names: {string.Join(',', duplicateNames)}");
    }

    binder.Files = binder.Files.OrderBy(file => file.ID).ToList();
    Directory.CreateDirectory(Path.GetDirectoryName(outputPath)!);
    binder.Write(outputPath);
    BND4 readback = ReadBnd4(outputPath);
    if (readback.Files.Count != binder.Files.Count)
    {
        throw new InvalidDataException($"Readback member count mismatch: {readback.Files.Count}/{binder.Files.Count}.");
    }
    for (int index = 0; index < binder.Files.Count; index++)
    {
        BinderFile expected = binder.Files[index];
        BinderFile actual = readback.Files[index];
        if (expected.ID != actual.ID
            || !NormalizedFullName(expected).Equals(NormalizedFullName(actual), StringComparison.Ordinal)
            || expected.Flags != actual.Flags
            || expected.CompressionInfo?.Type != actual.CompressionInfo?.Type
            || !expected.Bytes.SequenceEqual(actual.Bytes))
        {
            throw new InvalidDataException($"Readback mismatch at member index {index}, ID {expected.ID}.");
        }
    }
    int inversions = readback.Files.Zip(readback.Files.Skip(1), (left, right) => left.ID > right.ID ? 1 : 0).Sum();
    if (inversions != 0)
    {
        throw new InvalidDataException($"Renamed binder has {inversions} member-ID inversions.");
    }

    var report = new
    {
        Schema = "EldenNR.BinderMergeTool.RenameMemberPaths.v1",
        Input = new { Path = inputPath, Sha256 = Sha256File(inputPath), Members = before.Length },
        Output = new { Path = outputPath, Sha256 = Sha256File(outputPath), Members = readback.Files.Count },
        OldToken = oldToken,
        NewToken = newToken,
        RenamedMembers = changes,
        MemberIdInversions = inversions,
        ReadbackVerified = true,
    };
    Directory.CreateDirectory(Path.GetDirectoryName(reportPath)!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"RenameMemberPaths|Renamed={changes.Count}|Members={readback.Files.Count}|Inversions={inversions}|Readback=PASS");
    Console.WriteLine($"Report|{reportPath}");
    Console.WriteLine($"Wrote|{outputPath}");
    return 0;
}

static Func<BinderFile, string> ResolveNameIdentity(string identityMode)
{
    if (identityMode.Equals("shortname", StringComparison.OrdinalIgnoreCase))
    {
        return ShortName;
    }
    if (identityMode.Equals("fullpath", StringComparison.OrdinalIgnoreCase))
    {
        return NormalizedFullName;
    }
    throw new InvalidDataException($"Unsupported name identity mode '{identityMode}'. Expected shortname or fullpath.");
}

static (int Id, string Name) Key(BinderFile file)
{
    return (file.ID, ShortName(file).ToLowerInvariant());
}

static string Sha256Bytes(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes));

static string Sha256File(string path)
{
    using var stream = File.OpenRead(path);
    return Convert.ToHexString(SHA256.HashData(stream));
}

static BND4 ReadBnd4(string path)
{
    try
    {
        return BND4.Read(path);
    }
    catch (InvalidDataException)
    {
        byte[] decompressed = DCX.Decompress(path, out DCX.CompressionInfo compression);
        if (decompressed.Length < 0x40 ||
            decompressed[0] != (byte)'B' || decompressed[1] != (byte)'N' ||
            decompressed[2] != (byte)'D' || decompressed[3] != (byte)'4' ||
            decompressed[0x32] != 4)
            throw;

        byte[] normalizedHeader = decompressed.ToArray();
        normalizedHeader[0x32] = 0;
        Array.Clear(normalizedHeader, 0x38, 8);
        BND4 result = BND4.Read(normalizedHeader);
        result.Compression = compression;
        return result;
    }
}

static BinderFile CloneFile(BinderFile source)
{
    return new BinderFile(source.Flags, source.ID, source.Name, source.Bytes.ToArray())
    {
        CompressionInfo = source.CompressionInfo,
    };
}

static Dictionary<(int Id, string Name), BinderFile> Index(BND4 binder, string label)
{
    var result = new Dictionary<(int Id, string Name), BinderFile>();
    foreach (var file in binder.Files)
    {
        var key = Key(file);
        if (!result.TryAdd(key, file))
        {
            throw new InvalidDataException($"Duplicate binder member key in {label}: {key.Id}|{key.Name}");
        }
    }
    return result;
}

static Dictionary<string, List<BinderFile>> IndexByIdentity(BND4 binder, Func<BinderFile, string> identity)
{
    return binder.Files
        .GroupBy(identity, StringComparer.OrdinalIgnoreCase)
        .ToDictionary(
            group => group.Key,
            group => group.OrderBy(file => file.ID).ThenBy(file => file.Name, StringComparer.OrdinalIgnoreCase).ToList(),
            StringComparer.OrdinalIgnoreCase);
}

static int CountIdInversions(IReadOnlyList<BinderFile> files)
{
    return files.Zip(files.Skip(1), (left, right) => left.ID > right.ID ? 1 : 0).Sum();
}

static string[] DistinctHashes(IEnumerable<BinderFile> files)
{
    return files.Select(file => Sha256Bytes(file.Bytes)).Distinct(StringComparer.OrdinalIgnoreCase).Order().ToArray();
}

static int NameMerge(string authorPath, string currentPath, string outputPath, string reportPath, string identityMode)
{
    BND4 author = ReadBnd4(authorPath);
    BND4 current = ReadBnd4(currentPath);
    Func<BinderFile, string> identity = ResolveNameIdentity(identityMode);
    var authorByName = IndexByIdentity(author, identity);
    var currentByName = IndexByIdentity(current, identity);
    var conflicts = new List<object>();
    var operations = new List<object>();

    foreach (var pair in authorByName.OrderBy(pair => pair.Key, StringComparer.OrdinalIgnoreCase))
    {
        string[] hashes = DistinctHashes(pair.Value);
        if (hashes.Length > 1)
        {
            conflicts.Add(new
            {
                Kind = "AuthorNameHasDifferentBytes",
                Name = pair.Key,
                Members = pair.Value.Select(file => new { file.ID, file.Name, Sha256 = Sha256Bytes(file.Bytes) })
            });
        }
    }

    var result = new List<BinderFile>();
    var usedIds = new HashSet<int>();
    int authorReplaced = 0;
    int authorAlreadyPresent = 0;
    int authorAdded = 0;
    int duplicateMembersRemoved = 0;
    int currentOnlyNames = 0;

    foreach (var pair in currentByName.OrderBy(pair => pair.Value[0].ID).ThenBy(pair => pair.Key, StringComparer.OrdinalIgnoreCase))
    {
        string name = pair.Key;
        List<BinderFile> currentFiles = pair.Value;
        BinderFile currentCanonical = currentFiles[0];

        if (authorByName.TryGetValue(name, out List<BinderFile>? authorFiles))
        {
            BinderFile authorCanonical = authorFiles[0];
            var merged = CloneFile(authorCanonical);
            merged.ID = currentCanonical.ID;
            result.Add(merged);
            usedIds.Add(merged.ID);
            duplicateMembersRemoved += currentFiles.Count - 1;
            bool alreadyPresent = currentFiles.Count == 1 && currentCanonical.Bytes.SequenceEqual(authorCanonical.Bytes);
            if (alreadyPresent)
            {
                authorAlreadyPresent++;
            }
            else
            {
                authorReplaced++;
            }
            operations.Add(new
            {
                Kind = alreadyPresent ? "AuthorAlreadyPresent" : "AuthorReplace",
                Name = name,
                OutputId = merged.ID,
                AuthorId = authorCanonical.ID,
                CurrentIds = currentFiles.Select(file => file.ID).ToArray(),
                RemovedCurrentDuplicates = currentFiles.Count - 1,
                BeforeSha256 = DistinctHashes(currentFiles),
                AfterSha256 = Sha256Bytes(authorCanonical.Bytes)
            });
            continue;
        }

        string[] currentHashes = DistinctHashes(currentFiles);
        if (currentHashes.Length > 1)
        {
            conflicts.Add(new
            {
                Kind = "CurrentOnlyNameHasDifferentBytes",
                Name = name,
                Members = currentFiles.Select(file => new { file.ID, file.Name, Sha256 = Sha256Bytes(file.Bytes) })
            });
            continue;
        }

        result.Add(CloneFile(currentCanonical));
        usedIds.Add(currentCanonical.ID);
        currentOnlyNames++;
        duplicateMembersRemoved += currentFiles.Count - 1;
        if (currentFiles.Count > 1)
        {
            operations.Add(new
            {
                Kind = "CollapseIdenticalCurrentDuplicates",
                Name = name,
                OutputId = currentCanonical.ID,
                RemovedIds = currentFiles.Skip(1).Select(file => file.ID).ToArray(),
                Sha256 = currentHashes[0]
            });
        }
    }

    int nextId = Math.Max(
        current.Files.Count == 0 ? -1 : current.Files.Max(file => file.ID),
        author.Files.Count == 0 ? -1 : author.Files.Max(file => file.ID)) + 1;
    foreach (var pair in authorByName
        .Where(pair => !currentByName.ContainsKey(pair.Key))
        .OrderBy(pair => pair.Value[0].ID)
        .ThenBy(pair => pair.Key, StringComparer.OrdinalIgnoreCase))
    {
        BinderFile source = pair.Value[0];
        int assignedId = source.ID;
        if (!usedIds.Add(assignedId))
        {
            while (!usedIds.Add(nextId))
            {
                nextId++;
            }
            assignedId = nextId++;
        }
        var added = CloneFile(source);
        added.ID = assignedId;
        result.Add(added);
        authorAdded++;
        operations.Add(new
        {
            Kind = "AuthorAdd",
            Name = pair.Key,
            AuthorId = source.ID,
            OutputId = assignedId,
            Sha256 = Sha256Bytes(source.Bytes)
        });
    }

    current.Files = result
        .OrderBy(file => file.ID)
        .ThenBy(identity, StringComparer.OrdinalIgnoreCase)
        .ToList();
    int inversions = CountIdInversions(current.Files);
    if (inversions != 0)
    {
        throw new InvalidDataException($"Name merge member ID sort failed with {inversions} inversions.");
    }

    var report = new Dictionary<string, object?>
    {
        ["Schema"] = "EldenNR.BinderMergeTool.NameMerge.v2",
        ["LogicalIdentityMode"] = identityMode.ToLowerInvariant(),
        ["Author"] = new { Path = Path.GetFullPath(authorPath), Sha256 = Sha256File(authorPath), Members = author.Files.Count, LogicalNames = authorByName.Count },
        ["Current"] = new { Path = Path.GetFullPath(currentPath), Sha256 = Sha256File(currentPath), Members = ReadBnd4(currentPath).Files.Count, LogicalNames = currentByName.Count },
        ["Output"] = new { Path = Path.GetFullPath(outputPath) },
        ["Totals"] = new { AuthorReplaced = authorReplaced, AuthorAlreadyPresent = authorAlreadyPresent, AuthorAdded = authorAdded, CurrentOnlyNames = currentOnlyNames, DuplicateMembersRemoved = duplicateMembersRemoved, Conflicts = conflicts.Count },
        ["MemberIdInversions"] = inversions,
        ["Operations"] = operations,
        ["Conflicts"] = conflicts
    };

    if (conflicts.Count == 0)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(outputPath))!);
        current.Write(outputPath);
        BND4 verified = ReadBnd4(outputPath);
        int verifiedInversions = CountIdInversions(verified.Files);
        var duplicateNames = IndexByIdentity(verified, identity).Where(pair => pair.Value.Count > 1).Select(pair => pair.Key).Order(StringComparer.OrdinalIgnoreCase).ToArray();
        if (verifiedInversions != 0 || verified.Files.Count != current.Files.Count || duplicateNames.Length != 0)
        {
            throw new InvalidDataException($"Written name merge verification failed: members={verified.Files.Count}/{current.Files.Count}, inversions={verifiedInversions}, duplicateNames={duplicateNames.Length}.");
        }
        report["Output"] = new { Path = Path.GetFullPath(outputPath), Sha256 = Sha256File(outputPath), Members = verified.Files.Count, LogicalNames = IndexByIdentity(verified, identity).Count, MemberIdInversions = verifiedInversions };
    }

    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"NameMerge|Replaced={authorReplaced}|Already={authorAlreadyPresent}|Added={authorAdded}|DuplicatesRemoved={duplicateMembersRemoved}|Conflicts={conflicts.Count}|Inversions={inversions}");
    Console.WriteLine($"Report|{reportPath}");
    if (conflicts.Count == 0)
    {
        Console.WriteLine($"Wrote|{outputPath}");
    }
    return conflicts.Count == 0 ? 0 : 3;
}

static int ThreeWayNameUnion(
    string basePath,
    string modPath,
    string currentPath,
    string outputPath,
    string reportPath,
    string conflictChoice,
    string identityMode)
{
    if (!new[] { "Current", "Mod", "Block" }.Contains(conflictChoice, StringComparer.OrdinalIgnoreCase))
        throw new InvalidDataException($"Unsupported conflict choice '{conflictChoice}'. Expected Current, Mod, or Block.");

    BND4 baseBinder = ReadBnd4(basePath);
    BND4 modBinder = ReadBnd4(modPath);
    BND4 currentBinder = ReadBnd4(currentPath);
    Func<BinderFile, string> identity = ResolveNameIdentity(identityMode);
    var baseGroups = IndexByIdentity(baseBinder, identity);
    var modGroups = IndexByIdentity(modBinder, identity);
    var currentGroups = IndexByIdentity(currentBinder, identity);
    var conflicts = new List<object>();
    var operations = new List<object>();

    Dictionary<string, BinderFile> Canonicalize(Dictionary<string, List<BinderFile>> groups, string label)
    {
        var canonical = new Dictionary<string, BinderFile>(StringComparer.OrdinalIgnoreCase);
        foreach (var pair in groups.OrderBy(pair => pair.Key, StringComparer.OrdinalIgnoreCase))
        {
            string[] hashes = DistinctHashes(pair.Value);
            if (hashes.Length > 1)
            {
                conflicts.Add(new
                {
                    Kind = $"Ambiguous{label}LogicalIdentity",
                    Name = pair.Key,
                    Members = pair.Value.Select(file => new { file.ID, file.Name, Sha256 = Sha256Bytes(file.Bytes) })
                });
                continue;
            }
            canonical[pair.Key] = pair.Value[0];
        }
        return canonical;
    }

    var baseByName = Canonicalize(baseGroups, "Base");
    var modByName = Canonicalize(modGroups, "Mod");
    var currentByName = Canonicalize(currentGroups, "Current");
    int ambiguousConflicts = conflicts.Count;
    var result = new List<BinderFile>();
    var usedIds = new HashSet<int>();
    int appliedMod = 0;
    int alreadyApplied = 0;
    int modUnchanged = 0;
    int modAdded = 0;
    int currentOnly = 0;
    int resolvedCurrent = 0;
    int resolvedMod = 0;
    int duplicateMembersRemoved =
        baseGroups.Values.Sum(files => Math.Max(0, files.Count - 1)) +
        modGroups.Values.Sum(files => Math.Max(0, files.Count - 1)) +
        currentGroups.Values.Sum(files => Math.Max(0, files.Count - 1));

    foreach (var pair in currentByName
        .OrderBy(pair => pair.Value.ID)
        .ThenBy(pair => pair.Key, StringComparer.OrdinalIgnoreCase))
    {
        string name = pair.Key;
        BinderFile currentFile = pair.Value;
        BinderFile chosen = currentFile;
        string operationKind;

        if (!modByName.TryGetValue(name, out BinderFile? modFile))
        {
            currentOnly++;
            operationKind = "PreserveCurrentOnly";
        }
        else if (currentFile.Bytes.SequenceEqual(modFile.Bytes))
        {
            alreadyApplied++;
            operationKind = "AlreadyApplied";
        }
        else
        {
            bool hasBase = baseByName.TryGetValue(name, out BinderFile? baseFile);
            bool modChanged = !hasBase || !modFile.Bytes.SequenceEqual(baseFile!.Bytes);
            bool currentChanged = !hasBase || !currentFile.Bytes.SequenceEqual(baseFile!.Bytes);
            if (!modChanged)
            {
                modUnchanged++;
                operationKind = "PreserveCurrentModUnchanged";
            }
            else if (hasBase && !currentChanged)
            {
                chosen = modFile;
                appliedMod++;
                operationKind = "ApplyModChange";
            }
            else
            {
                string kind = hasBase ? "ChangedNameCollision" : "AddedNameCollision";
                string choice = conflictChoice.Equals("Current", StringComparison.OrdinalIgnoreCase)
                    ? "Current"
                    : conflictChoice.Equals("Mod", StringComparison.OrdinalIgnoreCase) ? "Mod" : "Block";
                conflicts.Add(new
                {
                    Kind = kind,
                    Name = name,
                    BaseSha256 = hasBase ? Sha256Bytes(baseFile!.Bytes) : null,
                    ModSha256 = Sha256Bytes(modFile.Bytes),
                    CurrentSha256 = Sha256Bytes(currentFile.Bytes),
                    Choice = choice
                });
                if (choice == "Mod")
                {
                    chosen = modFile;
                    resolvedMod++;
                    operationKind = "ResolveMod";
                }
                else
                {
                    resolvedCurrent++;
                    operationKind = choice == "Current" ? "ResolveCurrent" : "BlockedConflict";
                }
            }
        }

        var outputFile = CloneFile(chosen);
        outputFile.ID = currentFile.ID;
        result.Add(outputFile);
        usedIds.Add(outputFile.ID);
        operations.Add(new
        {
            Kind = operationKind,
            Name = name,
            OutputId = outputFile.ID,
            OutputSha256 = Sha256Bytes(outputFile.Bytes)
        });
    }

    int nextId = Math.Max(
        currentBinder.Files.Count == 0 ? -1 : currentBinder.Files.Max(file => file.ID),
        modBinder.Files.Count == 0 ? -1 : modBinder.Files.Max(file => file.ID)) + 1;
    foreach (var pair in modByName
        .Where(pair => !currentByName.ContainsKey(pair.Key))
        .OrderBy(pair => pair.Value.ID)
        .ThenBy(pair => pair.Key, StringComparer.OrdinalIgnoreCase))
    {
        BinderFile source = pair.Value;
        int assignedId = source.ID;
        if (!usedIds.Add(assignedId))
        {
            while (!usedIds.Add(nextId)) nextId++;
            assignedId = nextId++;
        }
        var added = CloneFile(source);
        added.ID = assignedId;
        result.Add(added);
        modAdded++;
        operations.Add(new
        {
            Kind = "AddModLogicalIdentity",
            Name = pair.Key,
            ModId = source.ID,
            OutputId = assignedId,
            OutputSha256 = Sha256Bytes(source.Bytes)
        });
    }

    currentBinder.Files = result
        .OrderBy(file => file.ID)
        .ThenBy(identity, StringComparer.OrdinalIgnoreCase)
        .ToList();
    int inversions = CountIdInversions(currentBinder.Files);
    int unresolvedConflicts = ambiguousConflicts + (conflictChoice.Equals("Block", StringComparison.OrdinalIgnoreCase)
        ? conflicts.Count - ambiguousConflicts
        : 0);
    var report = new Dictionary<string, object?>
    {
        ["Schema"] = "EldenNR.BinderMergeTool.ThreeWayNameUnion.v1",
        ["LogicalIdentityMode"] = identityMode.ToLowerInvariant(),
        ["ConflictChoice"] = conflictChoice,
        ["Base"] = new { Path = Path.GetFullPath(basePath), Sha256 = Sha256File(basePath), Members = baseBinder.Files.Count, LogicalNames = baseGroups.Count },
        ["Mod"] = new { Path = Path.GetFullPath(modPath), Sha256 = Sha256File(modPath), Members = modBinder.Files.Count, LogicalNames = modGroups.Count },
        ["Current"] = new { Path = Path.GetFullPath(currentPath), Sha256 = Sha256File(currentPath), Members = ReadBnd4(currentPath).Files.Count, LogicalNames = currentGroups.Count },
        ["Output"] = new { Path = Path.GetFullPath(outputPath) },
        ["Totals"] = new
        {
            AppliedMod = appliedMod,
            AlreadyApplied = alreadyApplied,
            ModUnchanged = modUnchanged,
            ModAdded = modAdded,
            CurrentOnly = currentOnly,
            ResolvedCurrent = resolvedCurrent,
            ResolvedMod = resolvedMod,
            DuplicateMembersRemoved = duplicateMembersRemoved,
            UnresolvedConflicts = unresolvedConflicts
        },
        ["MemberIdInversions"] = inversions,
        ["Operations"] = operations,
        ["Conflicts"] = conflicts
    };

    if (inversions != 0)
        throw new InvalidDataException($"Three-way name union member ID sort failed with {inversions} inversions.");
    if (unresolvedConflicts == 0)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(outputPath))!);
        currentBinder.Write(outputPath);
        BND4 verified = ReadBnd4(outputPath);
        int verifiedInversions = CountIdInversions(verified.Files);
        string[] duplicateNames = IndexByIdentity(verified, identity)
            .Where(pair => pair.Value.Count > 1)
            .Select(pair => pair.Key)
            .Order(StringComparer.OrdinalIgnoreCase)
            .ToArray();
        if (verifiedInversions != 0 || verified.Files.Count != currentBinder.Files.Count || duplicateNames.Length != 0)
            throw new InvalidDataException($"Written three-way name union verification failed: members={verified.Files.Count}/{currentBinder.Files.Count}, inversions={verifiedInversions}, duplicateNames={duplicateNames.Length}.");
        report["Output"] = new
        {
            Path = Path.GetFullPath(outputPath),
            Sha256 = Sha256File(outputPath),
            Members = verified.Files.Count,
            LogicalNames = IndexByIdentity(verified, identity).Count,
            MemberIdInversions = verifiedInversions
        };
    }

    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"ThreeWayNameUnion|Applied={appliedMod}|Added={modAdded}|Already={alreadyApplied}|ResolvedCurrent={resolvedCurrent}|ResolvedMod={resolvedMod}|Unresolved={unresolvedConflicts}|Inversions={inversions}");
    Console.WriteLine($"Report|{reportPath}");
    if (unresolvedConflicts == 0) Console.WriteLine($"Wrote|{outputPath}");
    return unresolvedConflicts == 0 ? 0 : 3;
}

static int AnchorNameUnion(
    string anchorPath,
    string currentPath,
    string outputPath,
    string reportPath,
    string identityMode,
    string? policyPath)
{
    BND4 anchorBinder = ReadBnd4(anchorPath);
    BND4 currentBinder = ReadBnd4(currentPath);
    Func<BinderFile, string> identity = ResolveNameIdentity(identityMode);
    string anchorSha256 = Sha256File(anchorPath);
    string currentSha256 = Sha256File(currentPath);
    using JsonDocument? policyDocument = policyPath == null ? null : JsonDocument.Parse(File.ReadAllText(policyPath));
    JsonElement? policyRoot = policyDocument?.RootElement;
    JsonElement[] sameNameRules = Array.Empty<JsonElement>();
    JsonElement[] relocationRules = Array.Empty<JsonElement>();
    bool[] sameNameRuleUsed = Array.Empty<bool>();
    bool[] relocationRuleUsed = Array.Empty<bool>();
    if (policyRoot is JsonElement root)
    {
        string schema = root.GetProperty("Schema").GetString() ?? string.Empty;
        if (!schema.Equals("EldenNR.BinderMergeTool.AnchorNameUnionPolicy.v1", StringComparison.Ordinal))
            throw new InvalidDataException($"Unsupported anchor-name-union policy schema '{schema}'.");
        string expectedAnchor = root.GetProperty("ExpectedAnchorSha256").GetString() ?? string.Empty;
        string expectedCurrent = root.GetProperty("ExpectedCurrentSha256").GetString() ?? string.Empty;
        string expectedIdentityMode = root.GetProperty("IdentityMode").GetString() ?? string.Empty;
        if (!expectedAnchor.Equals(anchorSha256, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"Anchor policy hash mismatch. Expected {expectedAnchor}, got {anchorSha256}.");
        if (!expectedCurrent.Equals(currentSha256, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"Current policy hash mismatch. Expected {expectedCurrent}, got {currentSha256}.");
        if (!expectedIdentityMode.Equals(identityMode, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"Anchor policy identity mode mismatch. Expected {expectedIdentityMode}, got {identityMode}.");
        sameNameRules = root.TryGetProperty("SameNameRules", out JsonElement sameNameElement)
            ? sameNameElement.EnumerateArray().ToArray()
            : Array.Empty<JsonElement>();
        relocationRules = root.TryGetProperty("RelocationRules", out JsonElement relocationElement)
            ? relocationElement.EnumerateArray().ToArray()
            : Array.Empty<JsonElement>();
        sameNameRuleUsed = new bool[sameNameRules.Length];
        relocationRuleUsed = new bool[relocationRules.Length];
    }
    var anchorGroups = IndexByIdentity(anchorBinder, identity);
    var currentGroups = IndexByIdentity(currentBinder, identity);
    var conflicts = new List<object>();
    var operations = new List<object>();
    var resolutions = new List<object>();

    Dictionary<string, BinderFile> Canonicalize(Dictionary<string, List<BinderFile>> groups, string label)
    {
        var canonical = new Dictionary<string, BinderFile>(StringComparer.OrdinalIgnoreCase);
        foreach (var pair in groups.OrderBy(pair => pair.Key, StringComparer.OrdinalIgnoreCase))
        {
            if (pair.Value.Count != 1)
            {
                conflicts.Add(new
                {
                    Kind = $"Duplicate{label}LogicalIdentity",
                    Name = pair.Key,
                    Members = pair.Value.Select(file => new { file.ID, FullName = NormalizedFullName(file), Sha256 = Sha256Bytes(file.Bytes) })
                });
                continue;
            }
            canonical[pair.Key] = pair.Value[0];
        }
        return canonical;
    }

    var anchorByName = Canonicalize(anchorGroups, "Anchor");
    var currentByName = Canonicalize(currentGroups, "Current");
    var anchorIds = anchorBinder.Files.GroupBy(file => file.ID).ToDictionary(group => group.Key, group => group.ToList());
    foreach (var pair in anchorIds.Where(pair => pair.Value.Count != 1))
    {
        conflicts.Add(new
        {
            Kind = "DuplicateAnchorMemberId",
            Id = pair.Key,
            Members = pair.Value.Select(file => new { Name = identity(file), FullName = NormalizedFullName(file), Sha256 = Sha256Bytes(file.Bytes) })
        });
    }

    var result = anchorBinder.Files.Select(CloneFile).ToList();
    var expectedAnchorByName = anchorByName.ToDictionary(pair => pair.Key, pair => CloneFile(pair.Value), StringComparer.OrdinalIgnoreCase);
    var expectedCurrentOnlyIds = new Dictionary<string, int>(StringComparer.OrdinalIgnoreCase);
    var usedIds = result.Select(file => file.ID).ToHashSet();
    int anchoredSame = 0;
    int currentOnlyAdded = 0;
    int currentOnlyIdCollisions = 0;
    int sameNameByteConflicts = 0;
    int resolvedAnchorBytes = 0;
    int resolvedCurrentBytesAtAnchorId = 0;
    int relocatedCurrentOnly = 0;

    int FindSameNameRule(string name, BinderFile anchorFile, BinderFile currentFile)
    {
        var matches = sameNameRules.Select((rule, index) => (rule, index)).Where(item =>
        {
            JsonElement rule = item.rule;
            return rule.GetProperty("Kind").GetString()?.Equals("AnchorNameDifferentBytes", StringComparison.Ordinal) == true
                && rule.GetProperty("Name").GetString()?.Equals(name, StringComparison.OrdinalIgnoreCase) == true
                && rule.GetProperty("AnchorId").GetInt32() == anchorFile.ID
                && rule.GetProperty("CurrentId").GetInt32() == currentFile.ID
                && rule.GetProperty("AnchorSha256").GetString()?.Equals(Sha256Bytes(anchorFile.Bytes), StringComparison.OrdinalIgnoreCase) == true
                && rule.GetProperty("CurrentSha256").GetString()?.Equals(Sha256Bytes(currentFile.Bytes), StringComparison.OrdinalIgnoreCase) == true;
        }).ToArray();
        if (matches.Length > 1)
            throw new InvalidDataException($"Duplicate exact same-name policy rules for {name}.");
        return matches.Length == 1 ? matches[0].index : -1;
    }

    int FindRelocationRule(string name, BinderFile currentFile, BinderFile occupying)
    {
        var matches = relocationRules.Select((rule, index) => (rule, index)).Where(item =>
        {
            JsonElement rule = item.rule;
            return rule.GetProperty("Kind").GetString()?.Equals("CurrentOnlyIdCollidesWithAnchor", StringComparison.Ordinal) == true
                && rule.GetProperty("CurrentName").GetString()?.Equals(name, StringComparison.OrdinalIgnoreCase) == true
                && rule.GetProperty("CurrentId").GetInt32() == currentFile.ID
                && rule.GetProperty("CurrentSha256").GetString()?.Equals(Sha256Bytes(currentFile.Bytes), StringComparison.OrdinalIgnoreCase) == true
                && rule.GetProperty("AnchorName").GetString()?.Equals(identity(occupying), StringComparison.OrdinalIgnoreCase) == true
                && rule.GetProperty("AnchorSha256").GetString()?.Equals(Sha256Bytes(occupying.Bytes), StringComparison.OrdinalIgnoreCase) == true;
        }).ToArray();
        if (matches.Length > 1)
            throw new InvalidDataException($"Duplicate exact relocation policy rules for {name} at current ID {currentFile.ID}.");
        return matches.Length == 1 ? matches[0].index : -1;
    }

    foreach (var pair in currentByName.OrderBy(pair => pair.Value.ID).ThenBy(pair => pair.Key, StringComparer.OrdinalIgnoreCase))
    {
        string name = pair.Key;
        BinderFile currentFile = pair.Value;
        if (anchorByName.TryGetValue(name, out BinderFile? anchorFile))
        {
            if (!anchorFile.Bytes.SequenceEqual(currentFile.Bytes))
            {
                sameNameByteConflicts++;
                int ruleIndex = FindSameNameRule(name, anchorFile, currentFile);
                if (ruleIndex < 0)
                {
                    conflicts.Add(new
                    {
                        Kind = "AnchorNameDifferentBytes",
                        Name = name,
                        AnchorId = anchorFile.ID,
                        CurrentId = currentFile.ID,
                        AnchorSha256 = Sha256Bytes(anchorFile.Bytes),
                        CurrentSha256 = Sha256Bytes(currentFile.Bytes)
                    });
                    continue;
                }
                sameNameRuleUsed[ruleIndex] = true;
                string choice = sameNameRules[ruleIndex].GetProperty("Choice").GetString() ?? string.Empty;
                if (choice.Equals("Anchor", StringComparison.OrdinalIgnoreCase))
                {
                    resolvedAnchorBytes++;
                }
                else if (choice.Equals("CurrentBytesAtAnchorId", StringComparison.OrdinalIgnoreCase))
                {
                    BinderFile outputFile = result.Single(file => file.ID == anchorFile.ID && identity(file).Equals(name, StringComparison.OrdinalIgnoreCase));
                    outputFile.Flags = currentFile.Flags;
                    outputFile.Bytes = currentFile.Bytes.ToArray();
                    outputFile.CompressionInfo = currentFile.CompressionInfo;
                    BinderFile expected = CloneFile(outputFile);
                    expectedAnchorByName[name] = expected;
                    resolvedCurrentBytesAtAnchorId++;
                }
                else
                {
                    throw new InvalidDataException($"Unsupported same-name policy choice '{choice}' for {name}.");
                }
                resolutions.Add(new
                {
                    Kind = "AnchorNameDifferentBytes",
                    Name = name,
                    Choice = choice,
                    AnchorId = anchorFile.ID,
                    CurrentId = currentFile.ID,
                    OutputId = anchorFile.ID,
                    AnchorSha256 = Sha256Bytes(anchorFile.Bytes),
                    CurrentSha256 = Sha256Bytes(currentFile.Bytes),
                    OutputSha256 = choice.Equals("Anchor", StringComparison.OrdinalIgnoreCase) ? Sha256Bytes(anchorFile.Bytes) : Sha256Bytes(currentFile.Bytes)
                });
                continue;
            }
            anchoredSame++;
            operations.Add(new
            {
                Kind = "UseAnchorIdentity",
                Name = name,
                AnchorId = anchorFile.ID,
                CurrentId = currentFile.ID,
                OutputId = anchorFile.ID,
                Sha256 = Sha256Bytes(anchorFile.Bytes)
            });
            continue;
        }

        if (usedIds.Contains(currentFile.ID))
        {
            currentOnlyIdCollisions++;
            BinderFile occupying = result.Single(file => file.ID == currentFile.ID);
            int ruleIndex = FindRelocationRule(name, currentFile, occupying);
            if (ruleIndex < 0)
            {
                conflicts.Add(new
                {
                    Kind = "CurrentOnlyIdCollidesWithAnchor",
                    Id = currentFile.ID,
                    CurrentName = name,
                    CurrentSha256 = Sha256Bytes(currentFile.Bytes),
                    AnchorName = identity(occupying),
                    AnchorSha256 = Sha256Bytes(occupying.Bytes)
                });
                continue;
            }
            relocationRuleUsed[ruleIndex] = true;
            int newId = relocationRules[ruleIndex].GetProperty("NewId").GetInt32();
            if (newId < 0 || usedIds.Contains(newId))
            {
                conflicts.Add(new
                {
                    Kind = "PolicyRelocationOutputIdInvalidOrOccupied",
                    CurrentName = name,
                    CurrentId = currentFile.ID,
                    NewId = newId
                });
                continue;
            }
            BinderFile relocated = CloneFile(currentFile);
            relocated.ID = newId;
            result.Add(relocated);
            usedIds.Add(newId);
            expectedCurrentOnlyIds[name] = newId;
            relocatedCurrentOnly++;
            resolutions.Add(new
            {
                Kind = "CurrentOnlyIdCollidesWithAnchor",
                CurrentName = name,
                CurrentId = currentFile.ID,
                OutputId = newId,
                CurrentSha256 = Sha256Bytes(currentFile.Bytes),
                AnchorName = identity(occupying),
                AnchorSha256 = Sha256Bytes(occupying.Bytes)
            });
            continue;
        }

        result.Add(CloneFile(currentFile));
        usedIds.Add(currentFile.ID);
        currentOnlyAdded++;
        expectedCurrentOnlyIds[name] = currentFile.ID;
        operations.Add(new
        {
            Kind = "PreserveCurrentOnlyIdentity",
            Name = name,
            CurrentId = currentFile.ID,
            OutputId = currentFile.ID,
            Sha256 = Sha256Bytes(currentFile.Bytes)
        });
    }

    for (int index = 0; index < sameNameRuleUsed.Length; index++)
    {
        if (!sameNameRuleUsed[index])
            conflicts.Add(new { Kind = "UnusedSameNamePolicyRule", RuleIndex = index, Rule = sameNameRules[index] });
    }
    for (int index = 0; index < relocationRuleUsed.Length; index++)
    {
        if (!relocationRuleUsed[index])
            conflicts.Add(new { Kind = "UnusedRelocationPolicyRule", RuleIndex = index, Rule = relocationRules[index] });
    }

    result = result.OrderBy(file => file.ID).ThenBy(identity, StringComparer.OrdinalIgnoreCase).ToList();
    int inversions = CountIdInversions(result);
    if (inversions != 0)
        throw new InvalidDataException($"Anchor name union member ID sort failed with {inversions} inversions.");

    var report = new Dictionary<string, object?>
    {
        ["Schema"] = "EldenNR.BinderMergeTool.AnchorNameUnion.v1",
        ["LogicalIdentityMode"] = identityMode.ToLowerInvariant(),
        ["MergePolicy"] = "Anchor member IDs are immutable. Exact hash-locked policy rules may select anchor bytes or current bytes at the anchor ID, and may relocate exact current-only members to explicit unoccupied IDs. No defaults are supported.",
        ["Policy"] = policyPath == null ? null : new
        {
            Path = Path.GetFullPath(policyPath),
            Sha256 = Sha256File(policyPath),
            Schema = "EldenNR.BinderMergeTool.AnchorNameUnionPolicy.v1",
            SameNameRules = sameNameRules.Length,
            SameNameRulesUsed = sameNameRuleUsed.Count(value => value),
            RelocationRules = relocationRules.Length,
            RelocationRulesUsed = relocationRuleUsed.Count(value => value)
        },
        ["Anchor"] = new { Path = Path.GetFullPath(anchorPath), Sha256 = anchorSha256, Members = anchorBinder.Files.Count, LogicalNames = anchorGroups.Count },
        ["Current"] = new { Path = Path.GetFullPath(currentPath), Sha256 = currentSha256, Members = currentBinder.Files.Count, LogicalNames = currentGroups.Count },
        ["Output"] = new { Path = Path.GetFullPath(outputPath) },
        ["Totals"] = new
        {
            AnchoredSame = anchoredSame,
            CurrentOnlyAdded = currentOnlyAdded,
            SameNameByteConflicts = sameNameByteConflicts,
            CurrentOnlyIdCollisions = currentOnlyIdCollisions,
            ResolvedAnchorBytes = resolvedAnchorBytes,
            ResolvedCurrentBytesAtAnchorId = resolvedCurrentBytesAtAnchorId,
            RelocatedCurrentOnly = relocatedCurrentOnly,
            Conflicts = conflicts.Count
        },
        ["MemberIdInversions"] = inversions,
        ["Operations"] = operations,
        ["Resolutions"] = resolutions,
        ["Conflicts"] = conflicts
    };

    if (conflicts.Count == 0)
    {
        anchorBinder.Files = result;
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(outputPath))!);
        anchorBinder.Write(outputPath);
        BND4 verified = ReadBnd4(outputPath);
        Func<BinderFile, string> verifiedIdentity = ResolveNameIdentity(identityMode);
        var verifiedGroups = IndexByIdentity(verified, verifiedIdentity);
        int verifiedInversions = CountIdInversions(verified.Files);
        var verificationErrors = new List<object>();

        foreach (var pair in expectedAnchorByName)
        {
            if (!verifiedGroups.TryGetValue(pair.Key, out List<BinderFile>? files) || files.Count != 1)
            {
                verificationErrors.Add(new { Kind = "AnchorIdentityMissingOrDuplicate", Name = pair.Key });
                continue;
            }
            BinderFile actual = files[0];
            if (actual.ID != pair.Value.ID || !actual.Bytes.SequenceEqual(pair.Value.Bytes))
                verificationErrors.Add(new { Kind = "AnchorIdentityChanged", Name = pair.Key, ExpectedId = pair.Value.ID, ActualId = actual.ID });
        }
        foreach (var pair in currentByName.Where(pair => !anchorByName.ContainsKey(pair.Key)))
        {
            if (!verifiedGroups.TryGetValue(pair.Key, out List<BinderFile>? files) || files.Count != 1)
            {
                verificationErrors.Add(new { Kind = "CurrentOnlyIdentityMissingOrDuplicate", Name = pair.Key });
                continue;
            }
            BinderFile actual = files[0];
            int expectedId = expectedCurrentOnlyIds[pair.Key];
            if (actual.ID != expectedId || !actual.Bytes.SequenceEqual(pair.Value.Bytes))
                verificationErrors.Add(new { Kind = "CurrentOnlyIdentityChanged", Name = pair.Key, ExpectedId = expectedId, ActualId = actual.ID });
        }
        if (verifiedInversions != 0 || verified.Files.Count != result.Count || verificationErrors.Count != 0)
            throw new InvalidDataException($"Written anchor name union verification failed: members={verified.Files.Count}/{result.Count}, inversions={verifiedInversions}, errors={verificationErrors.Count}.");

        report["Output"] = new
        {
            Path = Path.GetFullPath(outputPath),
            Sha256 = Sha256File(outputPath),
            Members = verified.Files.Count,
            LogicalNames = verifiedGroups.Count,
            MemberIdInversions = verifiedInversions,
            AnchorNumericIdentityPreserved = true,
            PolicySelectedAnchorOrCurrentBytesVerified = true,
            CurrentOnlyBytesPreserved = true,
            CurrentOnlyExplicitRelocationsVerified = true
        };
    }

    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"AnchorNameUnion|AnchoredSame={anchoredSame}|CurrentOnlyAdded={currentOnlyAdded}|ByteConflicts={sameNameByteConflicts}|IdCollisions={currentOnlyIdCollisions}|ResolvedAnchor={resolvedAnchorBytes}|ResolvedCurrentAtAnchor={resolvedCurrentBytesAtAnchorId}|Relocated={relocatedCurrentOnly}|Conflicts={conflicts.Count}|Inversions={inversions}");
    Console.WriteLine($"Report|{reportPath}");
    if (conflicts.Count == 0) Console.WriteLine($"Wrote|{outputPath}");
    return conflicts.Count == 0 ? 0 : 3;
}

static int ExtractMembers(
    string binderPath,
    string outputDirectory,
    string reportPath,
    IEnumerable<string> requestedNames,
    string identityMode = "shortname")
{
    BND4 binder = ReadBnd4(binderPath);
    Func<BinderFile, string> identity = ResolveNameIdentity(identityMode);
    var byName = IndexByIdentity(binder, identity);
    string[] requested = requestedNames.Distinct(StringComparer.OrdinalIgnoreCase).Order(StringComparer.OrdinalIgnoreCase).ToArray();
    var missing = new List<string>();
    var ambiguous = new List<object>();
    var extracted = new List<object>();
    Directory.CreateDirectory(outputDirectory);

    foreach (string requestedName in requested)
    {
        if (!byName.TryGetValue(requestedName, out List<BinderFile>? matches))
        {
            missing.Add(requestedName);
            continue;
        }
        string[] hashes = DistinctHashes(matches);
        if (hashes.Length > 1)
        {
            ambiguous.Add(new { Name = requestedName, Members = matches.Select(file => new { file.ID, file.Name, Sha256 = Sha256Bytes(file.Bytes) }) });
            continue;
        }
        BinderFile source = matches[0];
        string outputName = identityMode.Equals("fullpath", StringComparison.OrdinalIgnoreCase)
            ? $"{source.ID}_{ShortName(source)}"
            : ShortName(source);
        string outputPath = Path.Combine(outputDirectory, outputName);
        File.WriteAllBytes(outputPath, source.Bytes);
        extracted.Add(new { Identity = identity(source), Name = ShortName(source), source.ID, SourceFullName = source.Name, Path = Path.GetFullPath(outputPath), Length = source.Bytes.Length, Sha256 = Sha256Bytes(source.Bytes), DuplicateSourceMembers = matches.Count - 1 });
    }

    var report = new
    {
        Schema = "EldenNR.BinderMergeTool.ExtractMembers.v2",
        IdentityMode = identityMode.ToLowerInvariant(),
        Binder = new { Path = Path.GetFullPath(binderPath), Sha256 = Sha256File(binderPath), Members = binder.Files.Count },
        OutputDirectory = Path.GetFullPath(outputDirectory),
        Requested = requested,
        Extracted = extracted,
        Missing = missing,
        Ambiguous = ambiguous
    };
    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"ExtractMembers|Extracted={extracted.Count}|Missing={missing.Count}|Ambiguous={ambiguous.Count}");
    Console.WriteLine($"Report|{reportPath}");
    return missing.Count == 0 && ambiguous.Count == 0 ? 0 : 4;
}

static int SubsetMembers(
    string binderPath,
    string outputPath,
    string reportPath,
    IEnumerable<string> requestedNames)
{
    BND4 binder = ReadBnd4(binderPath);
    var byName = IndexByIdentity(binder, ShortName);
    string[] requested = requestedNames.Distinct(StringComparer.OrdinalIgnoreCase).Order(StringComparer.OrdinalIgnoreCase).ToArray();
    var missing = new List<string>();
    var ambiguous = new List<object>();
    var selected = new List<BinderFile>();
    foreach (string name in requested)
    {
        if (!byName.TryGetValue(name, out List<BinderFile>? matches))
        {
            missing.Add(name);
            continue;
        }
        string[] hashes = matches.Select(file => Sha256Bytes(file.Bytes)).Distinct(StringComparer.OrdinalIgnoreCase).ToArray();
        if (hashes.Length != 1)
        {
            ambiguous.Add(new { Name = name, Members = matches.Count, DistinctHashes = hashes });
            continue;
        }
        selected.Add(matches.OrderBy(file => file.ID).First());
    }
    if (missing.Count != 0 || ambiguous.Count != 0)
    {
        var blocked = new
        {
            Schema = "EldenNR.BinderMergeTool.SubsetMembers.v1",
            Source = new { Path = Path.GetFullPath(binderPath), Sha256 = Sha256File(binderPath), Members = binder.Files.Count },
            Requested = requested,
            Missing = missing,
            Ambiguous = ambiguous,
            Output = (object?)null
        };
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(blocked, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"SubsetMembers|Selected={selected.Count}|Missing={missing.Count}|Ambiguous={ambiguous.Count}|Inversions=0");
        Console.WriteLine($"Report|{reportPath}");
        return 4;
    }

    binder.Files = selected.OrderBy(file => file.ID).ToList();
    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(outputPath))!);
    binder.Write(outputPath);
    BND4 verified = ReadBnd4(outputPath);
    int inversions = CountIdInversions(verified.Files);
    if (inversions != 0 || verified.Files.Count != selected.Count)
        throw new InvalidDataException("Subset binder member count/order verification failed.");
    var expected = selected.ToDictionary(file => (file.ID, ShortName(file)), file => Sha256Bytes(file.Bytes));
    foreach (BinderFile file in verified.Files)
    {
        if (!expected.TryGetValue((file.ID, ShortName(file)), out string? hash) || !hash.Equals(Sha256Bytes(file.Bytes), StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException($"Subset binder readback mismatch for {file.ID}:{ShortName(file)}.");
    }
    var report = new
    {
        Schema = "EldenNR.BinderMergeTool.SubsetMembers.v1",
        Source = new { Path = Path.GetFullPath(binderPath), Sha256 = Sha256File(binderPath), Members = ReadBnd4(binderPath).Files.Count },
        Requested = requested,
        Output = new { Path = Path.GetFullPath(outputPath), Sha256 = Sha256File(outputPath), Members = verified.Files.Count, MemberIdInversions = inversions },
        Members = verified.Files.Select(file => new { file.ID, Name = ShortName(file), FullName = file.Name, Length = file.Bytes.Length, Sha256 = Sha256Bytes(file.Bytes), Flags = (int)file.Flags, Compression = file.CompressionInfo?.Type.ToString() }).ToArray(),
        Missing = missing,
        Ambiguous = ambiguous
    };
    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"SubsetMembers|Selected={verified.Files.Count}|Missing=0|Ambiguous=0|Inversions={inversions}");
    Console.WriteLine($"Report|{reportPath}");
    Console.WriteLine($"Wrote|{outputPath}");
    return 0;
}

static int RemoveMembers(
    string binderPath,
    string outputPath,
    string reportPath,
    IEnumerable<string> requestedNames)
{
    string sourceFullPath = Path.GetFullPath(binderPath);
    string outputFullPath = Path.GetFullPath(outputPath);
    if (string.Equals(sourceFullPath, outputFullPath, StringComparison.OrdinalIgnoreCase))
        throw new InvalidDataException("RemoveMembers requires a distinct output path; it will not overwrite the source binder in place.");

    BND4 binder = ReadBnd4(binderPath);
    int sourceMemberCount = binder.Files.Count;
    var byName = IndexByIdentity(binder, ShortName);
    string[] requested = requestedNames.Distinct(StringComparer.OrdinalIgnoreCase).Order(StringComparer.OrdinalIgnoreCase).ToArray();
    var missing = new List<string>();
    var ambiguous = new List<object>();
    var selected = new List<BinderFile>();
    foreach (string token in requested)
    {
        // "name@sha256" selects one copy among same-name duplicates.
        int at = token.LastIndexOf('@');
        string name = at > 0 ? token[..at] : token;
        if (!byName.TryGetValue(name, out List<BinderFile>? matches))
        {
            missing.Add(token);
            continue;
        }
        if (at > 0)
            matches = matches.Where(file => string.Equals(Sha256Bytes(file.Bytes), token[(at + 1)..], StringComparison.OrdinalIgnoreCase)).ToList();
        if (matches.Count == 0)
        {
            missing.Add(token);
            continue;
        }
        if (matches.Count != 1)
        {
            ambiguous.Add(new
            {
                Name = name,
                Members = matches.Select(file => new
                {
                    file.ID,
                    FullName = NormalizedFullName(file),
                    Sha256 = Sha256Bytes(file.Bytes)
                }).ToArray()
            });
            continue;
        }
        selected.Add(matches[0]);
    }

    if (requested.Length == 0 || missing.Count != 0 || ambiguous.Count != 0)
    {
        var blocked = new
        {
            Schema = "EldenNR.BinderMergeTool.RemoveMembers.v1",
            Source = new { Path = sourceFullPath, Sha256 = Sha256File(binderPath), Members = sourceMemberCount },
            Requested = requested,
            Removed = Array.Empty<object>(),
            Missing = missing,
            Ambiguous = ambiguous,
            Output = (object?)null
        };
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
        File.WriteAllText(reportPath, JsonSerializer.Serialize(blocked, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine($"RemoveMembers|Removed=0|Missing={missing.Count}|Ambiguous={ambiguous.Count}|Inversions=0");
        Console.WriteLine($"Report|{reportPath}");
        return 4;
    }

    var removed = selected.Select(file => new
    {
        file.ID,
        Name = ShortName(file),
        FullName = NormalizedFullName(file),
        Length = file.Bytes.Length,
        Sha256 = Sha256Bytes(file.Bytes),
        Flags = (int)file.Flags,
        Compression = file.CompressionInfo?.Type.ToString()
    }).OrderBy(member => member.ID).ToArray();
    foreach (BinderFile file in selected) binder.Files.Remove(file);
    binder.Files = binder.Files.OrderBy(file => file.ID).ThenBy(ShortName, StringComparer.OrdinalIgnoreCase).ToList();

    var expectedMembers = binder.Files.Select(file => new
    {
        file.ID,
        FullName = NormalizedFullName(file),
        Flags = (int)file.Flags,
        Compression = file.CompressionInfo?.Type.ToString(),
        Length = file.Bytes.Length,
        Sha256 = Sha256Bytes(file.Bytes)
    }).ToArray();
    Directory.CreateDirectory(Path.GetDirectoryName(outputFullPath)!);
    binder.Write(outputFullPath);

    BND4 verified = ReadBnd4(outputFullPath);
    int inversions = CountIdInversions(verified.Files);
    var verifiedMembers = verified.Files.Select(file => new
    {
        file.ID,
        FullName = NormalizedFullName(file),
        Flags = (int)file.Flags,
        Compression = file.CompressionInfo?.Type.ToString(),
        Length = file.Bytes.Length,
        Sha256 = Sha256Bytes(file.Bytes)
    }).ToArray();
    int readbackMismatches = expectedMembers.Zip(verifiedMembers, (expected, actual) =>
        expected.ID == actual.ID
        && expected.FullName == actual.FullName
        && expected.Flags == actual.Flags
        && expected.Compression == actual.Compression
        && expected.Length == actual.Length
        && expected.Sha256 == actual.Sha256 ? 0 : 1).Sum();
    string[] stillPresent = requested.Where(token =>
    {
        int at = token.LastIndexOf('@');
        string name = at > 0 ? token[..at] : token;
        return verified.Files.Any(file => string.Equals(ShortName(file), name, StringComparison.OrdinalIgnoreCase)
            && (at <= 0 || string.Equals(Sha256Bytes(file.Bytes), token[(at + 1)..], StringComparison.OrdinalIgnoreCase)));
    }).ToArray();
    if (verified.Files.Count != expectedMembers.Length
        || verified.Files.Count != sourceMemberCount - selected.Count
        || inversions != 0
        || readbackMismatches != 0
        || stillPresent.Length != 0)
    {
        throw new InvalidDataException($"RemoveMembers readback failed: members={verified.Files.Count}/{expectedMembers.Length}, inversions={inversions}, mismatches={readbackMismatches}, stillPresent={stillPresent.Length}.");
    }

    var report = new
    {
        Schema = "EldenNR.BinderMergeTool.RemoveMembers.v1",
        Source = new { Path = sourceFullPath, Sha256 = Sha256File(binderPath), Members = sourceMemberCount },
        Requested = requested,
        Removed = removed,
        Missing = missing,
        Ambiguous = ambiguous,
        Output = new
        {
            Path = outputFullPath,
            Sha256 = Sha256File(outputFullPath),
            Members = verified.Files.Count,
            MemberIdInversions = inversions,
            CompleteUntargetedMemberReadbackVerified = true,
            VerifiedUntargetedMemberCount = verifiedMembers.Length
        }
    };
    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"RemoveMembers|Removed={removed.Length}|Missing=0|Ambiguous=0|Inversions={inversions}");
    Console.WriteLine($"Report|{reportPath}");
    Console.WriteLine($"Wrote|{outputFullPath}");
    return 0;
}

static int UpsertMembers(string currentPath, string manifestPath, string outputPath, string reportPath)
{
    BND4 binder = ReadBnd4(currentPath);
    string manifestDirectory = Path.GetDirectoryName(Path.GetFullPath(manifestPath))!;
    using JsonDocument document = JsonDocument.Parse(File.ReadAllText(manifestPath));
    bool preserveMemberOrder = document.RootElement.TryGetProperty("PreserveMemberOrder", out JsonElement preserveOrderElement)
        && preserveOrderElement.GetBoolean();
    if (preserveMemberOrder && CountIdInversions(binder.Files) != 0)
        throw new InvalidDataException("PreserveMemberOrder requires an already ID-ordered input binder.");
    if (!document.RootElement.TryGetProperty("Entries", out JsonElement entriesElement) || entriesElement.ValueKind != JsonValueKind.Array)
    {
        throw new InvalidDataException("Upsert manifest must contain an Entries array.");
    }

    var entries = entriesElement.EnumerateArray().ToArray();
    var desiredNames = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
    foreach (JsonElement entry in entries)
    {
        string fullName = entry.GetProperty("FullName").GetString() ?? throw new InvalidDataException("FullName cannot be null.");
        string normalizedRequested = fullName.Replace('/', '\\');
        string identity = normalizedRequested.Contains('\\')
            ? "full:" + normalizedRequested
            : "short:" + Path.GetFileName(normalizedRequested);
        if (!desiredNames.Add(identity))
        {
            throw new InvalidDataException($"Duplicate logical name in upsert manifest: {fullName}");
        }
    }

    var changes = new List<object>();
    var conflicts = new List<object>();
    int nextId = (binder.Files.Count == 0 ? -1 : binder.Files.Max(file => file.ID)) + 1;

    foreach (JsonElement entry in entries)
    {
        string sourceValue = entry.GetProperty("SourcePath").GetString() ?? throw new InvalidDataException("SourcePath cannot be null.");
        string sourcePath = Path.IsPathFullyQualified(sourceValue) ? sourceValue : Path.Combine(manifestDirectory, sourceValue);
        string fullName = entry.GetProperty("FullName").GetString() ?? throw new InvalidDataException("FullName cannot be null.");
        string logicalName = Path.GetFileName(fullName.Replace('\\', Path.DirectorySeparatorChar).Replace('/', Path.DirectorySeparatorChar));
        string expectedSourceSha256 = entry.GetProperty("ExpectedSourceSha256").GetString() ?? throw new InvalidDataException($"ExpectedSourceSha256 cannot be null for {logicalName}.");
        byte[] bytes = File.ReadAllBytes(sourcePath);
        string sourceSha256 = Sha256Bytes(bytes);
        if (!sourceSha256.Equals(expectedSourceSha256, StringComparison.OrdinalIgnoreCase))
        {
            conflicts.Add(new { Kind = "SourceHashMismatch", Name = logicalName, SourcePath = Path.GetFullPath(sourcePath), ExpectedSha256 = expectedSourceSha256, ActualSha256 = sourceSha256 });
            continue;
        }

        string normalizedRequested = fullName.Replace('/', '\\');
        bool requestUsesFullPath = normalizedRequested.Contains('\\');
        var matches = binder.Files.Where(file => requestUsesFullPath
                ? string.Equals(NormalizedFullName(file), normalizedRequested, StringComparison.OrdinalIgnoreCase)
                : string.Equals(ShortName(file), logicalName, StringComparison.OrdinalIgnoreCase))
            .OrderBy(file => file.ID).ToList();
        bool requireExactId = entry.TryGetProperty("RequireExactId", out JsonElement requireExactIdElement) && requireExactIdElement.GetBoolean();
        int? manifestId = entry.TryGetProperty("Id", out JsonElement manifestIdElement) ? manifestIdElement.GetInt32() : null;
        if (matches.Count > 0)
        {
            BinderFile target = matches[0];
            bool replaceExisting = entry.TryGetProperty("ReplaceExisting", out JsonElement replaceElement) && replaceElement.GetBoolean();
            if (requireExactId && manifestId.HasValue && target.ID != manifestId.Value)
            {
                conflicts.Add(new { Kind = "ExistingMemberIdMismatch", Name = logicalName, ExistingId = target.ID, RequiredId = manifestId.Value, ExistingSha256 = Sha256Bytes(target.Bytes), DesiredSha256 = sourceSha256 });
                continue;
            }
            if (!target.Bytes.SequenceEqual(bytes) && !replaceExisting)
            {
                conflicts.Add(new { Kind = "ExistingDifferentBytesRequiresReplaceExisting", Name = logicalName, Existing = matches.Select(file => new { file.ID, Sha256 = Sha256Bytes(file.Bytes) }), DesiredSha256 = sourceSha256 });
                continue;
            }
            foreach (BinderFile duplicate in matches.Skip(1))
            {
                binder.Files.Remove(duplicate);
            }
            string beforeSha256 = Sha256Bytes(target.Bytes);
            target.Name = fullName;
            target.Bytes = bytes;
            changes.Add(new { Kind = beforeSha256 == sourceSha256 ? "AlreadyPresent" : "Replaced", Name = logicalName, target.ID, RemovedDuplicates = matches.Count - 1, BeforeSha256 = beforeSha256, AfterSha256 = sourceSha256 });
            continue;
        }

        BinderFile? template = null;
        if (entry.TryGetProperty("TemplateName", out JsonElement templateElement))
        {
            string templateName = templateElement.GetString() ?? string.Empty;
            template = binder.Files.FirstOrDefault(file => string.Equals(ShortName(file), templateName, StringComparison.OrdinalIgnoreCase));
            if (template == null)
            {
                conflicts.Add(new { Kind = "TemplateNotFound", Name = logicalName, TemplateName = templateName });
                continue;
            }
        }
        else
        {
            string extension = Path.GetExtension(logicalName);
            template = binder.Files.FirstOrDefault(file => string.Equals(Path.GetExtension(ShortName(file)), extension, StringComparison.OrdinalIgnoreCase));
            if (template == null)
            {
                conflicts.Add(new { Kind = "ExtensionTemplateNotFound", Name = logicalName, Extension = extension });
                continue;
            }
        }

        if (preserveMemberOrder)
        {
            conflicts.Add(new { Kind = "PreserveMemberOrderRequiresExistingMember", Name = logicalName });
            continue;
        }
        int requestedId = manifestId ?? nextId;
        int assignedId = requestedId;
        var usedIds = binder.Files.Select(file => file.ID).ToHashSet();
        if (requireExactId && usedIds.Contains(assignedId))
        {
            BinderFile occupying = binder.Files.First(file => file.ID == assignedId);
            conflicts.Add(new { Kind = "RequestedExactIdAlreadyOccupied", Name = logicalName, RequiredId = assignedId, OccupyingName = ShortName(occupying), OccupyingSha256 = Sha256Bytes(occupying.Bytes) });
            continue;
        }
        while (usedIds.Contains(assignedId))
        {
            assignedId = nextId++;
        }
        nextId = Math.Max(nextId, assignedId + 1);
        var added = new BinderFile(template.Flags, assignedId, fullName, bytes) { CompressionInfo = template.CompressionInfo };
        binder.Files.Add(added);
        changes.Add(new { Kind = "Added", Name = logicalName, RequestedId = requestedId, OutputId = assignedId, Sha256 = sourceSha256, TemplateName = ShortName(template) });
    }

    if (!preserveMemberOrder)
        binder.Files = binder.Files.OrderBy(file => file.ID).ThenBy(ShortName, StringComparer.OrdinalIgnoreCase).ToList();
    int inversions = CountIdInversions(binder.Files);
    var targetDuplicates = new List<string>();
    foreach (JsonElement entry in entries)
    {
        string requested = (entry.GetProperty("FullName").GetString() ?? string.Empty).Replace('/', '\\');
        bool full = requested.Contains('\\');
        string shortName = Path.GetFileName(requested);
        int count = binder.Files.Count(file => full
            ? string.Equals(NormalizedFullName(file), requested, StringComparison.OrdinalIgnoreCase)
            : string.Equals(ShortName(file), shortName, StringComparison.OrdinalIgnoreCase));
        if (count > 1) targetDuplicates.Add(requested);
    }
    if (inversions != 0 || targetDuplicates.Count != 0)
    {
        throw new InvalidDataException($"Upsert verification before write failed: inversions={inversions}, targetDuplicates={targetDuplicates.Count}.");
    }

    var report = new Dictionary<string, object?>
    {
        ["Schema"] = "EldenNR.BinderMergeTool.UpsertMembers.v1",
        ["PreserveMemberOrder"] = preserveMemberOrder,
        ["Current"] = new { Path = Path.GetFullPath(currentPath), Sha256 = Sha256File(currentPath) },
        ["Manifest"] = new { Path = Path.GetFullPath(manifestPath), Sha256 = Sha256File(manifestPath) },
        ["Output"] = new { Path = Path.GetFullPath(outputPath) },
        ["Changes"] = changes,
        ["Conflicts"] = conflicts,
        ["MemberIdInversions"] = inversions
    };

    if (conflicts.Count == 0)
    {
        var expectedMembers = binder.Files.Select(file => new
        {
            file.ID,
            FullName = NormalizedFullName(file),
            Flags = (int)file.Flags,
            Compression = file.CompressionInfo?.Type.ToString(),
            Length = file.Bytes.Length,
            Sha256 = Sha256Bytes(file.Bytes)
        }).ToArray();
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(outputPath))!);
        object? storageLayout = BinderAliasedStorage.TryWrite(currentPath, binder, outputPath);
        if (storageLayout == null) binder.Write(outputPath);
        else report["StorageLayout"] = storageLayout;
        BND4 verified = ReadBnd4(outputPath);
        int verifiedInversions = CountIdInversions(verified.Files);
        var verifiedMembers = verified.Files.Select(file => new
        {
            file.ID,
            FullName = NormalizedFullName(file),
            Flags = (int)file.Flags,
            Compression = file.CompressionInfo?.Type.ToString(),
            Length = file.Bytes.Length,
            Sha256 = Sha256Bytes(file.Bytes)
        }).ToArray();
        var readbackMismatches = expectedMembers.Zip(verifiedMembers, (expected, actual) => new
            {
                Expected = expected,
                Actual = actual,
                Matches = expected.ID == actual.ID
                    && string.Equals(expected.FullName, actual.FullName, StringComparison.Ordinal)
                    && expected.Flags == actual.Flags
                    && string.Equals(expected.Compression, actual.Compression, StringComparison.Ordinal)
                    && expected.Length == actual.Length
                    && string.Equals(expected.Sha256, actual.Sha256, StringComparison.Ordinal)
            })
            .Where(item => !item.Matches)
            .ToArray();
        var badTargets = desiredNames.Where(identity =>
        {
            if (identity.StartsWith("full:", StringComparison.OrdinalIgnoreCase))
            {
                string requested = identity.Substring(5);
                return verified.Files.Count(file => string.Equals(NormalizedFullName(file), requested, StringComparison.OrdinalIgnoreCase)) != 1;
            }
            string shortName = identity.StartsWith("short:", StringComparison.OrdinalIgnoreCase) ? identity.Substring(6) : identity;
            return verified.Files.Count(file => string.Equals(ShortName(file), shortName, StringComparison.OrdinalIgnoreCase)) != 1;
        }).Order(StringComparer.OrdinalIgnoreCase).ToArray();
        if (verifiedInversions != 0
            || verified.Files.Count != binder.Files.Count
            || badTargets.Length != 0
            || readbackMismatches.Length != 0)
        {
            throw new InvalidDataException($"Written upsert verification failed: members={verified.Files.Count}/{binder.Files.Count}, inversions={verifiedInversions}, badTargets={badTargets.Length}, memberMismatches={readbackMismatches.Length}.");
        }
        report["Output"] = new
        {
            Path = Path.GetFullPath(outputPath),
            Sha256 = Sha256File(outputPath),
            Members = verified.Files.Count,
            MemberIdInversions = verifiedInversions,
            CompleteMemberReadbackVerified = true,
            VerifiedMemberCount = verifiedMembers.Length
        };
    }

    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"UpsertMembers|Changes={changes.Count}|Conflicts={conflicts.Count}|Inversions={inversions}");
    Console.WriteLine($"Report|{reportPath}");
    if (conflicts.Count == 0)
    {
        Console.WriteLine($"Wrote|{outputPath}");
    }
    return conflicts.Count == 0 ? 0 : 3;
}

static int SfxResourceClosure(string configPath, string outputPath, string reportPath)
{
    string fullConfigPath = Path.GetFullPath(configPath);
    string configDirectory = Path.GetDirectoryName(fullConfigPath)!;
    using JsonDocument configDocument = JsonDocument.Parse(File.ReadAllText(fullConfigPath));
    JsonElement config = configDocument.RootElement;
    bool disambiguateTargetByAuthoritativeFullName = config.TryGetProperty("DisambiguateTargetByAuthoritativeFullName", out JsonElement disambiguateElement)
        && disambiguateElement.ValueKind == JsonValueKind.True;

    string ResolveConfigPath(string value) => Path.IsPathFullyQualified(value)
        ? Path.GetFullPath(value)
        : Path.GetFullPath(Path.Combine(configDirectory, value));

    var referenceIds = new HashSet<int>();
    var referenceSources = new List<object>();
    if (config.TryGetProperty("ExplicitFfxIds", out JsonElement explicitIds) && explicitIds.ValueKind == JsonValueKind.Array)
    {
        foreach (JsonElement item in explicitIds.EnumerateArray())
        {
            int id = item.GetInt32();
            if (id > 0) referenceIds.Add(id);
        }
        referenceSources.Add(new { Kind = "ExplicitFfxIds", Count = explicitIds.GetArrayLength() });
    }

    if (config.TryGetProperty("ReferenceReports", out JsonElement reportsElement) && reportsElement.ValueKind == JsonValueKind.Array)
    {
        foreach (JsonElement reportConfig in reportsElement.EnumerateArray())
        {
            string kind = reportConfig.GetProperty("Kind").GetString() ?? throw new InvalidDataException("ReferenceReports.Kind cannot be null.");
            string reportValue = reportConfig.GetProperty("Path").GetString() ?? throw new InvalidDataException("ReferenceReports.Path cannot be null.");
            string sourceReportPath = ResolveConfigPath(reportValue);
            using JsonDocument sourceDocument = JsonDocument.Parse(File.ReadAllText(sourceReportPath));
            int before = referenceIds.Count;
            if (kind.Equals("ParamRows", StringComparison.OrdinalIgnoreCase))
            {
                var fields = reportConfig.GetProperty("Fields").EnumerateArray()
                    .Select(item => item.GetString() ?? string.Empty)
                    .ToHashSet(StringComparer.OrdinalIgnoreCase);
                foreach (JsonElement row in sourceDocument.RootElement.GetProperty("rows").EnumerateArray())
                {
                    foreach (JsonElement cell in row.GetProperty("cells").EnumerateArray())
                    {
                        string internalName = cell.GetProperty("internalName").GetString() ?? string.Empty;
                        if (!fields.Contains(internalName)) continue;
                        JsonElement value = cell.GetProperty("value");
                        int id;
                        if (value.ValueKind == JsonValueKind.Number && value.TryGetInt32(out id) && id > 0)
                            referenceIds.Add(id);
                        else if (value.ValueKind == JsonValueKind.String && int.TryParse(value.GetString(), out id) && id > 0)
                            referenceIds.Add(id);
                    }
                }
            }
            else if (kind.Equals("TaeEventParameters", StringComparison.OrdinalIgnoreCase)
                || kind.Equals("IdList", StringComparison.OrdinalIgnoreCase))
            {
                string property = reportConfig.TryGetProperty("Property", out JsonElement propertyElement)
                    ? propertyElement.GetString() ?? "ReferencedFfxIds"
                    : "ReferencedFfxIds";
                foreach (JsonElement item in sourceDocument.RootElement.GetProperty(property).EnumerateArray())
                {
                    int id = item.GetInt32();
                    if (id > 0) referenceIds.Add(id);
                }
            }
            else
            {
                throw new InvalidDataException($"Unsupported reference report kind '{kind}'.");
            }
            referenceSources.Add(new
            {
                Kind = kind,
                Path = sourceReportPath,
                Sha256 = Sha256File(sourceReportPath),
                AddedUniqueIds = referenceIds.Count - before
            });
        }
    }
    if (referenceIds.Count == 0)
        throw new InvalidDataException("The SFX closure config resolved zero positive FXR IDs.");

    int[] rawReferenceIds = referenceIds.Order().ToArray();
    var aliases = new List<object>();
    if (config.TryGetProperty("FfxIdAliases", out JsonElement aliasesElement) && aliasesElement.ValueKind == JsonValueKind.Array)
    {
        foreach (JsonElement alias in aliasesElement.EnumerateArray())
        {
            int sourceId = alias.GetProperty("SourceId").GetInt32();
            int resourceId = alias.GetProperty("ResourceId").GetInt32();
            string reason = alias.GetProperty("Reason").GetString() ?? throw new InvalidDataException($"FfxIdAliases.Reason cannot be null for {sourceId}.");
            bool applied = referenceIds.Remove(sourceId);
            if (applied && resourceId > 0) referenceIds.Add(resourceId);
            aliases.Add(new { SourceId = sourceId, ResourceId = resourceId, Reason = reason, Applied = applied });
        }
    }
    var ignoredFfxIds = new List<object>();
    if (config.TryGetProperty("IgnoredFfxIds", out JsonElement ignoredElement) && ignoredElement.ValueKind == JsonValueKind.Array)
    {
        foreach (JsonElement ignored in ignoredElement.EnumerateArray())
        {
            int id = ignored.GetProperty("Id").GetInt32();
            string reason = ignored.GetProperty("Reason").GetString() ?? throw new InvalidDataException($"IgnoredFfxIds.Reason cannot be null for {id}.");
            string[] evidence = ignored.TryGetProperty("Evidence", out JsonElement evidenceElement)
                ? evidenceElement.EnumerateArray().Select(item => ResolveConfigPath(item.GetString() ?? string.Empty)).ToArray()
                : Array.Empty<string>();
            foreach (string evidencePath in evidence)
                if (!File.Exists(evidencePath)) throw new FileNotFoundException($"Ignored FXR evidence does not exist for {id}.", evidencePath);
            bool applied = referenceIds.Remove(id);
            ignoredFfxIds.Add(new
            {
                Id = id,
                Reason = reason,
                Applied = applied,
                Evidence = evidence.Select(path => new { Path = path, Sha256 = Sha256File(path) }).ToArray()
            });
        }
    }
    if (referenceIds.Count == 0)
        throw new InvalidDataException("Aliases and ignored IDs removed every positive FXR reference.");

    var targets = new List<(string Label, string Path, bool Writable, BND4 Binder, Dictionary<string, List<BinderFile>> ByName)>();
    foreach (JsonElement targetConfig in config.GetProperty("EffectiveTargets").EnumerateArray())
    {
        string label = targetConfig.GetProperty("Label").GetString() ?? throw new InvalidDataException("EffectiveTargets.Label cannot be null.");
        string path = ResolveConfigPath(targetConfig.GetProperty("Path").GetString() ?? throw new InvalidDataException($"EffectiveTargets.Path cannot be null for {label}."));
        bool targetWritable = targetConfig.TryGetProperty("Writable", out JsonElement writableElement) && writableElement.GetBoolean();
        BND4 binder = ReadBnd4(path);
        targets.Add((label, path, targetWritable, binder, IndexByIdentity(binder, ShortName)));
    }
    if (targets.Count == 0 || targets.Count(target => target.Writable) != 1)
        throw new InvalidDataException("EffectiveTargets must contain exactly one Writable=true binder.");
    int writableIndex = targets.FindIndex(target => target.Writable);
    if (writableIndex != 0)
        throw new InvalidDataException("The writable destination must be the first EffectiveTargets entry so it has highest effective precedence.");

    var sources = new List<(string Label, string Path, BND4 Binder, Dictionary<string, List<BinderFile>> ByName)>();
    foreach (JsonElement sourceConfig in config.GetProperty("Sources").EnumerateArray())
    {
        string label = sourceConfig.GetProperty("Label").GetString() ?? throw new InvalidDataException("Sources.Label cannot be null.");
        string path = ResolveConfigPath(sourceConfig.GetProperty("Path").GetString() ?? throw new InvalidDataException($"Sources.Path cannot be null for {label}."));
        BND4 binder = ReadBnd4(path);
        sources.Add((label, path, binder, IndexByIdentity(binder, ShortName)));
    }
    if (sources.Count == 0)
        throw new InvalidDataException("Sources cannot be empty.");

    var conflicts = new List<object>();
    (BinderFile File, string Label, string Path, object[] Shadowed)? ResolveAuthoritative(string name, string? reason = null)
    {
        var found = new List<(BinderFile File, string Label, string Path)>();
        foreach (var source in sources)
        {
            if (!source.ByName.TryGetValue(name, out List<BinderFile>? matches)) continue;
            string[] hashes = DistinctHashes(matches);
            if (hashes.Length != 1)
            {
                conflicts.Add(new
                {
                    Kind = "AmbiguousSourceLogicalIdentity",
                    Name = name,
                    Reason = reason,
                    Source = source.Label,
                    SourcePath = source.Path,
                    Members = matches.Select(file => new { file.ID, FullName = NormalizedFullName(file), Sha256 = Sha256Bytes(file.Bytes) }).ToArray()
                });
                return null;
            }
            found.Add((matches.OrderBy(file => file.ID).First(), source.Label, source.Path));
        }
        if (found.Count == 0)
        {
            conflicts.Add(new { Kind = "MissingAuthoritativeResource", Name = name, Reason = reason });
            return null;
        }
        var chosen = found[0];
        object[] shadowed = found.Skip(1).Select(item => (object)new
        {
            item.Label,
            SourcePath = item.Path,
            item.File.ID,
            Sha256 = Sha256Bytes(item.File.Bytes),
            SameAsChosen = item.File.Bytes.SequenceEqual(chosen.File.Bytes)
        }).ToArray();
        return (chosen.File, chosen.Label, chosen.Path, shadowed);
    }

    (BinderFile File, string Label, string Path)? ResolveEffectiveTarget(string name, BinderFile authoritativeFile, IReadOnlyList<(string Label, string Path, bool Writable, BND4 Binder, Dictionary<string, List<BinderFile>> ByName)> effectiveTargets)
    {
        string authoritativeFullName = NormalizedFullName(authoritativeFile);
        foreach (var target in effectiveTargets)
        {
            if (!target.ByName.TryGetValue(name, out List<BinderFile>? matches)) continue;
            string[] hashes = DistinctHashes(matches);
            if (disambiguateTargetByAuthoritativeFullName && matches.Count > 1)
            {
                List<BinderFile> exactFullNameMatches = matches
                    .Where(file => string.Equals(NormalizedFullName(file), authoritativeFullName, StringComparison.OrdinalIgnoreCase))
                    .ToList();
                if (exactFullNameMatches.Count != 0 && DistinctHashes(exactFullNameMatches).Length == 1)
                    return (exactFullNameMatches.OrderBy(file => file.ID).First(), target.Label, target.Path);
            }
            if (hashes.Length != 1)
            {
                conflicts.Add(new
                {
                    Kind = "AmbiguousTargetLogicalIdentity",
                    Name = name,
                    AuthoritativeFullName = authoritativeFullName,
                    Target = target.Label,
                    TargetPath = target.Path,
                    DisambiguateTargetByAuthoritativeFullName = disambiguateTargetByAuthoritativeFullName,
                    Members = matches.Select(file => new { file.ID, FullName = NormalizedFullName(file), Sha256 = Sha256Bytes(file.Bytes) }).ToArray()
                });
                return null;
            }
            return (matches.OrderBy(file => file.ID).First(), target.Label, target.Path);
        }
        return null;
    }

    string MapResourceToken(string token)
    {
        string name = Path.GetFileName(token.Trim().Replace('/', Path.DirectorySeparatorChar).Replace('\\', Path.DirectorySeparatorChar));
        string extension = Path.GetExtension(name);
        if (extension.Equals(".tif", StringComparison.OrdinalIgnoreCase)
            || extension.Equals(".tga", StringComparison.OrdinalIgnoreCase)
            || extension.Equals(".dds", StringComparison.OrdinalIgnoreCase))
            return Path.ChangeExtension(name, ".tpf");
        if (extension.Equals(".mdl", StringComparison.OrdinalIgnoreCase)
            || extension.Equals(".sib", StringComparison.OrdinalIgnoreCase))
            return Path.ChangeExtension(name, ".flver");
        if (extension.Equals(".hkt", StringComparison.OrdinalIgnoreCase)
            && name.EndsWith("_skeleton.hkt", StringComparison.OrdinalIgnoreCase))
            return name[..^"_skeleton.hkt".Length] + ".anibnd";
        return name;
    }

    string[] ParseResourceList(byte[] bytes)
    {
        string text = Encoding.UTF8.GetString(bytes).TrimStart('\uFEFF');
        return text.Split(new[] { "\r\n", "\n", "\r" }, StringSplitOptions.RemoveEmptyEntries)
            .Select(line => line.Trim())
            .Where(line => line.Length != 0 && !line.StartsWith("#", StringComparison.Ordinal))
            .Select(MapResourceToken)
            .Where(name => name.Length != 0)
            .Distinct(StringComparer.OrdinalIgnoreCase)
            .Order(StringComparer.OrdinalIgnoreCase)
            .ToArray();
    }

    var desired = new Dictionary<string, (BinderFile File, string Label, string Path, string Reason, object[] Shadowed)>(StringComparer.OrdinalIgnoreCase);
    var fxrClosure = new List<object>();
    foreach (int id in referenceIds.Order())
    {
        string stem = $"f{id:D9}";
        string fxrName = stem + ".fxr";
        string reslistName = stem + ".ffxreslist";
        var fxr = ResolveAuthoritative(fxrName, $"FXR:{id}");
        var reslist = ResolveAuthoritative(reslistName, $"ResourceList:{id}");
        if (fxr == null || reslist == null) continue;
        desired[fxrName] = (fxr.Value.File, fxr.Value.Label, fxr.Value.Path, $"FXR:{id}", fxr.Value.Shadowed);
        desired[reslistName] = (reslist.Value.File, reslist.Value.Label, reslist.Value.Path, $"ResourceList:{id}", reslist.Value.Shadowed);
        string[] dependencies = ParseResourceList(reslist.Value.File.Bytes);
        var dependencyEvidence = new List<object>();
        foreach (string dependency in dependencies)
        {
            var resolved = ResolveAuthoritative(dependency, $"DependencyOf:{id}");
            if (resolved == null) continue;
            if (desired.TryGetValue(dependency, out var existing)
                && !existing.File.Bytes.SequenceEqual(resolved.Value.File.Bytes))
            {
                conflicts.Add(new
                {
                    Kind = "DependencyResolvedToDifferentAuthoritativeBytes",
                    Name = dependency,
                    ExistingSource = existing.Label,
                    NewSource = resolved.Value.Label
                });
                continue;
            }
            desired[dependency] = (resolved.Value.File, resolved.Value.Label, resolved.Value.Path, $"DependencyOf:{id}", resolved.Value.Shadowed);
            dependencyEvidence.Add(new
            {
                Name = dependency,
                Source = resolved.Value.Label,
                SourcePath = resolved.Value.Path,
                resolved.Value.File.ID,
                Sha256 = Sha256Bytes(resolved.Value.File.Bytes),
                resolved.Value.Shadowed
            });
        }
        fxrClosure.Add(new
        {
            FfxId = id,
            Fxr = new { Name = fxrName, Source = fxr.Value.Label, SourcePath = fxr.Value.Path, fxr.Value.File.ID, Sha256 = Sha256Bytes(fxr.Value.File.Bytes), fxr.Value.Shadowed },
            ResourceList = new { Name = reslistName, Source = reslist.Value.Label, SourcePath = reslist.Value.Path, reslist.Value.File.ID, Sha256 = Sha256Bytes(reslist.Value.File.Bytes), reslist.Value.Shadowed },
            Dependencies = dependencyEvidence
        });
    }

    var writable = targets[writableIndex];
    BND4 outputBinder = writable.Binder;
    var originalWritableMembers = outputBinder.Files.Select(file => new
    {
        file.ID,
        FullName = NormalizedFullName(file),
        Flags = (int)file.Flags,
        Compression = file.CompressionInfo?.Type.ToString(),
        Length = file.Bytes.Length,
        Sha256 = Sha256Bytes(file.Bytes)
    }).ToArray();
    var changes = new List<object>();
    var changedOriginalIds = new HashSet<int>();
    var usedIds = outputBinder.Files.Select(file => file.ID).ToHashSet();

    int AllocateId(string name)
    {
        string extension = Path.GetExtension(name);
        (int Start, int End) band = extension.ToLowerInvariant() switch
        {
            ".fxr" => (0, 99999),
            ".tpf" => (100000, 199999),
            ".flver" => (200000, 299999),
            ".ffxreslist" => (400000, 499999),
            _ => (300000, 399999)
        };
        int next = outputBinder.Files.Where(file => file.ID >= band.Start && file.ID <= band.End)
            .Select(file => file.ID)
            .DefaultIfEmpty(band.Start - 1)
            .Max() + 1;
        while (next <= band.End && usedIds.Contains(next)) next++;
        if (next > band.End) throw new InvalidDataException($"No free binder member ID remains in {band.Start}-{band.End} for {name}.");
        usedIds.Add(next);
        return next;
    }

    foreach (var pair in desired.OrderBy(pair => pair.Key, StringComparer.OrdinalIgnoreCase))
    {
        string name = pair.Key;
        var authoritative = pair.Value;
        var effective = ResolveEffectiveTarget(name, authoritative.File, targets);
        string authoritativeHash = Sha256Bytes(authoritative.File.Bytes);
        if (effective != null && effective.Value.File.Bytes.SequenceEqual(authoritative.File.Bytes))
        {
            changes.Add(new
            {
                Kind = "AlreadyEffective",
                Name = name,
                authoritative.Reason,
                Source = authoritative.Label,
                SourcePath = authoritative.Path,
                AuthoritativeSha256 = authoritativeHash,
                EffectiveTarget = effective.Value.Label,
                EffectiveTargetPath = effective.Value.Path,
                EffectiveTargetId = effective.Value.File.ID
            });
            continue;
        }

        if (writable.ByName.TryGetValue(name, out List<BinderFile>? writableMatches))
        {
            List<BinderFile> selectedWritableMatches = writableMatches;
            if (disambiguateTargetByAuthoritativeFullName && writableMatches.Count > 1)
            {
                string authoritativeFullName = NormalizedFullName(authoritative.File);
                List<BinderFile> exactFullNameMatches = writableMatches
                    .Where(file => string.Equals(NormalizedFullName(file), authoritativeFullName, StringComparison.OrdinalIgnoreCase))
                    .ToList();
                if (exactFullNameMatches.Count != 0)
                    selectedWritableMatches = exactFullNameMatches;
            }
            if (selectedWritableMatches.Count == 0 || DistinctHashes(selectedWritableMatches).Length != 1)
            {
                    conflicts.Add(new
                    {
                        Kind = "AmbiguousWritableLogicalIdentity",
                        Name = name,
                        AuthoritativeFullName = NormalizedFullName(authoritative.File),
                        DisambiguateTargetByAuthoritativeFullName = disambiguateTargetByAuthoritativeFullName,
                        Members = writableMatches.Select(file => new { file.ID, FullName = NormalizedFullName(file), Sha256 = Sha256Bytes(file.Bytes) }).ToArray()
                });
                continue;
            }
            BinderFile target = selectedWritableMatches.OrderBy(file => file.ID).First();
            foreach (BinderFile duplicate in selectedWritableMatches.Skip(1))
            {
                changedOriginalIds.Add(duplicate.ID);
                outputBinder.Files.Remove(duplicate);
            }
            string beforeHash = Sha256Bytes(target.Bytes);
            changedOriginalIds.Add(target.ID);
            target.Bytes = authoritative.File.Bytes.ToArray();
            changes.Add(new
            {
                Kind = "ReplacedWritable",
                Name = name,
                FullName = NormalizedFullName(target),
                authoritative.Reason,
                Source = authoritative.Label,
                SourcePath = authoritative.Path,
                TargetId = target.ID,
                BeforeSha256 = beforeHash,
                AfterSha256 = authoritativeHash,
                RemovedDuplicates = selectedWritableMatches.Count - 1,
                PreservedSameShortNameMembers = writableMatches.Count - selectedWritableMatches.Count
            });
        }
        else
        {
            int id = AllocateId(name);
            var added = CloneFile(authoritative.File);
            added.ID = id;
            outputBinder.Files.Add(added);
            changes.Add(new
            {
                Kind = effective == null ? "AddedMissing" : "AddedOverride",
                Name = name,
                authoritative.Reason,
                Source = authoritative.Label,
                SourcePath = authoritative.Path,
                SourceId = authoritative.File.ID,
                TargetId = id,
                BeforeEffectiveSha256 = effective == null ? null : Sha256Bytes(effective.Value.File.Bytes),
                AfterSha256 = authoritativeHash
            });
        }
        writable.ByName = IndexByIdentity(outputBinder, ShortName);
        targets[writableIndex] = (writable.Label, writable.Path, writable.Writable, outputBinder, writable.ByName);
        writable = targets[writableIndex];
    }

    outputBinder.Files = outputBinder.Files.OrderBy(file => file.ID).ThenBy(ShortName, StringComparer.OrdinalIgnoreCase).ToList();
    int inversions = CountIdInversions(outputBinder.Files);
    if (inversions != 0) conflicts.Add(new { Kind = "OutputMemberIdInversions", Count = inversions });

    var report = new Dictionary<string, object?>
    {
        ["Schema"] = "EldenNR.BinderMergeTool.SfxResourceClosure.v1",
        ["Config"] = new { Path = fullConfigPath, Sha256 = Sha256File(fullConfigPath) },
        ["Policy"] = "Sources and effective targets are highest-precedence-first. Every referenced FXR, matching resource list, and mapped dependency must resolve. Authoritative bytes override differing target bytes through the writable first target. When explicitly enabled, differing same-short-name target members are disambiguated by the authoritative member full path.",
        ["DisambiguateTargetByAuthoritativeFullName"] = disambiguateTargetByAuthoritativeFullName,
        ["ReferenceSources"] = referenceSources,
        ["RawReferencedFfxIds"] = rawReferenceIds,
        ["FfxIdAliases"] = aliases,
        ["IgnoredFfxIds"] = ignoredFfxIds,
        ["ReferencedFfxIds"] = referenceIds.Order().ToArray(),
        ["EffectiveTargets"] = targets.Select(target => new { target.Label, target.Path, Sha256 = Sha256File(target.Path), target.Writable, Members = ReadBnd4(target.Path).Files.Count }).ToArray(),
        ["Sources"] = sources.Select(source => new { source.Label, source.Path, Sha256 = Sha256File(source.Path), Members = source.Binder.Files.Count }).ToArray(),
        ["FfxClosure"] = fxrClosure,
        ["DesiredResources"] = desired.OrderBy(pair => pair.Key, StringComparer.OrdinalIgnoreCase).Select(pair => new { Name = pair.Key, Source = pair.Value.Label, SourcePath = pair.Value.Path, pair.Value.Reason, Sha256 = Sha256Bytes(pair.Value.File.Bytes) }).ToArray(),
        ["Changes"] = changes,
        ["Conflicts"] = conflicts,
        ["Output"] = new { Path = Path.GetFullPath(outputPath) }
    };

    if (conflicts.Count == 0)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(outputPath))!);
        outputBinder.Write(outputPath);
        BND4 verified = ReadBnd4(outputPath);
        int verifiedInversions = CountIdInversions(verified.Files);
        var verifiedMembers = verified.Files.Select(file => new
        {
            file.ID,
            FullName = NormalizedFullName(file),
            Flags = (int)file.Flags,
            Compression = file.CompressionInfo?.Type.ToString(),
            Length = file.Bytes.Length,
            Sha256 = Sha256Bytes(file.Bytes)
        }).ToArray();
        var expectedMembers = outputBinder.Files.Select(file => new
        {
            file.ID,
            FullName = NormalizedFullName(file),
            Flags = (int)file.Flags,
            Compression = file.CompressionInfo?.Type.ToString(),
            Length = file.Bytes.Length,
            Sha256 = Sha256Bytes(file.Bytes)
        }).ToArray();
        int readbackMismatches = expectedMembers.Zip(verifiedMembers, (expected, actual) =>
            expected.ID == actual.ID
            && expected.FullName == actual.FullName
            && expected.Flags == actual.Flags
            && expected.Compression == actual.Compression
            && expected.Length == actual.Length
            && expected.Sha256 == actual.Sha256 ? 0 : 1).Sum();

        var untouchedErrors = new List<object>();
        var verifiedUntouchedCounts = verifiedMembers
            .GroupBy(member => (member.ID, member.FullName, member.Flags, member.Compression, member.Length, member.Sha256))
            .ToDictionary(group => group.Key, group => group.Count());
        foreach (var original in originalWritableMembers.Where(member => !changedOriginalIds.Contains(member.ID)))
        {
            var key = (original.ID, original.FullName, original.Flags, original.Compression, original.Length, original.Sha256);
            if (!verifiedUntouchedCounts.TryGetValue(key, out int count) || count == 0)
                untouchedErrors.Add(new { original.ID, original.FullName });
            else
                verifiedUntouchedCounts[key] = count - 1;
        }

        var verifiedTargets = new List<(string Label, string Path, bool Writable, BND4 Binder, Dictionary<string, List<BinderFile>> ByName)>
        {
            (writable.Label, Path.GetFullPath(outputPath), true, verified, IndexByIdentity(verified, ShortName))
        };
        verifiedTargets.AddRange(targets.Skip(1));
        var closureErrors = new List<object>();
        foreach (var pair in desired)
        {
            var effective = ResolveEffectiveTarget(pair.Key, pair.Value.File, verifiedTargets);
            if (effective == null || !effective.Value.File.Bytes.SequenceEqual(pair.Value.File.Bytes))
                closureErrors.Add(new { Name = pair.Key, ExpectedSha256 = Sha256Bytes(pair.Value.File.Bytes), ActualSha256 = effective == null ? null : Sha256Bytes(effective.Value.File.Bytes) });
        }
        if (verifiedInversions != 0 || verified.Files.Count != outputBinder.Files.Count || readbackMismatches != 0 || untouchedErrors.Count != 0 || closureErrors.Count != 0)
            throw new InvalidDataException($"Written SFX closure verification failed: members={verified.Files.Count}/{outputBinder.Files.Count}, inversions={verifiedInversions}, readbackMismatches={readbackMismatches}, untouchedErrors={untouchedErrors.Count}, closureErrors={closureErrors.Count}.");

        report["Output"] = new
        {
            Path = Path.GetFullPath(outputPath),
            Sha256 = Sha256File(outputPath),
            Members = verified.Files.Count,
            AddedMembers = verified.Files.Count - originalWritableMembers.Length,
            MemberIdInversions = verifiedInversions,
            CompleteMemberReadbackVerified = true,
            UntargetedMembersByteAndMetadataExact = true,
            AuthoritativeResourceClosureVerified = true,
            ReferencedFfxCount = referenceIds.Count,
            DesiredResourceCount = desired.Count
        };
    }

    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"SfxResourceClosure|Ffx={referenceIds.Count}|Desired={desired.Count}|Changes={changes.Count}|Conflicts={conflicts.Count}|Inversions={inversions}");
    Console.WriteLine($"Report|{reportPath}");
    if (conflicts.Count == 0) Console.WriteLine($"Wrote|{outputPath}");
    return conflicts.Count == 0 ? 0 : 3;
}

static string? ResolvePolicy(JsonElement? rootElement, string kind, (int Id, string Name) key)
{
    if (rootElement is not JsonElement root)
    {
        return null;
    }

    if (root.TryGetProperty("Rules", out var rules) && rules.ValueKind == JsonValueKind.Array)
    {
        foreach (var rule in rules.EnumerateArray())
        {
            var kindMatch = !rule.TryGetProperty("Kind", out var expectedKind)
                || string.Equals(expectedKind.GetString(), kind, StringComparison.OrdinalIgnoreCase);
            var idMatch = !rule.TryGetProperty("Id", out var expectedId) || expectedId.GetInt32() == key.Id;
            var nameMatch = !rule.TryGetProperty("Name", out var expectedName)
                || string.Equals(expectedName.GetString(), key.Name, StringComparison.OrdinalIgnoreCase);
            if (kindMatch && idMatch && nameMatch && rule.TryGetProperty("Choice", out var choice))
            {
                return choice.GetString();
            }
        }
    }

    if (root.TryGetProperty("Defaults", out var defaults)
        && defaults.ValueKind == JsonValueKind.Object
        && defaults.TryGetProperty(kind, out var defaultChoice))
    {
        return defaultChoice.GetString();
    }
    return null;
}

static int Run(string? basePath, string modPath, string currentPath, string? outputPath, string reportPath, string? policyPath)
{
    var baseBinder = basePath == null ? null : ReadBnd4(basePath);
    var modBinder = ReadBnd4(modPath);
    var currentBinder = ReadBnd4(currentPath);
    var baseFiles = baseBinder == null
        ? new Dictionary<(int Id, string Name), BinderFile>()
        : Index(baseBinder, "base");
    var modFiles = Index(modBinder, "mod");
    var currentFiles = Index(currentBinder, "current");
    using var policyDocument = policyPath == null ? null : JsonDocument.Parse(File.ReadAllText(policyPath));
    JsonElement? policyRoot = policyDocument?.RootElement;
    var changes = new List<Dictionary<string, object?>>();
    var conflicts = new List<Dictionary<string, object?>>();
    var resolutions = new List<Dictionary<string, object?>>();
    var totals = new Dictionary<string, int>
    {
        ["SourceAdded"] = 0,
        ["SourceChanged"] = 0,
        ["SourceRemoved"] = 0,
        ["AppliedAdded"] = 0,
        ["AppliedChanged"] = 0,
        ["AppliedRemoved"] = 0,
        ["AlreadyApplied"] = 0,
        ["ResolvedCurrent"] = 0,
        ["ResolvedMod"] = 0,
        ["Conflicts"] = 0,
    };

    void RecordChange(string kind, (int Id, string Name) key, BinderFile? before, BinderFile? after)
    {
        changes.Add(new Dictionary<string, object?>
        {
            ["Kind"] = kind,
            ["Id"] = key.Id,
            ["Name"] = key.Name,
            ["BeforeSha256"] = before == null ? null : Sha256Bytes(before.Bytes),
            ["AfterSha256"] = after == null ? null : Sha256Bytes(after.Bytes),
        });
    }

    bool ResolveOrConflict(string kind, (int Id, string Name) key, BinderFile modFile, BinderFile? currentFile)
    {
        var choice = ResolvePolicy(policyRoot, kind, key);
        if (choice == null)
        {
            conflicts.Add(new Dictionary<string, object?>
            {
                ["Kind"] = kind,
                ["Id"] = key.Id,
                ["Name"] = key.Name,
                ["ModSha256"] = Sha256Bytes(modFile.Bytes),
                ["CurrentSha256"] = currentFile == null ? null : Sha256Bytes(currentFile.Bytes),
            });
            totals["Conflicts"]++;
            return false;
        }
        if (!choice.Equals("Current", StringComparison.OrdinalIgnoreCase)
            && !choice.Equals("Mod", StringComparison.OrdinalIgnoreCase))
        {
            throw new InvalidDataException($"Unsupported policy choice '{choice}' for {kind} {key.Id}|{key.Name}.");
        }

        resolutions.Add(new Dictionary<string, object?>
        {
            ["Kind"] = kind,
            ["Choice"] = choice,
            ["Id"] = key.Id,
            ["Name"] = key.Name,
        });
        totals[choice.Equals("Current", StringComparison.OrdinalIgnoreCase) ? "ResolvedCurrent" : "ResolvedMod"]++;
        if (choice.Equals("Mod", StringComparison.OrdinalIgnoreCase))
        {
            if (currentFile == null)
            {
                var clone = CloneFile(modFile);
                currentBinder.Files.Add(clone);
                currentFiles[key] = clone;
            }
            else
            {
                RecordChange(kind, key, currentFile, modFile);
                currentFile.Flags = modFile.Flags;
                currentFile.Bytes = modFile.Bytes.ToArray();
                currentFile.CompressionInfo = modFile.CompressionInfo;
            }
        }
        return true;
    }

    foreach (var pair in modFiles.OrderBy(pair => pair.Key.Id).ThenBy(pair => pair.Key.Name, StringComparer.Ordinal))
    {
        var key = pair.Key;
        var modFile = pair.Value;
        if (!baseFiles.TryGetValue(key, out var baseFile))
        {
            totals["SourceAdded"]++;
            if (!currentFiles.TryGetValue(key, out var currentFile))
            {
                var clone = CloneFile(modFile);
                currentBinder.Files.Add(clone);
                currentFiles[key] = clone;
                RecordChange("Added", key, null, modFile);
                totals["AppliedAdded"]++;
            }
            else if (currentFile.Bytes.SequenceEqual(modFile.Bytes))
            {
                totals["AlreadyApplied"]++;
            }
            else
            {
                ResolveOrConflict("AddedMemberCollision", key, modFile, currentFile);
            }
            continue;
        }

        if (baseFile.Bytes.SequenceEqual(modFile.Bytes))
        {
            continue;
        }
        totals["SourceChanged"]++;
        if (!currentFiles.TryGetValue(key, out var targetFile))
        {
            ResolveOrConflict("ChangedMemberMissingInCurrent", key, modFile, null);
        }
        else if (targetFile.Bytes.SequenceEqual(modFile.Bytes))
        {
            totals["AlreadyApplied"]++;
        }
        else if (targetFile.Bytes.SequenceEqual(baseFile.Bytes))
        {
            RecordChange("Changed", key, targetFile, modFile);
            targetFile.Flags = modFile.Flags;
            targetFile.Bytes = modFile.Bytes.ToArray();
            targetFile.CompressionInfo = modFile.CompressionInfo;
            totals["AppliedChanged"]++;
        }
        else
        {
            ResolveOrConflict("ChangedMemberCollision", key, modFile, targetFile);
        }
    }

    foreach (var pair in baseFiles.OrderBy(pair => pair.Key.Id).ThenBy(pair => pair.Key.Name, StringComparer.Ordinal))
    {
        var key = pair.Key;
        var baseFile = pair.Value;
        if (modFiles.ContainsKey(key))
        {
            continue;
        }
        totals["SourceRemoved"]++;
        if (!currentFiles.TryGetValue(key, out var currentFile))
        {
            totals["AlreadyApplied"]++;
        }
        else if (currentFile.Bytes.SequenceEqual(baseFile.Bytes))
        {
            currentBinder.Files.Remove(currentFile);
            currentFiles.Remove(key);
            RecordChange("Removed", key, currentFile, null);
            totals["AppliedRemoved"]++;
        }
        else
        {
            var choice = ResolvePolicy(policyRoot, "RemovedMemberCollision", key);
            if (choice == null)
            {
                conflicts.Add(new Dictionary<string, object?>
                {
                    ["Kind"] = "RemovedMemberCollision",
                    ["Id"] = key.Id,
                    ["Name"] = key.Name,
                    ["CurrentSha256"] = Sha256Bytes(currentFile.Bytes),
                });
                totals["Conflicts"]++;
            }
            else if (choice.Equals("Current", StringComparison.OrdinalIgnoreCase))
            {
                resolutions.Add(new Dictionary<string, object?> { ["Kind"] = "RemovedMemberCollision", ["Choice"] = choice, ["Id"] = key.Id, ["Name"] = key.Name });
                totals["ResolvedCurrent"]++;
            }
            else if (choice.Equals("Mod", StringComparison.OrdinalIgnoreCase))
            {
                currentBinder.Files.Remove(currentFile);
                currentFiles.Remove(key);
                RecordChange("RemovedMemberCollision", key, currentFile, null);
                resolutions.Add(new Dictionary<string, object?> { ["Kind"] = "RemovedMemberCollision", ["Choice"] = choice, ["Id"] = key.Id, ["Name"] = key.Name });
                totals["ResolvedMod"]++;
            }
            else
            {
                throw new InvalidDataException($"Unsupported policy choice '{choice}' for RemovedMemberCollision {key.Id}|{key.Name}.");
            }
        }
    }

    currentBinder.Files = currentBinder.Files
        .OrderBy(file => file.ID)
        .ThenBy(file => ShortName(file), StringComparer.OrdinalIgnoreCase)
        .ToList();
    var inversions = currentBinder.Files.Zip(currentBinder.Files.Skip(1), (left, right) => left.ID > right.ID ? 1 : 0).Sum();
    if (inversions != 0)
    {
        throw new InvalidDataException($"Binder member ID sort failed with {inversions} inversions.");
    }

    var report = new Dictionary<string, object?>
    {
        ["Schema"] = "EldenNR.BinderMergeTool.ThreeWay.v1",
        ["Mode"] = outputPath == null ? "Audit" : "Merge",
        ["Base"] = basePath == null ? null : new { Path = Path.GetFullPath(basePath), Sha256 = Sha256File(basePath) },
        ["Mod"] = new { Path = Path.GetFullPath(modPath), Sha256 = Sha256File(modPath) },
        ["Current"] = new { Path = Path.GetFullPath(currentPath), Sha256 = Sha256File(currentPath) },
        ["Policy"] = policyPath == null ? null : new { Path = Path.GetFullPath(policyPath), Sha256 = Sha256File(policyPath) },
        ["Output"] = outputPath == null ? null : new { Path = Path.GetFullPath(outputPath) },
        ["Totals"] = totals,
        ["MemberIdInversions"] = inversions,
        ["Changes"] = changes,
        ["Resolutions"] = resolutions,
        ["Conflicts"] = conflicts,
    };

    if (outputPath != null && conflicts.Count == 0)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(outputPath))!);
        currentBinder.Write(outputPath);
        var verified = ReadBnd4(outputPath);
        var verifiedInversions = verified.Files.Zip(verified.Files.Skip(1), (left, right) => left.ID > right.ID ? 1 : 0).Sum();
        if (verifiedInversions != 0 || verified.Files.Count != currentBinder.Files.Count)
        {
            throw new InvalidDataException($"Written binder verification failed: members={verified.Files.Count}/{currentBinder.Files.Count}, inversions={verifiedInversions}.");
        }
        report["Output"] = new { Path = Path.GetFullPath(outputPath), Sha256 = Sha256File(outputPath), Members = verified.Files.Count, MemberIdInversions = verifiedInversions };
    }

    Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(reportPath))!);
    File.WriteAllText(reportPath, JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true }));
    Console.WriteLine($"ThreeWay|Mode={(outputPath == null ? "Audit" : "Merge")}|Added={totals["SourceAdded"]}|Changed={totals["SourceChanged"]}|Removed={totals["SourceRemoved"]}|Conflicts={conflicts.Count}|Inversions={inversions}");
    Console.WriteLine($"Report|{reportPath}");
    if (outputPath != null && conflicts.Count == 0)
    {
        Console.WriteLine($"Wrote|{outputPath}");
    }
    return conflicts.Count == 0 ? 0 : 3;
}

if (args.Length < 1)
{
    return Usage();
}

var mode = args[0].ToLowerInvariant();
if (mode == "storagecompress" && args.Length == 4)
{
    return BinderStorageCompression.Run(args[1], args[2], args[3], ReadBnd4);
}

if (mode == "memberhash" && args.Length >= 4)
{
    return InspectMembers(args[1], args[2], args.Skip(3));
}
if (mode == "binderinfo" && args.Length == 3)
{
    return InspectBinder(args[1], args[2]);
}
if (mode == "memberlist" && (args.Length == 3 || args.Length == 4))
{
    return InspectMemberList(args[1], args[2], args.Length == 4 ? args[3] : "shortname");
}
if (mode == "extractmembers" && args.Length >= 5)
{
    return ExtractMembers(args[1], args[2], args[3], args.Skip(4));
}
if (mode == "fmggrep" && args.Length >= 4)
{
    return InspectFmgText(args[1], args[2], args.Skip(3));
}
if (mode == "extractmembersbyname" && args.Length >= 6)
{
    return ExtractMembers(args[1], args[2], args[3], args.Skip(5), args[4]);
}
if (mode == "subsetmembers" && args.Length >= 5)
{
    return SubsetMembers(args[1], args[2], args[3], args.Skip(4));
}
if (mode == "removemembers" && args.Length >= 5)
{
    return RemoveMembers(args[1], args[2], args[3], args.Skip(4));
}
if (mode == "renamememberpaths" && args.Length == 6)
{
    return RenameMemberPaths(args[1], args[2], args[3], args[4], args[5]);
}
if (mode == "namemerge" && (args.Length == 5 || args.Length == 6))
{
    return NameMerge(args[1], args[2], args[3], args[4], args.Length == 6 ? args[5] : "shortname");
}
if (mode == "threewaynameunion" && (args.Length == 7 || args.Length == 8))
{
    return ThreeWayNameUnion(args[1], args[2], args[3], args[4], args[5], args[6], args.Length == 8 ? args[7] : "shortname");
}
if (mode == "anchornameunion" && (args.Length == 5 || args.Length == 6 || args.Length == 7))
{
    return AnchorNameUnion(args[1], args[2], args[3], args[4], args.Length >= 6 ? args[5] : "shortname", args.Length == 7 ? args[6] : null);
}
if (mode == "upsertmembers" && args.Length == 5)
{
    return UpsertMembers(args[1], args[2], args[3], args[4]);
}
if (mode == "sfxresourceclosure" && args.Length == 4)
{
    return SfxResourceClosure(args[1], args[2], args[3]);
}
if (mode == "threewayaudit" && args.Length == 5)
{
    return Run(args[1], args[2], args[3], null, args[4], null);
}
if (mode == "threewaymerge" && (args.Length == 6 || args.Length == 7))
{
    return Run(args[1], args[2], args[3], args[4], args[5], args.Length == 7 ? args[6] : null);
}
if (mode == "overlayaudit" && args.Length == 4)
{
    return Run(null, args[1], args[2], null, args[3], null);
}
if (mode == "overlaymerge" && (args.Length == 5 || args.Length == 6))
{
    return Run(null, args[1], args[2], args[3], args[4], args.Length == 6 ? args[5] : null);
}
return Usage();
