# Changelog

## 1.0.0 (2026-12-18)

The first public release of Meshlens.

### Viewer
- Opens FBX, glTF/GLB, OBJ, DAE, 3DS, STL, PLY, 3MF and the other formats Assimp reads.
- Overview, Hierarchy, Meshes, Materials, UV and Animation panels; checks for inside-out meshes, bad normals, mirrored scale, missing textures, missing UVs, too many bone influences, degenerate triangles and UVs outside 0–1.
- PBR rendering with image-based lighting, soft shadows and the Khronos PBR Neutral tone mapper; back faces in red; silhouette outline for the selection; clicking a material highlights its meshes.
- View modes Wireframe, Matcap, Base Color, Render, Normals, UV Checker, Vertex Color, and a wireframe overlay.
- Default viewer: Setup asks for it, and the settings menu has a button with the current state (formats that open in Meshlens). Free formats are taken directly; the rest go through Settings → Default apps, where Meshlens is listed with its Capabilities.
- UV editor: unwrap over any texture or a UV checker (256–4K), channels, choice of the UV set the textures use.
- Animation clips, skeleton and blend shape sliders.
- Transform · Unity at the top of Overview: the prefab root's (or the selected object's) Position / Rotation / Scale as Unity's Inspector will show them, with a verdict on rotated or scaled roots and Blender-style ±90° objects.
- Exact FBX transforms: Pre/Post Rotation, pivots and Geometric Transform are applied as in the FBX SDK, so 3ds Max exports no longer lie on their side. Pivot helper nodes are hidden in the hierarchy.
- Fly mode as in Unity's Scene view: hold the right button, WASD / Q / E, Shift, wheel for speed. Panning is on the middle button (or Ctrl + left).
- English and Ukrainian; units as in the file or mm / cm / m / in; system accent colour and theme; the window remembers its place and stays on screen.

### Windows
- Explorer thumbnails for every supported format; the previous thumbnail handler comes back on uninstall.
- Per-user installer without administrator rights, with an entry in Settings → Apps; Explorer is never restarted.
