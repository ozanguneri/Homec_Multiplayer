namespace Homec.ApiServer.Models;

// ── Class Types (mirrors C++ ClassType enum) ──
public enum ClassType : short
{
    Warrior = 0,
    Hunter  = 1,
    Priest  = 2,
    Mage    = 3
}

// ── Database Entities ──

public class LevelExpEntity
{
    public int  Level       { get; set; }
    public long RequiredExp { get; set; }
}

public class CharacterEntity
{
    public long   Id         { get; set; }
    public long   AccountId  { get; set; }
    public long   ServerId   { get; set; }
    public string Name       { get; set; } = "";
    public short  Level      { get; set; }
    public long   Experience { get; set; }
    public int    Hp         { get; set; }
    public int    MaxHp      { get; set; }
    public int    Mp         { get; set; }
    public int    MaxMp      { get; set; }
    public int    Attack     { get; set; }
    public int    Defense    { get; set; }
    public float  MoveSpeed  { get; set; }
    public float  PosX       { get; set; }
    public float  PosY       { get; set; }
    public float  PosZ       { get; set; }
    public string MapId      { get; set; } = "OakHollow";
    public short  ClassType  { get; set; }
}

public class CharStatEntity
{
    public long CharacterId { get; set; }
    public int StatPoints  { get; set; }
    public int SkillPoints { get; set; }
    public int HpPoints    { get; set; }
    public int MpPoints    { get; set; }
    public int Str         { get; set; }
    public int Dex         { get; set; }
    public int IntStat     { get; set; }
    public int BaseHp      { get; set; }
    public int BaseMp      { get; set; }
}

public class CombatCacheEntity
{
    public long     CharacterId  { get; set; }
    public int      TotalHp      { get; set; }
    public int      TotalMp      { get; set; }
    public int      TotalAttack  { get; set; }
    public int      TotalDefense { get; set; }
    public DateTime UpdatedAt    { get; set; }
}

public class ItemEntity
{
    public long   Id            { get; set; }
    public string Name          { get; set; } = "";
    public short  ItemType      { get; set; }
    public short  EquipSlot     { get; set; }
    public int    WeaponDamage  { get; set; }
    public int    Defense       { get; set; }
    public int    RequiredLevel { get; set; }
    public string VisualModelPath { get; set; } = "";
}

public class CharacterItemEntity
{
    public long Id          { get; set; }
    public long CharacterId { get; set; }
    public long ItemId      { get; set; }
    public bool IsEquipped  { get; set; }
    public short SlotType   { get; set; }

    // Joined from items table
    public string ItemName     { get; set; } = "";
    public short  ItemType     { get; set; }
    public short  EquipSlot    { get; set; }
    public int    WeaponDamage { get; set; }
    public int    ItemDefense  { get; set; }
    public string VisualModelPath { get; set; } = "";
}

public class PassiveSkillEntity
{
    public long   Id             { get; set; }
    public string Name           { get; set; } = "";
    public float  AttackPercent  { get; set; }
    public float  DefensePercent { get; set; }
    public float  EvasionPercent { get; set; }
}

public class CharacterPassiveEntity
{
    public long Id             { get; set; }
    public long CharacterId    { get; set; }
    public long PassiveSkillId { get; set; }

    // Joined fields
    public string SkillName      { get; set; } = "";
    public float  AttackPercent  { get; set; }
    public float  DefensePercent { get; set; }
    public float  EvasionPercent { get; set; }
}

public class SkillEntity
{
    public long   Id            { get; set; }
    public string Code          { get; set; } = "";
    public string Name          { get; set; } = "";
    public short  ClassType     { get; set; }
    public short  SkillTreeType { get; set; }
    public int    BaseDamage    { get; set; }
    public float  DamagePercent { get; set; }
    public float  Cooldown      { get; set; }
    public float  CastRange     { get; set; } = 1.5f;
    public int    RequiredLevel { get; set; }
    public int    SkillPointsRequired { get; set; }
    public string AnimationPath { get; set; } = "";
    public string IconPath      { get; set; } = "";
    public short  EffectType    { get; set; }
    public float  EffectChance  { get; set; }
    public int    EffectBaseDamage { get; set; }
    public float  EffectDamagePercent { get; set; }
    public float  EffectDuration { get; set; }
    public float  EffectTickInterval { get; set; } = 1.0f;
    public bool   Enabled       { get; set; } = true;
}

public class CharacterSkillEntity
{
    public long Id          { get; set; }
    public long CharacterId { get; set; }
    public long SkillId     { get; set; }
    public int  AllocatedPoints { get; set; }
    public short SkillTreeType { get; set; }

    // Joined fields
    public string SkillName     { get; set; } = "";
    public int    BaseDamage    { get; set; }
    public float  DamagePercent { get; set; }
    public float  Cooldown      { get; set; }
    public float  CastRange     { get; set; } = 1.5f;
    public string AnimationPath { get; set; } = "";
    public string IconPath      { get; set; } = "";
    public short  EffectType    { get; set; }
    public float  EffectChance  { get; set; }
    public int    EffectBaseDamage { get; set; }
    public float  EffectDamagePercent { get; set; }
    public float  EffectDuration { get; set; }
    public float  EffectTickInterval { get; set; } = 1.0f;
}

// ── Request / Response DTOs for Game Data endpoints ──

public record SaveCharacterRequest(
    long   CharacterId,
    int    Hp,
    int    Mp,
    int    MaxHp,
    int    MaxMp,
    int    Attack,
    int    Defense,
    int    Level,
    long   Experience,
    float  PosX,
    float  PosY,
    float  PosZ,
    string MapId,
    short  ClassType,
    SaveCharStatsDto?      Stats,
    SaveCombatCacheDto?    CombatCache,
    List<SaveEquipmentDto>? Equipment
);

public record SaveCharStatsDto(
    int StatPoints,
    int SkillPoints,
    int HpPoints,
    int MpPoints,
    int Str,
    int Dex,
    int IntStat,
    int BaseHp,
    int BaseMp
);

public record SaveCombatCacheDto(
    int TotalHp,
    int TotalMp,
    int TotalAttack,
    int TotalDefense
);

public record SaveEquipmentDto(
    long  ItemId,
    bool  IsEquipped,
    short SlotType
);

public class FullCharacterResponse
{
    public bool                        Success   { get; set; }
    public CharacterEntity?            Character { get; set; }
    public CharStatEntity?             Stats     { get; set; }
    public CombatCacheEntity?          Combat    { get; set; }
    public List<CharacterItemEntity>   Items     { get; set; } = [];
    public List<CharacterPassiveEntity> Passives { get; set; } = [];
    public List<CharacterSkillEntity>  Skills    { get; set; } = [];
}
