using System.Collections.Concurrent;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Imaging;
using System.Windows.Shell;
using System.Windows.Shapes;
using System.Windows.Threading;
using DockUi;
using IOPath = System.IO.Path;

namespace NhlLegacyLauncher;

public partial class MainWindow : Window, IBuildReporter
{
    readonly KitInfo? _kit = KitInfo.Load();
    readonly LauncherSettings _settings = LauncherSettings.Load();
    GameSource? _source;
    ToolchainStatus? _tools;
    Task<ToolchainStatus>? _toolsTask;

    // Build state
    CancellationTokenSource? _cts;
    Task? _buildTask;
    bool _allowClose;
    readonly Stopwatch _buildClock = new();
    readonly Stopwatch _compileClock = new();
    readonly Dictionary<Stage, StageRow> _rows = [];
    readonly Dictionary<Stage, double> _fraction = [];
    readonly ConcurrentQueue<string> _pendingLog = new();
    readonly DispatcherTimer _tick;
    const int MaxLogChars = 400_000;

    internal static readonly (Stage Stage, string Title)[] StageTitles =
    [
        (Stage.Unpack, "Unpack game files"),
        (Stage.Tools, "Check build tools"),
        (Stage.Prepare, "Prepare the build"),
        (Stage.Recompile, "Recompile the Xbox 360 code to C++"),
        (Stage.Compile, "Compile the PC version"),
        (Stage.Finish, "Install and tidy up"),
    ];

    public MainWindow()
    {
        InitializeComponent();
        TaskbarItemInfo = new TaskbarItemInfo();
        var v = typeof(MainWindow).Assembly.GetName().Version;
        VersionText.Text = _kit is { Version.Length: > 0 } && _kit.Version != "dev" ? $"v{_kit.Version}" : $"launcher {v?.ToString(3)}";
        CloseOnPlay.IsChecked = _settings.CloseOnPlay;
        BuildSteps();
        _tick = new DispatcherTimer(TimeSpan.FromMilliseconds(200), DispatcherPriority.Background, (_, _) => OnTick(), Dispatcher);
        Loaded += (_, _) => { Start(); _ = SnapshotIfAskedAsync(); };
        Closing += OnClosing;
        PreviewKeyDown += OnPreviewKeyDown;
    }

    void Start()
    {
        _toolsTask = ToolchainLocator.DetectAsync();
        // A package or folder dropped onto the launcher's icon arrives as an argument.
        string[] args = Environment.GetCommandLineArgs();
        if (args.Length > 1 && (File.Exists(args[1]) || Directory.Exists(args[1])))
        {
            ShowSetup(autoFind: false);
            _ = ResolveAsync(args[1]);
        }
        else if (IsSetUp) ShowReady();
        else ShowSetup(autoFind: true);
        if (Updater.FinishPending() is { } updated) _ = AnnounceUpdateAsync(updated);
    }

    /// <summary>The game is built and has its copy: the disc image it plays from (even one that has
    /// moved since, which the ready screen points out), or a folder unpacked earlier.</summary>
    static bool IsSetUp => AppPaths.GameBuilt && (GameSource.InstalledDiscImage() != null || AppPaths.GameUnpacked);

    /// <summary>For working on the launcher's look: NHLLEGACY_LAUNCHER_SHOT=&lt;file.png&gt; saves
    /// the window as a picture a moment after it opens, then closes it. NHLLEGACY_LAUNCHER_SCREEN=build
    /// or =install shows that screen or dialog first (the build screen with sample progress); =ready,
    /// =achievements, =settings and =mods show the ready screen or that page even without a built
    /// game, =toast the ready screen with a toast.</summary>
    async Task SnapshotIfAskedAsync()
    {
        string? shot = Environment.GetEnvironmentVariable("NHLLEGACY_LAUNCHER_SHOT");
        if (string.IsNullOrEmpty(shot)) return;
        await Task.Delay(1500);
        int settle = 900;
        switch (Environment.GetEnvironmentVariable("NHLLEGACY_LAUNCHER_SCREEN"))
        {
            case "ready":
                ShowReady();
                break;
            case "achievements":
                ShowReady();
                ShowAchievements();
                settle = 2600;  // the ring fills and the rows arrive
                break;
            case "settings":
                ShowReady();
                ShowPage(SettingsPage);
                break;
            case "mods":
                ShowReady();
                ShowPage(ModsPage);
                settle = 1500;  // the mods are counted
                break;
            case "toast":
                ShowReady();
                Toast("Game built", "NHL Ultimate Legacy is ready to play. Built in 9 min 40 s.", reward: true);
                settle = 1200;
                break;
            case "install":
                _ = ConfirmToolsInstallAsync();
                break;
            case "build":
                ShowPanel(BuildPanel, 1);
                BuildStageRows();
                _buildClock.Restart();
                SetStage(Stage.Unpack, StageState.Skipped, "Plays from your disc image, nothing to unpack");
                SetStage(Stage.Tools, StageState.Done, "Visual Studio Build Tools 2026 18.0 · Clang 20");
                SetStage(Stage.Prepare, StageState.Done);
                SetStage(Stage.Recompile, StageState.Done, "Done in 34 s");
                SetStage(Stage.Compile, StageState.Active);
                SetProgress(Stage.Compile, 0.42, "412 of 981 files");
                break;
        }
        await Task.Delay(settle);
        var root = (FrameworkElement)Content;
        var bitmap = new RenderTargetBitmap((int)root.ActualWidth, (int)root.ActualHeight, 96, 96, PixelFormats.Pbgra32);
        bitmap.Render(root);
        var png = new PngBitmapEncoder();
        png.Frames.Add(BitmapFrame.Create(bitmap));
        using (var file = File.Create(shot)) png.Save(file);
        _allowClose = true;
        Close();
    }

    // ================================================================== screens

    void ShowPanel(FrameworkElement panel, int step)
    {
        AchievementsPage.Visibility = SettingsPage.Visibility = ModsPage.Visibility = Visibility.Collapsed;
        Steps.Visibility = Visibility.Visible;
        foreach (var p in new FrameworkElement[] { SetupPanel, BuildPanel, ReadyPanel })
        {
            if (p == panel)
            {
                p.Visibility = Visibility.Visible;
                p.Opacity = 0;
                p.BeginAnimation(OpacityProperty, new DoubleAnimation(1, TimeSpan.FromMilliseconds(220)));
                var shift = new TranslateTransform(0, 10);
                p.RenderTransform = shift;
                shift.BeginAnimation(TranslateTransform.YProperty,
                    new DoubleAnimation(0, TimeSpan.FromMilliseconds(260)) { EasingFunction = new CubicEase { EasingMode = EasingMode.EaseOut } });
            }
            else p.Visibility = Visibility.Collapsed;
        }
        PlayButton.IsDefault = panel == ReadyPanel;
        SetStep(step);
    }

    // ------------------------------------------------------------------ setup

    async void ShowSetup(bool autoFind)
    {
        ShowPanel(SetupPanel, 0);
        HideSetupError();
        RefreshSource();

        if (!AppPaths.BaseDirWritable())
        {
            ShowSetupError("The launcher can't save files in its folder.",
                $"Move the whole “{IOPath.GetFileName(AppPaths.BaseDir)}” folder somewhere you can write to, such as Documents or another drive, then open it again.");
            BuildButton.IsEnabled = false;
            return;
        }
        if (_kit == null)
        {
            ShowSetupError("The buildkit folder is missing.",
                "It comes with the release download and is needed to build the game. Download the release again and unzip all of it.");
        }

        _ = UpdateToolsCardAsync();

        if (autoFind && _source == null)
        {
            if (GameSource.InstalledDiscImage() is { } image && File.Exists(image))
            {
                await ResolveAsync(image, quiet: true);
            }
            else if (AppPaths.GameUnpacked)
            {
                await ResolveAsync(AppPaths.GameDir, quiet: true);
            }
            else
            {
                SetDropState(busy: true, "Looking for your disc image next to the launcher…");
                string? found = await Task.Run(() => GameSource.FindDiscImage(AppPaths.BaseDir, 2));
                SetDropState(busy: false);
                if (found != null && _source == null) await ResolveAsync(found, quiet: true);
            }
        }
    }

    async Task UpdateToolsCardAsync()
    {
        ToolsIconHost.Content = MakeSpinner(16);
        ToolsTitle.Text = "Looking for build tools…";
        ToolsDetail.Visibility = Visibility.Collapsed;
        _tools = await (_toolsTask ??= ToolchainLocator.DetectAsync());
        if (_tools.Ready != null)
        {
            ToolsIconHost.Content = MakeStatusIcon(StageState.Done, 18);
            ToolsTitle.Text = "Build tools are ready";
            ToolsDetail.Text = _tools.Ready.Description;
        }
        else
        {
            ToolsIconHost.Content = Accent(MakeGlyph("", Brushes.Transparent, 16), TextBlock.ForegroundProperty, "Dock.AccentText");
            var missing = _tools.Missing;
            string names = ToolchainLocator.JoinNames(missing);
            if (_tools.ModifyTarget is { } buildTools)
            {
                ToolsTitle.Text = missing.Count == 1
                    ? "One Build Tools part will be added"
                    : $"{char.ToUpperInvariant(CountWord(missing.Count)[0])}{CountWord(missing.Count)[1..]} Build Tools parts will be added";
                ToolsDetail.Text = $"{buildTools.Name} needs {names}. The launcher adds {ItOrThem(missing)} with Microsoft's installer when you build.";
            }
            else
            {
                ToolsTitle.Text = "Microsoft C++ Build Tools will be installed";
                ToolsDetail.Text = _tools.Found is not { } found
                    ? $"The game is compiled with Microsoft's free Build Tools ({ToolchainLocator.ApproxDownload}). The launcher installs them for you."
                    : TooOld(_tools)
                        ? $"{found.Name} is too old to build the game, so the launcher installs Build Tools 2026 beside it ({ToolchainLocator.ApproxDownload})."
                        : $"{found.Name} needs {names}, so the launcher installs Build Tools 2026 beside it ({ToolchainLocator.ApproxDownload}).";
            }
        }
        ToolsDetail.Visibility = Visibility.Visible;
        RefreshBuildButton();
    }

    // What the setup card and the install prompt say about a Visual Studio that lacks parts. The
    // parts go by the names the Visual Studio Installer lists them under Individual components.
    static bool TooOld(ToolchainStatus tools) =>
        tools is { ModifyTarget: null, Found: { } found } && found.Version.Major < ToolchainLocator.MinVsMajor;
    static string ItOrThem(IReadOnlyList<string> parts) => parts.Count == 1 ? "it" : "them";
    static string CountWord(int n) => n switch { 1 => "one", 2 => "two", 3 => "three", 4 => "four", 5 => "five", _ => n.ToString() };

    /// <summary>"Visual Studio Build Tools 2026 on this PC needs one more part to build the game:"
    /// and the parts, one to a line.</summary>
    static string NeedsParts(VsInstance found, IReadOnlyList<string> parts) =>
        $"{found.Name} on this PC needs {CountWord(parts.Count)} more {(parts.Count == 1 ? "part" : "parts")} to build the game:\n"
        + string.Join("\n", parts.Select(p => "•  " + p));

    void RefreshBuildButton() =>
        BuildButton.IsEnabled = _source != null && _kit != null && _tools != null && _buildTask == null;

    async Task ResolveAsync(string path, bool quiet = false)
    {
        HideSetupError();
        SetDropState(busy: true, "Checking your copy…");
        try
        {
            _source = await Task.Run(() => GameSource.Resolve(path));
        }
        catch (GameSourceException ex)
        {
            if (!quiet) ShowSetupError(ex.Message, ex.Hint);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            if (!quiet) ShowSetupError("That couldn't be read.", ex.Message);
        }
        SetDropState(busy: false);
        RefreshSource();
    }

    void RefreshSource()
    {
        var s = _source;
        DropEmpty.Visibility = s == null ? Visibility.Visible : Visibility.Collapsed;
        DropChosen.Visibility = s == null ? Visibility.Collapsed : Visibility.Visible;
        DropBorder.StrokeDashArray = s == null ? new DoubleCollection([5, 4]) : null;
        DropBorder.Stroke = (Brush)new BrushConverter().ConvertFrom(s == null ? "#38FFFFFF" : "#24FFFFFF")!;
        if (s != null)
        {
            GameName.Text = s.DisplayName;
            GamePath.Text = s.Kind == SourceKind.Installed ? "Already unpacked in the launcher's game folder" : s.Path;
            GamePath.ToolTip = s.Path;
            GameSize.Text = s.Kind switch
            {
                SourceKind.DiscImage => $"{s.Size / (1024.0 * 1024 * 1024):0.0} GB disc image · played where it is",
                SourceKind.Package => $"{s.Size / (1024.0 * 1024):0} MB · Xbox 360 package",
                _ => $"{s.Size / (1024.0 * 1024 * 1024):0.0} GB · extracted disc",
            };
            GameThumb.Source = LoadImage(s.Thumbnail) ?? LoadImage(IOPath.Combine(s.Path, "icon.png"));
            bool known = s.IsKnownVersion;
            var color = (Brush)FindResource(known ? "SuccessBrush" : "WarningBrush");
            GameBadgeIcon.Text = known ? "" : "";
            GameBadgeIcon.Foreground = GameBadgeText.Foreground = color;
            GameBadgeText.Text = known ? "Verified copy of NHL Legacy Edition" : "Unrecognized version";
            GameBadge.ToolTip = known ? null : "This copy's game executable differs from the one the port was made for. The build may fail or the game may misbehave.";
            GameBadge.Background = new SolidColorBrush(Color.FromArgb(0x1A, ((SolidColorBrush)color).Color.R, ((SolidColorBrush)color).Color.G, ((SolidColorBrush)color).Color.B));
            GameBadge.BorderBrush = new SolidColorBrush(Color.FromArgb(0x55, ((SolidColorBrush)color).Color.R, ((SolidColorBrush)color).Color.G, ((SolidColorBrush)color).Color.B));
        }
        RefreshBuildButton();
    }

    void SetDropState(bool busy, string? text = null)
    {
        DropBusy.Visibility = busy ? Visibility.Visible : Visibility.Collapsed;
        if (busy)
        {
            DropEmpty.Visibility = DropChosen.Visibility = Visibility.Collapsed;
            DropSpinnerHost.Content = MakeSpinner(28);
            DropBusyText.Text = text ?? "";
        }
        else
        {
            DropSpinnerHost.Content = null;
            RefreshSource();
        }
    }

    void ShowSetupError(string message, string? hint)
    {
        SetupErrorText.Text = message;
        SetupErrorHint.Text = hint ?? "";
        SetupErrorHint.Visibility = string.IsNullOrEmpty(hint) ? Visibility.Collapsed : Visibility.Visible;
        SetupError.Visibility = Visibility.Visible;
    }

    void HideSetupError() => SetupError.Visibility = Visibility.Collapsed;

    // drag & drop
    void DropZone_DragEnter(object sender, DragEventArgs e) => DropZone_DragOver(sender, e);

    void DropZone_DragOver(object sender, DragEventArgs e)
    {
        bool ok = e.Data.GetDataPresent(DataFormats.FileDrop) && _buildTask == null;
        e.Effects = ok ? DragDropEffects.Copy : DragDropEffects.None;
        e.Handled = true;
        if (ok)
        {
            Accent(DropBorder, Shape.StrokeProperty);
            Accent(DropBorder, Shape.FillProperty, "Dock.AccentGlow");
        }
    }

    void DropZone_DragLeave(object sender, DragEventArgs e) => ResetDropHighlight();

    void ResetDropHighlight()
    {
        DropBorder.Fill = new SolidColorBrush(Color.FromArgb(0x0C, 0xFF, 0xFF, 0xFF));
        RefreshSource();
    }

    async void DropZone_Drop(object sender, DragEventArgs e)
    {
        ResetDropHighlight();
        if (e.Data.GetData(DataFormats.FileDrop) is string[] { Length: > 0 } paths)
            await ResolveAsync(paths[0]);
    }

    async void BrowseFile_Click(object sender, RoutedEventArgs e)
    {
        var dialog = new Microsoft.Win32.OpenFileDialog
        {
            Title = "Select your NHL Legacy Edition disc image",
            Filter = "Disc image (*.iso)|*.iso|Extracted disc (default.xex)|default.xex|All files|*.*",
        };
        if (dialog.ShowDialog(this) == true) await ResolveAsync(dialog.FileName);
    }

    async void BrowseFolder_Click(object sender, RoutedEventArgs e)
    {
        var dialog = new Microsoft.Win32.OpenFolderDialog { Title = "Select the folder with your disc image, or an extracted copy of the disc" };
        if (dialog.ShowDialog(this) == true) await ResolveAsync(dialog.FolderName);
    }

    void ChangeGame_Click(object sender, RoutedEventArgs e)
    {
        _source = null;
        HideSetupError();
        RefreshSource();
    }

    async void Build_Click(object sender, RoutedEventArgs e)
    {
        if (_source == null || _kit == null || _tools == null) return;
        if (await UpdateBusyAsync()) return;
        if (_tools.Ready == null && !await ConfirmToolsInstallAsync()) return;
        if (!_source.IsKnownVersion)
        {
            bool go = await ShowDialogAsync("", "Build an unrecognized version?",
                "This copy's game executable isn't the one the port was made for. It may be a different release of the game. " +
                "The build may fail, or the game may not work properly.",
                "Build anyway", "Cancel");
            if (!go) return;
        }
        if (AlreadyBuiltFrom(_source))
        {
            GameSource.UseDiscImage(_source.Path);
            Toast("Ready to play", $"The game now plays from {IOPath.GetFileName(_source.Path)}. It was built from the same disc, so there's nothing to rebuild.");
            _source = null;
            ShowReady();
            return;
        }
        StartBuild();
    }

    /// <summary>The game is built from this very disc with this kit: a disc image found again
    /// after it moved, say. Pointing the game at it is all it takes.</summary>
    bool AlreadyBuiltFrom(GameSource source) =>
        source.PlaysInPlace && AppPaths.GameBuilt && _kit != null
        && BuildInfo.Load() is { } built && built.KitVersion == _kit.Version && built.XexSha256 == source.XexSha256
        && GameSource.InstalledDiscImage() != null;

    /// <summary>True (after saying so) while an update is installing: the build kit is about to change.</summary>
    async Task<bool> UpdateBusyAsync()
    {
        if (_updateCts == null) return false;
        await ShowDialogAsync("", "An update is installing", "Build once it has finished and the launcher has restarted.", "OK", null);
        return true;
    }

    Task<bool> ConfirmToolsInstallAsync()
    {
        const string permission = "Windows will ask for permission, and Microsoft's installer window shows its progress. " +
                                  "By continuing you accept the Visual Studio Build Tools license terms.";
        const string install = "The launcher installs Microsoft's free Visual Studio Build Tools 2026 beside it, with everything the game needs: ";
        var tools = _tools;
        var parts = tools?.Missing ?? [];
        string it = ItOrThem(parts);
        string yourself(VsInstance target) =>
            $"Or add {it} to {target.Name} yourself: open the Visual Studio Installer, choose Modify, and tick {it} under " +
            "Individual components. Then open the launcher again.";
        if (tools is { ModifyTarget: { } buildTools })
            return ShowDialogAsync("", parts.Count == 1 ? "Add the missing Build Tools part?" : "Add the missing Build Tools parts?",
                $"{NeedsParts(buildTools, parts)}\n\nThe launcher adds {it} with Microsoft's installer and leaves the rest as it is. " +
                $"{permission}\n\n{yourself(buildTools)}",
                "Add and build", "Not now", "Build Tools and license terms", ToolchainLocator.InfoUrl);
        string body = tools?.Found is not { } found
            ? "The game is compiled with Microsoft's free C++ Build Tools (Visual Studio Build Tools 2026 with Clang). " +
              $"The launcher downloads Microsoft's installer and sets them up: {ToolchainLocator.ApproxDownload}, about 10–20 minutes.\n\n{permission}"
            : TooOld(tools)
                ? $"{found.Name} on this PC is too old to build the game: it needs Visual Studio 2026 or newer.\n\n" +
                  $"{install}{ToolchainLocator.ApproxDownload}, about 10–20 minutes. {permission}"
                : $"{NeedsParts(found, parts)}\n\n{install}{ToolchainLocator.ApproxDownload}, about 10–20 minutes. {permission}\n\n{yourself(found)}";
        return ShowDialogAsync("", "Install Microsoft C++ Build Tools?", body,
            "Install and build", "Not now", "Build Tools and license terms", ToolchainLocator.InfoUrl);
    }

    // ------------------------------------------------------------------ build

    void StartBuild()
    {
        if (_source == null || _kit == null || _tools == null) return;
        ShowPanel(BuildPanel, 1);
        BuildHeading.Text = "Lacing up";
        BuildError.Visibility = Visibility.Collapsed;
        RetryButton.Visibility = BackButton.Visibility = OpenLogButton.Visibility = Visibility.Collapsed;
        CancelButton.Visibility = Visibility.Visible;
        CancelButton.IsEnabled = true;
        LogBox.Clear();
        while (_pendingLog.TryDequeue(out _)) { }
        BuildStageRows();
        OverallBar.IsIndeterminate = false;
        OverallBar.Value = 0;
        BuildPercent.Text = "0%";
        _buildClock.Restart();
        _compileClock.Reset();
        _tick.Start();
        TaskbarItemInfo.ProgressState = TaskbarItemProgressState.Normal;

        _cts = new CancellationTokenSource();
        var pipeline = new BuildPipeline(_source, _tools, _kit, this);
        _buildTask = RunBuildAsync(pipeline, _cts.Token);
        RefreshBuildButton();
    }

    async Task RunBuildAsync(BuildPipeline pipeline, CancellationToken cancel)
    {
        try
        {
            await Task.Run(() => pipeline.RunAsync(cancel), CancellationToken.None);
            OnTick();
            OnBuildSucceeded();
        }
        catch (OperationCanceledException)
        {
            OnTick();
            OnBuildStopped(pipeline.Current, "Build cancelled.",
                "Nothing is lost: building again picks up where it stopped.", cancelled: true);
        }
        catch (BuildException ex)
        {
            OnTick();
            OnBuildStopped(pipeline.Current, ex.Message, ex.Hint, cancelled: false);
        }
        catch (Exception ex)
        {
            OnTick();
            OnBuildStopped(pipeline.Current, "Something went wrong: " + ex.Message, "See the build log for details.", cancelled: false);
        }
        finally
        {
            _buildClock.Stop();
            _compileClock.Stop();
            _tick.Stop();
            _buildTask = null;
            _cts?.Dispose();
            _cts = null;
            _tools = null;
            _toolsTask = ToolchainLocator.DetectAsync();  // the build may have installed them
            if (_allowClose) _ = Dispatcher.BeginInvoke(Close);
        }
    }

    void OnBuildSucceeded()
    {
        BuildHeading.Text = "Game on!";
        BuildPercent.Text = "100%";
        OverallBar.Value = 1;
        BuildSubtitle.Text = $"Built in {FormatDuration(_buildClock.Elapsed)}.";
        CancelButton.Visibility = Visibility.Collapsed;
        TaskbarItemInfo.ProgressState = TaskbarItemProgressState.None;
        Flash();
        Toast("Game built", $"NHL Ultimate Legacy is ready to play. Built in {FormatDuration(_buildClock.Elapsed)}.", reward: true);
        _source = null;
        var timer = new DispatcherTimer { Interval = TimeSpan.FromSeconds(1.4) };
        timer.Tick += (_, _) => { timer.Stop(); ShowReady(); };
        timer.Start();
    }

    void OnBuildStopped(Stage stage, string message, string? hint, bool cancelled)
    {
        if (_rows.TryGetValue(stage, out var row) && row.State == StageState.Active)
            SetStage(stage, cancelled ? StageState.Pending : StageState.Failed, cancelled ? "Stopped" : "Failed");
        BuildHeading.Text = cancelled ? "Timeout" : "The build stopped";
        BuildSubtitle.Text = $"After {FormatDuration(_buildClock.Elapsed)}.";
        BuildErrorIcon.Text = cancelled ? "" : "";
        BuildErrorIcon.Foreground = (Brush)FindResource(cancelled ? "WarningBrush" : "ErrorBrush");
        BuildError.Background = new SolidColorBrush(cancelled ? Color.FromArgb(0x1A, 0xFF, 0xC8, 0x57) : Color.FromArgb(0x1A, 0xFF, 0x6B, 0x7A));
        BuildError.BorderBrush = new SolidColorBrush(cancelled ? Color.FromArgb(0x55, 0xFF, 0xC8, 0x57) : Color.FromArgb(0x55, 0xFF, 0x6B, 0x7A));
        BuildErrorText.Text = message;
        BuildErrorHint.Text = hint ?? "";
        BuildErrorHint.Visibility = string.IsNullOrEmpty(hint) ? Visibility.Collapsed : Visibility.Visible;
        BuildError.Visibility = Visibility.Visible;
        if (!cancelled) Toast("Build stopped", message, seconds: 6);
        CancelButton.Visibility = Visibility.Collapsed;
        RetryButton.Visibility = BackButton.Visibility = Visibility.Visible;
        OpenLogButton.Visibility = File.Exists(AppPaths.BuildLog) ? Visibility.Visible : Visibility.Collapsed;
        TaskbarItemInfo.ProgressState = cancelled ? TaskbarItemProgressState.Paused : TaskbarItemProgressState.Error;
        if (!cancelled) Flash();
    }

    async void Cancel_Click(object sender, RoutedEventArgs e)
    {
        if (_cts == null) return;
        bool stop = await ShowDialogAsync("", "Stop building?",
            "You can build again later and it picks up where it stopped.", "Stop", "Keep building");
        if (stop && _cts != null)
        {
            CancelButton.IsEnabled = false;
            _cts.Cancel();
        }
    }

    async void Retry_Click(object sender, RoutedEventArgs e)
    {
        _source ??= await TryInstalledSourceAsync();
        if (_source == null) { ShowSetup(autoFind: true); return; }
        _tools = await (_toolsTask ??= ToolchainLocator.DetectAsync());
        StartBuild();
    }

    void Back_Click(object sender, RoutedEventArgs e)
    {
        if (IsSetUp && BuildInfo.Load() != null) ShowReady();
        else ShowSetup(autoFind: true);
    }

    void OpenLog_Click(object sender, RoutedEventArgs e) => Shell("notepad.exe", AppPaths.BuildLog);

    void Details_Click(object sender, RoutedEventArgs e)
    {
        bool show = LogBox.Visibility != Visibility.Visible;
        LogBox.Visibility = show ? Visibility.Visible : Visibility.Collapsed;
        DetailsText.Text = show ? "Hide details" : "Show details";
        DetailsChevron.Text = show ? "" : "";
        if (show) LogBox.ScrollToEnd();
    }

    // IBuildReporter: called from the build thread.
    public void SetStage(Stage stage, StageState state, string? detail = null) =>
        Dispatcher.BeginInvoke(() =>
        {
            if (!_rows.TryGetValue(stage, out var row)) return;
            row.State = state;
            row.Icon.Content = state == StageState.Active ? MakeSpinner(18) : MakeStatusIcon(state, 20);
            row.Title.Foreground = (Brush)FindResource(state == StageState.Pending ? "MutedBrush" : "TextBrush");
            row.Title.FontWeight = state == StageState.Active ? FontWeights.SemiBold : FontWeights.Normal;
            if (detail != null) row.Detail.Text = detail;
            else if (state is StageState.Done or StageState.Skipped) row.Detail.Text = "";
            row.Detail.Foreground = (Brush)FindResource(state == StageState.Failed ? "ErrorBrush" : "MutedBrush");
            if (state is StageState.Done or StageState.Skipped) _fraction[stage] = 1;
            if (stage == Stage.Compile && state == StageState.Active) _compileClock.Start();
            if (stage == Stage.Compile && state != StageState.Active) _compileClock.Stop();
            UpdateOverall();
        });

    public void SetProgress(Stage stage, double fraction, string? detail = null) =>
        Dispatcher.BeginInvoke(() =>
        {
            // Updates can trail the stage's own Done; drop those so the final text stays.
            if (!_rows.TryGetValue(stage, out var row) || row.State != StageState.Active) return;
            if (fraction >= 0) _fraction[stage] = Math.Clamp(fraction, 0, 1);
            if (detail != null) row.Detail.Text = detail;
            UpdateOverall();
        });

    public void Log(string line) => _pendingLog.Enqueue(line);

    void UpdateOverall()
    {
        double total = 0;
        foreach (var (stage, weight) in BuildPipeline.Weights)
            total += weight * (_fraction.TryGetValue(stage, out double f) ? f : 0);
        total = Math.Clamp(total, 0, 1);
        if (total < OverallBar.Value - 0.0001 && _buildTask != null) return;  // never go backwards
        OverallBar.Value = total;
        BuildPercent.Text = $"{Math.Floor(total * 100):0}%";
        TaskbarItemInfo.ProgressValue = total;
    }

    void OnTick()
    {
        if (!_pendingLog.IsEmpty)
        {
            var sb = new System.Text.StringBuilder();
            while (_pendingLog.TryDequeue(out string? line)) sb.Append(line).Append('\n');
            LogBox.AppendText(sb.ToString());
            if (LogBox.Text.Length > MaxLogChars)
                LogBox.Text = LogBox.Text[^(MaxLogChars / 2)..];
            if (LogBox.Visibility == Visibility.Visible) LogBox.ScrollToEnd();
        }
        if (_buildTask == null) return;
        string text = $"Elapsed {FormatDuration(_buildClock.Elapsed)}";
        double f = _fraction.TryGetValue(Stage.Compile, out double cf) ? cf : 0;
        if (_compileClock.IsRunning && f > 0.04 && f < 1)
        {
            var left = TimeSpan.FromSeconds(_compileClock.Elapsed.TotalSeconds / f * (1 - f));
            text += left.TotalMinutes >= 1.5 ? $" · about {Math.Ceiling(left.TotalMinutes):0} min left" : " · almost done";
        }
        else if (!_compileClock.IsRunning && f == 0)
        {
            text += " · usually 5–15 minutes in total";
        }
        BuildSubtitle.Text = text;
    }

    sealed class StageRow
    {
        public required ContentControl Icon { get; init; }
        public required TextBlock Title { get; init; }
        public required TextBlock Detail { get; init; }
        public StageState State { get; set; }
    }

    void BuildStageRows()
    {
        StageList.Children.Clear();
        _rows.Clear();
        _fraction.Clear();
        foreach (var (stage, title) in StageTitles)
        {
            var grid = new Grid { Margin = new Thickness(0, 7, 0, 7) };
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(34) });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            grid.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            var icon = new ContentControl { Content = MakeStatusIcon(StageState.Pending, 20), VerticalAlignment = VerticalAlignment.Center, HorizontalAlignment = HorizontalAlignment.Left };
            var titleText = new TextBlock { Text = title, FontSize = 14, VerticalAlignment = VerticalAlignment.Center, Foreground = (Brush)FindResource("MutedBrush") };
            var detail = new TextBlock { FontSize = 12.5, VerticalAlignment = VerticalAlignment.Center, Foreground = (Brush)FindResource("MutedBrush"), TextTrimming = TextTrimming.CharacterEllipsis, MaxWidth = 330, Margin = new Thickness(12, 0, 0, 0) };
            Grid.SetColumn(titleText, 1);
            Grid.SetColumn(detail, 2);
            grid.Children.Add(icon);
            grid.Children.Add(titleText);
            grid.Children.Add(detail);
            StageList.Children.Add(grid);
            _rows[stage] = new StageRow { Icon = icon, Title = titleText, Detail = detail, State = StageState.Pending };
        }
    }

    // ------------------------------------------------------------------ ready

    void ShowReady()
    {
        ShowPanel(ReadyPanel, 2);
        RefreshAchievementsButton();
        RefreshModsButton();
        PlayError.Visibility = Visibility.Collapsed;

        var info = BuildInfo.Load();
        string built = info != null ? $"Built {info.BuiltAt:d MMMM yyyy} on this PC." : "Installed.";
        string? image = GameSource.InstalledDiscImage();
        ReadyDetail.Text = image != null ? $"{built}\nPlays from {IOPath.GetFileName(image)}." : built;
        ReadyDetail.ToolTip = image;
        if (MissingDiscImage() is { } missing) ShowPlayError(missing);
        if (_kit != null && info != null && _kit.Version != info.KitVersion)
        {
            UpdateNoticeText.Text = $"This release has a newer version of the port ({_kit.Version}). Rebuilding takes 5–15 minutes.";
            UpdateNotice.Visibility = Visibility.Visible;
        }
        else UpdateNotice.Visibility = Visibility.Collapsed;

        // A crash the launcher hasn't pointed out yet: shown once.
        var dump = ProblemReport.NewestCrashDump();
        if (dump != null && dump.LastWriteTimeUtc > _settings.LastCrashSeen)
        {
            CrashNoticeText.Text = $"The game crashed on {dump.LastWriteTime:d MMMM} at {dump.LastWriteTime:t}.";
            CrashNotice.Visibility = Visibility.Visible;
            _settings.LastCrashSeen = dump.LastWriteTimeUtc;
            _settings.Save();
        }
        else CrashNotice.Visibility = Visibility.Collapsed;

        _ = CheckForReleaseAsync();
    }

    // ------------------------------------------------------------------ pages: achievements, settings, mods

    FrameworkElement? _beforePage;  // the screen a page covers

    static AchievementSummary? LoadAchievements() =>
        AchievementStore.Load(NhlPaths.AchievementsDir, App.Profile.TitleId.ToString("X8"));

    void RefreshAchievementsButton()
    {
        var summary = LoadAchievements();
        AchievementsButtonText.Text = summary == null ? "Achievements" : $"Achievements · {summary.Earned}/{summary.Total}";
    }

    void RefreshModsButton()
    {
        int on = 0;
        try
        {
            if (GameSettings.ModsOn(AppPaths.GameSettings))
                on = LoadOrder.Read(LoadOrder.Folder(AppPaths.GameSettings)).Count(m => m.On);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
        ModsButtonText.Text = on == 0 ? "Mods" : $"Mods · {on} on";
    }

    void Achievements_Click(object sender, RoutedEventArgs e) => ShowAchievements();
    void SettingsPage_Click(object sender, RoutedEventArgs e) => ShowPage(SettingsPage);
    void ModsPage_Click(object sender, RoutedEventArgs e) => ShowPage(ModsPage);

    /// <summary>Dock UI's achievements page in place of the screen, read fresh from the files the
    /// game keeps (it writes the list at every start; "Play once" until then).</summary>
    void ShowAchievements()
    {
        AchievementsPage.Summary = LoadAchievements();
        if (ShowPage(AchievementsPage)) AchievementsPage.Replay();
    }

    /// <summary>A page in place of the screen; Esc or its close button comes back. Returns false
    /// when it was showing already.</summary>
    bool ShowPage(FrameworkElement page)
    {
        if (page.Visibility == Visibility.Visible) return false;
        var pages = new FrameworkElement[] { AchievementsPage, SettingsPage, ModsPage };
        var panels = new FrameworkElement[] { SetupPanel, BuildPanel, ReadyPanel };
        if (!pages.Any(p => p.Visibility == Visibility.Visible))
            _beforePage = panels.FirstOrDefault(p => p.Visibility == Visibility.Visible);
        foreach (var p in panels.Concat(pages)) p.Visibility = Visibility.Collapsed;
        Steps.Visibility = Visibility.Collapsed;
        PlayButton.IsDefault = false;  // Enter on the page never starts the game behind it
        if (page == SettingsPage) SettingsPage.Refresh();
        if (page == ModsPage) ModsPage.Refresh();
        page.Visibility = Visibility.Visible;
        page.Opacity = 0;
        page.BeginAnimation(OpacityProperty, new DoubleAnimation(1, TimeSpan.FromMilliseconds(200)));
        page.Focus();
        return true;
    }

    void Page_Close(object? sender, EventArgs e)
    {
        var page = sender as FrameworkElement;
        if (page != null) page.Visibility = Visibility.Collapsed;
        Steps.Visibility = Visibility.Visible;
        var panel = _beforePage ?? ReadyPanel;
        panel.Visibility = Visibility.Visible;
        panel.Opacity = 0;
        panel.BeginAnimation(OpacityProperty, new DoubleAnimation(1, TimeSpan.FromMilliseconds(180)));
        PlayButton.IsDefault = panel == ReadyPanel;
        if (panel == ReadyPanel)
        {
            RefreshAchievementsButton();
            RefreshModsButton();
            (page == SettingsPage ? SettingsButton : page == ModsPage ? ModsButton : AchievementsButton).Focus();
        }
    }

    /// <summary>A Dock UI toast at the top of the window (build and update messages). Queued
    /// behind layout, so one shown while the window opens still finds the host.</summary>
    void Toast(string caption, string text, double seconds = 4.5, bool reward = false) =>
        Dispatcher.BeginInvoke(DispatcherPriority.Background, () => DockToasts.Show(caption, text, seconds, reward));

    // ------------------------------------------------------------------ updates (Updater.cs)

    Project.Release? _release;          // the newer release found, if any
    CancellationTokenSource? _updateCts; // while an update downloads or installs
    bool _updateMoving;                  // files are being swapped: the window can't close now

    /// <summary>The automatic check (at most twice a day, see Project.LatestReleaseAsync).</summary>
    async Task CheckForReleaseAsync()
    {
        var latest = await Project.LatestReleaseAsync(_settings);
        if (latest != null) ShowReleaseNotice(latest);
    }

    void ShowReleaseNotice(Project.Release latest, bool toast = true)
    {
        var current = Project.CurrentVersion(_kit);
        if (current == null || latest.Version <= current || _updateCts != null) return;
        bool isNew = _release?.Version != latest.Version;
        _release = latest;
        ReleaseNoticeText.Text = $"Version {latest.Version} is out (you have {current}).";
        ReleaseNotice.Visibility = Visibility.Visible;
        if (toast && isNew) Toast("Update available", $"NHL Ultimate Legacy {latest.Version} is out. Update now from the launcher.");
    }

    async void CheckForUpdates_Click(object sender, RoutedEventArgs e)
    {
        if (_updateCts != null) return;
        if (Project.UnderRecompLauncher)
        {
            await ShowDialogAsync("", "RecompLauncher keeps it up to date",
                "RecompLauncher installs new releases of NHL Ultimate Legacy itself.", "OK", null);
            return;
        }
        if (Project.Repo.Length == 0)
        {
            await ShowDialogAsync("", "No update source",
                "This launcher was built without a GitHub repository to check, so it can't look for updates.", "OK", null);
            return;
        }
        CheckUpdatesButton.IsEnabled = false;
        CheckUpdatesText.Text = "Checking…";
        Project.Release? latest;
        try { latest = await Project.LatestReleaseAsync(_settings, force: true); }
        finally
        {
            CheckUpdatesButton.IsEnabled = true;
            CheckUpdatesText.Text = "Check for updates";
        }
        var current = Project.CurrentVersion(_kit);
        if (latest == null)
        {
            await ShowDialogAsync("", "Couldn't check for updates",
                "GitHub didn't answer. Check your internet connection and try again.",
                "OK", null, "Releases on GitHub", Project.RepoUrl + "/releases");
            return;
        }
        if (current != null && latest.Version <= current)
        {
            Toast("You're up to date", $"Version {current} is the newest release of NHL Ultimate Legacy.");
            return;
        }
        ShowReleaseNotice(latest, toast: false);  // the dialog asks next
        await OfferUpdateAsync(latest);
    }

    async void InstallUpdate_Click(object sender, RoutedEventArgs e)
    {
        if (_release != null) await OfferUpdateAsync(_release);
    }

    void ReleaseNotes_Click(object sender, RoutedEventArgs e)
    {
        if (_release != null) OpenUrl(_release.Url);
    }

    void UpdateCancel_Click(object sender, RoutedEventArgs e) => _updateCts?.Cancel();

    async Task OfferUpdateAsync(Project.Release release)
    {
        if (_updateCts != null) return;
        if (_buildTask != null)
        {
            await ShowDialogAsync("", "Wait for the build", "Update once the game has finished building.", "OK", null);
            return;
        }
        if (!AppPaths.BaseDirWritable())
        {
            await ShowDialogAsync("", "Can't update here",
                "The launcher can't save files in its folder. Download the new release from GitHub instead.",
                "OK", null, "Open the release page", release.Url);
            return;
        }
        string size = release.Zip is { Size: > 0 } z ? $" ({z.Size / 1048576.0:N0} MB)" : "";
        string rebuild = AppPaths.GameBuilt ? " Then it asks to rebuild the game, which takes 5–15 minutes." : "";
        bool go = await ShowDialogAsync("", $"Update to {release.Version}?",
            $"The launcher downloads version {release.Version} from GitHub{size}, installs it in this folder and restarts.{rebuild}\n\n" +
            "Your disc image, saves, settings and mods stay as they are.",
            "Update now", "Later", "What's new", release.Url);
        if (go) await InstallUpdateAsync(release);
    }

    async Task InstallUpdateAsync(Project.Release release)
    {
        _updateCts = new CancellationTokenSource();
        ReleaseNoticeButtons.Visibility = Visibility.Collapsed;
        UpdateCancelButton.Visibility = Visibility.Visible;
        UpdateBar.Visibility = Visibility.Visible;
        UpdateBar.IsIndeterminate = true;
        CheckUpdatesButton.IsEnabled = false;
        ReleaseNoticeText.Text = "Asking GitHub for the download…";
        CheckUpdatesText.Text = "Updating…";
        TaskbarItemInfo.ProgressState = TaskbarItemProgressState.Indeterminate;
        string? newLauncher = null;
        string? error = null;
        try
        {
            // The saved answer from the automatic check doesn't name the download: ask again.
            if (release.Zip == null)
                release = await Project.LatestReleaseAsync(_settings, force: true) is { Zip: not null } fresh && fresh.Version >= release.Version
                    ? fresh : throw new Updater.UpdateException("GitHub didn't say where to download it. Try again in a moment.");
            newLauncher = await Updater.InstallAsync(release, (fraction, what) => Dispatcher.BeginInvoke(() =>
            {
                if (what == "Installing")
                {
                    _updateMoving = true;
                    UpdateCancelButton.Visibility = Visibility.Collapsed;
                }
                bool downloading = what.StartsWith("Downloading", StringComparison.Ordinal);
                UpdateBar.IsIndeterminate = !downloading;
                UpdateBar.Value = fraction;
                TaskbarItemInfo.ProgressState = downloading ? TaskbarItemProgressState.Normal : TaskbarItemProgressState.Indeterminate;
                TaskbarItemInfo.ProgressValue = fraction;
                ReleaseNoticeText.Text = what + "…";
                CheckUpdatesText.Text = downloading ? $"Updating · {fraction:P0}" : "Updating…";
            }), _updateCts.Token);
        }
        catch (OperationCanceledException) { error = null; }
        catch (Updater.UpdateException ex) { error = ex.Message; }
        finally
        {
            _updateCts.Dispose();
            _updateCts = null;
            _updateMoving = false;
        }

        if (newLauncher != null)
        {
            ReleaseNoticeText.Text = "Restarting…";
            try
            {
                Process.Start(new ProcessStartInfo(newLauncher) { WorkingDirectory = AppPaths.BaseDir, UseShellExecute = false });
                _allowClose = true;
                Application.Current.Shutdown();
                return;
            }
            catch (Exception ex)
            {
                // Installed but not started: the player can open it themselves.
                await ShowDialogAsync("", "Update installed",
                    $"Version {release.Version} is installed, but the new launcher didn't start ({ex.Message}). Close this one and open it from the folder.",
                    "OK", null);
                return;
            }
        }

        UpdateBar.Visibility = Visibility.Collapsed;
        UpdateCancelButton.Visibility = Visibility.Collapsed;
        ReleaseNoticeButtons.Visibility = Visibility.Visible;
        CheckUpdatesButton.IsEnabled = true;
        CheckUpdatesText.Text = "Check for updates";
        TaskbarItemInfo.ProgressState = TaskbarItemProgressState.None;
        ReleaseNoticeText.Text = $"Version {release.Version} is out (you have {Project.CurrentVersion(_kit)}).";
        if (error != null)
            await ShowDialogAsync("", "The update didn't install",
                error + "\n\nNothing in the folder was changed. Try again later, or download the release from GitHub.",
                "OK", null, "Open the release page", release.Url);
    }

    /// <summary>After an update the new launcher says so once and offers the rebuild that puts
    /// the new version of the game in place.</summary>
    async Task AnnounceUpdateAsync(Updater.Done done)
    {
        bool needsRebuild = AppPaths.GameBuilt && _kit != null && BuildInfo.Load() is { } info && info.KitVersion != _kit.Version;
        if (!needsRebuild)
        {
            Toast($"Updated to {done.Version}", "Your disc image, saves, settings and mods are as they were.", reward: true);
            return;
        }
        bool rebuild = await ShowDialogAsync("", $"Updated to {done.Version}",
            "One step left: rebuild the game so it plays the new version. It takes 5–15 minutes, and the current build " +
            "stays playable until the new one is ready. Your saves, settings and mods are as they were.",
            "Rebuild now", "Later", done.Url != null ? "What's new" : null, done.Url);
        if (rebuild) await RebuildAsync(confirm: false);
    }

    void CrashNotice_Dismiss(object sender, RoutedEventArgs e) => CrashNotice.Visibility = Visibility.Collapsed;

    async void ReportProblem_Click(object sender, RoutedEventArgs e)
    {
        CrashNotice.Visibility = Visibility.Collapsed;
        string zip;
        try
        {
            zip = await Task.Run(() =>
            {
                string path = ProblemReport.Create(_kit);
                HutSave.AddToReport(path, NhlPaths.HutDir);
                return path;
            });
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            await ShowDialogAsync("", "Couldn't save the report", ex.Message, "OK", null);
            return;
        }
        Shell("explorer.exe", "/select," + zip);
        await ShowDialogAsync("", "Problem report saved",
            $"{IOPath.GetFileName(zip)} is in the reports folder, open in File Explorer now. It holds the game's latest logs, " +
            "its newest crash report, your settings file, your PC's Windows version, processor, memory and graphics card, " +
            "and the sizes of any Ultimate Team save files (not what's in them).\n\n" +
            "Logs can show folder paths with your Windows user name. " +
            "Attach the zip to a bug report and say what you were doing when it went wrong.",
            "Done", null, Project.NewIssueUrl != null ? "Open a new issue on GitHub" : null, Project.NewIssueUrl);
    }


    async void ResetHut_Requested(object? sender, EventArgs e)
    {
        if (await GameStillRunning()) return;
        var answer = ShowDialogAsync("\uE777", "Reset Ultimate Team?",
            "Your team, cards and coins start over, for every player profile on this PC. " +
            "The old save isn't deleted: it's kept aside in the save folder under a new name.",
            "Reset HUT", "Cancel");
        DialogSecondary.Focus();  // Enter cancels
        if (!await answer || await GameStillRunning()) return;
        try
        {
            HutSave.Reset(NhlPaths.HutDir, DateTime.Now);
            SettingsPage.ShowResetHut("Ultimate Team was reset. The old save is kept aside.");
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            SettingsPage.ShowResetHut();
            await ShowDialogAsync("\uE7BA", "Couldn't reset Ultimate Team", ex.Message, "OK", null);
        }

        async Task<bool> GameStillRunning()
        {
            if (!NhlPaths.GameRunning()) return false;
            await ShowDialogAsync("\uE7BA", "Close the game first", "Ultimate Team can't be reset while the game is running.", "OK", null);
            return true;
        }
    }

    static void OpenUrl(string url)
    {
        try { Process.Start(new ProcessStartInfo(url) { UseShellExecute = true }); }
        catch (Exception) { }
    }

    /// <summary>What to tell the player when the disc image the game plays from isn't where it
    /// was; null when it is, or the game plays from an unpacked folder.</summary>
    static string? MissingDiscImage() =>
        GameSource.InstalledDiscImage() is { } image && !File.Exists(image)
            ? $"Your disc image isn't at {image} any more. Put it back there, or choose Use another copy and pick it where it is now."
            : null;

    void ShowPlayError(string text)
    {
        PlayError.Text = text;
        PlayError.Visibility = Visibility.Visible;
    }

    void Play_Click(object sender, RoutedEventArgs e)
    {
        if (MissingDiscImage() is { } missing)
        {
            ShowPlayError(missing);
            return;
        }
        try
        {
            Process.Start(new ProcessStartInfo(AppPaths.GameExe) { WorkingDirectory = AppPaths.BaseDir, UseShellExecute = false });
            if (CloseOnPlay.IsChecked == true) Close();
            else WindowState = WindowState.Minimized;
        }
        catch (Exception ex)
        {
            PlayError.Text = "The game didn't start: " + ex.Message;
            PlayError.Visibility = Visibility.Visible;
        }
    }

    void CloseOnPlay_Changed(object sender, RoutedEventArgs e)
    {
        _settings.CloseOnPlay = CloseOnPlay.IsChecked == true;
        if (IsLoaded) _settings.Save();
    }

    void OpenFolder_Click(object sender, RoutedEventArgs e) => Shell("explorer.exe", AppPaths.BaseDir);

    async void Rebuild_Click(object sender, RoutedEventArgs e) => await RebuildAsync(confirm: true);

    async Task RebuildAsync(bool confirm)
    {
        if (await UpdateBusyAsync()) return;
        if (_kit == null)
        {
            await ShowDialogAsync("", "Can't rebuild", "The buildkit folder is missing. Download the release again and unzip all of it.", "OK", null);
            return;
        }
        if (confirm && !await ShowDialogAsync("", "Rebuild the game?",
            "The launcher compiles the game again from your copy. It takes 5–15 minutes, and the current build stays in place until the new one is ready.",
            "Rebuild", "Cancel"))
            return;
        _source = await TryInstalledSourceAsync();
        if (_source == null) { ShowSetup(autoFind: false); return; }
        _tools = await (_toolsTask ??= ToolchainLocator.DetectAsync());
        if (_tools.Ready == null) { ShowSetup(autoFind: false); return; }  // let the player see and accept the install
        StartBuild();
    }

    void AnotherCopy_Click(object sender, RoutedEventArgs e)
    {
        _source = null;
        ShowSetup(autoFind: false);
    }

    static Task<GameSource?> TryInstalledSourceAsync() => Task.Run(GameSource.Installed);

    // ================================================================== dialog

    TaskCompletionSource<bool>? _dialog;
    string? _dialogUrl;

    Task<bool> ShowDialogAsync(string icon, string title, string body, string primary, string? secondary,
        string? linkText = null, string? linkUrl = null)
    {
        _dialog?.TrySetResult(false);
        _dialog = new TaskCompletionSource<bool>();
        DialogIcon.Text = icon;
        DialogTitle.Text = title;
        DialogBody.Text = body;
        DialogPrimary.Content = primary;
        DialogSecondary.Content = secondary;
        DialogSecondary.Visibility = secondary == null ? Visibility.Collapsed : Visibility.Visible;
        _dialogUrl = linkUrl;
        DialogLink.Content = linkText;
        DialogLink.Visibility = linkText == null ? Visibility.Collapsed : Visibility.Visible;
        DialogOverlay.Visibility = Visibility.Visible;
        DialogOverlay.Opacity = 0;
        DialogOverlay.BeginAnimation(OpacityProperty, new DoubleAnimation(1, TimeSpan.FromMilliseconds(150)));
        DialogPrimary.Focus();
        return _dialog.Task;
    }

    void CloseDialog(bool result)
    {
        DialogOverlay.Visibility = Visibility.Collapsed;
        var d = _dialog;
        _dialog = null;
        d?.TrySetResult(result);
    }

    void DialogPrimary_Click(object sender, RoutedEventArgs e) => CloseDialog(true);
    void DialogSecondary_Click(object sender, RoutedEventArgs e) => CloseDialog(false);
    void DialogLink_Click(object sender, RoutedEventArgs e)
    {
        if (_dialogUrl != null) Process.Start(new ProcessStartInfo(_dialogUrl) { UseShellExecute = true });
    }

    void OnPreviewKeyDown(object sender, KeyEventArgs e)
    {
        if (DialogOverlay.Visibility != Visibility.Visible) return;
        if (e.Key is Key.Escape or Key.Enter)
        {
            // Enter answers the dialog itself, never the button behind it (Play is the default).
            CloseDialog(e.Key == Key.Enter && !DialogSecondary.IsFocused);
            e.Handled = true;
        }
    }

    // ================================================================== window

    void Minimize_Click(object sender, RoutedEventArgs e) => WindowState = WindowState.Minimized;
    void Close_Click(object sender, RoutedEventArgs e) => Close();

    async void OnClosing(object? sender, System.ComponentModel.CancelEventArgs e)
    {
        // An update's files take a moment to swap; closing midway would leave half a release.
        if (_updateMoving && !_allowClose) { e.Cancel = true; return; }
        _updateCts?.Cancel();
        if (_buildTask == null || _allowClose) return;
        e.Cancel = true;
        bool stop = await ShowDialogAsync("", "Stop building and close?",
            "You can build again later and it picks up where it stopped.", "Stop and close", "Keep building");
        if (!stop) return;
        _allowClose = true;
        if (_cts != null) _cts.Cancel();
        else Close();
    }

    protected override void OnSourceInitialized(EventArgs e)
    {
        base.OnSourceInitialized(e);
        var hwnd = new WindowInteropHelper(this).Handle;
        int round = 2, dark = 1;
        DwmSetWindowAttribute(hwnd, 33, ref round, sizeof(int));  // DWMWA_WINDOW_CORNER_PREFERENCE: round
        DwmSetWindowAttribute(hwnd, 20, ref dark, sizeof(int));   // DWMWA_USE_IMMERSIVE_DARK_MODE
        int border = 0x00382F2A;                                    // COLORREF (BGR) for #2A2F38
        DwmSetWindowAttribute(hwnd, 34, ref border, sizeof(int)); // DWMWA_BORDER_COLOR
    }

    void Flash()
    {
        if (IsActive) return;
        var info = new FLASHWINFO
        {
            cbSize = (uint)Marshal.SizeOf<FLASHWINFO>(),
            hwnd = new WindowInteropHelper(this).Handle,
            dwFlags = 3 | 12,  // FLASHW_ALL | FLASHW_TIMERNOFG
        };
        FlashWindowEx(ref info);
    }

    [StructLayout(LayoutKind.Sequential)]
    struct FLASHWINFO
    {
        public uint cbSize;
        public IntPtr hwnd;
        public uint dwFlags;
        public uint uCount;
        public uint dwTimeout;
    }

    [DllImport("user32.dll")] static extern bool FlashWindowEx(ref FLASHWINFO info);
    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int value, int size);

    // ================================================================== visuals

    void BuildSteps()
    {
        Steps.Children.Clear();
        string[] names = ["Pick your disc", "Build", "Play"];
        for (int i = 0; i < names.Length; i++)
        {
            if (i > 0)
                Steps.Children.Add(new Rectangle { Width = 44, Height = 2, Margin = new Thickness(12, 0, 12, 0), VerticalAlignment = VerticalAlignment.Center, Fill = (Brush)FindResource("LineBrush"), RadiusX = 1, RadiusY = 1 });
            var circle = new Border { Width = 24, Height = 24, CornerRadius = new CornerRadius(12), BorderThickness = new Thickness(1.5) };
            circle.Child = new TextBlock { FontSize = 12, FontWeight = FontWeights.SemiBold, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center };
            var label = new TextBlock { Text = names[i], FontSize = 13, Margin = new Thickness(9, 0, 0, 0), VerticalAlignment = VerticalAlignment.Center };
            var item = new StackPanel { Orientation = Orientation.Horizontal, Tag = i };
            item.Children.Add(circle);
            item.Children.Add(label);
            Steps.Children.Add(item);
        }
    }

    void SetStep(int current)
    {
        foreach (var item in Steps.Children.OfType<StackPanel>())
        {
            int i = (int)item.Tag;
            var circle = (Border)item.Children[0];
            var text = (TextBlock)circle.Child;
            var label = (TextBlock)item.Children[1];
            if (i < current)
            {
                circle.Background = new SolidColorBrush(Color.FromArgb(0x14, 0xFF, 0xFF, 0xFF));
                Accent(circle, Border.BorderBrushProperty);
                text.Text = "";
                text.FontFamily = (FontFamily)FindResource("IconFont");
                text.FontSize = 11;
                Accent(text, TextBlock.ForegroundProperty, "Dock.AccentText");
                label.Foreground = (Brush)FindResource("MutedBrush");
                label.FontWeight = FontWeights.Normal;
            }
            else if (i == current)
            {
                Accent(circle, Border.BackgroundProperty, "Dock.AccentGlass");
                circle.BorderBrush = (Brush)FindResource("Dock.GlassRim");
                text.Text = (i + 1).ToString();
                text.FontFamily = (FontFamily)FindResource("UiFont");
                text.FontSize = 12;
                Accent(text, TextBlock.ForegroundProperty, "Dock.OnAccent");
                label.Foreground = (Brush)FindResource("TextBrush");
                label.FontWeight = FontWeights.SemiBold;
            }
            else
            {
                circle.Background = Brushes.Transparent;
                circle.BorderBrush = (Brush)FindResource("LineBrush");
                text.Text = (i + 1).ToString();
                text.FontFamily = (FontFamily)FindResource("UiFont");
                text.FontSize = 12;
                text.Foreground = (Brush)FindResource("DimBrush");
                label.Foreground = (Brush)FindResource("DimBrush");
                label.FontWeight = FontWeights.Normal;
            }
        }
    }

    FrameworkElement MakeSpinner(double size)
    {
        const double thickness = 2.4;
        double circumference = Math.PI * (size - thickness);
        var track = new Ellipse { Width = size, Height = size, Stroke = (Brush)FindResource("LineBrush"), StrokeThickness = thickness };
        var rotate = new RotateTransform();
        var arc = new Ellipse
        {
            Width = size, Height = size, StrokeThickness = thickness,
            StrokeDashArray = [circumference * 0.3 / thickness, 1000],
            StrokeDashCap = PenLineCap.Round,
            RenderTransformOrigin = new Point(0.5, 0.5), RenderTransform = rotate,
        };
        Accent(arc, Shape.StrokeProperty);
        rotate.BeginAnimation(RotateTransform.AngleProperty,
            new DoubleAnimation(0, 360, TimeSpan.FromSeconds(0.9)) { RepeatBehavior = RepeatBehavior.Forever });
        var grid = new Grid { Width = size, Height = size };
        grid.Children.Add(track);
        grid.Children.Add(arc);
        return grid;
    }

    FrameworkElement MakeStatusIcon(StageState state, double size)
    {
        var grid = new Grid { Width = size, Height = size };
        switch (state)
        {
            case StageState.Done:
            case StageState.Skipped:
                var color = state == StageState.Done ? Color.FromRgb(0x3D, 0xDC, 0x97) : (Color)FindResource("Dock.TextFaintColor");
                grid.Children.Add(new Ellipse { Fill = new SolidColorBrush(Color.FromArgb(0x2A, color.R, color.G, color.B)) });
                grid.Children.Add(MakeGlyph("", new SolidColorBrush(color), size * 0.5));
                break;
            case StageState.Failed:
                grid.Children.Add(new Ellipse { Fill = new SolidColorBrush(Color.FromArgb(0x2A, 0xFF, 0x6B, 0x7A)) });
                grid.Children.Add(MakeGlyph("", (Brush)FindResource("ErrorBrush"), size * 0.45));
                break;
            default:
                grid.Children.Add(new Ellipse { Stroke = (Brush)FindResource("LineBrush"), StrokeThickness = 1.5, Margin = new Thickness(size * 0.15) });
                break;
        }
        return grid;
    }

    TextBlock MakeGlyph(string glyph, Brush brush, double size) => new()
    {
        Text = glyph, FontFamily = (FontFamily)FindResource("IconFont"), FontSize = size, Foreground = brush,
        HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center,
    };

    /// <summary>Gives an element the game colour through a resource reference, so it follows
    /// DockTheme.SetAccent like XAML's {DynamicResource Dock.Accent...}.</summary>
    static T Accent<T>(T element, DependencyProperty property, string key = "Dock.Accent") where T : FrameworkElement
    {
        element.SetResourceReference(property, key);
        return element;
    }

    // ================================================================== helpers

    static BitmapImage? LoadImage(byte[]? bytes)
    {
        if (bytes == null || bytes.Length == 0) return null;
        try
        {
            var image = new BitmapImage();
            image.BeginInit();
            image.CacheOption = BitmapCacheOption.OnLoad;
            image.StreamSource = new MemoryStream(bytes);
            image.EndInit();
            image.Freeze();
            return image;
        }
        catch (Exception) { return null; }
    }

    static BitmapImage? LoadImage(string path)
    {
        try { return File.Exists(path) ? LoadImage(File.ReadAllBytes(path)) : null; }
        catch (Exception) { return null; }
    }

    static string FormatDuration(TimeSpan t) =>
        t.TotalHours >= 1 ? $"{(int)t.TotalHours}:{t.Minutes:00}:{t.Seconds:00}" : $"{t.Minutes}:{t.Seconds:00}";

    static void Shell(string exe, string arg)
    {
        try { Process.Start(new ProcessStartInfo(exe) { ArgumentList = { arg }, UseShellExecute = false }); }
        catch (Exception) { }
    }
}
