<p align="center">
  <img src="docs/images/overview.png" alt="Meshlens showing a model with its overview panel" width="100%">
</p>

<p align="center">
  <a href="https://github.com/PphotonN/Meshlens/releases/latest"><b>Download for Windows</b></a>
  &nbsp;·&nbsp; <a href="README.uk.md">Українською</a>
  &nbsp;·&nbsp; <a href="CHANGELOG.md">What's new</a>
</p>

# Meshlens

**A fast 3D model viewer for Windows, with thumbnails in Explorer.** Made to check a game asset at a glance: every parameter of the model, its object hierarchy, materials, UVs, animations and blend shapes, and the problems that usually show up only in the engine.

## What it does

- **Opens the game formats**, through [Assimp](https://github.com/assimp/assimp): FBX, glTF/GLB, OBJ, DAE, 3DS, STL, PLY, 3MF, X, MS3D, MD2/MD3/MD5, MDL, SMD, B3D, LWO, ASE, AC, OFF, IQM, X3D, PMX and more.
- **Fly through the model as in Unity's Scene view**: hold the right mouse button to look around, WASD to move, Q / E down / up, Shift faster, the wheel sets the speed. Handy for big scenes and interiors, where orbiting around the centre doesn't get you anywhere.
- **Thumbnails in Explorer** for all these formats, drawn with the model's textures. Uninstalling gives back the thumbnails of whatever program had them before.
- **Transform as Unity will import it** at the top of Overview (FBX): Position, Rotation and Scale of the prefab root, or of the selected object, exactly as Unity's Inspector shows them — File Scale, axis conversion, left-handed mirroring, pivots, the first animation frame, even the familiar −89.98° — plus a verdict: a rotated or scaled root, objects with Rotation X ±90° (export without Apply Transform), mirrored objects. Checked against Unity 2022.3 on 166 objects from 14 FBX files.
- **Overview** with what you check most often: tris, verts, faces in the file (quads and n-gons), meshes, materials, textures, bones, animations, blend shapes, dimensions in real units, and checks:
  inside-out meshes, normals against their faces, zero normals, mirrored scale, missing textures, meshes without UVs, more than 4 bone influences, degenerate triangles, UVs outside 0–1.
- **Hierarchy**: the node tree (mesh, bone, camera, light), transforms, metadata and user properties.
- **Meshes**: a sortable table, vertex attributes, UV sets, bones and blend shapes of each mesh.
- **Materials**: PBR parameters, texture slots with previews, every raw property, a texture viewer with channels. Clicking a material briefly highlights every mesh that uses it.
- **UV**: the unwrap over any texture of the model or a UV checker (256 to 4K, labelled cells), RGBA / R / G / B / A channels, crisp texels when zoomed in, u/v and texel under the cursor. *Textures from: Auto / UV0 / UV1 / UV2…* picks the UV set the textures use, for files where the base colour is not on the first set.
- **Animation**: clips, timeline, speed, skeleton, blend shape sliders.
- **Rendering**: PBR with image-based lighting (prefiltered studio environment, GGX), soft shadows and the Khronos PBR Neutral tone mapper, so colours stay as authored, as in Unity. Back faces are highlighted in red, so flipped normals are visible at once. The selection gets a silhouette outline.
- **View modes** one click away: Wireframe, Matcap, Base Color, Render, plus Normals, UV Checker and Vertex Color, and a wireframe overlay on top of any of them.
- **Windows 11 look**: the system accent colour and light or dark theme, English or Ukrainian, units as in the file or mm / cm / m / in. The window opens centred the first time and then where you left it, always inside the screen.

| | |
|---|---|
| ![UV editor with the unwrap over the texture](docs/images/uv.png) | ![Matcap with wireframe overlay and the selection outline](docs/images/meshes.png) |
| **UV.** The unwrap over the texture, islands filled, texels crisp when zoomed in. | **Meshes.** Matcap with the wire overlay; the selected mesh gets an outline. |
| ![An inside-out cube shown in red with the checks listing it](docs/images/checks.png) | |
| **Checks.** An inside-out mesh is red in the viewport and named in the checks. | |

## Install

Download `Meshlens-Setup-1.0.0.exe` from [Releases](https://github.com/PphotonN/Meshlens/releases/latest) and run it.

- It installs for your account only, without administrator rights, into `%LOCALAPPDATA%\Programs\Meshlens`.
- It registers the Explorer thumbnails (you can untick them) and *Open with → Meshlens*, and adds a Start menu shortcut.
- It asks whether to open 3D files in Meshlens by default (also in the viewer: ⚙ → *Make Meshlens the default…*). Windows lets a program take only the formats nobody chose yet; for formats you gave to another program, Settings → Default apps opens on Meshlens's page, where you confirm. Uninstalling gives those formats back.
- Explorer is never restarted. Thumbnails that Windows has already cached refresh as Windows renews its cache.
- The installer is not signed yet, so Windows SmartScreen may warn the first time: choose *More info → Run anyway*.
- To open models with a double click: right-click a file → *Open with* → *Meshlens* → *Always*. Windows does not let programs make themselves the default.

Remove it in **Settings → Apps → Meshlens**.

## Controls

| Action | Key / mouse |
|---|---|
| Orbit / pan / zoom | Left drag / middle drag or Ctrl + left drag / wheel |
| Fly, as in Unity | Hold right button: mouse looks, WASD move, Q / E down / up, Shift faster, wheel changes the speed |
| Frame selection / everything | F, double-click |
| Rotate the light | Shift + left drag |
| Modes: Wireframe, Matcap, Base Color, Render, Normals, UV Checker, Vertex Color | 1–7 |
| Wire overlay, Backfaces, Bones, Normals, Grid, Shadows | W, K, B, N, G, T |
| Clear selection / close the expanded UV editor | Esc |
| Play / pause | Space |
| Previous / next file in the folder | ← → |
| Open | Ctrl+O or drop a file |

## Build

Visual Studio 2022 with *Desktop development with C++*. The libraries (Assimp 6.0.2, GLFW 3.4, Dear ImGui docking, stb) are downloaded by CMake on the first build, at pinned versions with checked hashes.

```powershell
.\Build.cmd             # build\Release\Meshlens.exe and MeshlensThumb.dll
.\Build.cmd installer   # dist\installer\Meshlens-Setup-<version>.exe
```

The installer is compiled with the C# compiler that ships with Windows, so nothing else is needed. `Meshlens-Setup-<version>.exe /S` installs silently; `/D=<folder>`, `/NOTHUMBS` and `/NOLAUNCH` change the defaults, `/DEFAULT` also makes Meshlens the default viewer.

Layout: `src/core` import and image decoding, `src/viewer` the application (GLFW, OpenGL 3.3, Dear ImGui), `src/thumb` the Explorer thumbnail provider (`IThumbnailProvider` with a CPU rasteriser), `installer` the setup.

## Limits

- Current `.blend` files and USD are not supported (Assimp cannot read them). Export to FBX or glTF.
- BC6H / BC7 textures are decoded on the GPU only, so thumbnails show such materials without them.
- When a file does not state its up axis, it is guessed from the format; it can be set in the settings.

## License

Meshlens is free software under the [GNU General Public License v3.0](LICENSE). The libraries it uses are listed with their licenses in [THIRD-PARTY-NOTICES.txt](THIRD-PARTY-NOTICES.txt).

Models in the screenshots: *Fox* by PixelMannen (CC0) with rigging by tomkranis (CC BY 4.0), *Cesium Man* by Cesium (CC BY 4.0), both from the [Khronos glTF Sample Assets](https://github.com/KhronosGroup/glTF-Sample-Assets).
