#include "EditorLayer.h"

#include "Animation/AnimationCommand.h"
#include "Animation/AnimationSampler.h"
#include "Animation/CreatureAnimationPresets.h"
#include "AnimationPromptPanel.h"
#include "HierarchyPanel.h"
#include "InspectorPanel.h"
#include "TimelinePanel.h"
#include "ConsolePanel.h"
#include "Serialization/AnimationFbxExporter.h"
#include "Serialization/AnimationJsonSerializer.h"
#include "Utils/FileDialog.h"
#include "Utils/MathConvert.h"

#include "imgui.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <system_error>
#include <string>
#include <vector>

namespace Homec::Animation::Editor
{
    namespace
    {
        std::string SanitizeFileName(std::string fileName)
        {
            for (char& ch : fileName)
            {
                switch (ch)
                {
                case '<':
                case '>':
                case ':':
                case '"':
                case '/':
                case '\\':
                case '|':
                case '?':
                case '*':
                    ch = '_';
                    break;
                default:
                    break;
                }
            }
            return fileName;
        }

        std::filesystem::path RepositoryRoot()
        {
            return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
        }

        std::filesystem::path MonstersRootPath()
        {
            return RepositoryRoot() / "Homec.Renderer" / "assets" / "Monsters";
        }

        std::string ToLowerAscii(std::string value)
        {
            for (char& ch : value)
            {
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            }
            return value;
        }

        bool ContainsKeyword(const std::string& value, std::initializer_list<const char*> keywords)
        {
            for (const char* keyword : keywords)
            {
                if (value.find(keyword) != std::string::npos)
                {
                    return true;
                }
            }
            return false;
        }

        std::string InferMonsterFolderName(const EditorState& state)
        {
            if (!state.project.sourceFbxPath.empty())
            {
                const std::filesystem::path sourcePath = std::filesystem::path(state.project.sourceFbxPath).lexically_normal();
                std::string stem = sourcePath.stem().string();
                const std::string lowerStem = ToLowerAscii(stem);
                if ((lowerStem == "t-pose" || lowerStem == "tpose" || lowerStem == "bindpose")
                    && !sourcePath.parent_path().filename().empty())
                {
                    stem = sourcePath.parent_path().filename().string();
                }

                if (!stem.empty())
                {
                    return SanitizeFileName(stem);
                }
            }

            return "Monster";
        }

        CreatureType DetectPackageCreatureType(const EditorState& state)
        {
            std::string probe = ToLowerAscii(InferMonsterFolderName(state));
            if (ContainsKeyword(probe, { "frog", "kurbaga" }))
            {
                return CreatureType::Frog;
            }

            if (!state.project.sourceFbxPath.empty())
            {
                const std::string sourceText = ToLowerAscii(state.project.sourceFbxPath);
                if (ContainsKeyword(sourceText, { "frog", "kurbaga" }))
                {
                    return CreatureType::Frog;
                }
            }

            return CreatureType::Unknown;
        }

        std::filesystem::path ResolveMonsterPackageDirectory(const EditorState& state)
        {
            const std::filesystem::path monstersRoot = MonstersRootPath();

            if (!state.project.sourceFbxPath.empty())
            {
                const std::filesystem::path sourcePath = std::filesystem::path(state.project.sourceFbxPath).lexically_normal();
                const std::filesystem::path sourceParent = sourcePath.parent_path();
                const std::filesystem::path normalizedMonstersRoot = monstersRoot.lexically_normal();

                const auto sourceParentText = sourceParent.generic_string();
                const auto monstersRootText = normalizedMonstersRoot.generic_string();
                if (!sourceParentText.empty()
                    && sourceParentText.size() >= monstersRootText.size()
                    && sourceParentText.compare(0, monstersRootText.size(), monstersRootText) == 0)
                {
                    return sourceParent;
                }
            }

            return monstersRoot / InferMonsterFolderName(state);
        }

        std::string BuildDefaultAnimationExportPath(const EditorState& state)
        {
            const std::filesystem::path targetDirectory = ResolveMonsterPackageDirectory(state);
            std::string clipName = "animation_export";
            if (state.activeClip >= 0 && state.activeClip < static_cast<int>(state.project.clips.size()))
            {
                clipName = state.project.clips[state.activeClip].name;
            }

            return (targetDirectory / (SanitizeFileName(clipName) + ".fbx")).string();
        }

        std::string BuildDefaultMonsterAssetPath(const EditorState& state, const std::string& fileName)
        {
            return (ResolveMonsterPackageDirectory(state) / fileName).string();
        }

        const AnimationClip* FindClipByExactName(const AnimationProject& project, const std::string& clipName)
        {
            if (clipName.empty())
            {
                return nullptr;
            }

            for (const AnimationClip& clip : project.clips)
            {
                if (clip.name == clipName)
                {
                    return &clip;
                }
            }

            return nullptr;
        }

        const AnimationClip* FindClipByIndex(const AnimationProject& project, int clipIndex)
        {
            if (clipIndex < 0 || clipIndex >= static_cast<int>(project.clips.size()))
            {
                return nullptr;
            }

            return &project.clips[clipIndex];
        }

        const AnimationClip* FindClipByKeywords(const AnimationProject& project, std::initializer_list<const char*> keywords)
        {
            const AnimationClip* exactMatch = nullptr;
            const AnimationClip* partialMatch = nullptr;

            for (const AnimationClip& clip : project.clips)
            {
                const std::string lowerName = ToLowerAscii(clip.name);
                for (const char* keyword : keywords)
                {
                    if (lowerName == keyword && !exactMatch)
                    {
                        exactMatch = &clip;
                    }
                    if (lowerName.find(keyword) != std::string::npos && !partialMatch)
                    {
                        partialMatch = &clip;
                    }
                }
            }

            return exactMatch ? exactMatch : partialMatch;
        }

        void AddUniqueClip(const AnimationClip* clip, std::vector<const AnimationClip*>& clips)
        {
            if (!clip)
            {
                return;
            }

            if (std::find(clips.begin(), clips.end(), clip) == clips.end())
            {
                clips.push_back(clip);
            }
        }

        std::vector<const AnimationClip*> FindClipsByKeywords(const AnimationProject& project, std::initializer_list<const char*> keywords)
        {
            std::vector<const AnimationClip*> clips;
            for (const AnimationClip& clip : project.clips)
            {
                const std::string lowerName = ToLowerAscii(clip.name);
                if (ContainsKeyword(lowerName, keywords))
                {
                    clips.push_back(&clip);
                }
            }
            return clips;
        }
    }

    EditorLayer::EditorLayer()
        : m_importer(Import::CreateDefaultImporter())
    {
        m_state.logger.Info("Homec.Animation ready.");
    }

    bool EditorLayer::InitializeD3D(ID3D11Device* device, ID3D11DeviceContext* context)
    {
        m_state.logger.Info("Manual Weapon Effect Paint workspace ready.");
        if (!device || !context)
            return false;
        if (!m_weaponEffectPreview.Initialize(device, context))
            m_state.logger.Warning("Weapon flame preview could not initialize.");
        return true;
    }

    void EditorLayer::Draw(float deltaSeconds)
    {
        DrawDockspace();
        DrawMenuBar();

        if (m_state.workspaceMode == EditorWorkspaceMode::StartupChoice)
        {
            DrawStartupModeChooser();
            return;
        }

        if (m_state.workspaceMode == EditorWorkspaceMode::WeaponEffect)
        {
            DrawWeaponEffectWorkspace(deltaSeconds);
            return;
        }

        DrawAnimationWorkspace(deltaSeconds);
    }

    void EditorLayer::DrawStartupModeChooser()
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos({ viewport->WorkPos.x + viewport->WorkSize.x * 0.5f,
                                  viewport->WorkPos.y + viewport->WorkSize.y * 0.5f },
                                ImGuiCond_Always,
                                { 0.5f, 0.5f });
        ImGui::SetNextWindowSize({ 420.0f, 178.0f }, ImGuiCond_Always);

        const ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoSavedSettings;

        ImGui::Begin("Homec.Animation", nullptr, flags);
        ImGui::TextUnformatted("Choose workspace");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        const float buttonWidth = 180.0f;
        const float buttonHeight = 56.0f;
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float totalWidth = buttonWidth * 2.0f + spacing;
        const float startX = (std::max)(0.0f, (ImGui::GetContentRegionAvail().x - totalWidth) * 0.5f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + startX);

        if (ImGui::Button("Animation", { buttonWidth, buttonHeight }))
        {
            SetWorkspaceMode(EditorWorkspaceMode::Animation);
        }
        ImGui::SameLine();
        if (ImGui::Button("Weapon Effect", { buttonWidth, buttonHeight }))
        {
            SetWorkspaceMode(EditorWorkspaceMode::WeaponEffect);
        }

        ImGui::End();
    }

    void EditorLayer::DrawAnimationWorkspace(float deltaSeconds)
    {
        HandleShortcuts();
        UpdatePlayback(deltaSeconds);

        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const ImVec2 origin = viewport->WorkPos;
        const ImVec2 work = viewport->WorkSize;
        const float leftWidth = 280.0f;
        const float rightWidth = 360.0f;
        const float bottomHeight = 220.0f;
        const float consoleHeight = 180.0f;
        const float minCenterWidth = 360.0f;
        const float centerWidth = (std::max)(minCenterWidth, work.x - leftWidth - rightWidth);
        const ImGuiWindowFlags panelFlags = ImGuiWindowFlags_NoCollapse;
        const float leftAreaHeight = (std::max)(320.0f, work.y - bottomHeight);
        const float promptHeight = std::clamp(leftAreaHeight * 0.34f, 180.0f, 260.0f);
        const float hierarchyHeight = (std::max)(180.0f, leftAreaHeight - promptHeight);

        ImGui::SetNextWindowPos(origin, ImGuiCond_Always);
        ImGui::SetNextWindowSize({ leftWidth, hierarchyHeight }, ImGuiCond_Always);
        ImGui::Begin("Scene Hierarchy", nullptr, panelFlags);
        DrawHierarchyPanel(m_state);
        ImGui::End();

        ImGui::SetNextWindowPos({ origin.x, origin.y + hierarchyHeight }, ImGuiCond_Always);
        ImGui::SetNextWindowSize({ leftWidth, leftAreaHeight - hierarchyHeight }, ImGuiCond_Always);
        ImGui::Begin("Animation Prompt", nullptr, panelFlags);
        const AnimationPromptAction promptAction = DrawAnimationPromptPanel(m_state);
        ImGui::End();
        switch (promptAction)
        {
        case AnimationPromptAction::ApplyCommand:
            ApplyAnimationCommand();
            break;
        case AnimationPromptAction::Clear:
            ClearPromptFields();
            break;
        case AnimationPromptAction::GenerateFrogAttack:
            GenerateFrogAttackPreset();
            break;
        case AnimationPromptAction::GenerateIdle:
            GenerateIdlePreset();
            break;
        case AnimationPromptAction::GenerateWalking:
            GenerateWalkingPreset();
            break;
        case AnimationPromptAction::None:
        default:
            break;
        }

        ImGui::SetNextWindowPos({ origin.x + leftWidth, origin.y }, ImGuiCond_Always);
        ImGui::SetNextWindowSize({ centerWidth, (std::max)(240.0f, work.y - bottomHeight) }, ImGuiCond_Always);
        ImGui::Begin("Viewport", nullptr, panelFlags);
        m_viewport.Draw(
            m_state.project,
            m_state.selectedBone,
            m_state.selectedKeyFrame,
            m_state.fps,
            m_state.activeClip,
            m_state.showMesh,
            m_state.showGrid,
            m_state.showSkeleton,
            m_state.showBoneNames,
            [this] { PushUndoSnapshot(); });
        ImGui::End();

        ImGui::SetNextWindowPos({ origin.x + leftWidth + centerWidth, origin.y }, ImGuiCond_Always);
        ImGui::SetNextWindowSize({ rightWidth, (std::max)(220.0f, work.y - bottomHeight - consoleHeight) }, ImGuiCond_Always);
        ImGui::Begin("Inspector", nullptr, panelFlags);
        DrawInspectorPanel(m_state);
        ImGui::End();

        ImGui::SetNextWindowPos({ origin.x + leftWidth, origin.y + work.y - bottomHeight }, ImGuiCond_Always);
        ImGui::SetNextWindowSize({ (std::max)(minCenterWidth + rightWidth, work.x - leftWidth), bottomHeight }, ImGuiCond_Always);
        ImGui::Begin("Timeline", nullptr, panelFlags);
        DrawTimelinePanel(m_state, [this] { AddKeyframe(); }, [this] { DeleteKeyframe(); });
        ImGui::End();

        ImGui::SetNextWindowPos({ origin.x + leftWidth + centerWidth, origin.y + work.y - bottomHeight - consoleHeight }, ImGuiCond_Always);
        ImGui::SetNextWindowSize({ rightWidth, consoleHeight }, ImGuiCond_Always);
        ImGui::Begin("Console", nullptr, panelFlags);
        DrawConsolePanel(m_state);
        ImGui::End();

    }

    void EditorLayer::DrawWeaponEffectWorkspace(float deltaSeconds)
    {
        m_characterEffectPaintPanel.Draw(deltaSeconds);
        if (!m_weaponEffectPreview.IsVisible())
            DrawWeaponEffectPreviewLauncher();
        m_weaponEffectPreview.DrawWindow(deltaSeconds);
    }

    void EditorLayer::DrawWeaponEffectPreviewLauncher()
    {
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        const ImVec2 origin = viewport->WorkPos;
        constexpr ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoCollapse |
            ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoSavedSettings;

        ImGui::SetNextWindowPos({ origin.x + 330.0f, origin.y + 34.0f }, ImGuiCond_Always);
        ImGui::SetNextWindowSize({ 250.0f, 62.0f }, ImGuiCond_Always);
        ImGui::Begin("Weapon Effect Preview", nullptr, flags);
        if (ImGui::Button("Open Weapon Effect VFX Preview", { -1.0f, 0.0f }))
            m_weaponEffectPreview.SetVisible(true);
        ImGui::End();
    }

    void EditorLayer::SetWorkspaceMode(EditorWorkspaceMode mode)
    {
        m_state.workspaceMode = mode;
        switch (mode)
        {
        case EditorWorkspaceMode::Animation:
            m_state.logger.Info("Animation workspace selected.");
            break;
        case EditorWorkspaceMode::WeaponEffect:
            m_weaponEffectPreview.SetVisible(true);
            m_state.logger.Info("Weapon Effect workspace selected.");
            break;
        case EditorWorkspaceMode::StartupChoice:
        default:
            break;
        }
    }

    void EditorLayer::DrawDockspace()
    {
        ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;
        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        flags |= ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;

        ImGui::Begin("HomecAnimationDockspace", nullptr, flags);
        ImGui::End();
    }

    void EditorLayer::DrawMenuBar()
    {
        if (!ImGui::BeginMainMenuBar())
        {
            return;
        }

        if (ImGui::BeginMenu("Workspace"))
        {
            if (ImGui::MenuItem("Animation", nullptr, m_state.workspaceMode == EditorWorkspaceMode::Animation))
            {
                SetWorkspaceMode(EditorWorkspaceMode::Animation);
            }
            if (ImGui::MenuItem("Weapon Effect", nullptr, m_state.workspaceMode == EditorWorkspaceMode::WeaponEffect))
            {
                SetWorkspaceMode(EditorWorkspaceMode::WeaponEffect);
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("File"))
        {
            if (ImGui::MenuItem("Open FBX")) { OpenFbx(); }
            if (ImGui::MenuItem("Export Monster Package")) { ExportMonsterPackage(); }
            if (ImGui::MenuItem("Export T-Pose Model")) { ExportTPoseModel(); }
            if (ImGui::MenuItem("Save Animation")) { ExportAnimation(); }
            if (ImGui::MenuItem("Export Animation")) { ExportAnimation(); }
            if (ImGui::MenuItem("Exit")) { PostQuitMessage(0); }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("View"))
        {
            if (ImGui::MenuItem("Reset Camera")) { m_viewport.ResetCamera(); }
            ImGui::MenuItem("Show Mesh", nullptr, &m_state.showMesh);
            ImGui::MenuItem("Show Skeleton", nullptr, &m_state.showSkeleton);
            ImGui::MenuItem("Show Grid", nullptr, &m_state.showGrid);
            ImGui::MenuItem("Show Bone Names", nullptr, &m_state.showBoneNames);
            ImGui::Separator();
            const bool weaponPreviewVisible = m_weaponEffectPreview.IsVisible();
            if (ImGui::MenuItem("Weapon Effect VFX Preview", nullptr, weaponPreviewVisible))
                m_weaponEffectPreview.SetVisible(!weaponPreviewVisible);
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Animation"))
        {
            if (ImGui::MenuItem("New Clip")) { NewClip(); }
            if (ImGui::MenuItem("Duplicate Clip", nullptr, false, m_state.activeClip >= 0))
            {
                m_state.project.clips.push_back(m_state.project.clips[m_state.activeClip]);
                m_state.project.clips.back().name += "_Copy";
                m_state.activeClip = static_cast<int>(m_state.project.clips.size()) - 1;
            }
            if (ImGui::MenuItem("Delete Clip", nullptr, false, m_state.activeClip >= 0))
            {
                m_state.project.clips.erase(m_state.project.clips.begin() + m_state.activeClip);
                m_state.activeClip = m_state.project.clips.empty() ? -1 : 0;
            }
            if (ImGui::MenuItem("Bake Clip", nullptr, false, m_state.activeClip >= 0))
            {
                m_state.logger.Info("Bake Clip is reserved for the binary exporter pipeline.");
            }
            ImGui::EndMenu();
        }

        ImGui::EndMainMenuBar();
    }

    void EditorLayer::OpenFbx()
    {
        const std::string path = Utils::OpenFileDialog(L"Model files\0*.fbx;*.dae;*.gltf;*.glb\0FBX files\0*.fbx\0All files\0*.*\0");
        if (path.empty())
        {
            return;
        }
        if (!m_importer->CanImport(path))
        {
            m_state.logger.Error("Unsupported model extension: " + path);
            return;
        }
        if (m_importer->ImportFile(path, m_state.importSettings, m_state.project, m_state.logger))
        {
            m_state.selectedBone = m_state.project.skeleton.rootBoneIndex;
            m_state.selectedMesh = m_state.project.meshes.empty() ? -1 : 0;
            m_state.activeClip = m_state.project.clips.empty() ? -1 : 0;
            m_state.currentTime = 0.0f;
            m_state.packageIdleClipIndex = -1;
            m_state.packageWalkingClipIndex = -1;
            m_state.packageAttackClipIndex1 = -1;
            m_state.packageAttackClipIndex2 = -1;
            m_state.packageIdleClipName.clear();
            m_state.packageWalkingClipName.clear();
            m_state.packageAttackClipName1.clear();
            m_state.packageAttackClipName2.clear();
        }
    }

    void EditorLayer::ExportAnimation()
    {
        if (m_state.activeClip < 0 || m_state.activeClip >= static_cast<int>(m_state.project.clips.size()))
        {
            m_state.logger.Warning("No active animation clip to export.");
            return;
        }
        const std::string path = Utils::SaveFileDialog(
            L"FBX animation\0*.fbx\0All files\0*.*\0",
            L"fbx",
            BuildDefaultAnimationExportPath(m_state));
        if (path.empty())
        {
            return;
        }
        std::string errorMessage;
        if (Serialization::ExportClipFbx(
            m_state.project,
            m_state.project.clips[m_state.activeClip],
            path,
            m_state.project.sourceConvertedToLeftHanded,
            &errorMessage))
        {
            m_state.logger.Info("Exported animation FBX: " + path);
        }
        else
        {
            m_state.logger.Error("Failed to export animation FBX: " + path + (errorMessage.empty() ? "" : " (" + errorMessage + ")"));
        }
    }

    void EditorLayer::ExportMonsterPackage()
    {
        if (m_state.project.skeleton.bones.empty())
        {
            m_state.logger.Warning("Load a rigged creature before exporting a monster package.");
            return;
        }

        if (m_state.project.sourceFbxPath.empty())
        {
            m_state.logger.Warning("No source model is loaded, so T-Pose.fbx cannot be exported.");
            return;
        }

        const std::filesystem::path packageDirectory = ResolveMonsterPackageDirectory(m_state);
        std::error_code error;
        std::filesystem::create_directories(packageDirectory, error);
        if (error)
        {
            m_state.logger.Error("Failed to create monster export directory: " + packageDirectory.string());
            return;
        }

        const std::filesystem::path sourcePath = std::filesystem::path(m_state.project.sourceFbxPath);
        if (!std::filesystem::exists(sourcePath))
        {
            m_state.logger.Error("Source model file no longer exists: " + sourcePath.string());
            return;
        }

        const std::filesystem::path tPosePath = packageDirectory / "T-Pose.fbx";
        const std::filesystem::path normalizedSource = std::filesystem::absolute(sourcePath).lexically_normal();
        const std::filesystem::path normalizedTPosePath = std::filesystem::absolute(tPosePath).lexically_normal();
        if (normalizedSource != normalizedTPosePath)
        {
            std::filesystem::copy_file(sourcePath, tPosePath, std::filesystem::copy_options::overwrite_existing, error);
            if (error)
            {
                m_state.logger.Error("Failed to export T-Pose.fbx: " + error.message());
                return;
            }
        }

        const AnimationClip* idleClip = FindClipByIndex(m_state.project, m_state.packageIdleClipIndex);
        if (!idleClip)
        {
            idleClip = FindClipByExactName(m_state.project, m_state.packageIdleClipName);
        }
        if (!idleClip)
        {
            idleClip = FindClipByKeywords(m_state.project, { "idle", "bekleme" });
        }

        const AnimationClip* walkingClip = FindClipByIndex(m_state.project, m_state.packageWalkingClipIndex);
        if (!walkingClip)
        {
            walkingClip = FindClipByExactName(m_state.project, m_state.packageWalkingClipName);
        }
        if (!walkingClip)
        {
            walkingClip = FindClipByKeywords(m_state.project, { "walking", "walk", "run", "yurume", "yuru" });
        }

        std::vector<const AnimationClip*> attackClips;
        AddUniqueClip(FindClipByIndex(m_state.project, m_state.packageAttackClipIndex1), attackClips);
        AddUniqueClip(FindClipByIndex(m_state.project, m_state.packageAttackClipIndex2), attackClips);
        AddUniqueClip(FindClipByExactName(m_state.project, m_state.packageAttackClipName1), attackClips);
        AddUniqueClip(FindClipByExactName(m_state.project, m_state.packageAttackClipName2), attackClips);
        for (const AnimationClip* clip : FindClipsByKeywords(m_state.project, { "attack", "saldiri" }))
        {
            AddUniqueClip(clip, attackClips);
        }

        const AnimationClip* deathClip = FindClipByKeywords(m_state.project, { "death", "die", "ol" });
        AnimationClip generatedIdleClip;
        AnimationClip generatedWalkingClip;
        AnimationClip generatedAttackClip;

        auto generateFallbackClip = [this](const AnimationCommand& command, const char* clipName, AnimationClip& storage, const char* label) -> const AnimationClip*
        {
            GeneratedAnimationResult generated = Homec::Animation::GeneratePresetClip(m_state.project.skeleton, command, clipName);
            if (!generated.succeeded)
            {
                m_state.logger.Warning(std::string("Could not auto-generate ") + label + " clip for monster package export.");
                for (const std::string& warning : generated.warnings)
                {
                    m_state.logger.Warning(warning);
                }
                if (!generated.summary.empty())
                {
                    m_state.logger.Warning(generated.summary);
                }
                return nullptr;
            }

            storage = std::move(generated.clip);
            m_state.logger.Info(std::string("Auto-generated ") + label + " clip for monster package export.");
            return &storage;
        };

        if (!idleClip)
        {
            AnimationCommand idleCommand;
            idleCommand.action = ActionType::Idle;
            idleCommand.rawText = "idle";
            idleCommand.normalizedText = "idle";
            idleClip = generateFallbackClip(idleCommand, "idle", generatedIdleClip, "idle");
        }

        if (!walkingClip)
        {
            AnimationCommand walkingCommand;
            walkingCommand.action = ActionType::Walk;
            walkingCommand.rawText = "walking";
            walkingCommand.normalizedText = "walking";
            walkingClip = generateFallbackClip(walkingCommand, "walking", generatedWalkingClip, "walking");
        }

        if (attackClips.empty())
        {
            AnimationCommand attackCommand;
            attackCommand.creature = DetectPackageCreatureType(m_state);
            attackCommand.action = ActionType::Attack;
            attackCommand.rawText = "attack";
            attackCommand.normalizedText = "attack";
            if (const AnimationClip* generatedAttack = generateFallbackClip(attackCommand, "attack_1", generatedAttackClip, "attack"))
            {
                attackClips.push_back(generatedAttack);
            }
        }

        auto exportClipAs = [this, &packageDirectory](const AnimationClip* clip, const char* fileName) -> bool
        {
            if (!clip)
            {
                return false;
            }

            std::string errorMessage;
            const std::string fullPath = (packageDirectory / fileName).string();
            if (!Serialization::ExportClipFbx(
                m_state.project,
                *clip,
                fullPath,
                m_state.project.sourceConvertedToLeftHanded,
                &errorMessage))
            {
                m_state.logger.Error("Failed to export " + std::string(fileName) + ": " + (errorMessage.empty() ? fullPath : errorMessage));
                return false;
            }

            m_state.logger.Info("Exported " + std::string(fileName) + " from clip " + clip->name + ".");
            return true;
        };

        int exportedFiles = 1;
        m_state.logger.Info("Exported T-Pose.fbx to " + tPosePath.string() + ".");

        if (exportClipAs(idleClip, "idle.fbx"))
        {
            ++exportedFiles;
        }
        else
        {
            m_state.logger.Warning("Monster package is missing an idle clip. Generate or name one with 'idle'.");
        }

        if (exportClipAs(walkingClip, "walking.fbx"))
        {
            ++exportedFiles;
        }
        else
        {
            m_state.logger.Warning("Monster package is missing a walking clip. Generate or name one with 'walking' or 'walk'.");
        }

        if (!attackClips.empty())
        {
            if (exportClipAs(attackClips[0], "attack_1.fbx"))
            {
                ++exportedFiles;
            }

            const AnimationClip* secondAttack = attackClips.size() > 1 ? attackClips[1] : attackClips[0];
            if (exportClipAs(secondAttack, "attack_2.fbx"))
            {
                ++exportedFiles;
                if (attackClips.size() == 1)
                {
                    m_state.logger.Warning("Only one attack clip was found. attack_2.fbx was exported from the same clip as attack_1.fbx.");
                }
            }
        }
        else
        {
            m_state.logger.Warning("Monster package is missing an attack clip. Generate or name one with 'attack'.");
        }

        if (deathClip && exportClipAs(deathClip, "death.fbx"))
        {
            ++exportedFiles;
        }

        m_state.logger.Info("Monster package export completed: " + packageDirectory.string() + " (" + std::to_string(exportedFiles) + " files).");
    }

    void EditorLayer::ExportTPoseModel()
    {
        if (m_state.project.sourceFbxPath.empty())
        {
            m_state.logger.Warning("No source model is loaded to export as T-Pose.fbx.");
            return;
        }

        const std::filesystem::path sourcePath = std::filesystem::path(m_state.project.sourceFbxPath);
        if (!std::filesystem::exists(sourcePath))
        {
            m_state.logger.Error("Source model file no longer exists: " + sourcePath.string());
            return;
        }

        const std::string targetPathText = Utils::SaveFileDialog(
            L"FBX model\0*.fbx\0All files\0*.*\0",
            L"fbx",
            BuildDefaultMonsterAssetPath(m_state, "T-Pose.fbx"));
        if (targetPathText.empty())
        {
            return;
        }

        const std::filesystem::path targetPath = std::filesystem::path(targetPathText);
        const std::filesystem::path normalizedSource = std::filesystem::absolute(sourcePath).lexically_normal();
        const std::filesystem::path normalizedTarget = std::filesystem::absolute(targetPath).lexically_normal();
        if (normalizedSource == normalizedTarget)
        {
            m_state.logger.Info("Source model is already at the selected T-Pose path: " + targetPath.string());
            return;
        }

        std::error_code error;
        std::filesystem::create_directories(targetPath.parent_path(), error);
        if (error)
        {
            m_state.logger.Error("Failed to create export directory for T-Pose.fbx: " + targetPath.parent_path().string());
            return;
        }

        std::filesystem::copy_file(sourcePath, targetPath, std::filesystem::copy_options::overwrite_existing, error);
        if (error)
        {
            m_state.logger.Error("Failed to export T-Pose.fbx: " + error.message());
            return;
        }

        m_state.logger.Info("Exported T-Pose model: " + targetPath.string());
    }

    void EditorLayer::NewClip()
    {
        AnimationClip clip;
        clip.name = "NewClip";
        clip.durationSeconds = 1.0f;
        clip.ticksPerSecond = m_state.fps;
        m_state.project.clips.push_back(std::move(clip));
        m_state.activeClip = static_cast<int>(m_state.project.clips.size()) - 1;
        m_state.currentTime = 0.0f;
    }

    void EditorLayer::AddKeyframe()
    {
        if (m_state.project.skeleton.bones.empty())
        {
            m_state.logger.Warning("Load a rigged model before adding a keyframe.");
            return;
        }

        PushUndoSnapshot();

        if (m_state.activeClip < 0 || m_state.activeClip >= static_cast<int>(m_state.project.clips.size()))
        {
            AnimationClip newClip;
            newClip.name = "NewClip";
            newClip.ticksPerSecond = m_state.fps;
            newClip.durationSeconds = static_cast<float>((std::max)(1, m_state.timelineEndFrame - 1)) / (std::max)(1.0f, m_state.fps);
            m_state.project.clips.push_back(std::move(newClip));
            m_state.activeClip = static_cast<int>(m_state.project.clips.size()) - 1;
            m_state.logger.Info("Created NewClip.");
        }

        AnimationClip& clip = m_state.project.clips[m_state.activeClip];
        clip.ticksPerSecond = m_state.fps;
        clip.durationSeconds = static_cast<float>((std::max)(1, m_state.timelineEndFrame - 1)) / (std::max)(1.0f, m_state.fps);

        const int frame = m_state.selectedKeyFrame >= 0
            ? m_state.selectedKeyFrame
            : static_cast<int>(m_state.currentTime * m_state.fps + 0.5f) + 1;
        const float time = static_cast<float>(frame - 1) / (std::max)(1.0f, m_state.fps);

        auto upsertVec = [time](std::vector<VectorKey>& keys, Vec3 value)
        {
            for (auto& key : keys)
            {
                if (std::abs(key.time - time) < 0.0001f)
                {
                    key.value = value;
                    return;
                }
            }
            keys.push_back({ time, value });
        };
        auto upsertQuat = [time](std::vector<QuatKey>& keys, Quat value)
        {
            for (auto& key : keys)
            {
                if (std::abs(key.time - time) < 0.0001f)
                {
                    key.value = value;
                    return;
                }
            }
            keys.push_back({ time, value });
        };

        auto byTime = [](const auto& a, const auto& b) { return a.time < b.time; };
        int keyedBones = 0;
        for (int boneIndex = 0; boneIndex < static_cast<int>(m_state.project.skeleton.bones.size()); ++boneIndex)
        {
            const Bone& bone = m_state.project.skeleton.bones[boneIndex];
            if (!bone.isArmatureNode)
            {
                continue;
            }

            BoneTrack* track = clip.FindTrack(boneIndex);
            if (!track)
            {
                clip.tracks.push_back({});
                track = &clip.tracks.back();
                track->boneIndex = boneIndex;
            }

            const auto transform = Math::Decompose(bone.localTransform);
            upsertVec(track->positionKeys, transform.position);
            upsertQuat(track->rotationKeys, transform.rotation);
            upsertVec(track->scaleKeys, transform.scale);
            std::sort(track->positionKeys.begin(), track->positionKeys.end(), byTime);
            std::sort(track->rotationKeys.begin(), track->rotationKeys.end(), byTime);
            std::sort(track->scaleKeys.begin(), track->scaleKeys.end(), byTime);
            ++keyedBones;
        }

        m_state.selectedKeyFrame = frame;
        m_state.currentTime = time;
        m_state.logger.Info("Added full-rig keyframe at frame " + std::to_string(frame) + " (" + std::to_string(keyedBones) + " bones).");
    }

    void EditorLayer::DeleteKeyframe()
    {
        if (m_state.activeClip < 0 || m_state.activeClip >= static_cast<int>(m_state.project.clips.size()))
        {
            return;
        }
        PushUndoSnapshot();
        const int frame = m_state.selectedKeyFrame >= 0
            ? m_state.selectedKeyFrame
            : static_cast<int>(m_state.currentTime * m_state.fps + 0.5f) + 1;
        const float time = static_cast<float>(frame - 1) / (std::max)(1.0f, m_state.fps);

        int deletedKeys = 0;
        for (BoneTrack& track : m_state.project.clips[m_state.activeClip].tracks)
        {
            auto eraseAtTime = [time, &deletedKeys](auto& keys)
            {
                const auto oldSize = keys.size();
                keys.erase(std::remove_if(keys.begin(), keys.end(), [time](const auto& key)
                {
                    return std::abs(key.time - time) < 0.0001f;
                }), keys.end());
                deletedKeys += static_cast<int>(oldSize - keys.size());
            };
            eraseAtTime(track.positionKeys);
            eraseAtTime(track.rotationKeys);
            eraseAtTime(track.scaleKeys);
        }
        m_state.logger.Info("Deleted keyframe data at frame " + std::to_string(frame) + " (" + std::to_string(deletedKeys) + " keys).");
    }

    void EditorLayer::PushUndoSnapshot()
    {
        AnimationEditSnapshot snapshot;
        snapshot.skeleton = m_state.project.skeleton;
        snapshot.clips = m_state.project.clips;
        snapshot.activeClip = m_state.activeClip;
        snapshot.selectedBone = m_state.selectedBone;
        snapshot.selectedKeyFrame = m_state.selectedKeyFrame;
        snapshot.currentTime = m_state.currentTime;
        snapshot.packageIdleClipIndex = m_state.packageIdleClipIndex;
        snapshot.packageWalkingClipIndex = m_state.packageWalkingClipIndex;
        snapshot.packageAttackClipIndex1 = m_state.packageAttackClipIndex1;
        snapshot.packageAttackClipIndex2 = m_state.packageAttackClipIndex2;
        snapshot.packageIdleClipName = m_state.packageIdleClipName;
        snapshot.packageWalkingClipName = m_state.packageWalkingClipName;
        snapshot.packageAttackClipName1 = m_state.packageAttackClipName1;
        snapshot.packageAttackClipName2 = m_state.packageAttackClipName2;
        m_undoStack.push_back(std::move(snapshot));
        m_redoStack.clear();

        constexpr size_t MaxUndo = 100;
        if (m_undoStack.size() > MaxUndo)
        {
            m_undoStack.erase(m_undoStack.begin());
        }
    }

    void EditorLayer::RestoreSnapshot(const AnimationEditSnapshot& snapshot)
    {
        m_state.project.skeleton = snapshot.skeleton;
        m_state.project.clips = snapshot.clips;
        m_state.activeClip = snapshot.activeClip;
        m_state.selectedBone = snapshot.selectedBone;
        m_state.selectedKeyFrame = snapshot.selectedKeyFrame;
        m_state.currentTime = snapshot.currentTime;
        m_state.packageIdleClipIndex = snapshot.packageIdleClipIndex;
        m_state.packageWalkingClipIndex = snapshot.packageWalkingClipIndex;
        m_state.packageAttackClipIndex1 = snapshot.packageAttackClipIndex1;
        m_state.packageAttackClipIndex2 = snapshot.packageAttackClipIndex2;
        m_state.packageIdleClipName = snapshot.packageIdleClipName;
        m_state.packageWalkingClipName = snapshot.packageWalkingClipName;
        m_state.packageAttackClipName1 = snapshot.packageAttackClipName1;
        m_state.packageAttackClipName2 = snapshot.packageAttackClipName2;
        m_state.project.skeleton.UpdateGlobalTransforms();
    }

    void EditorLayer::ApplyAnimationCommand()
    {
        const std::string commandText = m_state.animationCommandText.data();
        const AnimationCommandParseResult parseResult = ParseAnimationCommand(commandText);
        m_state.lastCommandSummary = parseResult.summary;

        if (parseResult.recognized)
        {
            m_state.logger.Info(parseResult.summary);
        }
        else
        {
            m_state.logger.Warning(parseResult.summary);
        }

        for (const std::string& warning : parseResult.warnings)
        {
            m_state.logger.Warning(warning);
        }

        if (!parseResult.recognized)
        {
            return;
        }

        std::string fallbackClipName = "Generated_Animation";
        switch (parseResult.command.action)
        {
        case ActionType::Idle:
            fallbackClipName = "Idle_Generated";
            break;
        case ActionType::Walk:
            fallbackClipName = "Walking_Generated";
            break;
        case ActionType::Attack:
            fallbackClipName = "Frog_Attack_Generated";
            break;
        default:
            fallbackClipName = "Generated_Animation";
            break;
        }

        GeneratePresetFromCommand(parseResult.command, fallbackClipName);
    }

    void EditorLayer::GenerateFrogAttackPreset()
    {
        AnimationCommand command;
        command.creature = CreatureType::Frog;
        command.action = ActionType::Attack;
        command.rawText = "frog attack";
        command.normalizedText = "frog attack";
        m_state.lastCommandSummary = "Generating frog attack preset.";
        GeneratePresetFromCommand(command, "Frog_Attack_Generated");
    }

    void EditorLayer::GenerateIdlePreset()
    {
        AnimationCommand command;
        command.action = ActionType::Idle;
        command.rawText = "idle";
        command.normalizedText = "idle";
        m_state.lastCommandSummary = "Generating idle preset.";
        GeneratePresetFromCommand(command, "Idle_Generated");
    }

    void EditorLayer::GenerateWalkingPreset()
    {
        AnimationCommand command;
        command.action = ActionType::Walk;
        command.rawText = "walking";
        command.normalizedText = "walking";
        m_state.lastCommandSummary = "Generating walking preset.";
        GeneratePresetFromCommand(command, "Walking_Generated");
    }

    bool EditorLayer::GeneratePresetFromCommand(const Homec::Animation::AnimationCommand& command, const std::string& fallbackClipName)
    {
        GeneratedAnimationResult result = Homec::Animation::GeneratePresetClip(
            m_state.project.skeleton,
            command,
            ResolveGeneratedClipName(fallbackClipName));

        m_state.lastCommandSummary = result.summary;
        for (const std::string& warning : result.warnings)
        {
            m_state.logger.Warning(warning);
        }

        if (!result.succeeded)
        {
            m_state.logger.Warning(result.summary);
            return false;
        }

        PushUndoSnapshot();
        CommitGeneratedClip(result);

        switch (command.action)
        {
        case ActionType::Idle:
            m_state.packageIdleClipIndex = m_state.activeClip;
            m_state.packageIdleClipName = result.clip.name;
            break;
        case ActionType::Walk:
            m_state.packageWalkingClipIndex = m_state.activeClip;
            m_state.packageWalkingClipName = result.clip.name;
            break;
        case ActionType::Attack:
            if (m_state.packageAttackClipIndex1 < 0 || m_state.packageAttackClipName1 == result.clip.name)
            {
                m_state.packageAttackClipIndex1 = m_state.activeClip;
                m_state.packageAttackClipName1 = result.clip.name;
            }
            else
            {
                m_state.packageAttackClipIndex2 = m_state.activeClip;
                m_state.packageAttackClipName2 = result.clip.name;
            }
            break;
        default:
            break;
        }

        return true;
    }

    void EditorLayer::CommitGeneratedClip(const Homec::Animation::GeneratedAnimationResult& result)
    {
        m_state.project.clips.push_back(result.clip);
        m_state.activeClip = static_cast<int>(m_state.project.clips.size()) - 1;
        m_state.fps = result.fps;
        m_state.timelineStartFrame = result.startFrame;
        m_state.timelineEndFrame = result.endFrame;
        m_state.currentTime = static_cast<float>((std::max)(1, result.startFrame) - 1) / (std::max)(1.0f, result.fps);
        m_state.selectedKeyFrame = result.startFrame;
        m_state.playing = true;

        AnimationSampler::ApplyPose(
            m_state.project.skeleton,
            AnimationSampler::Sample(m_state.project.skeleton, m_state.project.clips[m_state.activeClip], m_state.currentTime));

        std::string roleLog = "Detected roles:";
        for (const BoneRoleMatch& match : result.detectedRoles.matches)
        {
            roleLog += " ";
            roleLog += ToString(match.role);
            roleLog += "=";
            roleLog += match.boneName;
            roleLog += " (" + match.matchedKeyword + ")";
        }
        if (result.detectedRoles.matches.empty())
        {
            roleLog += " none";
        }
        m_state.logger.Info(roleLog);

        std::string animatedBonesLog = "Animated bones:";
        if (result.animatedBoneNames.empty())
        {
            animatedBonesLog += " none";
        }
        else
        {
            for (const std::string& boneName : result.animatedBoneNames)
            {
                animatedBonesLog += " ";
                animatedBonesLog += boneName;
            }
        }
        m_state.logger.Info(animatedBonesLog);
        m_state.logger.Info(result.summary + " Clip: " + result.clip.name + ".");
    }

    std::string EditorLayer::ResolveGeneratedClipName(const std::string& fallbackClipName) const
    {
        std::string clipName = m_state.generatedClipName.data();
        clipName.erase(clipName.begin(), std::find_if(clipName.begin(), clipName.end(), [](unsigned char ch)
        {
            return !std::isspace(ch);
        }));
        clipName.erase(std::find_if(clipName.rbegin(), clipName.rend(), [](unsigned char ch)
        {
            return !std::isspace(ch);
        }).base(), clipName.end());
        return clipName.empty() ? fallbackClipName : clipName;
    }

    void EditorLayer::ClearPromptFields()
    {
        m_state.animationCommandText[0] = '\0';
        m_state.lastCommandSummary.clear();
    }

    void EditorLayer::Undo()
    {
        if (m_undoStack.empty())
        {
            return;
        }

        AnimationEditSnapshot redo;
        redo.skeleton = m_state.project.skeleton;
        redo.clips = m_state.project.clips;
        redo.activeClip = m_state.activeClip;
        redo.selectedBone = m_state.selectedBone;
        redo.selectedKeyFrame = m_state.selectedKeyFrame;
        redo.currentTime = m_state.currentTime;
        redo.packageIdleClipIndex = m_state.packageIdleClipIndex;
        redo.packageWalkingClipIndex = m_state.packageWalkingClipIndex;
        redo.packageAttackClipIndex1 = m_state.packageAttackClipIndex1;
        redo.packageAttackClipIndex2 = m_state.packageAttackClipIndex2;
        redo.packageIdleClipName = m_state.packageIdleClipName;
        redo.packageWalkingClipName = m_state.packageWalkingClipName;
        redo.packageAttackClipName1 = m_state.packageAttackClipName1;
        redo.packageAttackClipName2 = m_state.packageAttackClipName2;
        m_redoStack.push_back(std::move(redo));

        const AnimationEditSnapshot snapshot = m_undoStack.back();
        m_undoStack.pop_back();
        RestoreSnapshot(snapshot);
        m_state.logger.Info("Undo.");
    }

    void EditorLayer::Redo()
    {
        if (m_redoStack.empty())
        {
            return;
        }

        AnimationEditSnapshot undo;
        undo.skeleton = m_state.project.skeleton;
        undo.clips = m_state.project.clips;
        undo.activeClip = m_state.activeClip;
        undo.selectedBone = m_state.selectedBone;
        undo.selectedKeyFrame = m_state.selectedKeyFrame;
        undo.currentTime = m_state.currentTime;
        undo.packageIdleClipIndex = m_state.packageIdleClipIndex;
        undo.packageWalkingClipIndex = m_state.packageWalkingClipIndex;
        undo.packageAttackClipIndex1 = m_state.packageAttackClipIndex1;
        undo.packageAttackClipIndex2 = m_state.packageAttackClipIndex2;
        undo.packageIdleClipName = m_state.packageIdleClipName;
        undo.packageWalkingClipName = m_state.packageWalkingClipName;
        undo.packageAttackClipName1 = m_state.packageAttackClipName1;
        undo.packageAttackClipName2 = m_state.packageAttackClipName2;
        m_undoStack.push_back(std::move(undo));

        const AnimationEditSnapshot snapshot = m_redoStack.back();
        m_redoStack.pop_back();
        RestoreSnapshot(snapshot);
        m_state.logger.Info("Redo.");
    }

    void EditorLayer::HandleShortcuts()
    {
        const ImGuiIO& io = ImGui::GetIO();
        if (io.WantTextInput || !io.KeyCtrl)
        {
            return;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Z))
        {
            Undo();
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Y))
        {
            Redo();
        }
    }

    void EditorLayer::UpdatePlayback(float deltaSeconds)
    {
        if (!m_state.playing || m_state.activeClip < 0)
        {
            return;
        }
        AnimationClip& clip = m_state.project.clips[m_state.activeClip];
        m_state.currentTime += deltaSeconds;
        const float startTime = static_cast<float>((std::max)(1, m_state.timelineStartFrame) - 1) / (std::max)(1.0f, m_state.fps);
        const float endTime = static_cast<float>((std::max)(m_state.timelineStartFrame, m_state.timelineEndFrame) - 1) / (std::max)(1.0f, m_state.fps);
        if (m_state.currentTime < startTime)
        {
            m_state.currentTime = startTime;
        }
        if (clip.durationSeconds > 0.0f && m_state.currentTime > endTime)
        {
            m_state.currentTime = startTime;
        }
        AnimationSampler::ApplyPose(m_state.project.skeleton, AnimationSampler::Sample(m_state.project.skeleton, clip, m_state.currentTime));
    }
}
