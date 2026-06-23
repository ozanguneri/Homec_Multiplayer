#include "Homec/Engine/WeaponAttachmentComponent.h"
#include "Homec/Engine/Entity.h"
#include "Homec/Engine/RenderComponent.h"
#include "Homec/Engine/TransformComponent.h"
#include "Homec/Engine/WeaponFlameComponent.h"
#include "Homec/Renderer/DX11Renderer.h"
#include "Homec/Renderer/Model.h"
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

using namespace DirectX;
using namespace Homec::Engine;
using json = nlohmann::json;

namespace
{
    std::string NormalizeNodeSearchText(const std::string& text)
    {
        std::string normalized;
        normalized.reserve(text.size());
        for (unsigned char ch : text)
        {
            if (std::isalnum(ch))
                normalized.push_back(static_cast<char>(std::tolower(ch)));
        }
        return normalized;
    }

    std::string ToLowerAscii(std::string value)
    {
        for (char& ch : value)
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return value;
    }

    int ParseWeaponEffectKind(std::string value)
    {
        value = NormalizeNodeSearchText(ToLowerAscii(std::move(value)));
        if (value == "testflame" || value == "flameblade" || value == "bladeflame")
            return 3;
        if (value == "ice" || value == "glacier" || value == "buz" || value == "frost" || value == "cold" || value == "freeze")
            return 1;
        if (value == "electric" || value == "lightning" || value == "thunder" || value == "shock")
            return 2;
        return 0;
    }

    std::string MatrixToString(const XMFLOAT4X4& m)
    {
        char buf[512];
        std::snprintf(
            buf, sizeof(buf),
            "[[%.4f %.4f %.4f %.4f] [%.4f %.4f %.4f %.4f] [%.4f %.4f %.4f %.4f] [%.4f %.4f %.4f %.4f]]",
            m._11, m._12, m._13, m._14,
            m._21, m._22, m._23, m._24,
            m._31, m._32, m._33, m._34,
            m._41, m._42, m._43, m._44);
        return buf;
    }

    XMFLOAT3 MatrixTranslation(const XMFLOAT4X4& matrix)
    {
        return { matrix._41, matrix._42, matrix._43 };
    }

    void ApplyDefaultAttachmentOffsets(WeaponAttachmentComponent& component)
    {
        component.WeaponAttachOffsetPosition = { 0.0f, 0.0f, 0.0f };
        // x: blade lateral aim, y: blade axial twist, z: hand grip angle
        component.WeaponAttachOffsetRotationEuler = { -10.0f, -50.0f, -75.0f };
        component.WeaponAttachOffsetScale = { 0.65f, 0.65f, 0.65f };
    }

    bool TryReadFloat3(const json& value, XMFLOAT3& outValue)
    {
        if (value.is_array() && value.size() >= 3)
        {
            outValue.x = value[0].get<float>();
            outValue.y = value[1].get<float>();
            outValue.z = value[2].get<float>();
            return true;
        }

        if (value.is_object())
        {
            outValue.x = value.value("x", outValue.x);
            outValue.y = value.value("y", outValue.y);
            outValue.z = value.value("z", outValue.z);
            return true;
        }

        return false;
    }

    bool TryReadFloat4(const json& value, XMFLOAT4& outValue)
    {
        if (value.is_array() && value.size() >= 4)
        {
            outValue.x = value[0].get<float>();
            outValue.y = value[1].get<float>();
            outValue.z = value[2].get<float>();
            outValue.w = value[3].get<float>();
            return true;
        }

        if (value.is_object())
        {
            outValue.x = value.value("x", outValue.x);
            outValue.y = value.value("y", outValue.y);
            outValue.z = value.value("z", outValue.z);
            outValue.w = value.value("w", outValue.w);
            outValue.w = value.value("a", outValue.w);
            return true;
        }

        return false;
    }

    void LoadAttachmentOffsetsFromJson(const std::string& weaponPath, WeaponAttachmentComponent& component)
    {
        if (weaponPath.empty())
            return;

        const std::filesystem::path sourcePath(weaponPath);
        const std::array<std::filesystem::path, 2> candidates = {
            sourcePath.parent_path() / (sourcePath.stem().string() + ".attach.json"),
            sourcePath.parent_path() / (sourcePath.stem().string() + ".json")
        };

        for (const auto& candidate : candidates)
        {
            if (!std::filesystem::exists(candidate))
                continue;

            try
            {
                std::ifstream stream(candidate);
                if (!stream.is_open())
                    continue;

                json root;
                stream >> root;

                if (root.contains("WeaponAttachOffsetPosition"))
                    TryReadFloat3(root["WeaponAttachOffsetPosition"], component.WeaponAttachOffsetPosition);
                if (root.contains("WeaponAttachOffsetRotationEuler"))
                    TryReadFloat3(root["WeaponAttachOffsetRotationEuler"], component.WeaponAttachOffsetRotationEuler);
                if (root.contains("WeaponAttachOffsetScale"))
                    TryReadFloat3(root["WeaponAttachOffsetScale"], component.WeaponAttachOffsetScale);

                if (Entity* owner = component.GetOwner())
                {
                    if (auto* flame = owner->GetComponent<WeaponFlameComponent>())
                    {
                        auto& settings = flame->Settings();

                        const json* flameRoot = nullptr;
                        if (root.contains("WeaponFlameSettings") && root["WeaponFlameSettings"].is_object())
                            flameRoot = &root["WeaponFlameSettings"];

                        auto readBool = [&](const char* key, bool& target)
                        {
                            if (flameRoot && flameRoot->contains(key))
                                target = (*flameRoot)[key].get<bool>();
                            else if (root.contains(std::string("WeaponFlame") + key))
                                target = root[std::string("WeaponFlame") + key].get<bool>();
                        };

                        auto readFloat = [&](const char* key, float& target)
                        {
                            if (flameRoot && flameRoot->contains(key))
                                target = (*flameRoot)[key].get<float>();
                            else if (root.contains(std::string("WeaponFlame") + key))
                                target = root[std::string("WeaponFlame") + key].get<float>();
                        };

                        auto readInt = [&](const char* key, int& target)
                        {
                            if (flameRoot && flameRoot->contains(key))
                                target = (*flameRoot)[key].get<int>();
                            else if (root.contains(std::string("WeaponFlame") + key))
                                target = root[std::string("WeaponFlame") + key].get<int>();
                        };

                        auto readEffectType = [&](int& target)
                        {
                            const json* source = nullptr;
                            if (flameRoot)
                            {
                                if (flameRoot->contains("EffectType"))
                                    source = &(*flameRoot)["EffectType"];
                                else if (flameRoot->contains("ElementType"))
                                    source = &(*flameRoot)["ElementType"];
                                else if (flameRoot->contains("Element"))
                                    source = &(*flameRoot)["Element"];
                            }

                            if (!source)
                            {
                                if (root.contains("WeaponFlameEffectType"))
                                    source = &root["WeaponFlameEffectType"];
                                else if (root.contains("WeaponFlameElementType"))
                                    source = &root["WeaponFlameElementType"];
                                else if (root.contains("WeaponFlameElement"))
                                    source = &root["WeaponFlameElement"];
                            }

                            if (!source)
                                return;

                            if (source->is_string())
                                target = ParseWeaponEffectKind(source->get<std::string>());
                            else if (source->is_number_integer())
                                target = source->get<int>();
                        };

                        auto readColor = [&](const char* key, XMFLOAT4& target)
                        {
                            if (flameRoot && flameRoot->contains(key))
                                TryReadFloat4((*flameRoot)[key], target);
                            else if (root.contains(std::string("WeaponFlame") + key))
                                TryReadFloat4(root[std::string("WeaponFlame") + key], target);
                        };

                        readBool("Enabled", settings.Enabled);
                        readInt("EffectKind", settings.EffectKind);
                        readEffectType(settings.EffectKind);
                        readFloat("CoreWidth", settings.CoreWidth);
                        readFloat("OuterWidth", settings.OuterWidth);
                        readFloat("FlameHeight", settings.FlameHeight);
                        readFloat("FlameAlpha", settings.FlameAlpha);
                        readFloat("Intensity", settings.Intensity);
                        readFloat("FlameLength", settings.FlameLength);
                        readFloat("CoreWidthScale", settings.CoreWidthScale);
                        readFloat("OuterWidthScale", settings.OuterWidthScale);
                        readFloat("CoreBrightness", settings.CoreBrightness);
                        readFloat("OuterBrightness", settings.OuterBrightness);
                        readFloat("OuterLift", settings.OuterLift);
                        readFloat("TipLift", settings.TipLift);
                        readFloat("ParticleSpawnRate", settings.ParticleSpawnRate);
                        readFloat("SparkSpawnRate", settings.SparkSpawnRate);
                        readFloat("ParticleLifetime", settings.ParticleLifetime);
                        readFloat("SparkLifetime", settings.SparkLifetime);
                        readFloat("TrailLifetime", settings.TrailLifetime);
                        readFloat("TrailMinVelocity", settings.TrailMinVelocity);
                        readFloat("NoiseStrength", settings.NoiseStrength);
                        readFloat("NoiseScrollSpeed1", settings.NoiseScrollSpeed1);
                        readFloat("NoiseScrollSpeed2", settings.NoiseScrollSpeed2);
                        readColor("ColorHot", settings.ColorHot);
                        readColor("ColorMid", settings.ColorMid);
                        readColor("ColorSmokeDark", settings.ColorSmokeDark);
                        readColor("SparkColor", settings.SparkColor);

                        // Backward-compatible flat overrides.
                        if (root.contains("WeaponFlameThickness"))
                            settings.OuterWidth = root["WeaponFlameThickness"].get<float>();
                        if (root.contains("WeaponFlameOuterColor"))
                            TryReadFloat4(root["WeaponFlameOuterColor"], settings.ColorMid);
                        if (root.contains("WeaponFlameCoreColor"))
                            TryReadFloat4(root["WeaponFlameCoreColor"], settings.ColorHot);
                        if (root.contains("WeaponFlameTipColor"))
                            TryReadFloat4(root["WeaponFlameTipColor"], settings.ColorSmokeDark);
                        if (root.contains("WeaponFlameSparkColor"))
                            TryReadFloat4(root["WeaponFlameSparkColor"], settings.SparkColor);
                    }
                }

                OutputDebugStringA(("[WeaponAttachment] Config loaded: " + candidate.string() + "\n").c_str());
                return;
            }
            catch (const std::exception& ex)
            {
                OutputDebugStringA((
                    "[WeaponAttachment] Config parse failed: " + candidate.string() +
                    " error=" + ex.what() + "\n").c_str());
                return;
            }
        }
    }

    XMMATRIX RemoveScaleFromMatrix(const XMFLOAT4X4& matrixValue)
    {
        const XMMATRIX matrix = XMLoadFloat4x4(&matrixValue);
        XMVECTOR scale{};
        XMVECTOR rotationQuat{};
        XMVECTOR translation{};
        if (XMMatrixDecompose(&scale, &rotationQuat, &translation, matrix))
            return XMMatrixRotationQuaternion(rotationQuat) * XMMatrixTranslationFromVector(translation);

        XMFLOAT4X4 fallback = matrixValue;
        fallback._11 = fallback._22 = fallback._33 = 1.0f;
        fallback._12 = fallback._13 = fallback._14 = 0.0f;
        fallback._21 = fallback._23 = fallback._24 = 0.0f;
        fallback._31 = fallback._32 = fallback._34 = 0.0f;
        return XMLoadFloat4x4(&fallback);
    }

    const std::vector<std::string>& CharacterSocketExactNames()
    {
        static const std::vector<std::string> names = {
            "weapon_socket_r"
        };
        return names;
    }

    const std::vector<std::string>& CharacterHandExactNames()
    {
        static const std::vector<std::string> names = {
            "hand_r",
            "RightHand",
            "mixamorig:RightHand"
        };
        return names;
    }

    const std::vector<std::string>& CharacterRightHandFallbackKeywords()
    {
        static const std::vector<std::string> keywords = {
            "weapon_socket_r",
            "weaponsocketr",
            "right_hand_socket",
            "righthandsocket",
            "hand_r",
            "righthand",
            "handr",
            "right_hand",
            "ik_hand_r",
            "ikhandr",
            "ik_hand_gun",
            "ikhandgun",
            "weapon_r",
            "weaponr",
            "rightweapon",
            "rweapon"
        };
        return keywords;
    }

    const std::vector<std::string>& WeaponGripExactNames()
    {
        static const std::vector<std::string> names = {
            "weapon_socket_r",
            "weapon_grip",
            "grip"
        };
        return names;
    }

    const std::vector<std::string>& WeaponGripKeywords()
    {
        static const std::vector<std::string> keywords = {
            "weapon_grip",
            "weapongrip",
            "grip_socket",
            "gripsocket",
            "grip",
            "handle",
            "hilt",
            "pommel"
        };
        return keywords;
    }

    const std::vector<std::string>& WeaponSocketExactNames()
    {
        static const std::vector<std::string> names = {
            "weapon_socket_r"
        };
        return names;
    }

    const std::vector<std::string>& WeaponFxBaseExactNames()
    {
        static const std::vector<std::string> names = {
            "weapon_fx_base"
        };
        return names;
    }

    const std::vector<std::string>& WeaponFxBaseKeywords()
    {
        static const std::vector<std::string> keywords = {
            "weapon_fx_base",
            "weaponfxbase",
            "fx_base",
            "fxbase"
        };
        return keywords;
    }

    const std::vector<std::string>& WeaponTipKeywords()
    {
        static const std::vector<std::string> keywords = {
            "weapon_fx_tip",
            "weaponfxtip",
            "blade_tip",
            "bladetip",
            "tip"
        };
        return keywords;
    }

    const std::vector<std::string>& WeaponFxTipExactNames()
    {
        static const std::vector<std::string> names = {
            "weapon_fx_tip"
        };
        return names;
    }

    bool TryGetNodeName(const Homec::Renderer::Model* model, int nodeIndex, std::string& outName)
    {
        return model && model->GetNodeName(nodeIndex, outName);
    }

    bool TryGetNodeTransform(const Homec::Renderer::Model* model,
                             int nodeIndex,
                             XMFLOAT4X4& outTransform)
    {
        return model && model->GetNodeModelTransform(nodeIndex, outTransform);
    }

    bool NameMatchesExactList(const std::string& nodeName,
                              const std::vector<std::string>& exactNames)
    {
        const std::string normalizedNodeName = NormalizeNodeSearchText(nodeName);
        for (const auto& exactName : exactNames)
        {
            if (normalizedNodeName == NormalizeNodeSearchText(exactName))
                return true;
        }
        return false;
    }

    bool NameMatchesKeywordList(const std::string& nodeName,
                                const std::vector<std::string>& keywords)
    {
        const std::string normalizedNodeName = NormalizeNodeSearchText(nodeName);
        if (normalizedNodeName.empty())
            return false;

        for (const auto& keyword : keywords)
        {
            const std::string normalizedKeyword = NormalizeNodeSearchText(keyword);
            if (!normalizedKeyword.empty() &&
                normalizedNodeName.find(normalizedKeyword) != std::string::npos)
            {
                return true;
            }
        }

        return false;
    }

    bool NodeHasRightHandAncestor(const Homec::Renderer::Model* model, int nodeIndex)
    {
        if (!model || nodeIndex < 0)
            return false;

        int current = model->GetNodeParent(nodeIndex);
        while (current >= 0)
        {
            std::string currentName;
            if (TryGetNodeName(model, current, currentName))
            {
                if (NameMatchesExactList(currentName, CharacterHandExactNames()) ||
                    NameMatchesKeywordList(currentName, CharacterRightHandFallbackKeywords()))
                {
                    return true;
                }
            }

            current = model->GetNodeParent(current);
        }

        return false;
    }

    int ResolveCharacterSocketNodeIndex(const Homec::Renderer::Model* model)
    {
        if (!model)
            return -1;

        const int socketIndex = model->FindNodeIndexByExactNames(CharacterSocketExactNames());
        if (socketIndex >= 0 && NodeHasRightHandAncestor(model, socketIndex))
            return socketIndex;

        return -1;
    }

    int ResolveCharacterHandNodeIndex(const Homec::Renderer::Model* model)
    {
        if (!model)
            return -1;

        const std::array<std::string, 3> exactNames = {
            "hand_r",
            "RightHand",
            "mixamorig:RightHand"
        };

        for (const auto& exactName : exactNames)
        {
            const int nodeIndex = model->FindNodeIndexByExactNames({ exactName });
            if (nodeIndex >= 0)
                return nodeIndex;
        }

        return model->FindNodeIndexByKeywords(CharacterRightHandFallbackKeywords());
    }

    int ResolveWeaponNodeIndex(const Homec::Renderer::Model* model,
                               const std::vector<std::string>& exactNames,
                               const std::vector<std::string>& fallbackKeywords)
    {
        if (!model)
            return -1;

        for (const auto& exactName : exactNames)
        {
            const int exactIndex = model->FindNodeIndexByExactNames({ exactName });
            if (exactIndex >= 0)
                return exactIndex;
        }

        return fallbackKeywords.empty() ? -1 : model->FindNodeIndexByKeywords(fallbackKeywords);
    }

    XMMATRIX BuildCorrectionMatrix(const WeaponAttachmentComponent& component)
    {
        const XMFLOAT3& scale = component.WeaponAttachOffsetScale;
        const XMFLOAT3& rotationDegrees = component.WeaponAttachOffsetRotationEuler;
        const XMFLOAT3& translation = component.WeaponAttachOffsetPosition;

        return XMMatrixScaling(scale.x, scale.y, scale.z)
            * XMMatrixRotationX(XMConvertToRadians(rotationDegrees.x))
            * XMMatrixRotationY(XMConvertToRadians(rotationDegrees.y))
            * XMMatrixRotationZ(XMConvertToRadians(rotationDegrees.z))
            * XMMatrixTranslation(translation.x, translation.y, translation.z);
    }

    bool TryStoreNodeWorldMatrix(const Homec::Renderer::Model* model,
                                 int nodeIndex,
                                 const XMMATRIX& modelWorld,
                                 XMFLOAT4X4& outWorld)
    {
        XMFLOAT4X4 localTransform{};
        if (!TryGetNodeTransform(model, nodeIndex, localTransform))
            return false;

        XMStoreFloat4x4(&outWorld, XMLoadFloat4x4(&localTransform) * modelWorld);
        return true;
    }

    bool TryBuildHandTipTransform(const Homec::Renderer::Model* model,
                                  int handNodeIndex,
                                  XMFLOAT4X4& outTransform)
    {
        if (!model || handNodeIndex < 0)
            return false;

        XMFLOAT4X4 handTransform{};
        if (!TryGetNodeTransform(model, handNodeIndex, handTransform))
            return false;

        XMFLOAT3 handPos{};
        if (!model->GetNodeModelSpacePosition(handNodeIndex, handPos))
            return false;

        XMFLOAT3 accumulatedChildPos{};
        int childCount = 0;
        const int nodeCount = static_cast<int>(model->GetNodeCount());
        for (int nodeIndex = 0; nodeIndex < nodeCount; ++nodeIndex)
        {
            if (model->GetNodeParent(nodeIndex) != handNodeIndex)
                continue;

            XMFLOAT3 childPos{};
            if (!model->GetNodeModelSpacePosition(nodeIndex, childPos))
                continue;

            accumulatedChildPos.x += childPos.x;
            accumulatedChildPos.y += childPos.y;
            accumulatedChildPos.z += childPos.z;
            ++childCount;
        }

        if (childCount <= 0)
            return false;

        const float invChildCount = 1.0f / static_cast<float>(childCount);
        accumulatedChildPos.x *= invChildCount;
        accumulatedChildPos.y *= invChildCount;
        accumulatedChildPos.z *= invChildCount;

        XMMATRIX handNoScale = RemoveScaleFromMatrix(handTransform);
        XMFLOAT4X4 tipTransform{};
        XMStoreFloat4x4(&tipTransform, handNoScale);
        tipTransform._41 = accumulatedChildPos.x;
        tipTransform._42 = accumulatedChildPos.y;
        tipTransform._43 = accumulatedChildPos.z;
        outTransform = tipTransform;
        return true;
    }

    float ComputeDistance(const XMFLOAT4X4& a, const XMFLOAT4X4& b)
    {
        const XMFLOAT3 pa = MatrixTranslation(a);
        const XMFLOAT3 pb = MatrixTranslation(b);
        const float dx = pa.x - pb.x;
        const float dy = pa.y - pb.y;
        const float dz = pa.z - pb.z;
        return sqrtf(dx * dx + dy * dy + dz * dz);
    }
}

WeaponAttachmentComponent::~WeaponAttachmentComponent()
{
    ClearWeaponModel();
}

bool WeaponAttachmentComponent::LoadWeaponModel(const std::string& filepath, ID3D11Device* device)
{
    ClearWeaponModel();

    if (filepath.empty() || !device)
        return false;

    ApplyDefaultAttachmentOffsets(*this);

    auto* model = new Homec::Renderer::Model();
    if (!model->LoadFromFile(filepath, device))
    {
        delete model;
        return false;
    }

    m_WeaponPath = filepath;
    m_WeaponModel = model;
    LoadAttachmentOffsetsFromJson(filepath, *this);
    m_HasLoggedAlignmentMismatch = false;
    m_LastAlignmentMismatchSignature.clear();
    return true;
}

void WeaponAttachmentComponent::ClearWeaponModel()
{
    delete m_WeaponModel;
    m_WeaponModel = nullptr;
    m_WeaponPath.clear();
    m_HasLoggedAlignmentMismatch = false;
    m_LastAlignmentMismatchSignature.clear();
}

bool WeaponAttachmentComponent::GetDebugInfo(DebugInfo& outInfo) const
{
    outInfo = DebugInfo{};
    outInfo.DebugDrawEnabled = m_DebugDrawEnabled;

    if (!m_WeaponModel)
        return false;

    Entity* owner = GetOwner();
    if (!owner)
        return false;

    auto* transform = owner->GetComponent<TransformComponent>();
    auto* render = owner->GetComponent<RenderComponent>();
    if (!transform || !render)
        return false;

    Homec::Renderer::Model* characterModel = render->GetModel();
    if (!characterModel || characterModel->IsHorseDebugModel())
        return false;

    XMMATRIX characterWorld = transform->GetWorldMatrix();
    if (characterModel->MirrorLocalXOnDraw())
        characterWorld = XMMatrixScaling(-1.0f, 1.0f, 1.0f) * characterWorld;
    if (std::fabs(render->GetVisualYOffset()) > 0.0001f)
        characterWorld = characterWorld * XMMatrixTranslation(0.0f, render->GetVisualYOffset(), 0.0f);

    const int characterHandNodeIndex = ResolveCharacterHandNodeIndex(characterModel);
    if (characterHandNodeIndex >= 0)
    {
        outInfo.HasCharacterHand = TryStoreNodeWorldMatrix(
            characterModel, characterHandNodeIndex, characterWorld, outInfo.CharacterHandWorld);
        TryGetNodeName(characterModel, characterHandNodeIndex, outInfo.CharacterHandNodeName);
    }

    const int characterSocketNodeIndex = ResolveCharacterSocketNodeIndex(characterModel);
    if (characterSocketNodeIndex >= 0)
    {
        outInfo.HasCharacterSocket = TryStoreNodeWorldMatrix(
            characterModel, characterSocketNodeIndex, characterWorld, outInfo.CharacterSocketWorld);
        TryGetNodeName(characterModel, characterSocketNodeIndex, outInfo.CharacterSocketNodeName);
    }

    const int characterAttachNodeIndex =
        characterSocketNodeIndex >= 0 ? characterSocketNodeIndex : characterHandNodeIndex;
    if (characterAttachNodeIndex < 0 ||
        !TryStoreNodeWorldMatrix(characterModel, characterAttachNodeIndex, characterWorld, outInfo.CharacterAttachWorld))
    {
        return false;
    }

    outInfo.HasCharacterAttach = true;
    outInfo.CharacterAttachNodeName =
        characterSocketNodeIndex >= 0 ? outInfo.CharacterSocketNodeName : outInfo.CharacterHandNodeName;

    XMFLOAT4X4 characterAttachLocalValue{};
    const bool usingCharacterSocket = characterSocketNodeIndex >= 0;
    if (usingCharacterSocket)
    {
        if (!TryGetNodeTransform(characterModel, characterAttachNodeIndex, characterAttachLocalValue))
            return false;
    }
    else
    {
        if (!TryBuildHandTipTransform(characterModel, characterAttachNodeIndex, characterAttachLocalValue) &&
            !TryGetNodeTransform(characterModel, characterAttachNodeIndex, characterAttachLocalValue))
        {
            return false;
        }
    }

    const int weaponGripNodeIndex = ResolveWeaponNodeIndex(
        m_WeaponModel, WeaponGripExactNames(), WeaponGripKeywords());
    if (weaponGripNodeIndex < 0)
        return false;

    XMFLOAT4X4 weaponGripLocalValue{};
    if (!TryGetNodeTransform(m_WeaponModel, weaponGripNodeIndex, weaponGripLocalValue))
        return false;

    outInfo.HasWeaponGrip = true;
    outInfo.WeaponGripLocal = weaponGripLocalValue;
    TryGetNodeName(m_WeaponModel, weaponGripNodeIndex, outInfo.WeaponGripNodeName);

    const int weaponSocketNodeIndex = ResolveWeaponNodeIndex(
        m_WeaponModel, WeaponSocketExactNames(), {});
    if (weaponSocketNodeIndex >= 0)
    {
        outInfo.HasWeaponSocket = true;
        TryGetNodeName(m_WeaponModel, weaponSocketNodeIndex, outInfo.WeaponSocketNodeName);
    }

    const int weaponFxBaseNodeIndex = ResolveWeaponNodeIndex(
        m_WeaponModel, WeaponFxBaseExactNames(), WeaponFxBaseKeywords());
    if (weaponFxBaseNodeIndex >= 0)
    {
        outInfo.HasWeaponFxBase = true;
        TryGetNodeName(m_WeaponModel, weaponFxBaseNodeIndex, outInfo.WeaponFxBaseNodeName);
    }

    const int weaponFxTipNodeIndex = ResolveWeaponNodeIndex(
        m_WeaponModel, WeaponFxTipExactNames(), WeaponTipKeywords());
    if (weaponFxTipNodeIndex >= 0)
    {
        outInfo.HasWeaponFxTip = true;
        TryGetNodeName(m_WeaponModel, weaponFxTipNodeIndex, outInfo.WeaponFxTipNodeName);
    }

    const XMMATRIX gripLocal = RemoveScaleFromMatrix(weaponGripLocalValue);
    const XMMATRIX gripInverse = XMMatrixInverse(nullptr, gripLocal);
    const XMMATRIX correction = BuildCorrectionMatrix(*this);
    const XMMATRIX characterAttachLocal = RemoveScaleFromMatrix(characterAttachLocalValue);
    const XMMATRIX finalWeaponWorld = gripInverse * correction * characterAttachLocal * characterWorld;
    XMStoreFloat4x4(&outInfo.FinalWeaponWorld, finalWeaponWorld);

    outInfo.HasWeaponGrip = TryStoreNodeWorldMatrix(
        m_WeaponModel, weaponGripNodeIndex, finalWeaponWorld, outInfo.WeaponGripWorld);

    if (outInfo.HasWeaponSocket)
    {
        outInfo.HasWeaponSocket = TryStoreNodeWorldMatrix(
            m_WeaponModel, weaponSocketNodeIndex, finalWeaponWorld, outInfo.WeaponSocketWorld);
    }

    if (outInfo.HasWeaponFxBase)
    {
        outInfo.HasWeaponFxBase = TryStoreNodeWorldMatrix(
            m_WeaponModel, weaponFxBaseNodeIndex, finalWeaponWorld, outInfo.WeaponFxBaseWorld);
    }

    if (outInfo.HasWeaponFxTip)
    {
        outInfo.HasWeaponFxTip = TryStoreNodeWorldMatrix(
            m_WeaponModel, weaponFxTipNodeIndex, finalWeaponWorld, outInfo.WeaponFxTipWorld);
    }

    const XMFLOAT4X4& validationWorld =
        outInfo.HasWeaponSocket ? outInfo.WeaponSocketWorld : outInfo.WeaponGripWorld;
    outInfo.AlignmentError = ComputeDistance(outInfo.CharacterAttachWorld, validationWorld);

    if (outInfo.AlignmentError > 0.01f)
    {
        const std::string signature =
            outInfo.CharacterAttachNodeName + "|" +
            outInfo.WeaponGripNodeName + "|" +
            std::to_string(static_cast<int>(outInfo.AlignmentError * 10000.0f));

        if (!m_HasLoggedAlignmentMismatch || signature != m_LastAlignmentMismatchSignature)
        {
            OutputDebugStringA((
                "[WeaponAttachment] Alignment mismatch"
                " characterAttachNode='" + outInfo.CharacterAttachNodeName +
                "' weaponGripNode='" + outInfo.WeaponGripNodeName +
                "' characterAttachWorld=" + MatrixToString(outInfo.CharacterAttachWorld) +
                " weaponGripLocal=" + MatrixToString(outInfo.WeaponGripLocal) +
                " finalWeaponWorld=" + MatrixToString(outInfo.FinalWeaponWorld) +
                " distanceError=" + std::to_string(outInfo.AlignmentError) + "\n").c_str());

            m_HasLoggedAlignmentMismatch = true;
            m_LastAlignmentMismatchSignature = signature;
        }
    }
    else
    {
        m_HasLoggedAlignmentMismatch = false;
        m_LastAlignmentMismatchSignature.clear();
    }

    return true;
}

bool WeaponAttachmentComponent::BuildWeaponWorldMatrix(XMMATRIX& outWorld) const
{
    DebugInfo debugInfo;
    if (!GetDebugInfo(debugInfo))
        return false;

    outWorld = XMLoadFloat4x4(&debugInfo.FinalWeaponWorld);
    return true;
}

void WeaponAttachmentComponent::Draw(Homec::Renderer::DX11Renderer& renderer,
                                     const XMMATRIX& view,
                                     const XMMATRIX& proj) const
{
    if (!m_WeaponModel)
        return;

    XMMATRIX world;
    if (!BuildWeaponWorldMatrix(world))
        return;

    renderer.DrawModel(*m_WeaponModel, world, view, proj, nullptr, true);
}

void WeaponAttachmentComponent::DrawShadow(Homec::Renderer::DX11Renderer& renderer,
                                           const XMMATRIX& lightVP) const
{
    if (!m_WeaponModel)
        return;

    XMMATRIX world;
    if (!BuildWeaponWorldMatrix(world))
        return;

    renderer.DrawModelShadow(*m_WeaponModel, world, lightVP);
}
