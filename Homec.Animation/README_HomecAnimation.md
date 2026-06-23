# Homec.Animation

Homec.Animation is a native C++/DirectX11/Dear ImGui animation editor for rigged model inspection and first-pass skeletal animation authoring.

## How to build

Open `HomecPhysicsEngine.sln` in Visual Studio and build `Homec.Animation` for `x64 Debug` or `x64 Release`. The executable is emitted to the solution-level `x64/<Configuration>/` folder.

## Required dependencies

- Dear ImGui from `Homec.TerrainEditor/ThirdParty/imgui`
- DirectX 11 and Windows SDK
- Assimp from the repo vcpkg manifest
- Autodesk FBX SDK is not required for version 1; `FbxImporter` is a stub and the default importer is Assimp.

## How to open FBX

Run `Homec.Animation.exe`, choose `File > Open FBX`, and select a `.fbx` file. The importer also has extension hooks for `.dae`, `.gltf`, and `.glb`.

## Expected Blender FBX export settings

- Select the armature and mesh before export.
- Apply transforms before export when needed.
- Disable Add Leaf Bones if possible.
- Enable Bake Animation when exporting existing actions.
- Keep scale consistent, preferably `1.0`.
- The default import settings convert to a left-handed coordinate system and flip UVs to match the DirectX renderer path.

## Known limitations

- Autodesk FBX SDK support is not compiled in yet; Assimp is used.
- The viewport currently uses an editor debug projection over ImGui draw lists. It is structured so a Homec.Renderer or GPU skinned viewport can replace it.
- CPU pose sampling and key authoring are implemented; full material/shader preview is a roadmap item.
- Transform gizmos are only available after adding ImGuizmo.

## Custom format proposal

- `.hcanim`: animation clips, initially JSON for debugging and later binary.
- `.hcskel`: reusable skeleton data.
- `.hcmodel`: mesh metadata that can reference skeletons and animation clips.

## Roadmap

- IK/FK controls
- Animation layers
- Root motion extraction
- Foot locking
- Retargeting
- Animation blending preview
- Additive animations
- Event markers, such as attack hit frame and footstep frame
- Binary `.hcanim` export
- Integration with `Homec.ModelEditor`
- Direct preview through the in-game shader/material pipeline
