namespace Homec.UIEditor;

internal static class ColorUtil
{
    public static Color FromLayoutColor(string? value, Color fallback)
    {
        if (string.IsNullOrWhiteSpace(value)) return fallback;

        var text = value.Trim();
        if (text.StartsWith("#", StringComparison.Ordinal)) text = text[1..];

        try
        {
            if (text.Length == 8)
            {
                var a = Convert.ToInt32(text[..2], 16);
                var r = Convert.ToInt32(text.Substring(2, 2), 16);
                var g = Convert.ToInt32(text.Substring(4, 2), 16);
                var b = Convert.ToInt32(text.Substring(6, 2), 16);
                return Color.FromArgb(a, r, g, b);
            }

            if (text.Length == 6)
            {
                var r = Convert.ToInt32(text[..2], 16);
                var g = Convert.ToInt32(text.Substring(2, 2), 16);
                var b = Convert.ToInt32(text.Substring(4, 2), 16);
                return Color.FromArgb(255, r, g, b);
            }
        }
        catch
        {
            return fallback;
        }

        return fallback;
    }

    public static string ToLayoutColor(Color color)
    {
        return $"#{color.A:X2}{color.R:X2}{color.G:X2}{color.B:X2}";
    }
}
