# Meshlens — notes for coding agents

- Code: `src/core` (Assimp import, image decoding), `src/viewer` (GLFW + OpenGL 3.3 + Dear ImGui), `src/thumb` (COM `IThumbnailProvider`, CPU rasteriser), `installer/Setup.cs` (setup and, with `/define:UNINSTALLER`, Uninstall.exe). UI design: Windows 11 Fluent, system accent colour.
- UI text: sentences in Ukrainian and English through `Tr("uk", "en")` (`src/viewer/Lang.h`); technical terms as in DCC tools (Tris, Verts, Base Color, Blend Shapes). Ukrainian is the default.
- Version: only `project(Meshlens VERSION x.y.z)` in `CMakeLists.txt`. Record changes in `CHANGELOG.md` and the state in the "Поточний стан" section of `README.uk.md`.
- Dependencies are pinned in `CMakeLists.txt` (URL + SHA-256). A local copy in `third_party/<name>` (git-ignored) is used instead when present. `third_party/glad` is generated code kept in git.
- Build: `Build.cmd` (or `build.ps1`); installer: `Build.cmd installer`. Do not commit `build/`, `dist/`, `obj/`, `test_models/`.
- Headless screenshots for checking UI: `build\Release\Meshlens.exe <model> --size 1500 900 --shot out.png --ops "dark;lang=1;tab=4;mode=4;mesh=0"` (`mode` is the 1–7 key; other ops: `uvbig`, `uvbg`, `uvview`, `uvset`, `chk`, `lighttheme`, `units`, `node`, `anim`, `t`, `yaw`, `pitch`, `matflash`, `settings`). Thumbnails: `MeshlensThumbTest <model> <out.png> [size]`. Unity transforms: `Meshlens.exe --unity-dump <model.fbx> <out.txt>` (same lines as an editor script that walks the imported prefab, so the two can be diffed; the math lives in `ComputeUnityImport` in Scene.cpp).
- Never restart Explorer (it breaks virtual desktops and desktop replacements such as Prostir+). Thumbnail handler registration is announced with `SHChangeNotify` only.
- Inside a packaged app such as the Claude desktop app, HKCU and `%LOCALAPPDATA%` are a private copy: run the installer and registry checks from a real terminal, not from the app's own processes. Ask the user to close Meshlens before installing over it.
- Colour reference is Unity (sRGB textures, PBR Neutral), not Blender's AgX view.
