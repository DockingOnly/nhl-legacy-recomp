using System.Windows;
using System.Windows.Media;
using System.Windows.Threading;

namespace NhlLegacyLauncher;

public partial class App : Application
{
    /// <summary>NHL Legacy as the launcher core knows it. The game plays from the player's disc
    /// image where it is (title.game_root at the top of nhllegacy.toml, the SDK's setting):
    /// nothing is unpacked.</summary>
    internal static readonly GameProfile Profile = new()
    {
        Id = "nhllegacy",
        Title = "NHL Legacy Edition",
        TitleId = 0x454109EC,
        KnownXexSha256 = "d818eb15775c1fee34b057b0fc494b211535d07123230ee45bd7d40991c55624",
        OnDisc = true,
        DiscImageSetting = "title.game_root",
        InstallExtra = ["dock-fonts", "nhllegacy-import.exe"],
        // user: a portable copy's saves (NhlPaths), Ultimate Team's in user\hut.
        PlayerOwned = ["mods", "boot-art", "cache", "user", "hut"],
        CrashDumpPattern = "nhllegacy_crash_*.dmp",
    };

    protected override void OnStartup(StartupEventArgs e)
    {
        GameProfile.Use(Profile);
        DispatcherUnhandledException += OnUnhandled;
        base.OnStartup(e);
        // RecompLauncher's setup step and Play run without a window (Dock.Launcher's LauncherCli).
        if (LauncherCli.Handles(e.Args))
        {
            Shutdown(LauncherCli.Run(e.Args));
            return;
        }
        // Dock UI's glass in the game's own accent, the one its overlays use (src/main.cpp).
        DockUi.DockTheme.SetAccent(Color.FromRgb(0xFF, 0x57, 0x5C), animate: false);
        new MainWindow().Show();
    }

    static void OnUnhandled(object sender, DispatcherUnhandledExceptionEventArgs e)
    {
        try
        {
            Directory.CreateDirectory(AppPaths.LogsDir);
            File.AppendAllText(Path.Combine(AppPaths.LogsDir, "launcher-error.log"), $"{DateTime.Now:u} {e.Exception}\n\n");
        }
        catch (Exception) { }
        MessageBox.Show(e.Exception.Message, "NHL Ultimate Legacy", MessageBoxButton.OK, MessageBoxImage.Error);
        e.Handled = true;
    }
}
