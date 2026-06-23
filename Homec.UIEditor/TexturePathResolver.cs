namespace Homec.UIEditor;

internal static class TexturePathResolver
{
    private static string? _assetRoot;

    public static string GetDefaultTextureDirectory()
    {
        var uiDir = Path.Combine(GetAssetRoot(), "UI");
        return Directory.Exists(uiDir) ? uiDir : GetAssetRoot();
    }

    public static string? Resolve(string? texture)
    {
        if (string.IsNullOrWhiteSpace(texture)) return null;

        var value = texture.Trim().Trim('"');
        if (Path.IsPathRooted(value))
            return File.Exists(value) ? value : null;

        var assetRoot = GetAssetRoot();
        var direct = Path.Combine(assetRoot, NormalizeSeparators(value));
        if (File.Exists(direct)) return direct;

        var uiRelative = Path.Combine(assetRoot, "UI", NormalizeSeparators(value));
        if (File.Exists(uiRelative)) return uiRelative;

        return null;
    }

    public static string ToAssetRelativePath(string absolutePath)
    {
        var assetRoot = Path.GetFullPath(GetAssetRoot()).TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar);
        var fullPath = Path.GetFullPath(absolutePath);

        if (fullPath.StartsWith(assetRoot, StringComparison.OrdinalIgnoreCase))
        {
            var relative = fullPath[(assetRoot.Length + 1)..];
            return relative.Replace('\\', '/');
        }

        return absolutePath;
    }

    private static string GetAssetRoot()
    {
        if (!string.IsNullOrWhiteSpace(_assetRoot)) return _assetRoot;

        var dir = new DirectoryInfo(AppContext.BaseDirectory);
        while (dir != null)
        {
            var candidate = Path.Combine(dir.FullName, "Homec.Renderer", "assets");
            if (Directory.Exists(candidate))
            {
                _assetRoot = candidate;
                return _assetRoot;
            }
            dir = dir.Parent;
        }

        var cwdCandidate = Path.Combine(Environment.CurrentDirectory, "Homec.Renderer", "assets");
        _assetRoot = Directory.Exists(cwdCandidate)
            ? cwdCandidate
            : Environment.CurrentDirectory;
        return _assetRoot;
    }

    private static string NormalizeSeparators(string value)
    {
        return value.Replace('/', Path.DirectorySeparatorChar).Replace('\\', Path.DirectorySeparatorChar);
    }
}
