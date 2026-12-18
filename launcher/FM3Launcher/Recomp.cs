using System.Diagnostics;

namespace FM3Launcher;

/// <summary>
/// RecompLauncher (https://recomplauncher.com, recomplauncher.json at the release's top): it installs and updates the
/// release itself, asks the player for their discs and runs our setup step without a window, then starts the game.
/// It sets RECOMPLAUNCHER=1 and RECOMPLAUNCHER_DATA (its {data} folder, inside the install) for both; everything the
/// game makes goes there then (settings, saves, caches, the extracted Disc 1, Disc 2's packages). Without those
/// variables nothing here runs.
/// </summary>
public static class Recomp
{
    /// <summary>Started by RecompLauncher (the updater is off then: it installs every release itself).</summary>
    public static bool Active => Environment.GetEnvironmentVariable("RECOMPLAUNCHER") == "1";

    /// <summary>RecompLauncher's data folder for this game, or null.</summary>
    public static string? Data => Environment.GetEnvironmentVariable("RECOMPLAUNCHER_DATA") is { Length: > 0 } d ? Path.GetFullPath(d) : null;

    /// <summary>Written into the game folder once Disc 1 is in place (removed before anything is written).</summary>
    const string Stamp = ".fm3-ready";

    // Invariant: the launcher reads "0.4", never a Dutch "0,4".
    static void Progress(double p, string text) =>
        Console.WriteLine(string.Create(System.Globalization.CultureInfo.InvariantCulture, $"progress {Math.Clamp(p, 0, 1):0.###} {text}"));

    /// <summary>
    /// The setup step: FM3Launcher --prepare [--disc1=&lt;Disc 1 .iso or folder&gt;] [--disc2=&lt;Disc 2 .iso, folder or
    /// package&gt;]. Disc 1 goes to the user folder's game\ (RECOMPLAUNCHER_DATA\game), Disc 2's packages to its dlc\.
    /// Without --disc1 a game folder already set up is enough ("Already built": the run after every update). A wrong
    /// pick prints "wrong-input &lt;id&gt; &lt;reason&gt;" (the launcher asks for that file again). Returns the exit code.
    /// </summary>
    public static int Prepare(string[] args)
    {
        string? Arg(string name) => args.FirstOrDefault(a => a.StartsWith($"--{name}=", StringComparison.Ordinal)) is { } a && a.Length > name.Length + 3
            ? a[(name.Length + 3)..].Trim('"') : null;
        var disc1 = Arg("disc1");
        var disc2 = Arg("disc2");
        var game = Paths.GameDirDefault;
        var stamp = Path.Combine(game, Stamp);
        try
        {
            if (disc1 is null)
            {
                if (File.Exists(stamp) && File.Exists(Path.Combine(game, "default.xex")))
                {
                    if (disc2 is not null) InstallDisc2(disc2, 0, 1);
                    Progress(1, "Already built");
                    return 0;
                }
                Console.WriteLine("wrong-input game Choose your Forza Motorsport 3 Disc 1 (Play Disc): its .iso, or a folder with its files.");
                return 2;
            }

            if (File.Exists(stamp) && SameSource(stamp, disc1) && File.Exists(Path.Combine(game, "default.xex")))
                Progress(disc2 is null ? 1 : 0.8, "Disc 1 is already in place");
            else
            {
                try { File.Delete(stamp); } catch (IOException) { }
                Progress(0, "Checking Disc 1");
                if (Directory.Exists(disc1)) CopyFolder(disc1, game);
                else
                {
                    var last = -1;
                    Disc1.Install(disc1, line =>
                    {
                        if (line.EndsWith('%') && int.TryParse(line[..^1], out var p)) { if (p == last) return; last = p; Progress(p / 100.0 * 0.8, $"Unpacking Disc 1 ({p}%)"); }
                        else Console.WriteLine(line);
                    }, game);
                }
                Xex.Require(game);
                File.WriteAllText(stamp, Source(disc1));
            }
            if (disc2 is not null) InstallDisc2(disc2, 0.8, 1);
            Progress(1, "Ready to play");
            return 0;
        }
        catch (InvalidDataException ex)
        {
            // The checks that say a pick is the wrong file (wrong disc, no default.xex, Disc 2 given as Disc 1).
            // (The messages name our launcher's tiles; here the player picks in RecompLauncher's rows.)
            var input = (ex.Data["input"] as string) ?? "game";
            var message = ex.Message.Contains("Disc 2 tile") ? "That's Disc 2 (Content Install Disc): pick it in the Disc 2 row. This one needs Disc 1 (Play Disc)."
                : ex.Message == Xex.Mismatch ? "That isn't Forza Motorsport 3 Ultimate Collection (USA) Disc 1 (Play Disc): its default.xex is a different version."
                : ex.Message;
            Console.WriteLine($"wrong-input {input} {message}");
            return 2;
        }
        catch (Exception ex)
        {
            Console.WriteLine(ex.Message);
            return 1;
        }
    }

    static void InstallDisc2(string source, double from, double to)
    {
        Progress(from, "Installing Disc 2's content");
        try
        {
            Disc2.Install(source, line =>
            {
                if (line.EndsWith('%') && int.TryParse(line[..^1], out var p)) Progress(from + (to - from) * p / 100.0, $"Installing Disc 2 ({p}%)");
                else Console.WriteLine(line);
            });
        }
        catch (InvalidDataException ex) { ex.Data["input"] = "dlc1"; throw; }
        catch (FileNotFoundException ex) { var w = new InvalidDataException(ex.Message, ex); w.Data["input"] = "dlc1"; throw w; }
        Progress(to, "Disc 2 installed");
    }

    // The pick the game folder was made from (path, size, date), so a new pick unpacks again and the same one doesn't.
    static string Source(string path)
    {
        var full = Path.GetFullPath(path);
        if (Directory.Exists(full)) return "folder|" + full;
        var f = new FileInfo(full);
        return $"file|{full}|{f.Length}|{f.LastWriteTimeUtc.Ticks}";
    }
    static bool SameSource(string stamp, string path)
    {
        try { return File.ReadAllText(stamp).Trim() == Source(path); } catch (IOException) { return false; }
    }

    // A folder with Disc 1's files (extracted by the player): checked, then copied (a file of the same size is kept).
    static void CopyFolder(string from, string to)
    {
        from = Path.GetFullPath(from);
        if (string.Equals(from.TrimEnd('\\', '/'), Path.GetFullPath(to).TrimEnd('\\', '/'), StringComparison.OrdinalIgnoreCase)) return;
        Xex.Require(from);
        var files = new DirectoryInfo(from).EnumerateFiles("*", SearchOption.AllDirectories).ToList();
        long total = Math.Max(1, files.Sum(f => f.Length)), done = 0;
        int last = -1;
        foreach (var f in files)
        {
            var rel = Path.GetRelativePath(from, f.FullName);
            var dest = Path.Combine(to, rel);
            Directory.CreateDirectory(Path.GetDirectoryName(dest)!);
            if (!(File.Exists(dest) && new FileInfo(dest).Length == f.Length))
            {
                File.Copy(f.FullName, dest + ".part", true);
                File.Move(dest + ".part", dest, true);
            }
            done += f.Length;
            var p = (int)(done * 100 / total);
            if (p != last) { last = p; Progress(p / 100.0 * 0.8, $"Copying Disc 1 ({p}%)"); }
        }
    }

    /// <summary>FM3Launcher --play --wait: the game with the saved settings, and this process waits for it (so
    /// RecompLauncher sees the game running and its exit code).</summary>
    public static int PlayAndWait()
    {
        using var p = Game.Launch() ?? throw new InvalidOperationException("The game didn't start.");
        p.WaitForExit();
        return p.ExitCode;
    }
}
