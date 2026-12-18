#pragma once
#include "Scene.h"

namespace ml {

// Order matters: shader uses the same numbers.
enum ShadeMode { Shade_Render, Shade_Matcap, Shade_Color, Shade_Normals, Shade_UVChecker, Shade_VertexColor, Shade_Wire, Shade_Count };

struct RenderSettings {
    int mode = Shade_Render;
    bool wireframe = false;
    bool skeleton = false;
    bool normals = false;
    bool grid = true;
    bool backfaces = true;      // highlight back faces (flipped normals) in red
    bool shadows = true;
    bool bbox = false;
    bool lightBackground = false;
    float exposure = 1.0f;
    float lightYaw = 0.6f;      // radians
    int checkerRes = 1024;      // UV checker texture resolution
    int uvSet = -1;             // UV set used for textures: -1 as in the file, otherwise 0..7
    int zUpOverride = -1;       // -1 auto, 0 Y-up, 1 Z-up
    float accent[3] = {0.30f, 0.62f, 1.0f};
    int flashMaterial = -1;     // meshes of this material are highlighted ...
    float flashAlpha = 0;       // ... with this strength (fades out after a click in Materials)
    float uiScale = 1.f;
};

struct Camera {
    vec3 target{0, 0, 0};
    float yaw = 0.7f, pitch = 0.35f, dist = 5;
    float fov = 0.75f;          // radians (vertical)
    vec3 eye() const;
    mat4 view() const;
    void frame(const Box& b);
};

enum ShadeIcon { Icon_Wire, Icon_Matcap, Icon_Color, Icon_Render, Icon_Count };

class Renderer {
public:
    bool init();
    void shutdown();
    // vp: viewport in framebuffer pixels (x, y from bottom-left, w, h)
    void draw(Model* m, const Camera& cam, int vpx, int vpy, int vpw, int vph, const RenderSettings& s,
              int selectedNode, int selectedMesh);
    mat4 rootCorrection(const Model* m, const RenderSettings& s) const;
    Box renderBounds(const Model* m, const RenderSettings& s) const;
    unsigned checkerTexture(int res);
    unsigned icon(int i) const { return icons_[i]; }

private:
    void buildEnvironment();
    void drawMeshes(Model& m, const mat4& C, const mat4& V, const mat4& P, const RenderSettings& s, bool blendPass);
    void drawShadowMap(Model& m, const mat4& C, const mat4& lightVP);
    void drawLines(const std::vector<float>& data, const mat4& VP, float width, bool depth);
    void drawSelection(Model& m, const mat4& C, const mat4& VP, int vx, int vy, int vw, int vh,
                       const std::vector<std::pair<int, int>>& sel, const RenderSettings& s, float fill = 0.06f, float alpha = 1.f);
    unsigned prog_ = 0, depthProg_ = 0, flatProg_ = 0, lineProg_ = 0, bgProg_ = 0, groundProg_ = 0, outlineProg_ = 0;
    unsigned shadowFbo_ = 0, shadowTex_ = 0;
    int shadowSize_ = 2048;
    unsigned white_ = 0, flatNormal_ = 0, checker_ = 0;
    int checkerRes_ = 0;
    unsigned envCube_ = 0, irrCube_ = 0, specCube_ = 0, matcap_ = 0;
    unsigned icons_[Icon_Count] = {};
    unsigned maskFbo_ = 0, maskTex_ = 0, maskDepth_ = 0;
    int maskW_ = 0, maskH_ = 0;
    unsigned emptyVao_ = 0, lineVao_ = 0, lineVbo_ = 0;
    mat4 lightVP_;
    vec3 lightDir_;
};

} // namespace ml
