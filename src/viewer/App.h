#pragma once
#include "Scene.h"
#include "Renderer.h"
#include <future>
#include <memory>
#include <string>
#include <vector>

struct GLFWwindow;

namespace ml {

// Keys 1..7 in this order; the first four are the sphere buttons of the toolbar.
inline const int kModeByKey[7] = {Shade_Wire, Shade_Matcap, Shade_Color, Shade_Render, Shade_Normals, Shade_UVChecker, Shade_VertexColor};
const char* ModeName(int mode);

struct App {
    GLFWwindow* window = nullptr;
    std::unique_ptr<Model> model;
    std::future<std::unique_ptr<Model>> loading;
    std::wstring loadingPath;
    std::string loadError;
    double loadStarted = 0;

    Renderer renderer;
    Camera cam;
    RenderSettings rs;
    AnimState anim;
    bool poseDirty = false;

    int selNode = -1, selMesh = -1, selMaterial = -1;
    bool openSettings = false;     // screenshots: open the settings popup
    bool flying = false;           // right mouse button held in the viewport: fly like Unity's Scene view
    float flySpeed = 1.f;          // multiplier, changed with the wheel while flying
    int matFlash = -1;             // material highlighted in the viewport after a click in Materials
    double matFlashT = 0;          // ImGui time of that click; < 0 holds the highlight (screenshots)
    int viewTexture = -1;          // texture viewer window
    int texChannel = 0;            // texture viewer: 0 RGBA, 1 RGB, 2 R, 3 G, 4 B, 5 A
    // UV editor
    int uvMesh = -1, uvChannel = 0, uvBackground = -2; // -2 auto (material base), -1 none, -3 checker
    int uvView = 1;                // displayed channels, as texChannel
    bool uvAllOfMaterial = false;  // draw every mesh that shares the material
    bool uvExpanded = false;       // editor fills the viewport
    float uvWireAlpha = 0.9f, uvTexDim = 0.8f;
    bool uvFill = true;            // translucent fill of UV islands
    float uvZoom = 1, uvPanX = 0, uvPanY = 0;
    int focusTab = 0;              // request to focus a panel tab (Overview at start)

    // viewport rectangle in ImGui (window) coordinates
    float vpX = 0, vpY = 0, vpW = 1, vpH = 1;
    bool vpHovered = false;

    void open(const std::wstring& path);
    void openDialog();
    void openSibling(int dir);
    void pollLoading();
    void frameSelection();
    void setClip(int clip);
    bool isLoading() const { return loading.valid(); }
};

// accent: system accent colour (linear 0..1 sRGB values), light: system app theme is light
void SetupStyle(float scale, const float accent[3], bool light);
void DrawUI(App& app);

} // namespace ml
