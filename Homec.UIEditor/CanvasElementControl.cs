using System.ComponentModel;
using System.Drawing.Drawing2D;

namespace Homec.UIEditor;

internal sealed class CanvasElementControl : Control
{
    public static int CurrentFps { get; set; } = -1;

    [Browsable(false)]
    [DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
    public LayoutElementModel Model { get; }

    [Browsable(false)]
    [DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
    public bool IsSelected { get; set; }

    public CanvasElementControl(LayoutElementModel model)
    {
        Model = model;
        SetStyle(ControlStyles.AllPaintingInWmPaint |
                 ControlStyles.OptimizedDoubleBuffer |
                 ControlStyles.ResizeRedraw |
                 ControlStyles.UserPaint, true);
        Cursor = Cursors.SizeAll;
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        base.OnPaint(e);
        e.Graphics.SmoothingMode = SmoothingMode.AntiAlias;

        var rect = new Rectangle(0, 0, Width - 1, Height - 1);
        var style = StyleCssParser.Resolve(Model);
        using var bg = new SolidBrush(ColorUtil.FromLayoutColor(Model.BackgroundColor, Color.FromArgb(220, 31, 41, 55)));
        using var fg = new SolidBrush(ColorUtil.FromLayoutColor(Model.ForegroundColor, Color.FromArgb(255, 34, 197, 94)));
        using var border = new Pen(ColorUtil.FromLayoutColor(Model.BorderColor, Color.FromArgb(255, 17, 24, 39)), IsSelected ? 3f : 1.5f);
        using var textBrush = new SolidBrush(ColorUtil.FromLayoutColor(Model.TextColor, Color.White));
        var texture = TextureImageCache.Get(Model.Texture);

        switch (Model.Type)
        {
            case "HealthBar":
            case "ManaBar":
            case "ProgressBar":
                DrawBackground(e.Graphics, rect, bg, texture, style);
                FillRounded(e.Graphics, fg, new Rectangle(3, 3, Math.Max(0, Width - 6) * 3 / 4, Math.Max(0, Height - 6)), Math.Max(0, style.BorderRadius - 3));
                DrawBorder(e.Graphics, border, rect, style.BorderRadius);
                DrawCenteredText(e.Graphics, textBrush);
                break;

            case "FpsBar":
                DrawBackground(e.Graphics, rect, bg, texture, style);
                FillRounded(e.Graphics, fg, new Rectangle(3, 3, Math.Max(0, Width - 6) * 2 / 3, Math.Max(0, Height - 6)), Math.Max(0, style.BorderRadius - 3));
                DrawBorder(e.Graphics, border, rect, style.BorderRadius);
                DrawFpsText(e.Graphics, textBrush);
                break;

            case "SkillBar":
                DrawBackground(e.Graphics, rect, bg, texture, style);
                DrawSkillSlots(e.Graphics, border);
                break;

            case "SkillButton":
            case "Button":
                DrawBackground(e.Graphics, rect, bg, texture, style);
                DrawBorder(e.Graphics, border, rect, style.BorderRadius);
                DrawCenteredText(e.Graphics, textBrush);
                break;

            case "Label":
                if (texture != null) DrawBackground(e.Graphics, rect, bg, texture, style);
                DrawCenteredText(e.Graphics, textBrush);
                if (IsSelected) DrawBorder(e.Graphics, border, rect, style.BorderRadius);
                break;

            case "OptionsPanel":
            case "Panel":
            default:
                DrawBackground(e.Graphics, rect, bg, texture, style);
                DrawBorder(e.Graphics, border, rect, style.BorderRadius);
                DrawCenteredText(e.Graphics, textBrush);
                break;
        }

        if (IsSelected)
        {
            using var handle = new SolidBrush(Color.FromArgb(255, 37, 99, 235));
            e.Graphics.FillRectangle(handle, Width - 9, Height - 9, 8, 8);
        }
    }

    private static void DrawBackground(Graphics g, Rectangle rect, Brush fallback, Image? texture, ElementStyle style)
    {
        var radius = style.BorderRadius;
        if (texture == null)
        {
            FillRounded(g, fallback, rect, radius);
            return;
        }

        using var path = CreateRoundedRect(rect, radius);
        var oldClip = g.Clip;
        g.SetClip(path);
        var imageRect = GetImageRect(texture, rect, style.ImageMode, style.Padding);
        using var attributes = new System.Drawing.Imaging.ImageAttributes();
        var matrix = new System.Drawing.Imaging.ColorMatrix { Matrix33 = style.ImageOpacity * style.Opacity };
        attributes.SetColorMatrix(matrix, System.Drawing.Imaging.ColorMatrixFlag.Default, System.Drawing.Imaging.ColorAdjustType.Bitmap);
        g.DrawImage(texture, imageRect, 0, 0, texture.Width, texture.Height, GraphicsUnit.Pixel, attributes);
        g.Clip = oldClip;
        oldClip.Dispose();
    }

    private static Rectangle GetImageRect(Image image, Rectangle bounds, string mode, float padding)
    {
        var pad = Math.Max(0, (int)Math.Round(padding));
        var target = Rectangle.Inflate(bounds, -pad, -pad);
        if (target.Width <= 0 || target.Height <= 0) return bounds;

        if (mode.Equals("contain", StringComparison.OrdinalIgnoreCase))
        {
            var scale = Math.Min(target.Width / (float)image.Width, target.Height / (float)image.Height);
            var w = (int)Math.Round(image.Width * scale);
            var h = (int)Math.Round(image.Height * scale);
            return new Rectangle(target.X + (target.Width - w) / 2, target.Y + (target.Height - h) / 2, w, h);
        }

        if (mode.Equals("cover", StringComparison.OrdinalIgnoreCase))
        {
            var scale = Math.Max(target.Width / (float)image.Width, target.Height / (float)image.Height);
            var w = (int)Math.Round(image.Width * scale);
            var h = (int)Math.Round(image.Height * scale);
            return new Rectangle(target.X + (target.Width - w) / 2, target.Y + (target.Height - h) / 2, w, h);
        }

        return target;
    }

    private static void FillRounded(Graphics g, Brush brush, Rectangle rect, float radius)
    {
        if (radius <= 0.0f)
        {
            g.FillRectangle(brush, rect);
            return;
        }

        using var path = CreateRoundedRect(rect, radius);
        g.FillPath(brush, path);
    }

    private static void DrawBorder(Graphics g, Pen pen, Rectangle rect, float radius)
    {
        if (radius <= 0.0f)
        {
            g.DrawRectangle(pen, rect);
            return;
        }

        using var path = CreateRoundedRect(rect, radius);
        g.DrawPath(pen, path);
    }

    private static GraphicsPath CreateRoundedRect(Rectangle rect, float radius)
    {
        var path = new GraphicsPath();
        var diameter = Math.Min(Math.Min(rect.Width, rect.Height), radius * 2.0f);
        if (diameter <= 0.0f)
        {
            path.AddRectangle(rect);
            return path;
        }

        var arc = new RectangleF(rect.X, rect.Y, diameter, diameter);
        path.AddArc(arc, 180, 90);
        arc.X = rect.Right - diameter;
        path.AddArc(arc, 270, 90);
        arc.Y = rect.Bottom - diameter;
        path.AddArc(arc, 0, 90);
        arc.X = rect.Left;
        path.AddArc(arc, 90, 90);
        path.CloseFigure();
        return path;
    }

    private void DrawFpsText(Graphics g, Brush brush)
    {
        var prefix = string.IsNullOrWhiteSpace(Model.Text) ? "oyundaki fps: " : Model.Text;
        var fpsStr = CurrentFps < 0 ? "--" : CurrentFps.ToString();
        var text = $"{prefix}{fpsStr}";
        using var font = new Font("Segoe UI", Math.Max(8f, Model.FontSize), FontStyle.Bold, GraphicsUnit.Pixel);
        using var format = new StringFormat
        {
            Alignment = StringAlignment.Near,
            LineAlignment = StringAlignment.Center,
            Trimming = StringTrimming.EllipsisCharacter
        };
        var textRect = new Rectangle(6, 0, Width - 10, Height);
        g.DrawString(text, font, brush, textRect, format);
    }

    private void DrawCenteredText(Graphics g, Brush brush)
    {
        var text = string.IsNullOrWhiteSpace(Model.Text) ? Model.Name : Model.Text;
        if (string.IsNullOrWhiteSpace(text)) text = Model.Type;

        using var font = new Font("Segoe UI", Math.Max(8f, Model.FontSize), FontStyle.Regular, GraphicsUnit.Pixel);
        using var format = new StringFormat
        {
            Alignment = StringAlignment.Center,
            LineAlignment = StringAlignment.Center,
            Trimming = StringTrimming.EllipsisCharacter
        };
        g.DrawString(text, font, brush, ClientRectangle, format);
    }

    private void DrawSkillSlots(Graphics g, Pen border)
    {
        var slot = Math.Max(24, Height - 8);
        var count = Math.Max(1, Width / Math.Max(1, slot + 6));
        for (var i = 0; i < count; i++)
        {
            var x = 4 + i * (slot + 6);
            if (x + slot > Width - 4) break;
            g.DrawRectangle(border, x, 4, slot, slot);
        }
    }
}
