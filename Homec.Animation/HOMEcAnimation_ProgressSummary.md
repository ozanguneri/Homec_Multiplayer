# Homec.Animation Progress Summary

This document summarizes the current state of the `Homec.Animation` editor project and the changes made so far.

## Project Integration

- Added new C++ project: `Homec.Animation`.
- Added `Homec.Animation` to `HomecPhysicsEngine.sln`.
- Output executable is built into the shared solution folders:
  - `x64/Debug/Homec.Animation.exe`
  - `x64/Release/Homec.Animation.exe`
- Uses existing vendored Dear ImGui from `Homec.TerrainEditor/ThirdParty/imgui`.
- Uses Assimp from the repo vcpkg setup for FBX import.
- Autodesk FBX SDK importer is still a stub; Assimp is the active importer.

## Editor UI

- Added Win32 + DirectX11 + Dear ImGui app shell.
- Added fixed editor layout because the vendored ImGui build does not include docking:
  - Scene Hierarchy
  - Viewport
  - Inspector
  - Timeline
  - Console
- Fixed overlapping UI panels by assigning deterministic panel positions and sizes.
- Added top menu bar:
  - File: Open FBX, Save Animation, Export Animation, Exit
  - View: Reset Camera, Show Mesh, Show Skeleton, Show Grid, Show Bone Names
  - Animation: New Clip, Duplicate Clip, Delete Clip, Bake Clip placeholder

## FBX Import

- Implemented importer abstraction with `IModelImporter`.
- Implemented Assimp importer for:
  - Mesh vertices and indices
  - Materials and diffuse texture path discovery
  - Missing texture reporting
  - Skeleton/armature hierarchy
  - Skin bones
  - Bone inverse bind matrices
  - Vertex bone IDs and weights
  - Existing animation clips
- Added import settings:
  - `unitScale`
  - `convertToLeftHanded`
  - `flipUVs`
  - `applyPreRotation`
  - `globalScale`
- Added logging for import summary:
  - mesh count
  - scene node count
  - skin bone count
  - clip count

## Rig and Viewport

- Fixed rig visibility when FBX contains skin bones.
- Separated actual skinning matrices from debug rig drawing.
- Rig debug drawing now uses FBX node global transform positions for correct placement.
- Fixed viewport frame recentering while editing bones by using bind-pose/model bounds for camera framing.
- Removed unwanted black helper/root/debug artifacts:
  - dummy/importer/root helper nodes are not drawn
  - only real skin bones are drawn
  - black outline strokes were removed
  - mesh wire/debug overlay was removed
- Normal viewport defaults to rig-only view.
- Mesh drawing is OFF by default and can be enabled from `View > Show Mesh`.
- Skeleton drawing shows only green bone lines and joints, with selected bone highlighted in orange.

## Timeline and Animation Authoring

- Timeline is frame-based.
- `Start:` and `Stop:` integer inputs define the editable frame range.
- Example: `Start: 1`, `Stop: 100` creates a 100-frame timeline.
- `Build Frames` rebuilds the timeline frame ticks.
- Clicking a frame selects that frame only.
- `Add Keyframe` stores the current full rig pose at the selected frame.
- `Add Keyframe` no longer requires a pre-existing animation clip.
- If there is no active clip, `Add Keyframe` automatically creates `NewClip`.
- `Delete Keyframe` removes key data at the selected frame across the rig.
- Existing keyframes are shown in yellow.
- The selected frame is shown in red.
- Playback loops inside the configured `Start` to `Stop` frame range.

## Bone Editing

- Bones can be selected in the viewport.
- When a frame/keyframe is selected, dragging a bone in the viewport edits the pose at that frame.
- Mouse dragging was corrected so the bone follows the mouse direction in screen space.
- Dragging a bone updates the active clip key data for the selected frame.
- Rig pose is updated in viewport while editing.

## Undo / Redo

- Added animation edit undo/redo:
  - `Ctrl+Z` undo
  - `Ctrl+Y` redo
- Undo/redo covers:
  - Add Keyframe
  - Delete Keyframe
  - Bone drag edits in the viewport
- Snapshots store:
  - skeleton pose
  - animation clips
  - active clip
  - selected bone
  - selected frame
  - current time
- Undo stack is limited to 100 snapshots.

## Export

- Added JSON animation export for debugging.
- Custom format proposal exists:
  - `.hcanim` for animation clips
  - `.hcskel` for skeleton data
  - `.hcmodel` for model references later
- Binary export is not implemented yet.

## Current Known Limitations

- Viewport rendering is still an ImGui debug renderer, not the final Homec.Renderer integrated preview.
- Mesh rendering is intentionally disabled by default because the current debug mesh path can visually clutter rig-only editing.
- No ImGuizmo integration yet.
- Bone editing currently uses simple screen-space translation.
- Rotation and scale gizmo editing are not implemented yet.
- No proper keyframe curve editor yet.
- No animation clip naming UI yet beyond default `NewClip`.
- Autodesk FBX SDK importer is not implemented.

## Build Status

Last verified:

- `Homec.Animation` Debug x64 builds successfully.
- `Homec.Animation` Release x64 builds successfully.

