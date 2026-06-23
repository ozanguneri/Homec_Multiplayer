# Homec Online - Seed SQL Üretici
# Kullaným: dotnet script ya da LINQPad ile çalýþtýr
# Veya: cd Homec.ApiServer; dotnet run --project . -- --seed

using BCrypt.Net;

var accounts = new[]
{
    (Username: "admin",      Email: "admin@homec.local",  Password: "admin123"),
    (Username: "testplayer", Email: "test@homec.local",   Password: "test123"),
};

Console.WriteLine("-- Otomatik üretilmiþ hash'ler:");
Console.WriteLine("-- Çalýþtýr: psql -U homec -d homec_game -f seed_generated.sql");
Console.WriteLine();

foreach (var (username, email, password) in accounts)
{
    var hash = BCrypt.HashPassword(password, workFactor: 11);
    Console.WriteLine($"-- {username} / {password}");
    Console.WriteLine($"INSERT INTO accounts (username, email, password_hash, is_banned, created_at)");
    Console.WriteLine($"VALUES ('{username}', '{email}', '{hash}', FALSE, NOW())");
    Console.WriteLine($"ON CONFLICT (username) DO NOTHING;");
    Console.WriteLine();
}
