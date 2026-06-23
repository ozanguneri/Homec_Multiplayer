using System.Text;
using Microsoft.AspNetCore.Authentication.JwtBearer;
using Microsoft.IdentityModel.Tokens;
using Homec.ApiServer.Services;
using Homec.ApiServer.Repositories;

var builder = WebApplication.CreateBuilder(args);

bool isInDocker = Environment.GetEnvironmentVariable("DOTNET_RUNNING_IN_CONTAINER") == "true";

builder.Configuration
    .AddJsonFile("appsettings.json", optional: false, reloadOnChange: true)
    .AddJsonFile($"appsettings.{builder.Environment.EnvironmentName}.json", optional: true);

if (isInDocker)
{
    builder.Configuration.AddJsonFile("appsettings.Docker.json", optional: true);
}

builder.Configuration.AddEnvironmentVariables();               // env vars ALWAYS win (highest priority)

builder.Services.AddControllers();
builder.Services.AddOpenApi();

var connString = builder.Configuration.GetConnectionString("GameDB")!;
var dbService  = new DatabaseService(connString);
builder.Services.AddSingleton(dbService);

var levelService = new LevelProgressionService(dbService);
builder.Services.AddSingleton(levelService);

var jwtSection = builder.Configuration.GetSection("Jwt");
var secretKey  = jwtSection["SecretKey"]!;
var issuer     = jwtSection["Issuer"]!;
var audience   = jwtSection["Audience"]!;

builder.Services.AddSingleton(new JwtService(secretKey, issuer, audience,
    int.Parse(jwtSection["ExpirationMinutes"] ?? "60")));

builder.Services.AddHostedService<ServerStatusService>();

builder.Services.AddScoped<CharacterRepository>();
builder.Services.AddScoped<ItemRepository>();
builder.Services.AddScoped<SkillRepository>();
builder.Services.AddScoped<CombatCacheRepository>();

builder.Services.AddAuthentication(JwtBearerDefaults.AuthenticationScheme)
    .AddJwtBearer(options =>
    {
        options.TokenValidationParameters = new TokenValidationParameters
        {
            ValidateIssuer           = true,
            ValidateAudience         = true,
            ValidateLifetime         = true,
            ValidateIssuerSigningKey = true,
            ValidIssuer              = issuer,
            ValidAudience            = audience,
            IssuerSigningKey = new SymmetricSecurityKey(Encoding.UTF8.GetBytes(secretKey))
        };
    });

builder.Services.AddAuthorization();

var app = builder.Build();

if (app.Environment.IsDevelopment())
    app.MapOpenApi();

app.UseAuthentication();
app.UseAuthorization();
app.MapControllers();
app.MapGet("/health", () => Results.Ok(new { status = "ok" })).AllowAnonymous();

var startupLogger = app.Services.GetRequiredService<ILogger<DatabaseService>>();

if (!isInDocker)
{
    try
    {
        var composeDir = DockerStartupService.FindComposeDir(app.Environment.ContentRootPath);
        startupLogger.LogInformation("[Startup] docker-compose dizini: {Dir}", composeDir);
        await DockerStartupService.EnsurePostgresRunningAsync(connString, composeDir, startupLogger);
    }
    catch (Exception ex)
    {
        startupLogger.LogError(ex, "[Startup] Docker/PostgreSQL baslatýlamadý!");
    }
}
else
{
    startupLogger.LogInformation("[Startup] Docker container modunda.");
}

Console.WriteLine("=== Homec API Server Hazir ===");
Console.WriteLine($"  URL    : http://localhost:5000");
Console.WriteLine($"  Docker : {isInDocker}");
Console.WriteLine($"  Issuer : {issuer}");

// Initialize DB tables & migrations first, then seed
try
{
    await dbService.InitializeAsync();
    await dbService.SeedLevelExpAsync(startupLogger);
    await dbService.SeedInitialDataAsync(startupLogger);
    await levelService.LoadAsync();
    startupLogger.LogInformation("[Startup] Level progression loaded: {MaxLevel} levels.", levelService.MaxLevel);
}
catch (Exception ex)
{
    startupLogger.LogError(ex, "[Startup] Failed to initialize level progression.");
}

if (app.Environment.IsDevelopment())
{
    try
    {
        await dbService.SeedDevAccountsAsync(startupLogger);
    }
    catch (Exception ex)
    {
        startupLogger.LogWarning(ex, "[Seed] Test hesaplari olusturulamadi.");
    }
}

app.Run();
