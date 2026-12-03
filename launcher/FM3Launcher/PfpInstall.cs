using System.IO.Compression;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.Data.Sqlite;

namespace FM3Launcher;

/// <summary>
/// Installs Project Forza Plus 3 (a community mod made for Xenia) as mods of this port, from the player's own copy of
/// the PFP-3 release (its folder or a .zip). The C# form of tools/pfp3_mod.py (same rules; the script's docstring has
/// the reasoning): PFP-3's databases are the original FM3's, so each career mode's database is merged into the
/// Ultimate Collection's own (Media\DB\gamedb.slt of the game folder) table by table: PFP-3's rows (the mode database,
/// then its DLC databases) win, ours stay only for cars, engines and tracks PFP-3 doesn't have, rewards / event
/// entrants / backfire levels are PFP-3's alone, and Data_Car keeps our IsInstalled. With PFP-3's Audio, Effects,
/// GameTunableSettings and Physics files that gives mods\pfp3@&lt;mode&gt;[-harder-ai] (8 variants, chosen on the Mods
/// tab, settings.ini mod_pfp3=) and its notes in mods\_pfp3-info. PFP-3's default.xex, TrackSettings.xml, Xenia config,
/// fps physics files and DLC copies are not used (the game handles the file-hash check, the AI rate and the DLC).
/// </summary>
public static class PfpInstall
{
    static readonly (string Value, string Folder)[] Modes =
        [("normal", "Normal Mode"), ("hard", "Hard Mode"), ("sandbox", "Sandbox Mode"), ("vanilla", "Vanilla Mode")];
    static readonly string[] SettingsFolders = ["Audio", "Effects", "GameTunableSettings", "Physics"];
    static readonly HashSet<string> Owned = ["Rewards_DriverLevelv3", "EventParticipants", "BackfireLevels"];
    static readonly HashSet<string> CarColumns = ["carid", "car_id", "ordinal"];
    static readonly HashSet<string> TrackColumns = ["trackid", "track_id", "tracks_id"];

    /// <summary>Installs from a PFP-3 folder or .zip. report gets progress lines. Returns the variants built.</summary>
    public static int Install(string source, Action<string> report)
    {
        if (Game.Running) throw new InvalidOperationException("Close the game first: it reads its mods when it starts.");
        var baseDb = Find(Paths.GameDir, "Media", "DB", "gamedb.slt")
            ?? throw new FileNotFoundException("The game folder has no Media\\DB\\gamedb.slt: install the game files (Play tab) first.");
        string? temp = null;
        try
        {
            var root = source;
            if (File.Exists(source))
            {
                if (!source.EndsWith(".zip", StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("Pick the Project Forza Plus 3 folder, or its .zip. A .7z or .rar: extract it first.");
                temp = Path.Combine(Mods.Dir, ".pfp3-unpack");
                if (Directory.Exists(temp)) Directory.Delete(temp, true);
                report("Unpacking the zip...");
                ZipFile.ExtractToDirectory(source, temp);
                root = temp;
            }
            root = LocateRelease(root) ?? throw new InvalidDataException(
                "That isn't the Project Forza Plus 3 release: it needs its \"Game Mode DBs\" and \"Main Game Changes\" folders.");
            var changes = Find(root, "Main Game Changes", "Media") ?? throw new InvalidDataException("No \"Main Game Changes\\Media\" folder in the release.");
            Directory.CreateDirectory(Mods.Dir);
            var old = Path.Combine(Mods.Dir, "pfp3"); // the single folder of the first script version
            if (Directory.Exists(old)) Directory.Delete(old, true);
            int built = 0;
            foreach (var (mode, folder) in Modes)
            {
                var modeDir = Find(root, "Game Mode DBs", folder);
                if (modeDir is null) { report($"{folder}: not in this release, skipped."); continue; }
                foreach (var harder in new[] { false, true })
                {
                    var db = harder ? Find(modeDir, "Harder AI", "gamedb.slt") : Find(modeDir, "gamedb.slt");
                    if (db is null) continue;
                    var name = "pfp3@" + mode + (harder ? "-harder-ai" : "");
                    report($"Building {folder}{(harder ? " with Harder AI" : "")}...");
                    var tables = Build(baseDb, db, modeDir, changes, name, $"{folder}{(harder ? " with Harder AI" : "")}");
                    report($"{name}: {tables} tables changed");
                    built++;
                }
            }
            if (built == 0) throw new InvalidDataException("No career-mode databases found in the release.");
            CopyNotes(root);
            report($"Project Forza Plus 3 installed: {built} modes. Pick one on the Mods tab, and start a new profile for it.");
            return built;
        }
        finally
        {
            if (temp is not null && Directory.Exists(temp)) try { Directory.Delete(temp, true); } catch (IOException) { }
        }
    }

    // The release folder itself, or the one folder inside a zip / folder that holds it.
    static string? LocateRelease(string dir)
    {
        if (Find(dir, "Game Mode DBs") is not null && Find(dir, "Main Game Changes") is not null) return dir;
        foreach (var sub in Directory.EnumerateDirectories(dir))
            if (Find(sub, "Game Mode DBs") is not null && Find(sub, "Main Game Changes") is not null) return sub;
        return null;
    }

    static string? Find(string root, params string[] parts)
    {
        var path = root;
        foreach (var part in parts)
        {
            if (!Directory.Exists(path)) return null;
            var hit = Directory.EnumerateFileSystemEntries(path).FirstOrDefault(e => string.Equals(Path.GetFileName(e), part, StringComparison.OrdinalIgnoreCase));
            if (hit is null) return null;
            path = hit;
        }
        return path;
    }

    static string Q(string name) => "[" + name.Replace("]", "]]") + "]";

    static List<string> Column(SqliteConnection c, string sql, int col = 0)
    {
        var list = new List<string>();
        using var cmd = c.CreateCommand();
        cmd.CommandText = sql;
        using var r = cmd.ExecuteReader();
        while (r.Read()) list.Add(r.IsDBNull(col) ? "" : Convert.ToString(r.GetValue(col), System.Globalization.CultureInfo.InvariantCulture)!);
        return list;
    }

    static long Scalar(SqliteConnection c, string sql)
    {
        using var cmd = c.CreateCommand();
        cmd.CommandText = sql;
        return Convert.ToInt64(cmd.ExecuteScalar() ?? 0L);
    }

    static void Exec(SqliteConnection c, string sql, params (string, object)[] args)
    {
        using var cmd = c.CreateCommand();
        cmd.CommandText = sql;
        foreach (var (k, v) in args) cmd.Parameters.AddWithValue(k, v);
        cmd.ExecuteNonQuery();
    }

    // (pk, name) of each column, in order.
    static List<(string Name, int Pk)> Info(SqliteConnection c, string table)
    {
        var list = new List<(string, int)>();
        using var cmd = c.CreateCommand();
        cmd.CommandText = $"PRAGMA main.table_info({Q(table)})";
        using var r = cmd.ExecuteReader();
        while (r.Read()) list.Add((r.GetString(1), r.GetInt32(5)));
        return list;
    }

    static int Build(string baseDb, string pfpDb, string modeDir, string changes, string name, string title)
    {
        var tmp = Path.Combine(Mods.Dir, "." + name + ".building.slt"); // '.': not used while it is built
        File.Copy(baseDb, tmp, true);
        int changed = 0;
        using (var db = new SqliteConnection(new SqliteConnectionStringBuilder { DataSource = tmp, Pooling = false }.ToString()))
        {
            db.Open();
            Exec(db, "ATTACH $p AS pfp", ("$p", pfpDb));
            var tables = Column(db, "SELECT name FROM main.sqlite_master WHERE type='table' ORDER BY name");
            var pfpTables = Column(db, "SELECT name FROM pfp.sqlite_master WHERE type='table'").ToHashSet();

            // PFP-3's rows: the mode database, then each DLC merge database in priority order (first row of a key wins).
            foreach (var t in tables.Where(pfpTables.Contains))
            {
                Exec(db, $"CREATE TEMP TABLE {Q("pf_" + t)} AS SELECT * FROM pfp.{Q(t)} WHERE 0");
                var pk = Info(db, t).Where(x => x.Pk > 0).Select(x => Q(x.Name)).ToList();
                if (pk.Count > 0) Exec(db, $"CREATE UNIQUE INDEX temp.{Q("pfk_" + t)} ON {Q("pf_" + t)} ({string.Join(",", pk)})");
                Exec(db, $"INSERT OR IGNORE INTO {Q("pf_" + t)} SELECT * FROM pfp.{Q(t)}");
            }
            foreach (var dlc in DlcDatabases(modeDir))
            {
                Exec(db, "ATTACH $p AS dlc", ("$p", dlc));
                foreach (var t in Column(db, "SELECT name FROM dlc.sqlite_master WHERE type='table'"))
                    if (tables.Contains(t) && pfpTables.Contains(t))
                        try { Exec(db, $"INSERT OR IGNORE INTO {Q("pf_" + t)} SELECT * FROM dlc.{Q(t)}"); }
                        catch (SqliteException) { } // a table whose columns differ: PFP-3's mode database has it
                Exec(db, "DETACH dlc");
            }

            var installed = new List<(long Id, long Installed)>();
            using (var cmd = db.CreateCommand())
            {
                cmd.CommandText = "SELECT Id, IsInstalled FROM main.Data_Car";
                using var r = cmd.ExecuteReader();
                while (r.Read()) installed.Add((r.GetInt64(0), r.IsDBNull(1) ? 0 : r.GetInt64(1)));
            }

            using (var tx = db.BeginTransaction())
            {
                foreach (var t in tables.Where(pfpTables.Contains))
                {
                    var info = Info(db, t);
                    var cols = info.Select(x => x.Name).ToList();
                    var pk = info.Where(x => x.Pk > 0).Select(x => x.Name).ToList();
                    string? car = t is "Data_Car" or "CarTrackOffsets" or "Data_CarBody" ? "Id" : cols.FirstOrDefault(c => CarColumns.Contains(c.ToLowerInvariant()));
                    string? track = t == "Tracks" ? "id" : cols.FirstOrDefault(c => TrackColumns.Contains(c.ToLowerInvariant()));
                    string? engine = t == "Data_Engine" ? null : cols.FirstOrDefault(c => c.Equals("EngineID", StringComparison.OrdinalIgnoreCase));
                    var pf = Q("pf_" + t);
                    if (Scalar(db, $"SELECT count(*) FROM (SELECT * FROM main.{Q(t)} EXCEPT SELECT * FROM temp.{pf})") == 0 &&
                        Scalar(db, $"SELECT count(*) FROM (SELECT * FROM temp.{pf} EXCEPT SELECT * FROM main.{Q(t)})") == 0)
                        continue;
                    string keep;
                    bool union = false;
                    if (Owned.Contains(t)) keep = "0";
                    else if (car is not null) keep = $"{Q(car)} NOT IN (SELECT [Id] FROM temp.pf_Data_Car)";
                    else if (engine is not null) keep = $"{Q(engine)} NOT IN (SELECT EngineID FROM temp.pf_Data_Engine)";
                    else if (track is not null) keep = $"{Q(track)} NOT IN (SELECT id FROM temp.pf_Tracks)";
                    else if (pk.Count == 1) keep = $"{Q(pk[0])} NOT IN (SELECT {Q(pk[0])} FROM temp.{pf})";
                    else if (pk.Count > 1)
                    {
                        var k = string.Join(",", pk.Select(Q));
                        keep = $"({k}) NOT IN (SELECT {k} FROM temp.{pf})";
                    }
                    else { keep = "1"; union = true; }
                    Exec(db, $"CREATE TEMP TABLE keep AS SELECT * FROM main.{Q(t)} WHERE {keep}");
                    Exec(db, $"DELETE FROM main.{Q(t)}");
                    Exec(db, $"INSERT OR IGNORE INTO main.{Q(t)} SELECT * FROM temp.{pf}");
                    Exec(db, union ? $"INSERT INTO main.{Q(t)} SELECT * FROM temp.keep EXCEPT SELECT * FROM main.{Q(t)}"
                                   : $"INSERT OR IGNORE INTO main.{Q(t)} SELECT * FROM temp.keep");
                    Exec(db, "DROP TABLE temp.keep");
                    changed++;
                }
                // Installed stays with the content packs the player has.
                foreach (var (id, inst) in installed)
                    Exec(db, "UPDATE main.Data_Car SET IsInstalled = $i WHERE Id = $id", ("$i", inst), ("$id", id));
                tx.Commit();
            }
            Exec(db, "DETACH pfp");
            Exec(db, "VACUUM");
        }

        var modRoot = Path.Combine(Mods.Dir, name);
        if (Directory.Exists(modRoot)) Directory.Delete(modRoot, true);
        var media = Path.Combine(modRoot, "game", "Media");
        Directory.CreateDirectory(Path.Combine(media, "DB"));
        File.Move(tmp, Path.Combine(media, "DB", "gamedb.slt"));
        foreach (var folder in SettingsFolders)
        {
            var src = Find(changes, folder);
            if (src is null || !Directory.Exists(src)) continue;
            foreach (var f in Directory.EnumerateFiles(src, "*", SearchOption.AllDirectories))
            {
                var dest = Path.Combine(media, Path.GetRelativePath(changes, f));
                Directory.CreateDirectory(Path.GetDirectoryName(dest)!);
                File.Copy(f, dest, true);
            }
        }
        File.WriteAllText(Path.Combine(modRoot, "README.txt"),
            $"Project Forza Plus 3, {title}, installed by the launcher.\r\nUsed when settings.ini has mod_pfp3={name[(name.IndexOf('@') + 1)..]} (launcher: Mods). PFP-3's own notes: ..\\_pfp3-info\r\n");
        return changed;
    }

    static IEnumerable<string> DlcDatabases(string modeDir)
    {
        var root = Find(modeDir, "DLC DBs");
        if (root is null || !Directory.Exists(root)) return [];
        var re = new Regex(@"^(\d+)_merge\.slt$", RegexOptions.IgnoreCase);
        var found = new List<(int Prio, string Pack, string Path)>();
        foreach (var pack in Directory.EnumerateDirectories(root).OrderBy(p => Path.GetFileName(p), StringComparer.Ordinal))
            foreach (var f in Directory.EnumerateFiles(pack, "*", SearchOption.AllDirectories))
                if (re.Match(Path.GetFileName(f)) is { Success: true } m) found.Add((int.Parse(m.Groups[1].Value), Path.GetFileName(pack), f));
        return found.OrderBy(x => x.Prio).ThenBy(x => x.Pack, StringComparer.Ordinal).ThenBy(x => x.Path, StringComparer.Ordinal).Select(x => x.Path);
    }

    static void CopyNotes(string root)
    {
        var dest = Path.Combine(Mods.Dir, "_pfp3-info");
        Directory.CreateDirectory(dest);
        if (Find(root, "Install Instructions and Other Info") is { } docs && Directory.Exists(docs))
            foreach (var f in Directory.EnumerateFiles(docs, "*.txt")) File.Copy(f, Path.Combine(dest, Path.GetFileName(f)), true);
        if (Find(root, "Main Game Changes", "PhysicsSettings.ini for higher FPS") is { } fps && Directory.Exists(fps))
            foreach (var f in Directory.EnumerateFiles(fps, "*.txt")) File.Copy(f, Path.Combine(dest, "Physics - " + Path.GetFileName(f)), true);
        File.WriteAllText(Path.Combine(dest, "README - in this port.txt"), PortNotes.Replace("\n", "\r\n"), Encoding.UTF8);
    }

    const string PortNotes = """
        Project Forza Plus 3 in FM3-ReGPU (written by the launcher)

        The other files here are PFP-3's own notes, made for Xenia. In this port:

        - Installing: nothing to replace. The launcher (Mods tab, Install Project Forza Plus 3) built the mod from the
          PFP-3 release into mods\pfp3@<mode> folders; the game files, its default.xex and your DLC stay as they are.
          PFP-3's default.xex only renamed five entries of the game's file-hash table so its edited files load; this
          port does that by itself for any file a mod replaces.
        - Switching career modes: the launcher's Mods tab (or settings.ini mod_pfp3=normal | hard | sandbox | vanilla,
          each also with -harder-ai; off = the plain game). PFP-3 suggests a new profile per mode, and so do we: each
          profile remembers the mode it was started or converted with (profiles\<name>\mods.ini), and the launcher
          shows it and warns when it is about to be played with another mode or without the mod.
        - DLC: not needed from PFP-3's folder. Its car data for every DLC car is in the mod's database; the cars'
          models come from your own Disc 2 and DLC packs, installed with the launcher.
        - Higher frame rates (Physics - If you do not see your fps here.txt): not needed. PFP-3 raised
          CarPhysicsUpdateHz with the frame rate so the AI kept cornering properly; this port runs the AI 60 times a
          second at any frame rate instead (FM3_AI_HZ, the fix the FM2 port found), with PFP-3's own physics rate.
        - Camera field of view (Instructions - Changing Camera FOV.txt): put your edited copy of
          Media\Camera\CameraSettings.ini in a mod folder of its own,
          mods\my-fov\game\Media\Camera\CameraSettings.ini, instead of editing the game files.
        - Best visual quality / Xenia config: don't apply. The shadows PFP-3 switched off for Xenia are left on here
          (its TrackSettings.xml files are not used).
        - Not included: the skip-intro saves.

        """;
}
