#include "BoneRoleMapper.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <limits>
#include <string>
#include <vector>

namespace Homec::Animation
{
    namespace
    {
        struct RoleKeywordSet
        {
            BoneRole role = BoneRole::Root;
            std::vector<const char*> keywords;
        };

        void ReplaceAll(std::string& value, const std::string& from, const std::string& to)
        {
            if (from.empty())
            {
                return;
            }

            size_t position = 0;
            while ((position = value.find(from, position)) != std::string::npos)
            {
                value.replace(position, from.length(), to);
                position += to.length();
            }
        }

        std::string NormalizeSearchText(std::string text)
        {
            ReplaceAll(text, "\xC3\x87", "c");
            ReplaceAll(text, "\xC3\xA7", "c");
            ReplaceAll(text, "\xC4\x9E", "g");
            ReplaceAll(text, "\xC4\x9F", "g");
            ReplaceAll(text, "\xC4\xB0", "i");
            ReplaceAll(text, "\xC4\xB1", "i");
            ReplaceAll(text, "\xC3\x96", "o");
            ReplaceAll(text, "\xC3\xB6", "o");
            ReplaceAll(text, "\xC5\x9E", "s");
            ReplaceAll(text, "\xC5\x9F", "s");
            ReplaceAll(text, "\xC3\x9C", "u");
            ReplaceAll(text, "\xC3\xBC", "u");

            std::string normalized;
            normalized.reserve(text.size());
            bool previousWasSpace = true;
            for (unsigned char ch : text)
            {
                if (ch < 128)
                {
                    if (std::isalnum(ch))
                    {
                        normalized.push_back(static_cast<char>(std::tolower(ch)));
                        previousWasSpace = false;
                    }
                    else if (!previousWasSpace)
                    {
                        normalized.push_back(' ');
                        previousWasSpace = true;
                    }
                }
                else if (!previousWasSpace)
                {
                    normalized.push_back(' ');
                    previousWasSpace = true;
                }
            }

            while (!normalized.empty() && normalized.back() == ' ')
            {
                normalized.pop_back();
            }

            return normalized;
        }

        std::vector<std::string> Tokenize(const std::string& text)
        {
            std::vector<std::string> tokens;
            size_t start = 0;
            while (start < text.size())
            {
                const size_t end = text.find(' ', start);
                if (end == std::string::npos)
                {
                    tokens.push_back(text.substr(start));
                    break;
                }
                if (end > start)
                {
                    tokens.push_back(text.substr(start, end - start));
                }
                start = end + 1;
            }
            return tokens;
        }

        std::string Compact(const std::string& text)
        {
            std::string compact;
            compact.reserve(text.size());
            for (char ch : text)
            {
                if (std::isalnum(static_cast<unsigned char>(ch)))
                {
                    compact.push_back(ch);
                }
            }
            return compact;
        }

        int ScoreBoneForKeyword(const Bone& bone, const std::string& keyword)
        {
            const std::string normalizedName = NormalizeSearchText(bone.name);
            const std::string normalizedKeyword = NormalizeSearchText(keyword);
            if (normalizedName.empty() || normalizedKeyword.empty())
            {
                return std::numeric_limits<int>::lowest();
            }

            const std::vector<std::string> tokens = Tokenize(normalizedName);
            const std::string compactName = Compact(normalizedName);
            const std::string compactKeyword = Compact(normalizedKeyword);

            int best = std::numeric_limits<int>::lowest();
            for (const std::string& token : tokens)
            {
                if (token == normalizedKeyword)
                {
                    best = (std::max)(best, 120);
                }
                else if (token.find(normalizedKeyword) != std::string::npos)
                {
                    best = (std::max)(best, 95);
                }
            }

            if (compactName == compactKeyword)
            {
                best = (std::max)(best, 130);
            }
            else if (compactName.find(compactKeyword) != std::string::npos)
            {
                best = (std::max)(best, 80);
            }

            if (best > std::numeric_limits<int>::lowest() && bone.isSkinBone)
            {
                best += 10;
            }

            return best;
        }

        const std::vector<RoleKeywordSet>& RoleKeywordSets()
        {
            static const std::vector<RoleKeywordSet> keywordSets = {
                { BoneRole::Root, { "root", "origin", "pelvis", "hips" } },
                { BoneRole::Body, { "body", "torso", "chest", "core" } },
                { BoneRole::Spine, { "spine", "spine1", "spine2", "back" } },
                { BoneRole::Head, { "head", "neck", "skull" } },
                { BoneRole::Jaw, { "jaw", "mouth", "mandible" } },
                { BoneRole::Tongue, { "tongue" } },
                { BoneRole::LeftFrontLeg, { "lf", "front_l", "leftfront", "foreleg_l", "arm_l", "frontleft", "forelegleft" } },
                { BoneRole::RightFrontLeg, { "rf", "front_r", "rightfront", "foreleg_r", "arm_r", "frontright", "forelegright" } },
                { BoneRole::LeftBackLeg, { "lb", "back_l", "hind_l", "leg_l", "thigh_l", "leftback", "hindleft" } },
                { BoneRole::RightBackLeg, { "rb", "back_r", "hind_r", "leg_r", "thigh_r", "rightback", "hindright" } },
                { BoneRole::LeftFoot, { "foot_l", "leftfoot", "ankle_l", "toe_l" } },
                { BoneRole::RightFoot, { "foot_r", "rightfoot", "ankle_r", "toe_r" } },
                { BoneRole::Tail, { "tail", "tailbase" } }
            };
            return keywordSets;
        }
    }

    BoneRoleMap::BoneRoleMap()
    {
        roleToBoneIndex.fill(-1);
    }

    int BoneRoleMap::Find(BoneRole role) const
    {
        return roleToBoneIndex[static_cast<size_t>(role)];
    }

    bool BoneRoleMap::Has(BoneRole role) const
    {
        return Find(role) >= 0;
    }

    void BoneRoleMap::Set(BoneRole role, int boneIndex)
    {
        roleToBoneIndex[static_cast<size_t>(role)] = boneIndex;
    }

    BoneRoleMap DetectBoneRoles(const Skeleton& skeleton)
    {
        BoneRoleMap roleMap;
        if (skeleton.bones.empty())
        {
            return roleMap;
        }

        std::vector<bool> usedBones(skeleton.bones.size(), false);
        for (const RoleKeywordSet& keywordSet : RoleKeywordSets())
        {
            int bestBoneIndex = -1;
            int bestScore = std::numeric_limits<int>::lowest();
            std::string bestKeyword;

            for (int boneIndex = 0; boneIndex < static_cast<int>(skeleton.bones.size()); ++boneIndex)
            {
                if (usedBones[boneIndex])
                {
                    continue;
                }

                const Bone& bone = skeleton.bones[boneIndex];
                if (!bone.isArmatureNode && !bone.isSkinBone)
                {
                    continue;
                }
                for (const char* keyword : keywordSet.keywords)
                {
                    const int score = ScoreBoneForKeyword(bone, keyword);
                    if (score > bestScore)
                    {
                        bestScore = score;
                        bestBoneIndex = boneIndex;
                        bestKeyword = keyword;
                    }
                }
            }

            if (bestBoneIndex >= 0 && bestScore > std::numeric_limits<int>::lowest())
            {
                roleMap.Set(keywordSet.role, bestBoneIndex);
                usedBones[bestBoneIndex] = true;
                roleMap.matches.push_back({ keywordSet.role, bestBoneIndex, skeleton.bones[bestBoneIndex].name, bestKeyword });
            }
        }

        if (!roleMap.Has(BoneRole::Root) && skeleton.rootBoneIndex >= 0 && skeleton.rootBoneIndex < static_cast<int>(skeleton.bones.size()))
        {
            roleMap.Set(BoneRole::Root, skeleton.rootBoneIndex);
            roleMap.matches.push_back({
                BoneRole::Root,
                skeleton.rootBoneIndex,
                skeleton.bones[skeleton.rootBoneIndex].name,
                "root-bone"
            });
        }

        return roleMap;
    }

    const char* ToString(BoneRole role)
    {
        switch (role)
        {
        case BoneRole::Root:
            return "Root";
        case BoneRole::Body:
            return "Body";
        case BoneRole::Spine:
            return "Spine";
        case BoneRole::Head:
            return "Head";
        case BoneRole::Jaw:
            return "Jaw";
        case BoneRole::Tongue:
            return "Tongue";
        case BoneRole::LeftFrontLeg:
            return "LeftFrontLeg";
        case BoneRole::RightFrontLeg:
            return "RightFrontLeg";
        case BoneRole::LeftBackLeg:
            return "LeftBackLeg";
        case BoneRole::RightBackLeg:
            return "RightBackLeg";
        case BoneRole::LeftFoot:
            return "LeftFoot";
        case BoneRole::RightFoot:
            return "RightFoot";
        case BoneRole::Tail:
            return "Tail";
        case BoneRole::Count:
        default:
            return "Unknown";
        }
    }
}
