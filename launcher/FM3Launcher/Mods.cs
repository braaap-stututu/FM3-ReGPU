namespace FM3Launcher;

/// <summary>
/// Mod groups in the user folder's mods\ (2026-12-03): a folder named &lt;group&gt;@&lt;variant&gt; is one variant of a
/// group, and the game uses only the variant settings.ini mod_&lt;group&gt;=&lt;variant&gt; names (none when unset or off;
/// src/kernel/imports_io.cpp ModFolderActive). Project Forza Plus 3's modes are such a group (tools/pfp3_mod.py builds
/// pfp3@normal, pfp3@normal-harder-ai, pfp3@hard, ...). Plain mod folders are always on and not listed here.
/// </summary>
public static class Mods
{
    public static string Dir => Path.Combine(Paths.User, "mods");

    public sealed record Variant(string Value, string Name, string Description);
    public sealed record Group(string Id, string Title, string Description, string Chosen, List<Variant> Variants, string? Info);

    // Names and short descriptions for the groups we know (from PFP-3's own notes, in _pfp3-info).
    static readonly Dictionary<string, (string Title, string Description)> KnownGroups = new()
    {
        ["pfp3"] = ("Project Forza Plus 3",
            "Community overhaul of FM3's cars and career by its PFP-3 authors (made for Xenia, rebuilt here as a mod): real turbos and superchargers on every car, engine and drivetrain swaps, a 100-points-per-class PI scale up to 1100, realistic fuel and tyre wear, FM4-style tyre physics, tougher AI. A new profile suits it best: the career modes change starter cars and rewards."),
    };

    static readonly Dictionary<string, string> KnownModes = new()
    {
        ["normal"] = "Normal: six 2000s sport compacts to start, every event open from the start, no driver-level reward cars, sharper AI",
        ["hard"] = "Hard: start in F class with a pre-1990 car, the next class opens every 5 levels, Event List races 50% longer, half the winnings",
        ["sandbox"] = "Sandbox: every car and upgrade costs 1 credit",
        ["vanilla"] = "Vanilla: FM3's own career, with PFP-3's car changes",
    };

    static string ModeName(string mode) => mode switch
    {
        "normal" => "Normal", "hard" => "Hard", "sandbox" => "Sandbox", "vanilla" => "Vanilla",
        _ => char.ToUpperInvariant(mode[0]) + mode[1..],
    };

    public static List<Group> List()
    {
        var groups = new List<Group>();
        if (!Directory.Exists(Dir)) return groups;
        var settings = Settings();
        var byGroup = new SortedDictionary<string, List<string>>(StringComparer.OrdinalIgnoreCase);
        foreach (var d in Directory.EnumerateDirectories(Dir))
        {
            var name = Path.GetFileName(d);
            int at = name.IndexOf('@');
            if (name.StartsWith('_') || name.StartsWith('.') || at <= 0 || at == name.Length - 1) continue;
            var g = name[..at].ToLowerInvariant();
            if (!byGroup.TryGetValue(g, out var list)) byGroup[g] = list = [];
            list.Add(name[(at + 1)..].ToLowerInvariant());
        }
        foreach (var (g, values) in byGroup)
        {
            var variants = values.OrderBy(v => v.Replace("-harder-ai", "~")).Select(v =>
            {
                var harder = v.EndsWith("-harder-ai");
                var mode = harder ? v[..^"-harder-ai".Length] : v;
                var name = g == "pfp3" ? ModeName(mode) + (harder ? " + Harder AI" : "") : v;
                var desc = g == "pfp3" && KnownModes.TryGetValue(mode, out var d) ? d + (harder ? "; with PFP-3's optional harder AI" : "") : "";
                return new Variant(v, name, desc);
            }).ToList();
            var known = KnownGroups.TryGetValue(g, out var k) ? k : (g, "");
            var info = Path.Combine(Dir, "_" + g + "-info");
            settings.TryGetValue("mod_" + g, out var chosen);
            groups.Add(new Group(g, known.Item1, known.Item2, string.IsNullOrEmpty(chosen) ? "off" : chosen.ToLowerInvariant(), variants,
                Directory.Exists(info) ? info : null));
        }
        return groups;
    }

    /// <summary>Chooses a group's variant (or "off"): settings.ini mod_&lt;group&gt;=, every other line kept.</summary>
    public static void Choose(string group, string variant)
    {
        if (Game.Running) throw new InvalidOperationException("Close the game first: it reads its mods when it starts.");
        group = group.ToLowerInvariant();
        variant = variant.ToLowerInvariant();
        if (group.Any(c => !char.IsLetterOrDigit(c) && c != '-' && c != '_')) throw new ArgumentException("Unknown mod.");
        if (variant != "off" && !Directory.Exists(Path.Combine(Dir, group + "@" + variant))) throw new ArgumentException("That mod variant isn't installed.");
        var key = "mod_" + group;
        var lines = File.Exists(Paths.SettingsFile) ? File.ReadAllLines(Paths.SettingsFile).ToList() : ["# Forza Motorsport 3 (fm3) settings; the launcher edits this file."];
        int i = lines.FindIndex(l => l.Trim().StartsWith(key + "=", StringComparison.OrdinalIgnoreCase));
        var line = key + "=" + variant;
        if (i >= 0) lines[i] = line; else lines.Add(line);
        Directory.CreateDirectory(Paths.User);
        File.WriteAllText(Paths.SettingsFile, string.Join("\n", lines) + "\n");
    }

    static Dictionary<string, string> Settings()
    {
        var map = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        if (!File.Exists(Paths.SettingsFile)) return map;
        foreach (var raw in File.ReadAllLines(Paths.SettingsFile))
        {
            var line = raw.Trim();
            int eq = line.IndexOf('=');
            if (line.StartsWith('#') || line.StartsWith(';') || eq <= 0) continue;
            map[line[..eq].Trim()] = line[(eq + 1)..].Trim();
        }
        return map;
    }
}
