using System.Globalization;
using System.Text.RegularExpressions;

namespace Homec.UIEditor;

internal static class StyleCssParser
{
    public static ElementStyle Resolve(LayoutElementModel model)
    {
        var style = new ElementStyle
        {
            BorderRadius = Math.Max(0, model.BorderRadius),
            Opacity = Clamp01(model.Opacity),
            ImageOpacity = Clamp01(model.ImageOpacity),
            ImageMode = string.IsNullOrWhiteSpace(model.ImageMode) ? "Stretch" : model.ImageMode,
            Padding = Math.Max(0, model.Padding)
        };

        foreach (var declaration in model.StyleCss.Split(';', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries))
        {
            var parts = declaration.Split(':', 2, StringSplitOptions.TrimEntries);
            if (parts.Length != 2) continue;

            var key = parts[0].Trim().ToLowerInvariant();
            var value = parts[1].Trim();

            switch (key)
            {
                case "border-radius":
                    style.BorderRadius = Math.Max(0, ReadPixels(value, style.BorderRadius));
                    break;
                case "opacity":
                    style.Opacity = Clamp01(ReadFloat(value, style.Opacity));
                    break;
                case "image-opacity":
                    style.ImageOpacity = Clamp01(ReadFloat(value, style.ImageOpacity));
                    break;
                case "image-mode":
                case "object-fit":
                    style.ImageMode = value;
                    break;
                case "padding":
                    style.Padding = Math.Max(0, ReadPixels(value, style.Padding));
                    break;
            }
        }

        return style;
    }

    private static float ReadPixels(string value, float fallback)
    {
        var match = Regex.Match(value, @"-?\d+(\.\d+)?");
        return match.Success && float.TryParse(match.Value, NumberStyles.Float, CultureInfo.InvariantCulture, out var result)
            ? result
            : fallback;
    }

    private static float ReadFloat(string value, float fallback)
    {
        var normalized = value.Trim().TrimEnd('%');
        if (!float.TryParse(normalized, NumberStyles.Float, CultureInfo.InvariantCulture, out var result))
            return fallback;

        return value.Trim().EndsWith("%", StringComparison.Ordinal) ? result / 100.0f : result;
    }

    private static float Clamp01(float value)
    {
        if (value < 0.0f) return 0.0f;
        if (value > 1.0f) return 1.0f;
        return value;
    }
}

internal sealed class ElementStyle
{
    public float BorderRadius { get; set; }
    public float Opacity { get; set; } = 1.0f;
    public float ImageOpacity { get; set; } = 1.0f;
    public string ImageMode { get; set; } = "Stretch";
    public float Padding { get; set; }
}
