using Dapper;
using Homec.ApiServer.Models;
using Homec.ApiServer.Services;

namespace Homec.ApiServer.Repositories;

public class CombatCacheRepository
{
    private readonly DatabaseService _db;

    public CombatCacheRepository(DatabaseService db)
    {
        _db = db;
    }

    public async Task<CombatCacheEntity?> GetCombatCacheAsync(long characterId)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        return await conn.QueryFirstOrDefaultAsync<CombatCacheEntity>(
            """
            SELECT character_id, total_hp, total_mp, total_attack, total_defense, updated_at
            FROM char_combat_cache WHERE character_id = @Id
            """, new { Id = characterId });
    }

    public async Task UpsertCombatCacheAsync(long characterId, int totalHp, int totalMp, int totalAttack, int totalDefense)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        await conn.ExecuteAsync(
            """
            INSERT INTO char_combat_cache (character_id, total_hp, total_mp, total_attack, total_defense, updated_at)
            VALUES (@Id, @Hp, @Mp, @Atk, @Def, NOW())
            ON CONFLICT (character_id) DO UPDATE SET
                total_hp      = EXCLUDED.total_hp,
                total_mp      = EXCLUDED.total_mp,
                total_attack  = EXCLUDED.total_attack,
                total_defense = EXCLUDED.total_defense,
                updated_at    = NOW()
            """,
            new { Id = characterId, Hp = totalHp, Mp = totalMp, Atk = totalAttack, Def = totalDefense });
    }
}
