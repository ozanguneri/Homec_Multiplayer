using System.ComponentModel;
using System.Drawing.Design;
using System.Text.Json.Serialization;

namespace Homec.UIEditor;

public sealed class UILayoutDocument
{
    public int Version { get; set; } = 1;
    public CanvasModel Canvas { get; set; } = new();
    public string DefaultScreen { get; set; } = "hud";
    public List<UIScreenModel> Screens { get; set; } = new();
    public List<UIHotkeyModel> Hotkeys { get; set; } = new();

    [JsonIgnore]
    public List<LayoutElementModel> Elements
    {
        get => GetOrCreateScreen(DefaultScreen).Elements;
        set => GetOrCreateScreen(DefaultScreen).Elements = value;
    }

    public UIScreenModel GetOrCreateScreen(string id)
    {
        var screen = Screens.FirstOrDefault(s => s.Id.Equals(id, StringComparison.OrdinalIgnoreCase));
        if (screen != null) return screen;

        screen = new UIScreenModel { Id = id, Name = id, StartsVisible = id.Equals(DefaultScreen, StringComparison.OrdinalIgnoreCase) };
        Screens.Add(screen);
        return screen;
    }
}

public sealed class CanvasModel
{
    public float Width { get; set; } = 1920;
    public float Height { get; set; } = 1080;
    public string BackgroundColor { get; set; } = "#FFFFFFFF";
}

public sealed class UIScreenModel
{
    public string Id { get; set; } = string.Empty;
    public string Name { get; set; } = string.Empty;
    public bool StartsVisible { get; set; }
    public bool Modal { get; set; }
    public bool PausesGameInput { get; set; }
    public List<LayoutElementModel> Elements { get; set; } = new();

    [JsonIgnore]
    public string DisplayName => string.IsNullOrWhiteSpace(Name) ? Id : $"{Name} ({Id})";
}

public sealed class UIHotkeyModel
{
    public string Key { get; set; } = string.Empty;
    public string Action { get; set; } = "ToggleScreen";
    public string TargetScreen { get; set; } = string.Empty;

    [JsonIgnore]
    public string DisplayName => $"{Key} -> {Action} {TargetScreen}".Trim();
}

public sealed class LayoutElementModel
{
    [Category("Identity")]
    public string Id { get; set; } = string.Empty;

    [Category("Identity")]
    public string Name { get; set; } = string.Empty;

    [Category("Identity")]
    public string Type { get; set; } = "Panel";

    [Category("Layout")]
    public float X { get; set; }

    [Category("Layout")]
    public float Y { get; set; }

    [Category("Layout")]
    public float Width { get; set; } = 100;

    [Category("Layout")]
    public float Height { get; set; } = 32;

    [Category("Layout")]
    public string Anchor { get; set; } = "TopLeft";

    [Category("Layout")]
    public int ZIndex { get; set; }

    [Category("Content")]
    public string Text { get; set; } = string.Empty;

    [Category("Content")]
    [Editor(typeof(TexturePathEditor), typeof(UITypeEditor))]
    public string Texture { get; set; } = string.Empty;

    [Category("Style")]
    public float FontSize { get; set; } = 14;

    [Category("Style")]
    public string BackgroundColor { get; set; } = "#DD1F2937";

    [Category("Style")]
    public string ForegroundColor { get; set; } = "#FF22C55E";

    [Category("Style")]
    public string BorderColor { get; set; } = "#FF111827";

    [Category("Style")]
    public string TextColor { get; set; } = "#FFFFFFFF";

    [Category("Style")]
    public float BorderRadius { get; set; }

    [Category("Style")]
    public float Opacity { get; set; } = 1.0f;

    [Category("Style")]
    public float ImageOpacity { get; set; } = 1.0f;

    [Category("Style")]
    public string ImageMode { get; set; } = "Stretch";

    [Category("Style")]
    public float Padding { get; set; }

    [Category("Style")]
    [Description("CSS-like overrides. Example: border-radius: 18px; opacity: .95; image-mode: cover; padding: 8px;")]
    public string StyleCss { get; set; } = string.Empty;

    [Category("Behavior")]
    public bool Visible { get; set; } = true;

    [Category("Interaction")]
    public string OnClickAction { get; set; } = "None";

    [Category("Interaction")]
    public string TargetScreen { get; set; } = string.Empty;

    [JsonIgnore]
    [Browsable(false)]
    public string DisplayName => string.IsNullOrWhiteSpace(Name) ? Id : $"{Name} ({Id})";
}
