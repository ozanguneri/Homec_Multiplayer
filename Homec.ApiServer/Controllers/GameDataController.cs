using Microsoft.AspNetCore.Authorization;
using Microsoft.AspNetCore.Mvc;
using Homec.ApiServer.Models;
using Homec.ApiServer.Repositories;
using Homec.ApiServer.Services;

namespace Homec.ApiServer.Controllers;

/// <summary>
/// Internal endpoints used by the C++ Game Server for persistence.
/// Save/load full character state via Dapper.
/// </summary>
[ApiController]
[Route("api/[controller]")]
[Authorize]
public class GameDataController : ControllerBase
{
    private readonly CharacterRepository    _charRepo;
    private readonly ItemRepository         _itemRepo;
    private readonly SkillRepository        _skillRepo;
    private readonly CombatCacheRepository  _combatRepo;
    private readonly LevelProgressionService _levelService;
    private readonly ILogger<GameDataController> _logger;

    public GameDataController(
        CharacterRepository   charRepo,
        ItemRepository        itemRepo,
        SkillRepository       skillRepo,
        CombatCacheRepository combatRepo,
        LevelProgressionService levelService,
        ILogger<GameDataController> logger)
    {
        _charRepo     = charRepo;
        _itemRepo     = itemRepo;
        _skillRepo    = skillRepo;
        _combatRepo   = combatRepo;
        _levelService = levelService;
        _logger       = logger;
    }

    // ── Full character load (game server calls on player connect) ──

    [HttpGet("character/{characterId:long}")]
    public async Task<IActionResult> LoadCharacter(long characterId)
    {
        var result = await _charRepo.LoadFullCharacterAsync(characterId);
        if (!result.Success)
            return NotFound(new ApiResponse(false, "Character not found"));

        return Ok(result);
    }

    // ── Full character save (game server calls on logout / periodic / level-up) ──

    [HttpPost("character/save")]
    public async Task<IActionResult> SaveCharacter([FromBody] SaveCharacterRequest req)
    {
        if (req.CharacterId <= 0)
            return BadRequest(new ApiResponse(false, "Invalid character id"));

        var success = await _charRepo.SaveFullCharacterAsync(req);
        return success
            ? Ok(new ApiResponse(true, "Saved"))
            : StatusCode(500, new ApiResponse(false, "Save failed"));
    }

    // ── Inventory ──

    [HttpGet("inventory/{characterId:long}")]
    public async Task<IActionResult> GetInventory(long characterId)
    {
        var items = await _itemRepo.GetInventoryAsync(characterId);
        return Ok(new { Success = true, Items = items });
    }

    [HttpPost("inventory/equip")]
    public async Task<IActionResult> EquipItem([FromQuery] long characterId, [FromQuery] long itemId, [FromQuery] short slot)
    {
        var success = await _itemRepo.EquipItemAsync(characterId, itemId, slot);
        return success
            ? Ok(new ApiResponse(true, "Equipped"))
            : BadRequest(new ApiResponse(false, "Equip failed"));
    }

    [HttpPost("inventory/unequip")]
    public async Task<IActionResult> UnequipItem([FromQuery] long characterId, [FromQuery] long itemId)
    {
        var success = await _itemRepo.UnequipItemAsync(characterId, itemId);
        return success
            ? Ok(new ApiResponse(true, "Unequipped"))
            : BadRequest(new ApiResponse(false, "Unequip failed"));
    }

    [HttpPost("inventory/give")]
    public async Task<IActionResult> GiveItem([FromQuery] long characterId, [FromQuery] long itemId)
    {
        var success = await _itemRepo.GiveItemToCharacterAsync(characterId, itemId);
        return success
            ? Ok(new ApiResponse(true, "Item given"))
            : BadRequest(new ApiResponse(false, "Failed to give item"));
    }

    // ── Skills ──

    [HttpGet("skills/{characterId:long}")]
    public async Task<IActionResult> GetSkills(long characterId)
    {
        var skills = await _skillRepo.GetCharacterSkillsAsync(characterId);
        return Ok(new { Success = true, Skills = skills });
    }

    [HttpPost("skills/learn")]
    public async Task<IActionResult> LearnSkill([FromQuery] long characterId, [FromQuery] long skillId)
    {
        var success = await _skillRepo.LearnSkillAsync(characterId, skillId);
        return success
            ? Ok(new ApiResponse(true, "Skill learned"))
            : BadRequest(new ApiResponse(false, "Already known or invalid"));
    }

    // ── Passives ──

    [HttpGet("passives/{characterId:long}")]
    public async Task<IActionResult> GetPassives(long characterId)
    {
        var passives = await _skillRepo.GetCharacterPassivesAsync(characterId);
        return Ok(new { Success = true, Passives = passives });
    }

    [HttpPost("passives/assign")]
    public async Task<IActionResult> AssignPassive([FromQuery] long characterId, [FromQuery] long passiveId)
    {
        var success = await _skillRepo.AssignPassiveAsync(characterId, passiveId);
        return success
            ? Ok(new ApiResponse(true, "Passive assigned"))
            : BadRequest(new ApiResponse(false, "Already assigned or invalid"));
    }

    // ── Combat Cache (direct access) ──

    [HttpGet("combat/{characterId:long}")]
    public async Task<IActionResult> GetCombatCache(long characterId)
    {
        var cache = await _combatRepo.GetCombatCacheAsync(characterId);
        return cache is not null
            ? Ok(new { Success = true, Cache = cache })
            : NotFound(new ApiResponse(false, "No combat cache"));
    }

    // ── Catalog endpoints (item/skill definitions) ──

    [HttpGet("catalog/items")]
    [AllowAnonymous]
    public async Task<IActionResult> GetAllItems()
    {
        var items = await _itemRepo.GetAllItemsAsync();
        return Ok(new { Success = true, Items = items });
    }

    [HttpGet("catalog/skills")]
    [AllowAnonymous]
    public async Task<IActionResult> GetAllSkills([FromQuery] short? classType = null)
    {
        if (classType is < 0 or > 3)
            return BadRequest(new ApiResponse(false, "classType must be 0..3"));

        var skills = await _skillRepo.GetAllSkillsAsync(classType);
        return Ok(new { Success = true, Skills = skills });
    }

    [HttpGet("catalog/passives")]
    [AllowAnonymous]
    public async Task<IActionResult> GetAllPassives()
    {
        var passives = await _skillRepo.GetAllPassiveSkillsAsync();
        return Ok(new { Success = true, Passives = passives });
    }

    // ── Level Progression ──

    /// <summary>
    /// Returns the cumulative EXP threshold table for client-side caching.
    /// </summary>
    [HttpGet("levelexp")]
    [AllowAnonymous]
    public IActionResult GetLevelExpTable()
    {
        var data = _levelService.CumulativeThresholds
            .Select(kv => new { Level = kv.Key, CumulativeExp = kv.Value });
        return Ok(new { Success = true, MaxLevel = _levelService.MaxLevel, LevelTable = data });
    }

    /// <summary>
    /// Calculates the player level from total EXP (server-authoritative).
    /// </summary>
    [HttpGet("levelexp/calculate")]
    public IActionResult CalculateLevel([FromQuery] long totalExp)
    {
        int level = _levelService.GetLevel(totalExp);
        long currentThreshold = _levelService.GetCumulativeExpForLevel(level);
        long nextThreshold = _levelService.GetCumulativeExpForLevel(level + 1);

        return Ok(new
        {
            Success = true,
            Level = level,
            TotalExp = totalExp,
            CurrentLevelCumulativeExp = currentThreshold,
            NextLevelCumulativeExp = nextThreshold
        });
    }
}
