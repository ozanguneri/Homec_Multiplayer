namespace Homec.UIEditor;

internal static class TextureImageCache
{
    private static readonly Dictionary<string, Image?> Cache = new(StringComparer.OrdinalIgnoreCase);

    public static Image? Get(string? texture)
    {
        var path = TexturePathResolver.Resolve(texture);
        if (string.IsNullOrWhiteSpace(path)) return null;

        if (Cache.TryGetValue(path, out var cached))
            return cached;

        try
        {
            using var stream = File.OpenRead(path);
            using var source = Image.FromStream(stream);
            cached = new Bitmap(source);
            Cache[path] = cached;
            return cached;
        }
        catch
        {
            Cache[path] = null;
            return null;
        }
    }
}
