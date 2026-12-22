namespace NhlLegacyLauncher;

/// <summary>Where NHL Legacy keeps the player's own data. The game decides it
/// (src/nhllegacy_settings.cpp, SetPathDefaults): next to the exe in a portable copy
/// (portable.txt), else %APPDATA%\NHLLegacyRecomp.</summary>
static class NhlPaths
{
    public static string UserDataDir =>
        File.Exists(Path.Combine(AppPaths.BaseDir, "portable.txt"))
            ? Path.Combine(AppPaths.BaseDir, "user")
            : Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "NHLLegacyRecomp");

    /// <summary>The achievements: the runtime's unlocks (454109EC.toml) and the list with its
    /// icons that the game writes at every start (454109EC.list.json).</summary>
    public static string AchievementsDir => Path.Combine(UserDataDir, "achievements");

    /// <summary>The Ultimate Team save (HutSave.cs).</summary>
    public static string HutDir => Path.Combine(UserDataDir, "hut");

    /// <summary>The player's mods: beside the exe when the game plays from a disc image, as the
    /// launcher sets it up (BesideGameFolder in src/nhllegacy_settings.cpp).</summary>
    public static string ModsDir => Path.Combine(AppPaths.BaseDir, "mods");

    /// <summary>Whether this copy of the game is running (not another one elsewhere, such as a
    /// developer's build): it reads its settings and mods only as it starts.</summary>
    public static bool GameRunning()
    {
        foreach (var p in System.Diagnostics.Process.GetProcessesByName(Path.GetFileNameWithoutExtension(AppPaths.GameExe)))
        {
            using (p)
            {
                try
                {
                    if (string.Equals(p.MainModule?.FileName, AppPaths.GameExe, StringComparison.OrdinalIgnoreCase)) return true;
                }
                catch (Exception ex) when (ex is System.ComponentModel.Win32Exception or InvalidOperationException) { }
            }
        }
        return false;
    }
}
