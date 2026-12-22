using System.Diagnostics;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace NhlLegacyLauncher;

/// <summary>The settings page: a glass card per setting, its value between two arrows, written to
/// nhllegacy.toml the moment it changes.</summary>
public partial class SettingsPage : UserControl
{
    /// <summary>The close button or Esc: the launcher goes back to wherever it was.</summary>
    public event EventHandler? CloseRequested;

    /// <summary>The Reset HUT button: the launcher asks, then renames the save aside.</summary>
    public event EventHandler? ResetHutRequested;

    Button? _resetHut;
    TextBlock? _resetHutHelp;

    sealed record RowView(SettingRow Row, TextBlock Value, Button Prev, Button Next);

    readonly List<RowView> _rows = [];

    static string Toml => AppPaths.GameSettings;

    public SettingsPage()
    {
        InitializeComponent();
        string? section = null;
        foreach (var row in GameSettings.Rows)
        {
            if (row.Section != section)
            {
                section = row.Section;
                RowsHost.Children.Add(new TextBlock
                {
                    Text = section.ToUpperInvariant(),
                    Style = (Style)FindResource("Dock.AccentCaption"),
                    Margin = new Thickness(4, RowsHost.Children.Count == 0 ? 0 : 14, 0, 8),
                });
            }
            RowsHost.Children.Add(MakeRow(row));
            if (row.Choices[0].Sets[0].Key == "nhllegacy.hut") RowsHost.Children.Add(MakeResetHut());
        }
    }

    /// <summary>Reads the file again (the game or the player may have changed it) and shows each
    /// row's value; called each time the page opens.</summary>
    public void Refresh()
    {
        foreach (var r in _rows) Show(r);
        ShowResetHut();
        Status.Text = GameRunning()
            ? "The game is running: a change here takes effect the next time it starts."
            : "Esc  Back      Saved as you change them";
        Scroll.ScrollToTop();
    }

    static bool GameRunning() => NhlPaths.GameRunning();

    /// <summary>After a reset, or a try at one: the button's state, and what happened.</summary>
    public void ShowResetHut(string? status = null)
    {
        bool saved = HutSave.Exists(NhlPaths.HutDir);
        _resetHut!.IsEnabled = saved;
        _resetHut.Opacity = saved ? 1 : 0.35;
        _resetHutHelp!.Text = saved
            ? "Starts Ultimate Team over with a new team. The old save is kept, not deleted."
            : "There's no saved team yet, so there's nothing to reset.";
        if (status != null) Status.Text = status;
    }

    FrameworkElement MakeResetHut()
    {
        _resetHut = new Button
        {
            Style = (Style)FindResource("Dock.Button"),
            Padding = new Thickness(16, 6, 16, 6),
            VerticalAlignment = VerticalAlignment.Center,
            Content = "Reset HUT",
        };
        _resetHut.Click += (_, _) => ResetHutRequested?.Invoke(this, EventArgs.Empty);
        return MakeCard("Reset HUT", "", _resetHut, out _resetHutHelp);
    }

    /// <summary>A glass card: a title and its help on the left, a control on the right.</summary>
    FrameworkElement MakeCard(string title, string help, FrameworkElement control, out TextBlock helpText)
    {
        var glass = new Border
        {
            CornerRadius = new CornerRadius(20),
            BorderThickness = new Thickness(1),
            BorderBrush = (Brush)FindResource("Dock.GlassRim"),
            Background = new SolidColorBrush(Color.FromArgb(0x0F, 0xFF, 0xFF, 0xFF)),
        };
        var hover = new Border { CornerRadius = new CornerRadius(20), Background = new SolidColorBrush(Color.FromArgb(0x10, 0xFF, 0xFF, 0xFF)), Opacity = 0 };
        var root = new Grid { Margin = new Thickness(0, 0, 0, 8), Background = Brushes.Transparent };
        root.MouseEnter += (_, _) => hover.Opacity = 1;
        root.MouseLeave += (_, _) => hover.Opacity = 0;
        root.Children.Add(glass);
        root.Children.Add(hover);

        var inner = new Grid { Margin = new Thickness(18, 12, 12, 12) };
        inner.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
        inner.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
        var text = new StackPanel { VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(0, 0, 18, 0) };
        text.Children.Add(new TextBlock { Text = title, Style = (Style)FindResource("Dock.Title"), FontSize = 15 });
        text.Children.Add(helpText = new TextBlock
        {
            Text = help,
            Style = (Style)FindResource("Muted"),
            FontSize = 12.5,
            LineHeight = 17,
            TextWrapping = TextWrapping.Wrap,
            Margin = new Thickness(0, 3, 0, 0),
        });
        inner.Children.Add(text);
        Grid.SetColumn(control, 1);
        inner.Children.Add(control);
        root.Children.Add(inner);
        return root;
    }

    FrameworkElement MakeRow(SettingRow row)
    {
        var value = new TextBlock
        {
            Width = 172,
            TextAlignment = TextAlignment.Center,
            VerticalAlignment = VerticalAlignment.Center,
            FontSize = 13.5,
            TextTrimming = TextTrimming.CharacterEllipsis,
            Foreground = (Brush)FindResource("Dock.Text"),
        };
        var prev = StepButton("\uE76B", $"{row.Label}: previous");
        var next = StepButton("\uE76C", $"{row.Label}: next");
        var view = new RowView(row, value, prev, next);
        prev.Tag = next.Tag = view;
        prev.Click += (_, _) => Step(view, -1);
        next.Click += (_, _) => Step(view, +1);
        var stepper = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
        stepper.Children.Add(prev);
        stepper.Children.Add(value);
        stepper.Children.Add(next);
        _rows.Add(view);
        return MakeCard(row.Label, row.Help, stepper, out _);
    }

    Button StepButton(string glyph, string name)
    {
        var b = new Button
        {
            Style = (Style)FindResource("Dock.Button"),
            Padding = new Thickness(0),
            Width = 30,
            Height = 30,
            Content = new TextBlock { Text = glyph, Style = (Style)FindResource("Icon"), FontSize = 11 },
        };
        AutomationProperties.SetName(b, name);
        return b;
    }

    void Show(RowView r)
    {
        int current = GameSettings.Current(Toml, r.Row);
        r.Value.Text = current >= 0 ? r.Row.Choices[current].Label : GameSettings.Custom(Toml, r.Row);
        r.Value.ToolTip = r.Value.Text;
        r.Prev.IsEnabled = current != 0;
        r.Next.IsEnabled = current != r.Row.Choices.Length - 1;
        ((TextBlock)r.Prev.Content).Opacity = r.Prev.IsEnabled ? 1 : 0.35;
        ((TextBlock)r.Next.Content).Opacity = r.Next.IsEnabled ? 1 : 0.35;
    }

    void Step(RowView r, int by)
    {
        int current = GameSettings.Current(Toml, r.Row);
        int n = r.Row.Choices.Length;
        int to = current < 0 ? (by > 0 ? 0 : n - 1) : Math.Clamp(current + by, 0, n - 1);
        if (to == current) return;
        try
        {
            GameSettings.Apply(Toml, r.Row.Choices[to]);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            Status.Text = "Couldn't save the settings: " + ex.Message;
            return;
        }
        // Rows can share keys (Picture shape and its widening), so every row reads the file again.
        foreach (var each in _rows) Show(each);
        Status.Text = GameRunning()
            ? "Saved. The game is running: it takes effect the next time it starts."
            : $"Saved: {r.Row.Label}, {r.Row.Choices[to].Label}.";
        // The button pressed can be disabled now (the last choice): keep the keys on the row.
        if (!(by < 0 ? r.Prev : r.Next).IsEnabled) (by < 0 ? r.Next : r.Prev).Focus();
    }

    void Close_Click(object sender, RoutedEventArgs e) => CloseRequested?.Invoke(this, EventArgs.Empty);

    void OpenFile_Click(object sender, RoutedEventArgs e)
    {
        if (!File.Exists(Toml))
        {
            Status.Text = "There's no settings file yet: the game writes it when it first starts.";
            return;
        }
        Process.Start(new ProcessStartInfo("notepad.exe", "\"" + Toml + "\"") { UseShellExecute = false });
    }

    protected override void OnPreviewKeyDown(KeyEventArgs e)
    {
        base.OnPreviewKeyDown(e);
        if (e.Key == Key.Escape)
        {
            CloseRequested?.Invoke(this, EventArgs.Empty);
            e.Handled = true;
        }
        else if (e.Key is Key.Left or Key.Right && Keyboard.FocusedElement is Button { Tag: RowView r })
        {
            Step(r, e.Key == Key.Left ? -1 : +1);
            e.Handled = true;
        }
    }
}
