# TODO: Animation Prompt and Creature Preset System

Goal: Add a first-pass prompt-driven animation generator for `Homec.Animation`, focused on MMO creature animation authoring. The first target use case is loading a creature such as a frog and typing a command like:

```text
kurbağa saldırı animasyonu yap
```

The tool should generate a usable starting animation clip with rig + mesh preview, then allow manual cleanup in the existing timeline/viewport editor.

## Design Direction

Do not try to build a full AI system in the first version. Implement a rule/preset based command system that can later be replaced or extended with an AI service.

Initial architecture:

```text
AnimationPromptPanel
AnimationCommandParser
AnimationAutoRigger
CreatureAnimationPresets
  FrogAttackPreset
  QuadrupedAttackPreset
  IdlePreset
  HitReactPreset
  DeathPreset
```

## UI Tasks

- Add a prompt input panel, probably in the left panel below Scene Hierarchy or in the Timeline panel.
- Add text input:

```text
Animation Command:
```

- Add buttons:
  - `Apply Command`
  - `Clear`
  - `Generate Frog Attack`
  - `Generate Idle`
- Add a generated clip name field.
- Show parser result in the console/log panel.
- Show warnings when required bone roles cannot be found.

## Command Parser

Create a simple command parser that recognizes Turkish and English keywords.

Initial Turkish keywords:

- `kurbağa`
- `saldırı`
- `animasyon`
- `zıpla`
- `idle`
- `bekleme`
- `hasar`
- `öl`

Initial English keywords:

- `frog`
- `attack`
- `animation`
- `jump`
- `idle`
- `hit`
- `death`

Example mapping:

```text
"kurbağa saldırı animasyonu yap" -> CreatureType::Frog + ActionType::Attack
"frog attack" -> CreatureType::Frog + ActionType::Attack
"idle animasyonu yap" -> ActionType::Idle
```

## Bone Role Mapping

The generator should not rely only on exact bone names. Add a bone role detection layer.

Suggested roles:

```cpp
enum class BoneRole
{
    Root,
    Body,
    Spine,
    Head,
    Jaw,
    Tongue,
    LeftFrontLeg,
    RightFrontLeg,
    LeftBackLeg,
    RightBackLeg,
    LeftFoot,
    RightFoot,
    Tail
};
```

Auto-detect roles from bone names using lowercase keyword matching.

Example keywords:

- Root: `root`, `origin`, `pelvis`
- Body/Spine: `body`, `spine`, `chest`, `torso`
- Head: `head`, `neck`
- Jaw: `jaw`, `mouth`
- Tongue: `tongue`
- Left front leg: `lf`, `front_l`, `leftfront`, `foreleg_l`, `arm_l`
- Right front leg: `rf`, `front_r`, `rightfront`, `foreleg_r`, `arm_r`
- Left back leg: `lb`, `back_l`, `hind_l`, `leg_l`, `thigh_l`
- Right back leg: `rb`, `back_r`, `hind_r`, `leg_r`, `thigh_r`

If auto detection is weak, add a manual role mapping UI later.

## Frog Attack Preset

Create a generated animation clip, for example `Frog_Attack_Generated`.

Default frame range:

```text
Start: 1
Stop: 40
FPS: 30
```

Suggested key poses:

- Frame 1: bind/current idle pose
- Frame 8: crouch / anticipation
  - body/root moves slightly down/back
  - back legs bend/compress
  - head pulls slightly back
- Frame 15: launch/attack
  - body/root moves forward/up
  - head moves forward
  - front legs extend
- Frame 22: hit pose
  - head/body most forward
  - optional jaw/tongue forward if bones exist
- Frame 32: recovery
  - body/root returns back
  - legs relax
- Frame 40: return to idle/bind

For version 1, use translation offsets only. Rotation support can be added after the generated motion feels stable.

## Idle Preset

Create a simple breathing/idle clip.

Default frame range:

```text
Start: 1
Stop: 60
FPS: 30
```

Suggested keys:

- Frame 1: bind/current pose
- Frame 30: body/head slightly up
- Frame 60: return to frame 1

## Integration Rules

- Generated animation should use the existing timeline/keyframe system.
- If no active clip exists, create one automatically.
- Generated keys should be full-rig keyframes where appropriate.
- Do not break manual editing.
- Undo/redo must work for generated animation:
  - push one undo snapshot before generating the preset
  - generation should undo as a single operation
- Log exactly what roles were detected and which bones were animated.

## Safety Rules

- Keep offsets small and relative to skeleton size.
- Clamp generated motion like viewport bone dragging does.
- Never move bones to extreme positions.
- If required bones are missing, generate a partial animation and log warnings.
- Do not modify the source FBX.

## Files To Add

Suggested new files:

```text
src/Animation/AnimationCommand.h
src/Animation/AnimationCommand.cpp
src/Animation/BoneRoleMapper.h
src/Animation/BoneRoleMapper.cpp
src/Animation/CreatureAnimationPresets.h
src/Animation/CreatureAnimationPresets.cpp
src/Animation/FrogAttackPreset.h
src/Animation/FrogAttackPreset.cpp
src/AnimationPromptPanel.h
src/AnimationPromptPanel.cpp
```

## First Implementation Steps

1. Add `AnimationPromptPanel`.
2. Add prompt input string to `EditorState`.
3. Add `Apply Command` button.
4. Add parser that detects frog attack.
5. Add bone role mapper.
6. Add `GenerateFrogAttackPreset`.
7. Use existing `AnimationClip`, `BoneTrack`, `VectorKey`, `QuatKey`, and `scaleKeys`.
8. Push undo snapshot before generation.
9. Auto-play generated clip after generation.
10. Verify mesh + rig preview does not explode.

## Acceptance Criteria

- Load a frog-like rigged FBX.
- Type:

```text
kurbağa saldırı animasyonu yap
```

- Click `Apply Command`.
- Tool creates a new attack clip.
- Timeline shows generated keyframes.
- Press Play and see a simple attack motion.
- User can manually refine the generated keyframes.
- Ctrl+Z removes the generated animation in one undo step.

