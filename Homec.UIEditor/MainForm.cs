using System.Text.Json;

namespace Homec.UIEditor;

public sealed class MainForm : Form
{
    private readonly Panel _canvasHost = new();
    private readonly Panel _canvas = new();
    private readonly FlowLayoutPanel _toolbox = new();
    private readonly PropertyGrid _propertyGrid = new();
    private readonly ListBox _elementList = new();
    private readonly ListBox _hotkeyList = new();
    private readonly ComboBox _screenSelector = new();
    private readonly ToolStripStatusLabel _statusLabel = new();
    private readonly UILayoutDocument _document = new();
    private readonly Dictionary<LayoutElementModel, CanvasElementControl> _controls = new();
    private readonly JsonSerializerOptions _jsonOptions = new()
    {
        WriteIndented = true,
        PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
        PropertyNameCaseInsensitive = true
    };

    private string _currentFile;
    private CanvasElementControl? _selectedControl;
    private UIScreenModel _activeScreen = new();
    private Point _dragStart;
    private Rectangle _startBounds;
    private bool _resizing;
    private readonly System.Windows.Forms.Timer _fpsTimer = new() { Interval = 1000 };
    private readonly System.Windows.Forms.Timer _fpsRedrawTimer = new() { Interval = 16 };
    private int _frameCount = 0;
    private DateTime _fpsLastTime = DateTime.UtcNow;
    private bool _fpsReady = false;

    public MainForm()
    {
        Text = "Homec UI Layout Editor";
        Width = 1440;
        Height = 900;
        MinimumSize = new Size(1120, 720);
        StartPosition = FormStartPosition.CenterScreen;
        _currentFile = GetDefaultLayoutPath();

        BuildUi();
        NewLayout();
        _fpsTimer.Tick += FpsTimer_Tick;
        _fpsTimer.Start();
        _fpsRedrawTimer.Tick += (_, _) =>
        {
            foreach (var ctrl in _controls.Values)
            {
                if (ctrl.Model.Type == "FpsBar")
                {
                    _frameCount++;
                    ctrl.Invalidate();
                }
            }
        };
        _fpsRedrawTimer.Start();
    }

    private void FpsTimer_Tick(object? sender, EventArgs e)
    {
        var now = DateTime.UtcNow;
        var elapsed = (now - _fpsLastTime).TotalSeconds;
        CanvasElementControl.CurrentFps = elapsed > 0 ? (int)Math.Round(_frameCount / elapsed) : 0;
        _fpsReady = true;
        _frameCount = 0;
        _fpsLastTime = now;
    }

    private void BuildUi()
    {
        var menu = new ToolStrip
        {
            GripStyle = ToolStripGripStyle.Hidden,
            RenderMode = ToolStripRenderMode.System
        };
        menu.Items.Add(Button("New", (_, _) => NewLayout()));
        menu.Items.Add(Button("Open", (_, _) => OpenLayout()));
        menu.Items.Add(Button("Save", (_, _) => SaveLayout()));
        menu.Items.Add(Button("Save As", (_, _) => SaveLayoutAs()));
        menu.Items.Add(new ToolStripSeparator());
        menu.Items.Add(Button("Add Screen", (_, _) => AddScreen()));
        menu.Items.Add(Button("Add Hotkey", (_, _) => AddHotkeyForActiveScreen()));
        menu.Items.Add(new ToolStripSeparator());
        menu.Items.Add(Button("Delete", (_, _) => DeleteSelected()));
        menu.Items.Add(Button("Duplicate", (_, _) => DuplicateSelected()));
        menu.Items.Add(Button("Front", (_, _) => MoveSelectedZ(1)));
        menu.Items.Add(Button("Back", (_, _) => MoveSelectedZ(-1)));

        var status = new StatusStrip();
        status.Items.Add(_statusLabel);

        var root = new TableLayoutPanel
        {
            Dock = DockStyle.Fill,
            ColumnCount = 3,
            RowCount = 1,
            BackColor = SystemColors.Control
        };
        root.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 250));
        root.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        root.ColumnStyles.Add(new ColumnStyle(SizeType.Absolute, 330));

        BuildToolbox();
        BuildCanvasHost();
        BuildInspector();

        root.Controls.Add(_toolbox, 0, 0);
        root.Controls.Add(_canvasHost, 1, 0);
        root.Controls.Add(BuildRightPanel(), 2, 0);

        Controls.Add(root);
        Controls.Add(status);
        Controls.Add(menu);
        menu.Dock = DockStyle.Top;
        status.Dock = DockStyle.Bottom;
    }

    private static ToolStripButton Button(string text, EventHandler handler)
    {
        return new ToolStripButton(text, null, handler) { DisplayStyle = ToolStripItemDisplayStyle.Text };
    }

    private void BuildToolbox()
    {
        _toolbox.Dock = DockStyle.Fill;
        _toolbox.FlowDirection = FlowDirection.TopDown;
        _toolbox.WrapContents = false;
        _toolbox.Padding = new Padding(10);
        _toolbox.AutoScroll = true;

        _toolbox.Controls.Add(Header("Screens"));
        _screenSelector.Width = 210;
        _screenSelector.DropDownStyle = ComboBoxStyle.DropDownList;
        _screenSelector.Margin = new Padding(0, 0, 0, 8);
        _screenSelector.SelectedIndexChanged += (_, _) =>
        {
            if (_screenSelector.SelectedItem is UIScreenModel screen)
                SwitchScreen(screen);
        };
        _toolbox.Controls.Add(_screenSelector);

        var addScreen = new Button { Text = "Add Screen", Width = 210, Height = 32, Margin = new Padding(0, 0, 0, 12) };
        addScreen.Click += (_, _) => AddScreen();
        _toolbox.Controls.Add(addScreen);

        _toolbox.Controls.Add(Header("Components"));
        AddTool("HP Bar", "HealthBar");
        AddTool("Mana Bar", "ManaBar");
        AddTool("Fps Bar", "FpsBar");
        AddTool("Skill Bar", "SkillBar");
        AddTool("Skill Button", "SkillButton");
        AddTool("Options Panel", "OptionsPanel");
        AddTool("Button", "Button");
        AddTool("Label", "Label");
        AddTool("Panel", "Panel");
        AddTool("Nameplate", "Nameplate");
        AddTool("Minimap", "Minimap");
    }

    private void AddTool(string label, string type)
    {
        var button = new Button
        {
            Text = label,
            Width = 190,
            Height = 34,
            Margin = new Padding(0, 0, 0, 6),
            Tag = type
        };
        button.Click += (_, _) => AddElement(type);
        _toolbox.Controls.Add(button);
    }

    private static Label Header(string text)
    {
        return new Label
        {
            Text = text,
            AutoSize = false,
            Width = 190,
            Height = 30,
            Font = new Font("Segoe UI", 10, FontStyle.Bold),
            TextAlign = ContentAlignment.MiddleLeft
        };
    }

    private void BuildCanvasHost()
    {
        _canvasHost.Dock = DockStyle.Fill;
        _canvasHost.AutoScroll = true;
        _canvasHost.BackColor = Color.FromArgb(232, 236, 241);
        _canvasHost.Padding = new Padding(24);

        _canvas.BackColor = Color.White;
        _canvas.BorderStyle = BorderStyle.FixedSingle;
        _canvas.Location = new Point(24, 24);
        _canvas.MouseDown += (_, _) => SelectControl(null);

        _canvasHost.Controls.Add(_canvas);
    }

    private void BuildInspector()
    {
        _propertyGrid.Dock = DockStyle.Fill;
        _propertyGrid.HelpVisible = true;
        _propertyGrid.ToolbarVisible = true;
        _propertyGrid.PropertyValueChanged += (_, _) =>
        {
            RefreshSelectedControl();
            RefreshElementList();
            RefreshHotkeyList();
            RefreshScreenSelector();
            MarkStatus("Property updated");
        };
    }

    private Control BuildRightPanel()
    {
        var panel = new TableLayoutPanel
        {
            Dock = DockStyle.Fill,
            RowCount = 5,
            ColumnCount = 1,
            Padding = new Padding(8)
        };
        panel.RowStyles.Add(new RowStyle(SizeType.Absolute, 28));
        panel.RowStyles.Add(new RowStyle(SizeType.Percent, 34));
        panel.RowStyles.Add(new RowStyle(SizeType.Absolute, 28));
        panel.RowStyles.Add(new RowStyle(SizeType.Percent, 26));
        panel.RowStyles.Add(new RowStyle(SizeType.Percent, 40));

        var title = Header("Elements");
        title.Width = 280;
        _elementList.Dock = DockStyle.Fill;
        _elementList.DisplayMember = nameof(LayoutElementModel.DisplayName);
        _elementList.SelectedIndexChanged += (_, _) =>
        {
            if (_elementList.SelectedItem is LayoutElementModel model && _controls.TryGetValue(model, out var control))
                SelectControl(control);
        };

        var hotkeyTitle = Header("Hotkeys");
        hotkeyTitle.Width = 280;
        _hotkeyList.Dock = DockStyle.Fill;
        _hotkeyList.DisplayMember = nameof(UIHotkeyModel.DisplayName);
        _hotkeyList.SelectedIndexChanged += (_, _) =>
        {
            if (_hotkeyList.SelectedItem is UIHotkeyModel hotkey)
                _propertyGrid.SelectedObject = hotkey;
        };

        panel.Controls.Add(title, 0, 0);
        panel.Controls.Add(_elementList, 0, 1);
        panel.Controls.Add(hotkeyTitle, 0, 2);
        panel.Controls.Add(_hotkeyList, 0, 3);
        panel.Controls.Add(_propertyGrid, 0, 4);
        return panel;
    }

    private void NewLayout()
    {
        _document.Version = 1;
        _document.Canvas.Width = 1920;
        _document.Canvas.Height = 1080;
        _document.Canvas.BackgroundColor = "#FFFFFFFF";
        _document.DefaultScreen = "hud";
        _document.Screens.Clear();
        _document.Hotkeys.Clear();
        _controls.Clear();
        _canvas.Controls.Clear();
        ApplyCanvasSize();

        var hud = _document.GetOrCreateScreen("hud");
        hud.Name = "Default HUD";
        hud.StartsVisible = true;
        hud.Modal = false;
        hud.PausesGameInput = false;
        var options = _document.GetOrCreateScreen("options");
        options.Name = "Options Menu";
        options.StartsVisible = false;
        options.Modal = true;
        options.PausesGameInput = true;
        var skills = _document.GetOrCreateScreen("skills");
        skills.Name = "Skill Window";
        skills.StartsVisible = false;
        var inventory = _document.GetOrCreateScreen("inventory");
        inventory.Name = "Inventory";
        inventory.StartsVisible = false;

        _document.Hotkeys.Add(new UIHotkeyModel { Key = "Escape", Action = "ToggleScreen", TargetScreen = "options" });
        _document.Hotkeys.Add(new UIHotkeyModel { Key = "K", Action = "ToggleScreen", TargetScreen = "skills" });
        _document.Hotkeys.Add(new UIHotkeyModel { Key = "I", Action = "ToggleScreen", TargetScreen = "inventory" });
        RefreshHotkeyList();

        _activeScreen = hud;
        RefreshScreenSelector();
        AddElement("HealthBar", 40, 32);
        AddElement("ManaBar", 40, 68);
        AddElement("SkillBar", 700, 980);
        SwitchScreen(options);
        AddElement("OptionsPanel", 710, 260);
        AddElement("Button", 870, 600);
        if (_activeScreen.Elements.LastOrDefault() is { } closeButton)
        {
            closeButton.Name = "Close Button";
            closeButton.Text = "Close";
            closeButton.OnClickAction = "HideScreen";
            closeButton.TargetScreen = "options";
        }
        SwitchScreen(hud);
        SelectControl(null);
        MarkStatus("New layout");
    }

    private void AddElement(string type, float? x = null, float? y = null)
    {
        var model = CreateDefaultElement(type);
        model.X = x ?? 80 + _activeScreen.Elements.Count * 18;
        model.Y = y ?? 80 + _activeScreen.Elements.Count * 18;
        model.ZIndex = _activeScreen.Elements.Count;

        _activeScreen.Elements.Add(model);
        var control = CreateControl(model);
        _canvas.Controls.Add(control);
        control.BringToFront();
        RefreshElementList();
        SelectControl(control);
        MarkStatus($"Added {type}");
    }

    private static LayoutElementModel CreateDefaultElement(string type)
    {
        var id = $"{ToSnake(type)}_{DateTime.Now:HHmmssfff}";
        var model = new LayoutElementModel
        {
            Id = id,
            Type = type,
            Name = type,
            Text = type,
            Visible = true
        };

        switch (type)
        {
            case "HealthBar":
                model.Width = 320; model.Height = 28; model.Text = "HP"; model.ForegroundColor = "#FFE11D48"; break;
            case "ManaBar":
                model.Width = 320; model.Height = 24; model.Text = "MP"; model.ForegroundColor = "#FF2563EB"; break;
            case "SkillBar":
                model.Width = 520; model.Height = 58; model.Text = ""; model.BackgroundColor = "#CC111827"; break;
            case "SkillButton":
                model.Width = 48; model.Height = 48; model.Text = "1"; break;
            case "OptionsPanel":
                model.Width = 500; model.Height = 420; model.Text = "Options"; model.BackgroundColor = "#EE111827"; break;
            case "Button":
                model.Width = 180; model.Height = 44; model.Text = "Button"; break;
            case "Label":
                model.Width = 160; model.Height = 32; model.Text = "Label"; model.BackgroundColor = "#00FFFFFF"; break;
            case "Nameplate":
                model.Width = 180; model.Height = 28; model.Text = "PlayerName"; model.BackgroundColor = "#AA111827"; break;
            case "Minimap":
                model.Width = 180; model.Height = 180; model.Text = "Map"; model.BackgroundColor = "#CC0F172A"; break;
            case "FpsBar":
                model.Width = 160; model.Height = 28; model.Text = "oyundaki fps: "; model.BackgroundColor = "#CC111827"; model.ForegroundColor = "#FF22C55E"; break;
            default:
                model.Width = 220; model.Height = 120; model.Text = type; break;
        }

        return model;
    }

    private CanvasElementControl CreateControl(LayoutElementModel model)
    {
        var control = new CanvasElementControl(model);
        RefreshControlBounds(control);
        control.MouseDown += ElementMouseDown;
        control.MouseMove += ElementMouseMove;
        control.MouseUp += ElementMouseUp;
        control.DoubleClick += (_, _) => _propertyGrid.Focus();
        _controls[model] = control;
        return control;
    }

    private void ElementMouseDown(object? sender, MouseEventArgs e)
    {
        if (sender is not CanvasElementControl control) return;
        SelectControl(control);
        _dragStart = e.Location;
        _startBounds = control.Bounds;
        _resizing = e.X >= control.Width - 12 && e.Y >= control.Height - 12;
        control.Capture = true;
    }

    private void ElementMouseMove(object? sender, MouseEventArgs e)
    {
        if (sender is not CanvasElementControl control || e.Button != MouseButtons.Left) return;

        var dx = e.X - _dragStart.X;
        var dy = e.Y - _dragStart.Y;
        if (_resizing)
        {
            control.Width = Math.Max(12, _startBounds.Width + dx);
            control.Height = Math.Max(12, _startBounds.Height + dy);
            control.Model.Width = control.Width;
            control.Model.Height = control.Height;
        }
        else
        {
            control.Left = Math.Max(0, _startBounds.Left + dx);
            control.Top = Math.Max(0, _startBounds.Top + dy);
            control.Model.X = control.Left;
            control.Model.Y = control.Top;
        }

        _propertyGrid.Refresh();
        MarkStatus($"{control.Model.Name}: x={control.Model.X:0}, y={control.Model.Y:0}, w={control.Model.Width:0}, h={control.Model.Height:0}");
    }

    private static void ElementMouseUp(object? sender, MouseEventArgs e)
    {
        if (sender is CanvasElementControl control) control.Capture = false;
    }

    private void SelectControl(CanvasElementControl? control)
    {
        if (_selectedControl != null)
        {
            _selectedControl.IsSelected = false;
            _selectedControl.Invalidate();
        }

        _selectedControl = control;
        if (control != null)
        {
            control.IsSelected = true;
            control.Invalidate();
            _propertyGrid.SelectedObject = control.Model;
            _elementList.SelectedItem = control.Model;
        }
        else
        {
            _propertyGrid.SelectedObject = null;
            _elementList.ClearSelected();
        }
    }

    private void DeleteSelected()
    {
        if (_selectedControl == null) return;
        var model = _selectedControl.Model;
        _canvas.Controls.Remove(_selectedControl);
        _controls.Remove(model);
        _activeScreen.Elements.Remove(model);
        SelectControl(null);
        RefreshElementList();
        MarkStatus("Deleted element");
    }

    private void DuplicateSelected()
    {
        if (_selectedControl == null) return;
        var source = _selectedControl.Model;
        var copy = new LayoutElementModel
        {
            Id = $"{source.Id}_copy",
            Name = $"{source.Name} Copy",
            Type = source.Type,
            X = source.X + 24,
            Y = source.Y + 24,
            Width = source.Width,
            Height = source.Height,
            Anchor = source.Anchor,
            ZIndex = _activeScreen.Elements.Count,
            Text = source.Text,
            Texture = source.Texture,
            FontSize = source.FontSize,
            BackgroundColor = source.BackgroundColor,
            ForegroundColor = source.ForegroundColor,
            BorderColor = source.BorderColor,
            TextColor = source.TextColor,
            Visible = source.Visible,
            OnClickAction = source.OnClickAction,
            TargetScreen = source.TargetScreen
        };
        _activeScreen.Elements.Add(copy);
        var control = CreateControl(copy);
        _canvas.Controls.Add(control);
        control.BringToFront();
        RefreshElementList();
        SelectControl(control);
        MarkStatus("Duplicated element");
    }

    private void MoveSelectedZ(int delta)
    {
        if (_selectedControl == null) return;
        _selectedControl.Model.ZIndex += delta;
        if (delta > 0) _selectedControl.BringToFront();
        else _selectedControl.SendToBack();
        _propertyGrid.Refresh();
    }

    private void RefreshSelectedControl()
    {
        if (_selectedControl == null) return;
        RefreshControlBounds(_selectedControl);
        _selectedControl.Visible = _selectedControl.Model.Visible;
        _selectedControl.Invalidate();
    }

    private static void RefreshControlBounds(CanvasElementControl control)
    {
        control.SetBounds(
            (int)Math.Round(control.Model.X),
            (int)Math.Round(control.Model.Y),
            Math.Max(12, (int)Math.Round(control.Model.Width)),
            Math.Max(12, (int)Math.Round(control.Model.Height)));
    }

    private void RefreshElementList()
    {
        var selected = _selectedControl?.Model;
        _elementList.DataSource = null;
        _elementList.DataSource = _activeScreen.Elements.OrderBy(e => e.ZIndex).ToList();
        _elementList.DisplayMember = nameof(LayoutElementModel.DisplayName);
        if (selected != null) _elementList.SelectedItem = selected;
    }

    private void ApplyCanvasSize()
    {
        _canvas.Size = new Size(
            Math.Max(320, (int)Math.Round(_document.Canvas.Width)),
            Math.Max(240, (int)Math.Round(_document.Canvas.Height)));
        _canvas.BackColor = ColorUtil.FromLayoutColor(_document.Canvas.BackgroundColor, Color.White);
    }

    private void OpenLayout()
    {
        using var dialog = new OpenFileDialog
        {
            Filter = "Homec UI Layout (*.json)|*.json|All files (*.*)|*.*",
            InitialDirectory = Path.GetDirectoryName(_currentFile),
            FileName = Path.GetFileName(_currentFile)
        };
        if (dialog.ShowDialog(this) != DialogResult.OK) return;
        LoadLayout(dialog.FileName);
    }

    private void LoadLayout(string path)
    {
        var json = File.ReadAllText(path);
        var loaded = JsonSerializer.Deserialize<UILayoutDocument>(json, _jsonOptions);
        if (loaded == null) return;

        _currentFile = path;
        _document.Version = loaded.Version;
        _document.Canvas = loaded.Canvas ?? new CanvasModel();
        _document.DefaultScreen = string.IsNullOrWhiteSpace(loaded.DefaultScreen) ? "hud" : loaded.DefaultScreen;
        _document.Screens = loaded.Screens ?? new List<UIScreenModel>();
        _document.Hotkeys = loaded.Hotkeys ?? new List<UIHotkeyModel>();
        if (_document.Screens.Count == 0 && loaded.Elements.Count > 0)
        {
            _document.GetOrCreateScreen(_document.DefaultScreen).Elements = loaded.Elements;
        }
        _activeScreen = _document.GetOrCreateScreen(_document.DefaultScreen);

        ApplyCanvasSize();
        RefreshScreenSelector();
        RenderActiveScreen();
        RefreshHotkeyList();
        RefreshElementList();
        SelectControl(null);
        MarkStatus($"Loaded {path}");
    }

    private void SaveLayout()
    {
        Directory.CreateDirectory(Path.GetDirectoryName(_currentFile)!);
        File.WriteAllText(_currentFile, JsonSerializer.Serialize(_document, _jsonOptions));
        MarkStatus($"Saved {_currentFile}");
    }

    private void SaveLayoutAs()
    {
        using var dialog = new SaveFileDialog
        {
            Filter = "Homec UI Layout (*.json)|*.json|All files (*.*)|*.*",
            InitialDirectory = Path.GetDirectoryName(_currentFile),
            FileName = Path.GetFileName(_currentFile)
        };
        if (dialog.ShowDialog(this) != DialogResult.OK) return;
        _currentFile = dialog.FileName;
        SaveLayout();
    }

    private string GetDefaultLayoutPath()
    {
        var dir = new DirectoryInfo(AppContext.BaseDirectory);
        while (dir != null)
        {
            var candidate = Path.Combine(dir.FullName, "Homec.Renderer", "assets", "UI", "game_ui_layout.json");
            if (Directory.Exists(Path.Combine(dir.FullName, "Homec.Renderer")))
                return candidate;
            dir = dir.Parent;
        }

        return Path.Combine(Environment.CurrentDirectory, "game_ui_layout.json");
    }

    private void MarkStatus(string text)
    {
        _statusLabel.Text = $"{text} | {_currentFile}";
    }

    private void AddScreen()
    {
        var baseId = "screen";
        var index = _document.Screens.Count + 1;
        var id = $"{baseId}_{index}";
        while (_document.Screens.Any(s => s.Id.Equals(id, StringComparison.OrdinalIgnoreCase)))
        {
            index++;
            id = $"{baseId}_{index}";
        }

        var screen = new UIScreenModel
        {
            Id = id,
            Name = $"Screen {index}",
            StartsVisible = false,
            Modal = false,
            PausesGameInput = false
        };
        _document.Screens.Add(screen);
        RefreshScreenSelector();
        SwitchScreen(screen);
        MarkStatus($"Added screen {id}");
    }

    private void AddHotkeyForActiveScreen()
    {
        var hotkey = new UIHotkeyModel
        {
            Key = "F1",
            Action = "ToggleScreen",
            TargetScreen = _activeScreen.Id
        };
        _document.Hotkeys.Add(hotkey);
        RefreshHotkeyList();
        _hotkeyList.SelectedItem = hotkey;
        _propertyGrid.SelectedObject = hotkey;
    }

    private void RefreshScreenSelector()
    {
        var selectedId = _activeScreen.Id;
        _screenSelector.DataSource = null;
        _screenSelector.DataSource = _document.Screens.ToList();
        _screenSelector.DisplayMember = nameof(UIScreenModel.DisplayName);
        var selected = _document.Screens.FirstOrDefault(s => s.Id == selectedId) ?? _document.Screens.FirstOrDefault();
        if (selected != null) _screenSelector.SelectedItem = selected;
    }

    private void RefreshHotkeyList()
    {
        _hotkeyList.DataSource = null;
        _hotkeyList.DataSource = _document.Hotkeys.ToList();
        _hotkeyList.DisplayMember = nameof(UIHotkeyModel.DisplayName);
    }

    private void SwitchScreen(UIScreenModel screen)
    {
        if (ReferenceEquals(_activeScreen, screen) && _canvas.Controls.Count > 0) return;
        _activeScreen = screen;
        RenderActiveScreen();
        RefreshElementList();
        SelectControl(null);
        MarkStatus($"Screen: {_activeScreen.DisplayName}");
    }

    private void RenderActiveScreen()
    {
        _controls.Clear();
        _canvas.Controls.Clear();
        foreach (var model in _activeScreen.Elements.OrderBy(e => e.ZIndex))
        {
            var control = CreateControl(model);
            control.Visible = model.Visible;
            _canvas.Controls.Add(control);
        }
    }

    private static string ToSnake(string value)
    {
        var chars = new List<char>();
        for (var i = 0; i < value.Length; i++)
        {
            var ch = value[i];
            if (char.IsUpper(ch) && i > 0) chars.Add('_');
            chars.Add(char.ToLowerInvariant(ch));
        }
        return new string(chars.ToArray());
    }
}
