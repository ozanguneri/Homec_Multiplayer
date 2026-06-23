using Dapper;
using Homec.ApiServer.Models;
using Homec.ApiServer.Services;

namespace Homec.ApiServer.Repositories;

public class ItemRepository
{
    private readonly DatabaseService _db;

    public ItemRepository(DatabaseService db)
    {
        _db = db;
    }

    public async Task<List<CharacterItemEntity>> GetEquippedItemsAsync(long characterId)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        return (await conn.QueryAsync<CharacterItemEntity>(
            """
            SELECT ci.id, ci.character_id, ci.item_id, ci.is_equipped, ci.slot_type,
                   i.name AS item_name, i.item_type, i.weapon_damage, i.defense AS item_defense
            FROM character_items ci
            JOIN items i ON i.id = ci.item_id
            WHERE ci.character_id = @Id AND ci.is_equipped = TRUE
            """, new { Id = characterId })).AsList();
    }

    public async Task<List<CharacterItemEntity>> GetInventoryAsync(long characterId)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        return (await conn.QueryAsync<CharacterItemEntity>(
            """
            SELECT ci.id, ci.character_id, ci.item_id, ci.is_equipped, ci.slot_type,
                   i.name AS item_name, i.item_type, i.weapon_damage, i.defense AS item_defense
            FROM character_items ci
            JOIN items i ON i.id = ci.item_id
            WHERE ci.character_id = @Id
            ORDER BY ci.is_equipped DESC, ci.slot_type
            """, new { Id = characterId })).AsList();
    }

    public async Task<bool> EquipItemAsync(long characterId, long characterItemId, short slotType)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();
        await using var tx = await conn.BeginTransactionAsync();

        try
        {
            // Unequip current item in this slot
            await conn.ExecuteAsync(
                """
                UPDATE character_items SET is_equipped = FALSE
                WHERE character_id = @CharId AND slot_type = @Slot AND is_equipped = TRUE
                """, new { CharId = characterId, Slot = slotType }, tx);

            // Equip the new item
            var affected = await conn.ExecuteAsync(
                """
                UPDATE character_items SET is_equipped = TRUE, slot_type = @Slot
                WHERE id = @ItemId AND character_id = @CharId
                """, new { ItemId = characterItemId, CharId = characterId, Slot = slotType }, tx);

            await tx.CommitAsync();
            return affected > 0;
        }
        catch
        {
            await tx.RollbackAsync();
            return false;
        }
    }

    public async Task<bool> UnequipItemAsync(long characterId, long characterItemId)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        var affected = await conn.ExecuteAsync(
            """
            UPDATE character_items SET is_equipped = FALSE
            WHERE id = @ItemId AND character_id = @CharId
            """, new { ItemId = characterItemId, CharId = characterId });

        return affected > 0;
    }

    public async Task<List<ItemEntity>> GetAllItemsAsync()
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        return (await conn.QueryAsync<ItemEntity>(
            "SELECT id, name, item_type, weapon_damage, defense, required_level FROM items ORDER BY id"
        )).AsList();
    }

    public async Task<bool> GiveItemToCharacterAsync(long characterId, long itemId)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        var affected = await conn.ExecuteAsync(
            """
            INSERT INTO character_items (character_id, item_id, is_equipped, slot_type)
            VALUES (@CharId, @ItemId, FALSE, 0)
            """, new { CharId = characterId, ItemId = itemId });

        return affected > 0;
    }
}
