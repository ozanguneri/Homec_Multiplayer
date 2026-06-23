#pragma once

#include "Animation/AnimationClip.h"
#include "Effects/CharacterEffectPaintPanel.h"
#include "Import/IModelImporter.h"
#include "Import/ImportSettings.h"
#include "Rendering/AnimationViewport.h"
#include "Rendering/WeaponEffectPreview.h"
#include "Utils/Logger.h"

#include <d3d11.h>

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace Homec::Animation
{
    struct AnimationCommand;
    struct GeneratedAnimationResult;
}

namespace Homec::Animation::Editor
{
    enum class EditorWorkspaceMode
    {
        StartupChoice,
        Animation,
        WeaponEffect
    };

    struct AnimationEditSnapshot
    {
        Skeleton skeleton;
        std::vector<AnimationClip> clips;
        int activeClip = -1;
        int selectedBone = -1;
        int selectedKeyFrame = -1;
        float currentTime = 0.0f;
        int packageIdleClipIndex = -1;
        int packageWalkingClipIndex = -1;
        int packageAttackClipIndex1 = -1;
        int packageAttackClipIndex2 = -1;
        std::string packageIdleClipName;
        std::string packageWalkingClipName;
        std::string packageAttackClipName1;
        std::string packageAttackClipName2;
    };

    struct EditorState
    {
        AnimationProject project;
        Import::ImportSettings importSettings;
        Logger logger;
        int selectedBone = -1;
        int selectedMesh = -1;
        int activeClip = -1;
        float currentTime = 0.0f;
        float fps = 30.0f;
        int timelineStartFrame = 1;
        int timelineEndFrame = 100;
        int markerStep = 5;
        int selectedKeyFrame = -1;
        std::vector<int> markedFrames;
        bool playing = false;
        bool showMesh = false;
        bool showGrid = true;
        bool showSkeleton = true;
        bool showBoneNames = false;
        std::array<char, 256> animationCommandText{};
        std::array<char, 128> generatedClipName{};
        std::string lastCommandSummary;
        EditorWorkspaceMode workspaceMode = EditorWorkspaceMode::StartupChoice;
        int packageIdleClipIndex = -1;
        int packageWalkingClipIndex = -1;
        int packageAttackClipIndex1 = -1;
        int packageAttackClipIndex2 = -1;
        std::string packageIdleClipName;
        std::string packageWalkingClipName;
        std::string packageAttackClipName1;
        std::string packageAttackClipName2;
    };

    class EditorLayer
    {
    public:
        EditorLayer();
        bool InitializeD3D(ID3D11Device* device, ID3D11DeviceContext* context);
        void Draw(float deltaSeconds);

    private:
        void DrawMenuBar();
        void DrawDockspace();
        void DrawStartupModeChooser();
        void DrawAnimationWorkspace(float deltaSeconds);
        void DrawWeaponEffectWorkspace(float deltaSeconds);
        void DrawWeaponEffectPreviewLauncher();
        void SetWorkspaceMode(EditorWorkspaceMode mode);
        void OpenFbx();
        void ExportAnimation();
        void ExportMonsterPackage();
        void ExportTPoseModel();
        void NewClip();
        void AddKeyframe();
        void DeleteKeyframe();
        void PushUndoSnapshot();
        void RestoreSnapshot(const AnimationEditSnapshot& snapshot);
        void ApplyAnimationCommand();
        void GenerateFrogAttackPreset();
        void GenerateIdlePreset();
        void GenerateWalkingPreset();
        bool GeneratePresetFromCommand(const Homec::Animation::AnimationCommand& command, const std::string& fallbackClipName);
        void CommitGeneratedClip(const Homec::Animation::GeneratedAnimationResult& result);
        std::string ResolveGeneratedClipName(const std::string& fallbackClipName) const;
        void ClearPromptFields();
        void Undo();
        void Redo();
        void HandleShortcuts();
        void UpdatePlayback(float deltaSeconds);

        EditorState m_state;
        std::vector<AnimationEditSnapshot> m_undoStack;
        std::vector<AnimationEditSnapshot> m_redoStack;
        std::unique_ptr<Import::IModelImporter> m_importer;
        Rendering::AnimationViewport m_viewport;
        Rendering::WeaponEffectPreview m_weaponEffectPreview;
        Effects::CharacterEffectPaintPanel m_characterEffectPaintPanel;
    };
}
