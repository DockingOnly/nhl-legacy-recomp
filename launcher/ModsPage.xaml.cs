using System.Diagnostics;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace NhlLegacyLauncher;

/// <summary>The mods page: each mod in the order the game loads it, a switch to turn it off and
/// arrows to move it, saved to mods\load-order.txt the moment it changes.</summary>
public partial class ModsPage : UserControl
{
    /// <summary>The close button or Esc: the launcher goes back to wherever it was.</summary>
    public event EventHandler? CloseRequested;

    static string Toml => AppPaths.GameSettings;

    string _folder = "";
    List<ModEntry> _mods = [];
    bool _loading;

    public ModsPage() => InitializeComponent();

    /// <summary>Reads the folder and its list again; called each time the page opens.</summary>
    public void Refresh()
    {
        _loading = true;
        LoadMods.IsChecked = GameSettings.ModsOn(Toml);
        _loading = false;
        _folder = LoadOrder.Folder(Toml);
        try { _mods = LoadOrder.Read(_folder); }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            _mods = [];
            Status.Text = "Couldn't read the mods folder: " + ex.Message;
        }
        Rebuild();
        Scroll.ScrollToTop();
        Status.Text = GameRunning() ? "The game is running: a change here takes effect the next time it starts." : "Esc  Back";
        var folder = _folder;
        foreach (var m in _mods)
        {
            var mod = m;
            _ = Task.Run(() => LoadOrder.Measure(folder, mod.Name)).ContinueWith(t =>
            {
                (mod.Files, mod.Bytes, var changes) = t.Result;
                mod.Changes = changes;
                mod.Measured = true;
                if (_mods.Contains(mod)) Rebuild();
            }, TaskScheduler.FromCurrentSynchronizationContext());
        }
    }

    static bool GameRunning() => NhlPaths.GameRunning();

    void Rebuild()
    {
        // Keep the keys where they were: on the same button of the same mod.
        var focused = Keyboard.FocusedElement as FrameworkElement;
        var focusMod = focused?.Tag as ModEntry;
        string? focusRole = focused?.Name;
        RowsHost.Children.Clear();
        Empty.Visibility = _mods.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        int movable = _mods.Count(m => !m.Fixed);
        for (int i = 0; i < _mods.Count; i++)
        {
            var row = MakeRow(_mods[i], i, movable);
            RowsHost.Children.Add(row);
        }
        RowsHost.Opacity = LoadMods.IsChecked == true ? 1 : 0.45;
        if (focusMod != null && focusRole != null)
        {
            Dispatcher.BeginInvoke(() =>
            {
                foreach (var b in FindAll(RowsHost).Where(e => e.Tag == focusMod && e.Name == focusRole && e.IsEnabled)) { b.Focus(); break; }
            }, System.Windows.Threading.DispatcherPriority.Input);
        }
    }

    static IEnumerable<FrameworkElement> FindAll(DependencyObject parent)
    {
        for (int i = 0; i < VisualTreeHelper.GetChildrenCount(parent); i++)
        {
            var child = VisualTreeHelper.GetChild(parent, i);
            if (child is FrameworkElement fe) yield return fe;
            foreach (var deeper in FindAll(child)) yield return deeper;
        }
    }

    static string Size(long bytes) => bytes switch
    {
        < 1024 => $"{bytes} bytes",
        < 1024 * 1024 => $"{bytes / 1024.0:0.#} KB",
        < 1024L * 1024 * 1024 => $"{bytes / (1024.0 * 1024):0.#} MB",
        _ => $"{bytes / (1024.0 * 1024 * 1024):0.##} GB",
    };

    static string Detail(ModEntry m)
    {
        if (!m.Measured) return "Looking…";
        if (m.Files == 0) return "Empty: nothing to load";
        string changes = m.Changes.Count switch
        {
            0 => "",
            <= 3 => " · changes " + string.Join(", ", m.Changes),
            _ => $" · changes {string.Join(", ", m.Changes.Take(2))} and {m.Changes.Count - 2} more",
        };
        return $"{m.Files} {(m.Files == 1 ? "file" : "files")} · {Size(m.Bytes)}{changes}";
    }

    FrameworkElement MakeRow(ModEntry m, int index, int movable)
    {
        var glass = new Border
        {
            CornerRadius = new CornerRadius(20),
            BorderThickness = new Thickness(1),
            BorderBrush = (Brush)FindResource("Dock.GlassRim"),
            Background = new SolidColorBrush(Color.FromArgb(m.On ? (byte)0x14 : (byte)0x08, 0xFF, 0xFF, 0xFF)),
        };
        var root = new Grid { Margin = new Thickness(0, 0, 0, 8), Background = Brushes.Transparent };
        root.Children.Add(glass);
        var inner = new Grid { Margin = new Thickness(16, 11, 12, 11) };
        inner.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        inner.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        inner.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });

        var toggle = new CheckBox
        {
            Name = "Toggle",
            Tag = m,
            Style = (Style)FindResource("Switch"),
            IsChecked = m.On,
            VerticalAlignment = VerticalAlignment.Center,
            ToolTip = m.On ? "On: the game loads it" : "Off: the game leaves it out",
        };
        AutomationProperties.SetName(toggle, m.Name);
        // Checked and Unchecked, not Click: the keyboard (Space) and screen readers toggle it too.
        void Changed(object sender, RoutedEventArgs e)
        {
            if (m.On == (toggle.IsChecked == true)) return;
            m.On = toggle.IsChecked == true;
            Save($"{m.Name} is {(m.On ? "on" : "off")}.");
        }
        toggle.Checked += Changed;
        toggle.Unchecked += Changed;
        inner.Children.Add(toggle);

        var text = new StackPanel { VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(6, 0, 16, 0) };
        var title = new StackPanel { Orientation = Orientation.Horizontal };
        title.Children.Add(new TextBlock
        {
            Text = m.Name,
            Style = (Style)FindResource("Dock.Title"),
            FontSize = 15,
            Opacity = m.On ? 1 : 0.6,
            TextTrimming = TextTrimming.CharacterEllipsis,
        });
        if (m.Fixed)
        {
            string tag = m.Name.Equals("my", StringComparison.OrdinalIgnoreCase) ? "Your edits · loads last" : "From your other games · loads after the list";
            var chip = new Border { Style = (Style)FindResource("Dock.Chip"), Padding = new Thickness(9, 2, 9, 3), Margin = new Thickness(10, 1, 0, 0), VerticalAlignment = VerticalAlignment.Center };
            chip.Child = new TextBlock { Text = tag, FontSize = 11, Foreground = (Brush)FindResource("Dock.TextDim") };
            title.Children.Add(chip);
        }
        text.Children.Add(title);
        text.Children.Add(new TextBlock
        {
            Text = Detail(m),
            Style = (Style)FindResource("Muted"),
            FontSize = 12.5,
            Margin = new Thickness(0, 3, 0, 0),
            TextTrimming = TextTrimming.CharacterEllipsis,
        });
        Grid.SetColumn(text, 1);
        inner.Children.Add(text);

        if (!m.Fixed)
        {
            var arrows = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            var up = Arrow("Up", "\uE70E", m, $"{m.Name}: load earlier", index > 0);
            var down = Arrow("Down", "\uE70D", m, $"{m.Name}: load later (wins over the ones above)", index < movable - 1);
            up.Click += (_, _) => Move(m, -1);
            down.Click += (_, _) => Move(m, +1);
            arrows.Children.Add(up);
            arrows.Children.Add(down);
            Grid.SetColumn(arrows, 2);
            inner.Children.Add(arrows);
        }
        root.Children.Add(inner);
        return root;
    }

    Button Arrow(string role, string glyph, ModEntry m, string name, bool enabled)
    {
        var b = new Button
        {
            Name = role,
            Tag = m,
            Style = (Style)FindResource("Dock.Button"),
            Padding = new Thickness(0),
            Width = 30,
            Height = 30,
            Margin = new Thickness(6, 0, 0, 0),
            IsEnabled = enabled,
            ToolTip = name,
            Content = new TextBlock { Text = glyph, Style = (Style)FindResource("Icon"), FontSize = 11, Opacity = enabled ? 1 : 0.35 },
        };
        AutomationProperties.SetName(b, name);
        return b;
    }

    void Move(ModEntry m, int by)
    {
        int at = _mods.IndexOf(m);
        int to = at + by;
        if (at < 0 || to < 0 || to >= _mods.Count || _mods[to].Fixed) return;
        _mods.RemoveAt(at);
        _mods.Insert(to, m);
        Save(by < 0 ? $"{m.Name} loads earlier." : $"{m.Name} loads later.");
    }

    void Save(string what)
    {
        try
        {
            LoadOrder.Write(_folder, _mods);
            Status.Text = GameRunning() ? what + " The game is running: it takes effect the next time it starts." : what + " Saved.";
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            Status.Text = "Couldn't save the load order: " + ex.Message;
        }
        Rebuild();
    }

    void LoadMods_Changed(object sender, RoutedEventArgs e)
    {
        if (_loading) return;
        bool on = LoadMods.IsChecked == true;
        try
        {
            GameSettings.SetModsOn(Toml, on);
            Status.Text = on ? "The game loads the mods below." : "The game starts without any mods.";
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            Status.Text = "Couldn't save the settings: " + ex.Message;
        }
        RowsHost.Opacity = on ? 1 : 0.45;
    }

    void Refresh_Click(object sender, RoutedEventArgs e) => Refresh();

    void OpenFolder_Click(object sender, RoutedEventArgs e)
    {
        try
        {
            Directory.CreateDirectory(_folder);
            Process.Start(new ProcessStartInfo("explorer.exe", "\"" + _folder + "\"") { UseShellExecute = false });
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or System.ComponentModel.Win32Exception)
        {
            Status.Text = "Couldn't open the mods folder: " + ex.Message;
        }
    }

    void Close_Click(object sender, RoutedEventArgs e) => CloseRequested?.Invoke(this, EventArgs.Empty);

    protected override void OnPreviewKeyDown(KeyEventArgs e)
    {
        base.OnPreviewKeyDown(e);
        if (e.Key != Key.Escape) return;
        CloseRequested?.Invoke(this, EventArgs.Empty);
        e.Handled = true;
    }
}
