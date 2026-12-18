namespace Nightreign.Regulation.Cli;

internal static class Program
{
    public static int Main(string[] args)
    {
        try
        {
            return new CliApp().Run(args);
        }
        catch (UsageException ex)
        {
            Console.Error.WriteLine($"usage error: {ex.Message}");
            Console.Error.WriteLine();
            Console.Error.WriteLine(CliApp.Usage);
            return 2;
        }
        catch (ValidationException ex)
        {
            Console.Error.WriteLine($"validation failed: {ex.Message}");
            return 3;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine($"fatal: {ex}");
            return 1;
        }
    }
}

internal sealed class UsageException(string message) : Exception(message);
internal sealed class ValidationException(string message) : Exception(message);
