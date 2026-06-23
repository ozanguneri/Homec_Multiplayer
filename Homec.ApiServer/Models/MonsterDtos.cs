namespace Homec.ApiServer.Models;

public sealed record MonsterTypeDto(
    long Id,
    string Code,
    string DisplayName,
    string ModelDir,
    string ModelFile,
    string TexturePath,
    float ModelRotationX,
    float ModelRotationY,
    float ModelRotationZ,
    string IdleAnim,
    string RunAnim,
    string Attack1Anim,
    string Attack2Anim,
    string DeathAnim,
    float Scale,
    int MaxHp,
    int AttackDamage,
    int Defense,
    int ExpReward,
    float RespawnSeconds,
    bool Enabled);

public sealed record MonsterTypeUpsertRequest(
    long Id,
    string Code,
    string DisplayName,
    string ModelDir,
    string ModelFile,
    string? TexturePath,
    float ModelRotationX,
    float ModelRotationY,
    float ModelRotationZ,
    string? IdleAnim,
    string? RunAnim,
    string? Attack1Anim,
    string? Attack2Anim,
    string? DeathAnim,
    float Scale,
    int MaxHp,
    int AttackDamage,
    int Defense,
    int ExpReward,
    float RespawnSeconds,
    bool Enabled);

public sealed record MonsterSpawnDto(
    long Id,
    long MonsterTypeId,
    string MonsterCode,
    string MonsterName,
    string MapName,
    string? SpawnKey,
    string? SpawnGroup,
    double PosX,
    double PosY,
    double PosZ,
    float RotationY,
    float? ScaleOverride,
    int? MaxHpOverride,
    int? AttackDamageOverride,
    int? DefenseOverride,
    int? ExpRewardOverride,
    float? RespawnSecondsOverride,
    bool Enabled);

public sealed record MonsterSpawnUpsertRequest(
    long Id,
    long MonsterTypeId,
    string MapName,
    string? SpawnKey,
    string? SpawnGroup,
    double PosX,
    double PosY,
    double PosZ,
    float RotationY,
    float? ScaleOverride,
    int? MaxHpOverride,
    int? AttackDamageOverride,
    int? DefenseOverride,
    int? ExpRewardOverride,
    float? RespawnSecondsOverride,
    bool Enabled);

public sealed record LootTableDto(
    long Id,
    string Name,
    string? Description,
    int MaxSlots,
    bool Enabled);

public sealed record LootTableUpsertRequest(
    long Id,
    string Name,
    string? Description,
    int MaxSlots,
    bool Enabled);

public sealed record MonsterLootLinkRequest(
    long MonsterTypeId,
    long LootTableId,
    bool Enabled);

public sealed record LootEntryDto(
    long Id,
    long LootTableId,
    long ItemTemplateId,
    string ItemName,
    int MinQuantity,
    int MaxQuantity,
    int DropChanceBps,
    string? Rarity,
    int Priority,
    bool Enabled);

public sealed record LootEntryUpsertRequest(
    long Id,
    long LootTableId,
    long ItemTemplateId,
    int MinQuantity,
    int MaxQuantity,
    int DropChanceBps,
    string? Rarity,
    int Priority,
    bool Enabled);

public sealed record MonsterAdminItemDto(
    long Id,
    string Name,
    int ItemType,
    int EquipSlot,
    int WeaponDamage,
    int Defense,
    int RequiredLevel);
