using System.Buffers.Binary;
using System.IO.Compression;
using System.Text;
using System.Text.RegularExpressions;

namespace NhlLegacyLauncher;

/// <summary>The Ultimate Team save the game writes in its user folder's hut\: per player
/// &lt;XUID&gt;.hut, with its last good copy (.hut.bak) and a temporary file (.hut.tmp) a stopped
/// save can leave. The launcher never reads more than the header and never deletes any of
/// it.</summary>
static class HutSave
{
    /// <summary>In the order Reset renames them: the main save last, so a reset that stops
    /// midway never leaves an older copy to come back in its place.</summary>
    static readonly string[] Live = [".hut.tmp", ".hut.bak", ".hut"];

    static IEnumerable<string> Files(string folder) =>
        Directory.Exists(folder) ? Directory.GetFiles(folder) : [];

    static List<string> LiveFiles(string folder) =>
        Live.SelectMany(end => Files(folder).Where(f => f.EndsWith(end, StringComparison.OrdinalIgnoreCase))).ToList();

    public static bool Exists(string folder)
    {
        try { return LiveFiles(folder).Count > 0; }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return false; }
    }

    /// <summary>Starts Ultimate Team over by renaming every player's save aside (.reset-date).
    /// Throws IOException or UnauthorizedAccessException when one can't be renamed; those
    /// after it stay as they were.</summary>
    public static void Reset(string folder, DateTime now)
    {
        string suffix = $".reset-{now:yyyyMMdd-HHmmss}";
        foreach (string file in LiveFiles(folder))
        {
            string aside = file + suffix;
            for (int n = 2; File.Exists(aside) || Directory.Exists(aside); n++) aside = $"{file}{suffix}-{n}";
            File.Move(file, aside);
        }
    }

    /// <summary>For a problem report: each save file's size and format version. Nothing from
    /// inside the saves, and no file names: they hold the player's XUID.</summary>
    public static string Summary(string folder)
    {
        var s = new StringBuilder("Ultimate Team save files (sizes and format versions only)\r\n");
        var players = Files(folder)
            .Select(f => (Path: f, Name: Regex.Match(Path.GetFileName(f), @"^([0-9a-f]{16})(\..+)$", RegexOptions.IgnoreCase)))
            .Where(f => f.Name.Success)
            .GroupBy(f => f.Name.Groups[1].Value.ToUpperInvariant())
            .OrderBy(g => g.Key, StringComparer.Ordinal)
            .ToList();
        for (int i = 0; i < players.Count; i++)
        {
            s.Append($"\r\nplayer {i + 1}\r\n");
            foreach (var f in players[i].OrderBy(f => f.Path, StringComparer.OrdinalIgnoreCase))
                s.Append($"  {Kind(f.Name.Groups[2].Value)}: {Describe(f.Path)}\r\n");
        }
        if (players.Count == 0) s.Append("\r\nnone\r\n");
        string old = Path.Combine(folder, "hut.json");
        if (File.Exists(old)) s.Append($"\r\nold test save (hut.json): {new FileInfo(old).Length} bytes\r\n");
        return s.ToString();
    }

    // What a file is, in our own words: nothing of its name goes into the report.
    static string Kind(string ending) => ending.ToLowerInvariant() switch
    {
        ".hut" => "save",
        ".hut.bak" => "last good copy",
        ".hut.tmp" => "unfinished save",
        var e when e.Contains(".damaged-") => "set aside as damaged",
        var e when e.Contains(".reset-") => "set aside by a reset",
        _ => "other file",
    };

    // The size, and the version from the header: "NHUT", then a little-endian u32.
    static string Describe(string path)
    {
        try
        {
            using var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            Span<byte> head = stackalloc byte[8];
            bool ours = file.ReadAtLeast(head, head.Length, throwOnEndOfStream: false) == head.Length && head[..4].SequenceEqual("NHUT"u8);
            return $"{file.Length} bytes, " + (ours ? $"format {BinaryPrimitives.ReadUInt32LittleEndian(head[4..])}" : "no save header");
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return "couldn't be read"; }
    }

    /// <summary>Adds hut.txt (<see cref="Summary"/>) to a problem report's zip. It works on a
    /// copy, so a failure leaves the report as it was, without it.</summary>
    public static void AddToReport(string zipPath, string folder)
    {
        string copy = zipPath + ".tmp";
        try
        {
            string summary = Summary(folder);
            File.Copy(zipPath, copy, overwrite: true);
            using (var zip = ZipFile.Open(copy, ZipArchiveMode.Update))
            using (var w = new StreamWriter(zip.CreateEntry("hut.txt").Open(), new UTF8Encoding(false)))
                w.Write(summary);
            File.Move(copy, zipPath, overwrite: true);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            try { File.Delete(copy); }
            catch (Exception again) when (again is IOException or UnauthorizedAccessException) { }
        }
    }
}
