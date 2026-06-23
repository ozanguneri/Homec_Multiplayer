// ═══════════════════════════════════════════════════════════
//  Homec Launcher — Minimal Static File Server
//  Kullanım:  dotnet run --project test_server_app
//  http://localhost:8080 üzerinden test_server/ klasörünü sunar
// ═══════════════════════════════════════════════════════════

var root = Path.GetFullPath(Path.Combine(AppContext.BaseDirectory, "..", "..", "..", "..", "test_server"));
if (!Directory.Exists(root))
{
    root = Path.GetFullPath(Path.Combine(Directory.GetCurrentDirectory(), "..", "test_server"));
}

Console.WriteLine($"Serving from: {root}");

var builder = WebApplication.CreateBuilder(args);
builder.WebHost.UseUrls("http://localhost:8080");
var app = builder.Build();

app.Use(async (HttpContext ctx, RequestDelegate next) =>
{
    var path = ctx.Request.Path.Value?.TrimStart('/') ?? "";
    var file = Path.Combine(root, path.Replace('/', Path.DirectorySeparatorChar));

    if (File.Exists(file))
    {
        var ext = Path.GetExtension(file).ToLower();
        ctx.Response.ContentType = ext switch
        {
            ".json" => "application/json",
            ".exe" => "application/octet-stream",
            ".dat" => "application/octet-stream",
            _ => "application/octet-stream"
        };

        Console.ForegroundColor = ConsoleColor.Green;
        Console.WriteLine($"  200 OK   {ctx.Request.Method} /{path} ({new FileInfo(file).Length} bytes)");
        Console.ResetColor();

        await ctx.Response.SendFileAsync(file);
    }
    else
    {
        ctx.Response.StatusCode = 404;
        Console.ForegroundColor = ConsoleColor.Red;
        Console.WriteLine($"  404 MISS {ctx.Request.Method} /{path}");
        Console.ResetColor();
        await ctx.Response.WriteAsync("Not found");
    }
});

Console.WriteLine();
Console.WriteLine("========================================");
Console.WriteLine("  Homec Launcher Test Sunucusu");
Console.WriteLine("========================================");
Console.WriteLine();
Console.WriteLine("  http://localhost:8080");
Console.WriteLine();
Console.WriteLine("  Endpoints:");
Console.WriteLine("    /patch/manifest.json");
Console.WriteLine("    /patch/files/bin/GameClient.exe");
Console.WriteLine("    /patch/files/data/config.dat");
Console.WriteLine("    /patch/files/data/world.dat");
Console.WriteLine("    /news.json");
Console.WriteLine();
Console.WriteLine("  Ctrl+C ile durdurun");
Console.WriteLine("========================================");
Console.WriteLine();

app.Run();
