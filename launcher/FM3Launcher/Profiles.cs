using System.IO.Compression;
using System.Text;

namespace FM3Launcher;

/// <summary>
/// Game profiles: Documents\fm3\profiles\&lt;name&gt;, one per profile name in settings.ini. The saves inside are
/// encrypted and signed for the profile's XUID, which fm3.exe keeps in the folder's xuid file (src/kernel/
/// imports_xam.cpp), so a copied, renamed or restored folder keeps working. A folder from before that file
/// existed gets the XUID fm3.exe derives from the name, written here before the folder is copied or renamed.
/// Backups are zips of the folder in Documents\fm3\backups (the user folder's backups, FM3_USER_DIR too).
/// </summary>
internal static class Profiles
{
    public static readonly string Root = Path.Combine(Paths.User, "profiles");
    public static readonly string Backups = Path.Combine(Paths.User, "backups");

    public record Info(string Name, string Xuid, long Bytes, DateTime? LastPlayed, bool Active, string? PendingEdit, List<Mods.Flag> Mods, bool PendingRebuild, string? LastRebuild);
    public record Backup(string File, string Profile, long Bytes, DateTime Made);

    public static List<Info> List()
    {
        var active = GameSettings.Load().Profile;
        var list = new List<Info>();
        // The game plays the active profile (and shows its name) whether or not it has a folder yet, so list it.
        Directory.CreateDirectory(Path.Combine(Root, FolderName(active)));
        foreach (var dir in new DirectoryInfo(Root).EnumerateDirectories().OrderBy(d => d.Name, StringComparer.OrdinalIgnoreCase))
        {
            var content = Path.Combine(dir.FullName, "content");
            var files = Directory.Exists(content) ? new DirectoryInfo(content).EnumerateFiles("*", SearchOption.AllDirectories).ToList() : [];
            DateTime? last = files.Count > 0 ? files.Max(f => f.LastWriteTime) : null;
            list.Add(new Info(dir.Name, XuidOf(dir.Name), files.Sum(f => f.Length), last,
                string.Equals(FolderName(active), dir.Name, StringComparison.OrdinalIgnoreCase), PendingEdit(dir.FullName), FlagsOrNone(dir.FullName),
                File.Exists(Path.Combine(dir.FullName, "profile-rebuild.ini")), LastRebuild(dir.FullName)));
        }
        return list;
    }

    static List<Mods.Flag> FlagsOrNone(string folder)
    {
        try { return Mods.FlagsOf(folder); } catch (IOException) { return []; }
    }

    // Profile editing (session 44): fm3.exe applies <profile>\profile-edit.ini through the game's own SetCredits the
    // first time it reads the credits (src/hooks/profile_edit.cpp), then renames it profile-edit.applied.ini.
    // 20,000,000 is the game's own cap at load: more would be cut back.
    public const long MaxCredits = 20_000_000;

    static string? PendingEdit(string folder)
    {
        var file = Path.Combine(folder, "profile-edit.ini");
        if (!File.Exists(file)) return null;
        foreach (var line in File.ReadAllLines(file))
        {
            var kv = line.Split('=', 2);
            if (kv.Length != 2 || !long.TryParse(kv[1].Trim(), out var n)) continue;
            if (kv[0].Trim() == "credits") return $"set the credits to {n:N0}";
            if (kv[0].Trim() == "add_credits") return n >= 0 ? $"add {n:N0} credits" : $"take away {-n:N0} credits";
        }
        return null;
    }

    /// <summary>Asks the game to set ("set") or add ("add") credits the next time this profile is played.</summary>
    public static void RequestCredits(string name, string mode, long amount)
    {
        if (amount < 0 || amount > MaxCredits) throw new ArgumentException($"Pick an amount from 0 to {MaxCredits:N0}.");
        var key = mode == "set" ? "credits" : mode == "add" ? "add_credits" : throw new ArgumentException("Unknown mode.");
        File.WriteAllText(Path.Combine(Dir(name), "profile-edit.ini"),
            $"; Written by the launcher: fm3.exe applies this the next time the profile is played, then renames it.\n{key}={amount}\n");
    }

    public static void CancelEdit(string name) => File.Delete(Path.Combine(Dir(name), "profile-edit.ini"));

    // Garage rebuild (src/hooks/profile_rebuild.cpp): the game gives the profile a fresh stock starter, makes it the career
    // car, deletes every other car with its upgrades and liveries, keeps events, results and stats, and saves. A backup
    // is made first. starter = a car ordinal, 0 = the profile's first career car.
    public static Backup RequestRebuild(string name, int starter)
    {
        var backup = MakeBackup(name, "before garage rebuild");
        File.WriteAllText(Path.Combine(Dir(name), "profile-rebuild.ini"),
            "; Written by the launcher: fm3.exe rebuilds the garage the next time the profile is played, then renames it.\r\n" +
            $"starter={(starter > 0 ? starter.ToString() : "")}\r\n");
        return backup;
    }

    public static void CancelRebuild(string name) => File.Delete(Path.Combine(Dir(name), "profile-rebuild.ini"));

    static string? LastRebuild(string folder)
    {
        var file = Path.Combine(folder, "profile-rebuild.applied.ini");
        if (!File.Exists(file)) return null;
        var result = File.ReadAllLines(file).LastOrDefault(l => l.StartsWith("result="));
        return result is null ? null : $"{File.GetLastWriteTime(file):d}: {result[7..]}";
    }

    /// <summary>The folder fm3.exe uses for a profile name (runtime.cpp: characters Windows forbids become '_').</summary>
    public static string FolderName(string name) =>
        new(name.Select(c => "<>:\"/\\|?*".Contains(c) || c < 32 ? '_' : c).ToArray());

    static string Dir(string name)
    {
        var dir = Path.Combine(Root, FolderName(name));
        if (!Directory.Exists(dir)) throw new DirectoryNotFoundException($"There is no profile called {name}.");
        return dir;
    }

    /// <summary>Checks a new profile name: what settings.ini and the game accept (15 characters, not empty, not taken).</summary>
    static string NewName(string name)
    {
        name = new string((name ?? "").Trim().Where(c => !char.IsControl(c) && c != '=').Take(15).ToArray());
        if (name.Length == 0) throw new ArgumentException("Give the profile a name.");
        if (Directory.Exists(Path.Combine(Root, FolderName(name)))) throw new ArgumentException($"A profile called {name} already exists.");
        return name;
    }

    /// <summary>The profile's XUID: its xuid file, else the one fm3.exe derives from the name (FNV-1a of the name's bytes).</summary>
    public static string XuidOf(string folder)
    {
        var file = Path.Combine(Root, folder, "xuid");
        try
        {
            var text = File.ReadAllText(file).Trim();
            if (text.Length == 16 && text[0] is 'E' or 'e') return text.ToUpperInvariant();
        }
        catch { }
        ulong h = 0xCBF29CE484222325;
        foreach (var b in Encoding.UTF8.GetBytes(folder))
            h = (h ^ b) * 0x100000001B3;
        return (0xE000000000000000 | (h & 0x0000FFFFFFFFFFFF)).ToString("X16");
    }

    /// <summary>Writes the xuid file if it's missing, so the saves stay valid under another folder name.</summary>
    static void PinXuid(string dir)
    {
        var file = Path.Combine(dir, "xuid");
        if (!File.Exists(file)) File.WriteAllText(file, XuidOf(Path.GetFileName(dir)) + "\n");
    }

    static void NotRunning()
    {
        if (Game.Running) throw new InvalidOperationException("Close the game first: it keeps the profile open.");
    }

    public static void SetActive(string name)
    {
        Dir(name);
        var s = GameSettings.Load();
        s.Profile = name;
        s.Save();
    }

    public static string Create(string name)
    {
        name = NewName(name);
        Directory.CreateDirectory(Path.Combine(Root, FolderName(name)));
        return name;
    }

    public static string Duplicate(string name, string newName)
    {
        NotRunning();
        var from = Dir(name);
        newName = NewName(newName);
        PinXuid(from);
        CopyDir(from, Path.Combine(Root, FolderName(newName)));
        return newName;
    }

    public static string Rename(string name, string newName)
    {
        NotRunning();
        var from = Dir(name);
        newName = NewName(newName);
        PinXuid(from);
        Directory.Move(from, Path.Combine(Root, FolderName(newName)));
        var s = GameSettings.Load();
        if (string.Equals(FolderName(s.Profile), Path.GetFileName(from), StringComparison.OrdinalIgnoreCase))
        {
            s.Profile = newName;
            s.Save();
        }
        return newName;
    }

    /// <summary>Deletes a profile, backing it up first (the backup is the way back).</summary>
    public static Backup Delete(string name)
    {
        NotRunning();
        var dir = Dir(name);
        var backup = MakeBackup(name, "deleted");
        Directory.Delete(dir, true);
        // Deleting the active profile: play another one, so the game doesn't quietly recreate it empty.
        var s = GameSettings.Load();
        if (string.Equals(FolderName(s.Profile), Path.GetFileName(dir), StringComparison.OrdinalIgnoreCase))
        {
            s.Profile = new DirectoryInfo(Root).EnumerateDirectories().Select(d => d.Name)
                .OrderBy(n => n, StringComparer.OrdinalIgnoreCase).FirstOrDefault() ?? "Player";
            s.Save();
        }
        return backup;
    }

    public static Backup MakeBackup(string name, string? tag = null)
    {
        var dir = Dir(name);
        PinXuid(dir);
        Directory.CreateDirectory(Backups);
        var stamp = DateTime.Now.ToString("yyyy-MM-dd HHmmss");
        var file = Path.Combine(Backups, $"{Path.GetFileName(dir)} {stamp}{(tag is null ? "" : " " + tag)}.zip");
        Zip(dir, file);
        var fi = new FileInfo(file);
        return new Backup(fi.FullName, Path.GetFileName(dir), fi.Length, fi.LastWriteTime);
    }

    public static List<Backup> ListBackups()
    {
        if (!Directory.Exists(Backups)) return [];
        return new DirectoryInfo(Backups).EnumerateFiles("*.zip").OrderByDescending(f => f.LastWriteTime)
            .Select(f => new Backup(f.FullName, ProfileInZip(f.FullName) ?? "?", f.Length, f.LastWriteTime)).ToList();
    }

    /// <summary>Restores a backup (or an exported zip) as a profile: over the profile it came from (backed up first),
    /// or as a new profile when a name is given.</summary>
    public static string Restore(string zip, string? asName)
    {
        NotRunning();
        var source = ProfileInZip(zip) ?? throw new InvalidDataException("That zip doesn't hold a Forza profile.");
        string name;
        if (string.IsNullOrWhiteSpace(asName))
        {
            name = source;
            if (Directory.Exists(Path.Combine(Root, FolderName(name))))
            {
                MakeBackup(name, "before restore");
                Directory.Delete(Path.Combine(Root, FolderName(name)), true);
            }
        }
        else
            name = NewName(asName);
        var target = Path.Combine(Root, FolderName(name));
        Directory.CreateDirectory(target);
        using var archive = ZipFile.OpenRead(zip);
        var prefix = source + "/";
        foreach (var e in archive.Entries)
        {
            var rel = e.FullName.Replace('\\', '/');
            if (!rel.StartsWith(prefix, StringComparison.OrdinalIgnoreCase) || rel.EndsWith('/')) continue;
            var dest = Path.GetFullPath(Path.Combine(target, rel[prefix.Length..]));
            if (!dest.StartsWith(Path.GetFullPath(target) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase)) continue;
            Directory.CreateDirectory(Path.GetDirectoryName(dest)!);
            e.ExtractToFile(dest, true);
        }
        // a zip made before the xuid file existed: the saves belong to the name it was made under
        var xuid = Path.Combine(target, "xuid");
        if (!File.Exists(xuid)) File.WriteAllText(xuid, XuidOf(source) + "\n");
        return name;
    }

    public static void Export(string name, string file)
    {
        var dir = Dir(name);
        PinXuid(dir);
        Zip(dir, file);
    }

    static string? ProfileInZip(string zip)
    {
        try
        {
            using var archive = ZipFile.OpenRead(zip);
            var first = archive.Entries.Select(e => e.FullName.Replace('\\', '/')).FirstOrDefault(n => n.Contains("/content/"));
            return first?[..first.IndexOf('/')];
        }
        catch { return null; }
    }

    static void Zip(string dir, string file)
    {
        var tmp = file + ".tmp";
        if (File.Exists(tmp)) File.Delete(tmp);
        ZipFile.CreateFromDirectory(dir, tmp, CompressionLevel.Optimal, includeBaseDirectory: true);
        File.Move(tmp, file, true);
    }

    internal static void CopyDir(string from, string to)
    {
        foreach (var d in Directory.GetDirectories(from, "*", SearchOption.AllDirectories))
            Directory.CreateDirectory(Path.Combine(to, Path.GetRelativePath(from, d)));
        Directory.CreateDirectory(to);
        foreach (var f in Directory.GetFiles(from, "*", SearchOption.AllDirectories))
            File.Copy(f, Path.Combine(to, Path.GetRelativePath(from, f)));
    }
}
