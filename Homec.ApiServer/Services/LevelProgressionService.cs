using Dapper;
using Homec.ApiServer.Models;

namespace Homec.ApiServer.Services;

/// <summary>
/// Singleton service that loads level_exp from PostgreSQL once at startup,
/// builds cumulative EXP thresholds in memory, and calculates player level
/// from total EXP without any per-request DB queries.
/// </summary>
public class LevelProgressionService
{
    private readonly DatabaseService _db;
    private List<LevelExpEntity> _levelExpList = [];
    private readonly SortedDictionary<int, long> _cumulativeExp = new();
    private int _maxLevel = 1;

    public LevelProgressionService(DatabaseService db)
    {
        _db = db;
    }

    /// <summary>
    /// Loads level_exp rows via Dapper, then builds cumulative thresholds.
    /// Call once at application startup.
    /// </summary>
    public async Task LoadAsync()
    {
        await using var conn = _db.CreateConnection();
        await conn.OpenAsync();

        _levelExpList = (await conn.QueryAsync<LevelExpEntity>(
            "SELECT level, required_exp AS RequiredExp FROM level_exp ORDER BY level"))
            .AsList();

        BuildCumulativeThresholds();
    }

    /// <summary>
    /// Builds cumulative EXP thresholds from per-level required_exp values.
    /// Example: Level 1→200, Level 2→200+1600=1800, Level 3→1800+5400=7200
    /// </summary>
    private void BuildCumulativeThresholds()
    {
        _cumulativeExp.Clear();

        long sum = 0;
        foreach (var lvl in _levelExpList.OrderBy(x => x.Level))
        {
            sum += lvl.RequiredExp;
            _cumulativeExp[lvl.Level] = sum;
        }

        _maxLevel = _cumulativeExp.Count > 0 ? _cumulativeExp.Keys.Max() : 1;
    }

    /// <summary>
    /// Calculates the player level from their total accumulated EXP.
    /// Finds the highest level where totalExp >= cumulativeExp[level].
    /// EXP is never reset or subtracted.
    /// </summary>
    public int GetLevel(long totalExp)
    {
        int level = 1;
        foreach (var kv in _cumulativeExp)
        {
            if (totalExp >= kv.Value)
                level = kv.Key;
            else
                break;
        }
        return level;
    }

    /// <summary>
    /// Returns the cumulative EXP required to reach a given level.
    /// Returns 0 for level 1 or below (no EXP needed to be level 1).
    /// </summary>
    public long GetCumulativeExpForLevel(int level)
    {
        return _cumulativeExp.TryGetValue(level, out var exp) ? exp : 0;
    }

    /// <summary>
    /// Returns the per-level EXP requirement for a given level.
    /// </summary>
    public long GetRequiredExpForLevel(int level)
    {
        var entry = _levelExpList.FirstOrDefault(x => x.Level == level);
        return entry?.RequiredExp ?? 0;
    }

    public int MaxLevel => _maxLevel;

    /// <summary>
    /// Returns the full cumulative threshold table (level → cumulative EXP).
    /// Used by API endpoints to send data to game clients.
    /// </summary>
    public IReadOnlyDictionary<int, long> CumulativeThresholds => _cumulativeExp;
}
