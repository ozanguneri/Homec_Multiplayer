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
            SELECT ci.id AS Id, ci.character_id AS CharacterId, ci.item_id AS ItemId,
                   ci.is_equipped AS IsEquipped, ci.slot_type AS SlotType,
                   i.name AS ItemName, i.item_type AS ItemType,
                   COALESCE(i.equip_slot, ci.slot_type) AS EquipSlot,
                   i.weapon_damage AS WeaponDamage, i.defense AS ItemDefense,
                   COALESCE(i.visual_model_path, '') AS VisualModelPath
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
            SELECT ci.id AS Id, ci.character_id AS CharacterId, ci.item_id AS ItemId,
                   ci.is_equipped AS IsEquipped, ci.slot_type AS SlotType,
                   i.name AS ItemName, i.item_type AS ItemType,
                   COALESCE(i.equip_slot, ci.slot_type) AS EquipSlot,
                   i.weapon_damage AS WeaponDamage, i.defense AS ItemDefense,
                   COALESCE(i.visual_model_path, '') AS VisualModelPath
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
            var resolvedSlot = await conn.ExecuteScalarAsync<short?>(
                """
                SELECT COALESCE(i.equip_slot, @RequestedSlot)
                FROM character_items ci
                JOIN items i ON i.id = ci.item_id
                WHERE ci.id = @ItemId AND ci.character_id = @CharId
                """, new { ItemId = characterItemId, CharId = characterId, RequestedSlot = slotType }, tx);

            if (resolvedSlot is null)
            {
                await tx.RollbackAsync();
                return false;
            }

            slotType = resolvedSlot.Value;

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
            """
            SELECT id, name, item_type AS ItemType, equip_slot AS EquipSlot,
                   weapon_damage AS WeaponDamage, defense, required_level AS RequiredLevel,
                   COALESCE(visual_model_path, '') AS VisualModelPath
            FROM items ORDER BY id
            """
        )).AsList();
    }

    public async Task<bool> GiveItemToCharacterAsync(long characterId, long itemId)
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        var affected = await conn.ExecuteAsync(
            """
            INSERT INTO character_items (character_id, item_id, is_equipped, slot_type)
            SELECT @CharId, id, FALSE, COALESCE(equip_slot, 0)
            FROM items
            WHERE id = @ItemId
            """, new { CharId = characterId, ItemId = itemId });

        return affected > 0;
    }
}
