using System.Buffers.Binary;
using SoulsFormats;

if (args.Length > 0 && args[0] == "--json") return RuntimeJsonExport.Run(args);

if (args.Length == 2 && args[0] == "--scan-dual")
{
    string directory = Path.GetFullPath(args[1]);
    foreach (string taePath in Directory.EnumerateFiles(directory, "*.tae")
                 .OrderBy(path => path, StringComparer.OrdinalIgnoreCase))
    {
        TAE scannedTae = TAE.Read(taePath);
        var standingStages = scannedTae.Animations
            .Where(animation => animation.ID >= 34000
                && animation.ID <= 34090
                && animation.ID % 10 == 0)
            .OrderBy(animation => animation.ID)
            .ToArray();
        if (standingStages.Length == 0)
        {
            continue;
        }

        int attackEvents = standingStages
            .SelectMany(animation => animation.Events)
            .Count(taeEvent => taeEvent.Type == 1);
        int forcedLeftEvents = standingStages
            .SelectMany(animation => animation.Events)
            .Where(taeEvent => taeEvent.Type == 1)
            .Count(taeEvent =>
            {
                byte[] parameters = taeEvent.GetParameterBytes(false);
                return parameters.Length >= 14 && parameters[13] == 2;
            });
        string stages = string.Join(
            ",",
            standingStages.Select(animation => animation.ID.ToString("D6")));
        Console.WriteLine(
            $"{Path.GetFileNameWithoutExtension(taePath),-6} " +
            $"Stages={standingStages.Length} [{stages}] " +
            $"Attacks={attackEvents} ForcedLeft={forcedLeftEvents}");
    }

    return 0;
}

if (args.Length >= 4 && args[0] == "--binder")
{
    string binderPath = Path.GetFullPath(args[1]);
    string wantedTaeName = args[2].EndsWith(".tae", StringComparison.OrdinalIgnoreCase)
        ? args[2]
        : $"{args[2]}.tae";
    var wantedBinderAnimations = args
        .Skip(3)
        .Select(value => long.Parse(value))
        .ToHashSet();

    BND4 binder = BND4.Read(binderPath);
    BinderFile binderFile = binder.Files.Single(file =>
        Path.GetFileName((file.Name ?? string.Empty).Replace('\\', Path.DirectorySeparatorChar))
            .Equals(wantedTaeName, StringComparison.OrdinalIgnoreCase));
    TAE binderTae = TAE.Read(binderFile.Bytes);
    DumpAnimations($"{Path.GetFileName(binderPath)}::{wantedTaeName}", binderTae, wantedBinderAnimations);
    return 0;
}

if (args.Length >= 3 && args[0] == "--scan-state")
{
    string directory = Path.GetFullPath(args[1]);
    var wantedStates = args
        .Skip(2)
        .Select(short.Parse)
        .ToHashSet();

    foreach (string taePath in Directory.EnumerateFiles(directory, "*.tae")
                 .OrderBy(path => path, StringComparer.OrdinalIgnoreCase))
    {
        TAE scannedTae = TAE.Read(taePath);
        foreach (TAE.Animation animation in scannedTae.Animations)
        {
            foreach (TAE.Event taeEvent in animation.Events.Where(taeEvent => taeEvent.Type == 1))
            {
                byte[] parameters = taeEvent.GetParameterBytes(false);
                if (parameters.Length < 16)
                {
                    continue;
                }

                short stateInfo = BinaryPrimitives.ReadInt16LittleEndian(parameters.AsSpan(14, 2));
                if (!wantedStates.Contains(stateInfo))
                {
                    continue;
                }

                int attackIndex = BinaryPrimitives.ReadInt32LittleEndian(parameters.AsSpan(4, 4));
                int behaviorJudgeId = BinaryPrimitives.ReadInt32LittleEndian(parameters.AsSpan(8, 4));
                Console.WriteLine(
                    $"{Path.GetFileNameWithoutExtension(taePath),-6} " +
                    $"Anim={animation.ID,6} {taeEvent.StartTime,7:0.###}-{taeEvent.EndTime,7:0.###} " +
                    $"Index={attackIndex,2} Judge={behaviorJudgeId,5} " +
                    $"Direction={parameters[12],3} Source={parameters[13]} State={stateInfo}");
            }
        }
    }

    return 0;
}

if (args.Length < 2)
{
    Console.Error.WriteLine(
        "Usage:\n" +
        "  TaeEventDump <file.tae> <animation-id> [animation-id ...]\n" +
        "  TaeEventDump --binder <file.anibnd.dcx> <aNNN[.tae]> <animation-id> [animation-id ...]\n" +
        "  TaeEventDump --scan-dual <tae-directory>\n" +
        "  TaeEventDump --scan-state <tae-directory> <state-info> [state-info ...]");
    return 2;
}

string path = Path.GetFullPath(args[0]);
var wantedAnimations = args
    .Skip(1)
    .Select(value => long.Parse(value))
    .ToHashSet();

TAE tae = TAE.Read(path);
DumpAnimations(Path.GetFileName(path), tae, wantedAnimations);
return 0;

static void DumpAnimations(string sourceName, TAE tae, HashSet<long> wantedAnimations)
{
Console.WriteLine($"{sourceName}  TAE_ID={tae.ID}  Format={tae.Format}  Bank={tae.EventBank}");
foreach (TAE.Animation animation in tae.Animations.Where(animation => wantedAnimations.Contains(animation.ID)))
{
    Console.WriteLine();
    Console.WriteLine(
        $"Animation {animation.ID:D6}  File={animation.AnimFileName ?? "-"}  " +
        $"Events={animation.Events.Count}");

    foreach (TAE.Event taeEvent in animation.Events
                 .OrderBy(taeEvent => taeEvent.StartTime)
                 .ThenBy(taeEvent => taeEvent.EndTime)
                 .ThenBy(taeEvent => taeEvent.Type))
    {
        byte[] parameters = taeEvent.GetParameterBytes(false);
        string decoded = taeEvent.Type switch
        {
            0 when parameters.Length >= 16 => DecodeActionFlag(parameters),
            1 when parameters.Length >= 16 => DecodeAttackBehavior(parameters),
            _ => $"Raw={Convert.ToHexString(parameters)}",
        };

        Console.WriteLine(
            $"  {taeEvent.StartTime,7:0.###}-{taeEvent.EndTime,7:0.###}  " +
            $"Type={taeEvent.Type,4}  {decoded}");
    }
}

var missingAnimations = wantedAnimations
    .Except(tae.Animations.Select(animation => animation.ID))
    .Order()
    .ToArray();
if (missingAnimations.Length > 0)
{
    Console.WriteLine();
    Console.WriteLine($"Missing animation(s): {string.Join(", ", missingAnimations)}");
}
}

static string DecodeActionFlag(byte[] parameters)
{
    int flagType = BinaryPrimitives.ReadInt32LittleEndian(parameters.AsSpan(0, 4));
    float argA = BitConverter.Int32BitsToSingle(
        BinaryPrimitives.ReadInt32LittleEndian(parameters.AsSpan(4, 4)));
    int argB = BinaryPrimitives.ReadInt32LittleEndian(parameters.AsSpan(8, 4));
    byte argC = parameters[12];
    byte argD = parameters[13];
    short stateInfo = BinaryPrimitives.ReadInt16LittleEndian(parameters.AsSpan(14, 2));
    return $"ActionFlag Flag={flagType} ArgA={argA:0.###} ArgB={argB} " +
           $"ArgC={argC} ArgD={argD} State={stateInfo}";
}

static string DecodeAttackBehavior(byte[] parameters)
{
    int attackType = BinaryPrimitives.ReadInt32LittleEndian(parameters.AsSpan(0, 4));
    int attackIndex = BinaryPrimitives.ReadInt32LittleEndian(parameters.AsSpan(4, 4));
    int behaviorJudgeId = BinaryPrimitives.ReadInt32LittleEndian(parameters.AsSpan(8, 4));
    byte directionType = parameters[12];
    byte source = parameters[13];
    short stateInfo = BinaryPrimitives.ReadInt16LittleEndian(parameters.AsSpan(14, 2));
    return $"Attack Type={attackType} Index={attackIndex} Judge={behaviorJudgeId} " +
           $"Direction={directionType} Source={source} State={stateInfo}";
}
