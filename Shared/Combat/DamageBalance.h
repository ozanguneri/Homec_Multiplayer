#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Homec::Combat
{
    enum class CharacterClass : uint8_t
    {
        Warrior = 0,
        Hunter  = 1,
        Priest  = 2,
        Mage    = 3
    };

    namespace BalanceConstants
    {
        constexpr int32_t MaxDefense = 2000;
        constexpr float DefenseCurve = 1200.0f;
        constexpr float PvPDamageScale = 0.45f;
        constexpr float CounterBonus = 1.08f;
    }

    inline int32_t ClampNonNegative(int32_t value)
    {
        return (std::max)(0, value);
    }

    inline int32_t ClampDefense(int32_t defense)
    {
        return (std::clamp)(defense, 0, BalanceConstants::MaxDefense);
    }

    inline int32_t GetJobStatDamage(CharacterClass characterClass)
    {
        switch (characterClass)
        {
        case CharacterClass::Warrior: return 12;
        case CharacterClass::Hunter:  return 8;
        case CharacterClass::Mage:    return 10;
        case CharacterClass::Priest:  return 6;
        default:                      return 8;
        }
    }

    inline int32_t GetBaseHP(CharacterClass characterClass)
    {
        switch (characterClass)
        {
        case CharacterClass::Warrior: return 136;
        case CharacterClass::Hunter:  return 120;
        case CharacterClass::Mage:    return 90;
        case CharacterClass::Priest:  return 110;
        default:                      return 120;
        }
    }

    inline int32_t GetMainStatHP(CharacterClass characterClass)
    {
        switch (characterClass)
        {
        case CharacterClass::Warrior: return 12;
        case CharacterClass::Hunter:  return 9;
        case CharacterClass::Mage:    return 5;
        case CharacterClass::Priest:  return 7;
        default:                      return 9;
        }
    }

    inline int32_t GetHPStatMultiplier(CharacterClass characterClass)
    {
        switch (characterClass)
        {
        case CharacterClass::Warrior: return 36;
        case CharacterClass::Hunter:  return 30;
        case CharacterClass::Mage:    return 24;
        case CharacterClass::Priest:  return 28;
        default:                      return 30;
        }
    }

    inline int32_t GetLevelHP(CharacterClass characterClass)
    {
        switch (characterClass)
        {
        case CharacterClass::Warrior: return 18;
        case CharacterClass::Hunter:  return 15;
        case CharacterClass::Mage:    return 12;
        case CharacterClass::Priest:  return 14;
        default:                      return 15;
        }
    }

    inline int32_t CalculateAttackPower(
        CharacterClass characterClass,
        int32_t weaponAttack,
        int32_t mainStat,
        int32_t level)
    {
        const double safeWeapon = static_cast<double>(ClampNonNegative(weaponAttack));
        const double safeMainStat = static_cast<double>(ClampNonNegative(mainStat));
        const double safeLevel = static_cast<double>((std::max)(1, level));
        const double z = static_cast<double>(GetJobStatDamage(characterClass));

        const double attackPower =
            (((safeWeapon * safeWeapon) / 10.0) + ((safeMainStat + safeLevel) * z)) *
            safeLevel / 100.0;

        return (std::max)(0, static_cast<int32_t>(std::lround(attackPower)));
    }

    inline int32_t CalculateMaxHP(
        CharacterClass characterClass,
        int32_t mainStat,
        int32_t hpStat,
        int32_t level)
    {
        const int32_t safeMainStat = ClampNonNegative(mainStat);
        const int32_t safeHpStat = ClampNonNegative(hpStat);
        const int32_t safeLevel = (std::max)(1, level);

        return GetBaseHP(characterClass) +
            (safeMainStat * GetMainStatHP(characterClass)) +
            (safeHpStat * GetHPStatMultiplier(characterClass)) +
            (safeLevel * GetLevelHP(characterClass));
    }

    inline float CalculateDefenseReduction(int32_t defense)
    {
        const float effectiveDefense = static_cast<float>(ClampDefense(defense));
        if (effectiveDefense <= 0.0f)
            return 0.0f;

        return effectiveDefense / (effectiveDefense + BalanceConstants::DefenseCurve);
    }

    inline float GetClassCounterMultiplier(CharacterClass attacker, CharacterClass target)
    {
        if (attacker == CharacterClass::Warrior && target == CharacterClass::Hunter)
            return BalanceConstants::CounterBonus;
        if (attacker == CharacterClass::Hunter && target == CharacterClass::Priest)
            return BalanceConstants::CounterBonus;
        if (attacker == CharacterClass::Priest && target == CharacterClass::Mage)
            return BalanceConstants::CounterBonus;
        if (attacker == CharacterClass::Mage && target == CharacterClass::Warrior)
            return BalanceConstants::CounterBonus;

        return 1.0f;
    }

    inline int32_t CalculateFinalDamage(
        int32_t attackPower,
        int32_t targetDefense,
        float damageScale = BalanceConstants::PvPDamageScale,
        float multiplier = 1.0f)
    {
        if (attackPower <= 0 || damageScale <= 0.0f || multiplier <= 0.0f)
            return 0;

        const float reduction = CalculateDefenseReduction(targetDefense);
        const double damage =
            static_cast<double>(attackPower) *
            static_cast<double>(1.0f - reduction) *
            static_cast<double>(damageScale) *
            static_cast<double>(multiplier);

        return (std::max)(1, static_cast<int32_t>(damage));
    }
}
