using System.Text.Json;

static int Fail(string message)
{
    Console.Error.WriteLine(message);
    return 1;
}

if (args.Length == 0)
{
    Console.WriteLine("Usage:");
    Console.WriteLine("  dotnet run --project tools/DecalSplatTool -- --file <decals_splat.bin> --layers 6,7 --radius 2 [--backup]");
    return 0;
}

string? filePath = null;
string? layersPath = null;
string? outputPath = null;
string? layerSpec = null;
int radius = 1;
bool backup = false;

for (int i = 0; i < args.Length; i++)
{
    switch (args[i])
    {
        case "--file":
            if (++i >= args.Length) return Fail("--file requires a path.");
            filePath = args[i];
            break;
        case "--layers-json":
            if (++i >= args.Length) return Fail("--layers-json requires a path.");
            layersPath = args[i];
            break;
        case "--output":
            if (++i >= args.Length) return Fail("--output requires a path.");
            outputPath = args[i];
            break;
        case "--layers":
            if (++i >= args.Length) return Fail("--layers requires a comma-separated list.");
            layerSpec = args[i];
            break;
        case "--radius":
            if (++i >= args.Length || !int.TryParse(args[i], out radius) || radius < 1)
                return Fail("--radius must be a positive integer.");
            break;
        case "--backup":
            backup = true;
            break;
        default:
            return Fail($"Unknown argument: {args[i]}");
    }
}

if (string.IsNullOrWhiteSpace(filePath))
    return Fail("--file is required.");
if (!File.Exists(filePath))
    return Fail($"Splat file not found: {filePath}");

outputPath ??= filePath;
layersPath ??= Path.Combine(Path.GetDirectoryName(Path.GetFullPath(filePath)) ?? ".", "decals_layers.json");

int width;
int height;
byte[] payload;
long pixelCount;

using (var fs = File.OpenRead(filePath))
using (var br = new BinaryReader(fs))
{
    width = br.ReadInt32();
    height = br.ReadInt32();
    if (width <= 0 || height <= 0)
        return Fail($"Invalid splat header: {width}x{height}");

    payload = br.ReadBytes((int)(fs.Length - fs.Position));
    pixelCount = (long)width * height;
    if (pixelCount <= 0)
        return Fail("Invalid pixel count.");
    if (payload.Length % pixelCount != 0)
        return Fail("Payload size is not divisible by pixel count.");
}

int channels = (int)(payload.Length / pixelCount);
if (channels <= 0)
    return Fail("Could not infer channel count.");

var layerNames = LoadLayerNames(layersPath, channels);
var targetLayers = ResolveTargetLayers(layerSpec, layerNames, channels);
if (targetLayers.Count == 0)
    return Fail("No target layers resolved. Pass --layers, e.g. --layers 6,7");

Console.WriteLine($"file={filePath}");
Console.WriteLine($"size={width}x{height}");
Console.WriteLine($"channels={channels}");
Console.WriteLine($"radius={radius}");
Console.WriteLine("targets=" + string.Join(", ", targetLayers.Select(idx => $"{idx}:{layerNames[idx]}")));

var original = payload;
var result = new byte[original.Length];
Buffer.BlockCopy(original, 0, result, 0, original.Length);

foreach (int layerIndex in targetLayers)
{
    ErodeLayer(original, result, width, height, channels, layerIndex, radius);
}

if (backup && string.Equals(Path.GetFullPath(outputPath), Path.GetFullPath(filePath), StringComparison.OrdinalIgnoreCase))
{
    var backupPath = filePath + ".bak";
    File.Copy(filePath, backupPath, overwrite: true);
    Console.WriteLine($"backup={backupPath}");
}

using var outFs = File.Create(outputPath);
using var bw = new BinaryWriter(outFs);
bw.Write(width);
bw.Write(height);
bw.Write(result);

Console.WriteLine($"written={outputPath}");
return 0;

static string[] LoadLayerNames(string layersPath, int channels)
{
    var names = Enumerable.Repeat(string.Empty, channels).ToArray();
    if (!File.Exists(layersPath))
        return names;

    using var doc = JsonDocument.Parse(File.ReadAllText(layersPath));
    if (!doc.RootElement.TryGetProperty("layers", out var layers) || layers.ValueKind != JsonValueKind.Array)
        return names;

    int n = Math.Min(channels, layers.GetArrayLength());
    for (int i = 0; i < n; i++)
        names[i] = layers[i].GetString() ?? string.Empty;

    return names;
}

static List<int> ResolveTargetLayers(string? spec, string[] layerNames, int channels)
{
    var result = new List<int>();
    if (string.IsNullOrWhiteSpace(spec))
        return result;

    foreach (var rawToken in spec.Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries))
    {
        if (int.TryParse(rawToken, out int layerIndex))
        {
            if (layerIndex >= 0 && layerIndex < channels && !result.Contains(layerIndex))
                result.Add(layerIndex);
            continue;
        }

        for (int i = 0; i < layerNames.Length; i++)
        {
            if (string.Equals(layerNames[i], rawToken, StringComparison.OrdinalIgnoreCase) && !result.Contains(i))
                result.Add(i);
        }
    }

    return result;
}

static void ErodeLayer(byte[] original, byte[] result, int width, int height, int channels, int layerIndex, int radius)
{
    int stride = channels;
    for (int y = 0; y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            byte minValue = byte.MaxValue;
            int x0 = Math.Max(0, x - radius);
            int x1 = Math.Min(width - 1, x + radius);
            int y0 = Math.Max(0, y - radius);
            int y1 = Math.Min(height - 1, y + radius);

            for (int ny = y0; ny <= y1; ny++)
            {
                int rowBase = (ny * width) * stride;
                for (int nx = x0; nx <= x1; nx++)
                {
                    byte v = original[rowBase + nx * stride + layerIndex];
                    if (v < minValue)
                        minValue = v;
                }
            }

            result[(y * width + x) * stride + layerIndex] = minValue;
        }
    }
}
