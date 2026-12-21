namespace NhlLegacyLauncher;

/// <summary>A mod in the mods folder, in load order.</summary>
sealed class ModEntry
{
    public required string Name { get; init; }
    public bool On { get; set; } = true;
    /// <summary>imported or my: loads after every listed mod, in that order, and isn't moved.</summary>
    public bool Fixed { get; init; }
    /// <summary>Its files counted yet (LoadOrder.Measure).</summary>
    public bool Measured { get; set; }
    public int Files { get; set; }
    public long Bytes { get; set; }
    /// <summary>The game files it changes: its top-level names (an archive is a folder).</summary>
    public IReadOnlyList<string> Changes { get; set; } = [];
}

/// <summary>mods\load-order.txt, read and written the way the game reads it (LoadOrder in
/// src/nhllegacy_mods.cpp): one folder name a line, lower wins where two mods replace the same
/// file, '#' before a name turns it off, a folder the list doesn't name loads after the listed
/// ones, and imported then my load last unless the list names them. Keep the two in step.</summary>
static class LoadOrder
{
    public const string FileName = "load-order.txt";

    /// <summary>The folders with fixed places after every listed mod, in their order.</summary>
    static readonly string[] SlotFolders = ["imported", "my"];

    static bool IsSlot(string name) => SlotFolders.Contains(name, StringComparer.OrdinalIgnoreCase);

    /// <summary>The comment the game writes at the top of a new list (nhllegacy_mods.cpp).</summary>
    static readonly string[] Header =
    [
        "# The mods in this folder, in the order they load: lower in the list wins where two",
        "# replace the same file. Put # before a mod to turn it off. A new mod folder is added",
        "# at the end the next time the game starts.",
        "# Two folders load after all of these without being listed: imported (content the",
        "# importers bring from your other EA games), then my (your own edits). A line",
        "# \"# imported\" turns it off; naming it here puts it at that line instead.",
    ];

    /// <summary>The mods folder the game reads: nhllegacy.mods_folder, else mods beside the exe
    /// (the launcher's install plays from a disc image or game\ beside it: BesideGameFolder).</summary>
    public static string Folder(string toml) =>
        GameConfig.Get(toml, "nhllegacy.mods_folder") is { Length: > 0 } named
            ? Path.GetFullPath(Path.Combine(AppPaths.BaseDir, named))
            : NhlPaths.ModsDir;

    /// <summary>Every mod folder, in the order the game loads them, each on or off.</summary>
    public static List<ModEntry> Read(string folder)
    {
        var folders = Directory.Exists(folder)
            ? Directory.GetDirectories(folder).Select(Path.GetFileName).OfType<string>()
                .OrderBy(n => n, StringComparer.OrdinalIgnoreCase).ToList()
            : [];
        string? Find(string name) => folders.FirstOrDefault(f => string.Equals(f, name, StringComparison.OrdinalIgnoreCase));

        var order = new List<ModEntry>();
        var named = new HashSet<string>(StringComparer.OrdinalIgnoreCase);    // off ones too
        var slotsOff = new HashSet<string>(StringComparer.OrdinalIgnoreCase); // "# imported"
        string list = Path.Combine(folder, FileName);
        if (File.Exists(list))
        {
            foreach (string raw in File.ReadAllLines(list))
            {
                string text = raw.Trim();
                if (text.Length == 0) continue;
                bool off = text.StartsWith('#');
                if (off) text = text[1..].TrimStart();
                if (text.Length == 0) continue;
                // Only a line naming a folder counts: the rest are notes.
                if (Find(text) is not { } dir || !named.Add(dir)) continue;
                // A slot folder named on a line loads there like any other mod; "# imported"
                // turns it off in its fixed place.
                if (off && IsSlot(dir)) slotsOff.Add(dir);
                else order.Add(new ModEntry { Name = dir, On = !off });
            }
        }
        foreach (string f in folders)
        {
            if (!named.Contains(f) && !IsSlot(f)) order.Add(new ModEntry { Name = f });
        }
        foreach (string slot in SlotFolders)
        {
            if (Find(slot) is not { } dir) continue;
            if (slotsOff.Contains(dir)) order.Add(new ModEntry { Name = dir, Fixed = true, On = false });
            else if (!named.Contains(dir)) order.Add(new ModEntry { Name = dir, Fixed = true });
        }
        return order;
    }

    /// <summary>Writes the list: the file's own notes first (the game's header, the player's),
    /// then each mod in order, '#' before the ones turned off. A slot folder in its fixed place is
    /// left out when on, as the game leaves it, and written "# imported" when off.</summary>
    public static void Write(string folder, IReadOnlyList<ModEntry> mods)
    {
        string list = Path.Combine(folder, FileName);
        var names = new HashSet<string>(mods.Select(m => m.Name), StringComparer.OrdinalIgnoreCase);
        var notes = new List<string>();
        if (File.Exists(list))
        {
            foreach (string raw in File.ReadAllLines(list))
            {
                string text = raw.Trim();
                if (text.Length == 0) continue;
                string name = text.StartsWith('#') ? text[1..].TrimStart() : text;
                if (text.StartsWith('#') && !names.Contains(name)) notes.Add(raw.TrimEnd());
            }
        }
        if (notes.Count == 0) notes.AddRange(Header);
        var lines = new List<string>(notes);
        foreach (var m in mods)
        {
            if (m.Fixed && m.On) continue;
            lines.Add((m.On ? "" : "# ") + m.Name);
        }
        Directory.CreateDirectory(folder);
        string tmp = list + ".tmp";
        File.WriteAllText(tmp, string.Join("\r\n", lines) + "\r\n");
        File.Move(tmp, list, overwrite: true);
    }

    /// <summary>Counts a mod's files and lists what it changes. Slow for the importers' thousands
    /// of files, so it runs off the UI thread; the caller puts the result on the entry.</summary>
    public static (int Files, long Bytes, List<string> Changes) Measure(string folder, string name)
    {
        var dir = new DirectoryInfo(Path.Combine(folder, name));
        int files = 0;
        long bytes = 0;
        var changes = new List<string>();
        try
        {
            foreach (var f in dir.EnumerateFiles("*", SearchOption.AllDirectories))
            {
                files++;
                bytes += f.Length;
            }
            changes.AddRange(dir.EnumerateFileSystemInfos().Select(i => i.Name).OrderBy(n => n, StringComparer.OrdinalIgnoreCase));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
        return (files, bytes, changes);
    }
}
