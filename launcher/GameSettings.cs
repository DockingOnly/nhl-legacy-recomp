using System.Globalization;

namespace NhlLegacyLauncher;

/// <summary>One choice of a setting: its name and the keys it sets, each to a TOML value
/// (quoted when it's a string).</summary>
sealed record SettingChoice(string Label, params (string Key, string Toml)[] Sets);

/// <summary>A setting on the launcher's settings page: a row of the game's own settings menu (F1),
/// in the same words, with the same choices.</summary>
sealed record SettingRow(string Section, string Label, string Help, SettingChoice[] Choices);

/// <summary>The settings page's rows, read from and written to nhllegacy.toml the way the game
/// reads it. The rows and their choices are the in-game menu's (src/nhllegacy_menu.cpp, GameRows,
/// and Dock UI's SdkSettings in thirdparty/dock-ui/src/rex13/dock_settings_menu.cpp); keep them
/// in step. Only the ones that make sense before the game starts are here: the menu has the rest
/// (the display to open on, the audio device, dead zones, the keys). Ultimate Team is the
/// exception: it takes effect only as the game starts.</summary>
static class GameSettings
{
    /// <summary>What the game uses for a key the file doesn't set: the SDK's default, or the
    /// game's own at the title layer (kTitleDefaults in src/nhllegacy_settings.cpp), which wins
    /// over the SDK's. A row whose keys aren't set shows the choice these make.</summary>
    static readonly Dictionary<string, string> Defaults = new()
    {
        ["ui.fullscreen"] = "true",
        ["ui.fullscreen_exclusive"] = "false",
        ["gpu.xenos.present_letterbox"] = "false",   // the game's; the SDK's is true
        ["nhllegacy.widescreen"] = "true",
        ["nhllegacy.refresh_rate"] = "auto",
        ["nhllegacy.frame_rate"] = "60",
        ["nhllegacy.force_60fps"] = "true",
        ["nhllegacy.movie_interpolation"] = "true",
        ["gpu.resolution_scale_x"] = "1",
        ["gpu.resolution_scale_y"] = "1",
        ["gpu.xenos.swap_post_effect"] = "none",
        ["gpu.anisotropic_override"] = "3",
        ["gpu.xenos.readback_resolve"] = "fast",     // the game's; the SDK's is none
        ["nhllegacy.low_latency"] = "true",
        ["apu.gain"] = "1",
        ["apu.mute"] = "false",
        ["nhllegacy.check_volume"] = "200",
        ["nhllegacy.button_prompts"] = "auto",
        ["hid.vibration"] = "true",
        ["hid.mnk_mode"] = "false",
        ["nhllegacy.mods"] = "true",
        ["nhllegacy.hut"] = "false",
    };

    static SettingChoice On(string key) => new("On", (key, "true"));
    static SettingChoice Off(string key) => new("Off", (key, "false"));
    static string Quote(string text) => "'" + text + "'";

    static SettingChoice[] Percent(string key, int[] percents, double scale) =>
        percents.Select(p => new SettingChoice($"{p}%", (key, (p * scale).ToString("0.##", CultureInfo.InvariantCulture)))).ToArray();

    public static readonly SettingRow[] Rows =
    [
        new("Display", "Window mode",
            "Fullscreen covers the display and lets the game set its refresh rate. Exclusive fullscreen hands the display to the game alone. Window runs in a normal window.",
            [
                new("Fullscreen", ("ui.fullscreen", "true"), ("ui.fullscreen_exclusive", "false")),
                new("Exclusive fullscreen", ("ui.fullscreen", "true"), ("ui.fullscreen_exclusive", "true")),
                new("Window", ("ui.fullscreen", "false"), ("ui.fullscreen_exclusive", "false")),
            ]),
        new("Display", "Picture shape",
            "For displays wider or taller than 16:9. Widen shows more of the rink at the sides and keeps the scoreboard and menus 16:9 in the centre. Keep 16:9 adds black bars instead. Stretch fills the screen with the 16:9 picture.",
            [
                new("Widen", ("gpu.xenos.present_letterbox", "false"), ("nhllegacy.widescreen", "true")),
                new("Keep 16:9", ("gpu.xenos.present_letterbox", "true")),
                new("Stretch", ("gpu.xenos.present_letterbox", "false"), ("nhllegacy.widescreen", "false")),
            ]),
        new("Display", "Frame rate",
            "60 is the console's rate. 120 needs a display at 120 Hz or faster and a fast PC; 144 a 144 Hz display (or G-Sync or FreeSync) and a faster one. At 120 or 144, keep Render resolution at 1440p or lower.",
            [
                new("60", ("nhllegacy.frame_rate", "60")),
                new("120", ("nhllegacy.frame_rate", "120")),
                new("144", ("nhllegacy.frame_rate", "144")),
            ]),
        new("Display", "Refresh rate (fullscreen)",
            "Automatic switches a 144 or 165 Hz display to 120 Hz while the game runs, so every frame shows for the same time, unless G-Sync or FreeSync already does that. Leave as is keeps your display's rate.",
            [
                new("Automatic", ("nhllegacy.refresh_rate", Quote("auto"))),
                new("Leave as is", ("nhllegacy.refresh_rate", Quote("off"))),
                new("120 Hz", ("nhllegacy.refresh_rate", Quote("120"))),
                new("60 Hz", ("nhllegacy.refresh_rate", Quote("60"))),
            ]),
        new("Display", "Menus and cutscenes",
            "The console shows menus, replays and cutscenes at half the frame rate. Full rate shows them at the game's frame rate too: the same speed, only smoother.",
            [
                new("Full rate", ("nhllegacy.force_60fps", "true")),
                new("Half (as on the console)", ("nhllegacy.force_60fps", "false")),
            ]),
        new("Display", "Movie smoothing",
            "The full-screen movies are made at 30 frames a second. Smoothing adds a frame between each two, so they play at 60. Needs Menus and cutscenes at Full rate.",
            [
                new("On (60)", ("nhllegacy.movie_interpolation", "true")),
                new("Off (30, as made)", ("nhllegacy.movie_interpolation", "false")),
            ]),

        new("Graphics", "Render resolution",
            "The game draws at 1280x720, as on the console. Higher is sharper and costs more of the graphics card: 1440p suits an RTX 3070 or 4070 class card, 2160p an RTX 4080 class one at 60.",
            [
                new("720p (console)", ("gpu.resolution_scale_x", "1"), ("gpu.resolution_scale_y", "1")),
                new("1440p (2x)", ("gpu.resolution_scale_x", "2"), ("gpu.resolution_scale_y", "2")),
                new("2160p (3x)", ("gpu.resolution_scale_x", "3"), ("gpu.resolution_scale_y", "3")),
            ]),
        new("Graphics", "Anti-aliasing",
            "Smooths jagged edges after the game draws. FXAA costs very little.",
            [
                new("Off", ("gpu.xenos.swap_post_effect", Quote("none"))),
                new("FXAA", ("gpu.xenos.swap_post_effect", Quote("fxaa"))),
                new("FXAA (strong)", ("gpu.xenos.swap_post_effect", Quote("fxaa_extreme"))),
            ]),
        new("Graphics", "Texture filtering",
            "Keeps the ice, boards and crowd sharp at an angle. Costs very little.",
            [
                new("Game's choice", ("gpu.anisotropic_override", "-1")),
                new("2x", ("gpu.anisotropic_override", "2")),
                new("4x", ("gpu.anisotropic_override", "3")),
                new("8x", ("gpu.anisotropic_override", "4")),
                new("16x", ("gpu.anisotropic_override", "5")),
            ]),

        new("Performance", "Low latency",
            "Keeps the game from running a frame ahead of the graphics card, so what you press shows a frame sooner. Turn it off if the game stutters on a slower PC.",
            [On("nhllegacy.low_latency"), Off("nhllegacy.low_latency")]),
        new("Performance", "Graphics readback",
            "How the game reads pictures back from the graphics card (team colours on helmets, gloves and pads). Accurate is much slower; use it only if something looks wrong.",
            [
                new("Fast (recommended)", ("gpu.xenos.readback_resolve", Quote("fast"))),
                new("Accurate (slower)", ("gpu.xenos.readback_resolve", Quote("full"))),
            ]),

        new("Audio", "Volume",
            "The game's overall volume. Music, commentary, effects and crowd have their own levels in the game's own Settings menu.",
            Percent("apu.gain", [0, 10, 25, 50, 75, 100, 125, 150, 200], 0.01)),
        new("Audio", "Check volume",
            "How loud body checks are, against the game's own level. Only checks change.",
            Percent("nhllegacy.check_volume", [100, 125, 150, 200, 250, 300], 1)),
        new("Audio", "Mute", "Silence the game.", [Off("apu.mute"), On("apu.mute")]),

        new("Controls", "Button prompts",
            "The buttons the game shows in its menus and help. Automatic follows the controller used last: PlayStation shapes on a DualSense or DualShock, Switch letters on a Switch controller, Xbox on any other.",
            [
                new("Automatic", ("nhllegacy.button_prompts", Quote("auto"))),
                new("Xbox", ("nhllegacy.button_prompts", Quote("xbox"))),
                new("PlayStation", ("nhllegacy.button_prompts", Quote("playstation"))),
                new("Switch", ("nhllegacy.button_prompts", Quote("switch"))),
            ]),
        new("Controls", "Vibration", "Controller rumble.", [On("hid.vibration"), Off("hid.vibration")]),
        new("Controls", "Keyboard as a controller",
            "Play with the keyboard: WASD is the left stick, arrows the right stick, Space is A, Enter is Start. The keys can be changed in the game's menu (F1).",
            [Off("hid.mnk_mode"), On("hid.mnk_mode")]),

        new("Ultimate Team", "Ultimate Team",
            "Hockey Ultimate Team, single player. Works offline: your team is saved on this PC.",
            [Off("nhllegacy.hut"), On("nhllegacy.hut")]),
    ];

    /// <summary>The value the game uses for key: the file's, else its default.</summary>
    public static string? Value(string toml, string key) => GameConfig.Get(toml, key) ?? Defaults.GetValueOrDefault(key);

    /// <summary>Whether the value text the game would read equals the TOML value (a string's
    /// quotes off; numbers as numbers, so 1 is 1.0).</summary>
    static bool Same(string? text, string toml)
    {
        if (text == null) return false;
        string want = toml.Length >= 2 && toml[0] is '\'' or '"' ? toml[1..^1] : toml;
        if (double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out double a) &&
            double.TryParse(want, NumberStyles.Float, CultureInfo.InvariantCulture, out double b))
            return Math.Abs(a - b) < 1e-6;
        return string.Equals(text.Trim(), want, StringComparison.OrdinalIgnoreCase);
    }

    /// <summary>The row's choice the game is on (the first whose keys all match), or -1 when the
    /// file holds something else (edited by hand).</summary>
    public static int Current(string toml, SettingRow row)
    {
        for (int i = 0; i < row.Choices.Length; i++)
        {
            if (row.Choices[i].Sets.All(s => Same(Value(toml, s.Key), s.Toml))) return i;
        }
        return -1;
    }

    /// <summary>Writes a choice's keys into the file, each where the file keeps it.</summary>
    public static void Apply(string toml, SettingChoice choice)
    {
        foreach (var (key, value) in choice.Sets) GameConfig.Set(toml, key, value);
    }

    /// <summary>How a row's value reads when the file holds something none of its choices make.</summary>
    public static string Custom(string toml, SettingRow row) =>
        "Custom: " + string.Join(", ", row.Choices[0].Sets.Select(s => Value(toml, s.Key) ?? "?").Distinct());

    /// <summary>Whether the game loads the mods folder (nhllegacy.mods).</summary>
    public static bool ModsOn(string toml) => Same(Value(toml, "nhllegacy.mods"), "true");

    public static void SetModsOn(string toml, bool on) => GameConfig.Set(toml, "nhllegacy.mods", on ? "true" : "false");
}
