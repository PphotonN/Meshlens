#include "Version.h"
#include "App.h"
#include "Assoc.h"
#include <glad/glad.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <assimp/scene.h>
#include <filesystem>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <set>

namespace fs = std::filesystem;

namespace ml {

// Segoe Fluent Icons (merged into the UI font)
#define ICON_OPEN "\xEE\xA3\xA5"
#define ICON_SETTINGS "\xEE\x9C\x93"
#define ICON_FIT "\xEE\xA6\xA6"
#define ICON_EXPAND "\xEE\x9D\x80"
#define ICON_PLAY "\xEE\x9D\xA8"
#define ICON_PAUSE "\xEE\x9D\xA9"

// ------------------------------------------------------------------ style
static ImVec4 kAccent(0.30f, 0.62f, 1.f, 1.f);
static ImVec4 kAccentText(0.f, 0.f, 0.f, 1.f);   // readable text on an accent fill
static ImVec4 kRed(0.95f, 0.36f, 0.33f, 1.f);
static ImVec4 kYellow(0.95f, 0.78f, 0.30f, 1.f);
static ImVec4 kBlue(0.45f, 0.70f, 0.98f, 1.f);
static ImVec4 kGreen(0.45f, 0.85f, 0.55f, 1.f);
static ImVec4 kDim(0.62f, 0.62f, 0.64f, 1.f);
static ImVec4 kBone(0.40f, 0.88f, 0.72f, 1.f);
static bool gLight = false;
int gLang = 0;   // 0 Українська, 1 English
int gUnits = 0;  // 0 as in file, 1 mm, 2 cm, 3 m, 4 in

const char* ModeName(int mode) {
    switch (mode) {
    case Shade_Wire: return "Wireframe";
    case Shade_Matcap: return "Matcap";
    case Shade_Color: return "Base Color";
    case Shade_Render: return "Render";
    case Shade_Normals: return "Normals";
    case Shade_UVChecker: return "UV Checker";
    case Shade_VertexColor: return "Vertex Color";
    }
    return "?";
}

static ImVec4 A(const ImVec4& c, float a) { return ImVec4(c.x, c.y, c.z, a); }

// Windows 11 look: neutral greys, thin borders, system accent for selection and active state.
void SetupStyle(float scale, const float accent[3], bool light) {
    gLight = light;
    kAccent = ImVec4(accent[0], accent[1], accent[2], 1);
    float lum = 0.2126f * accent[0] + 0.7152f * accent[1] + 0.0722f * accent[2];
    kAccentText = lum > 0.45f ? ImVec4(0.05f, 0.05f, 0.06f, 1) : ImVec4(1, 1, 1, 1);
    if (light) {
        kRed = ImVec4(0.77f, 0.17f, 0.11f, 1); kYellow = ImVec4(0.62f, 0.42f, 0.0f, 1);
        kBlue = ImVec4(0.0f, 0.37f, 0.72f, 1); kGreen = ImVec4(0.06f, 0.48f, 0.06f, 1);
        kDim = ImVec4(0.38f, 0.38f, 0.40f, 1); kBone = ImVec4(0.0f, 0.50f, 0.40f, 1);
    } else {
        kRed = ImVec4(1.0f, 0.45f, 0.42f, 1); kYellow = ImVec4(0.99f, 0.80f, 0.35f, 1);
        kBlue = ImVec4(0.50f, 0.74f, 1.0f, 1); kGreen = ImVec4(0.42f, 0.86f, 0.52f, 1);
        kDim = ImVec4(0.62f, 0.62f, 0.64f, 1); kBone = ImVec4(0.40f, 0.88f, 0.72f, 1);
    }
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle();
    if (light) ImGui::StyleColorsLight(); else ImGui::StyleColorsDark();
    s.FontSizeBase = 15.f;
    s.FontScaleDpi = scale;
    s.WindowRounding = 8; s.ChildRounding = 6; s.FrameRounding = 4; s.PopupRounding = 8;
    s.ScrollbarRounding = 8; s.GrabRounding = 4; s.TabRounding = 4;
    s.WindowBorderSize = 0; s.ChildBorderSize = 1; s.FrameBorderSize = 1; s.PopupBorderSize = 1; s.TabBorderSize = 0;
    s.WindowPadding = ImVec2(12, 10); s.FramePadding = ImVec2(9, 5); s.ItemSpacing = ImVec2(8, 6); s.ItemInnerSpacing = ImVec2(6, 4);
    s.CellPadding = ImVec2(6, 4); s.IndentSpacing = 16; s.ScrollbarSize = 11; s.GrabMinSize = 10;
    s.TabBarBorderSize = 1; s.TabBarOverlineSize = 2; s.DockingSeparatorSize = 1;
    s.SeparatorTextBorderSize = 1; s.SeparatorTextPadding = ImVec2(0, 4);
    s.WindowMenuButtonPosition = ImGuiDir_None;

    ImVec4* c = s.Colors;
    ImVec4 bg, panel, ctl, ctlHover, ctlActive, border, text, sel;
    if (light) {
        bg = ImVec4(0.953f, 0.953f, 0.953f, 1); panel = ImVec4(0.984f, 0.984f, 0.984f, 1);
        ctl = ImVec4(1, 1, 1, 1); ctlHover = ImVec4(0.965f, 0.965f, 0.965f, 1); ctlActive = ImVec4(0.94f, 0.94f, 0.94f, 1);
        border = ImVec4(0, 0, 0, 0.10f); text = ImVec4(0.105f, 0.105f, 0.105f, 1);
    } else {
        bg = ImVec4(0.125f, 0.125f, 0.125f, 1); panel = ImVec4(0.153f, 0.153f, 0.153f, 1);
        ctl = ImVec4(0.215f, 0.215f, 0.215f, 1); ctlHover = ImVec4(0.245f, 0.245f, 0.245f, 1); ctlActive = ImVec4(0.19f, 0.19f, 0.19f, 1);
        border = ImVec4(1, 1, 1, 0.075f); text = ImVec4(1, 1, 1, 0.95f);
    }
    sel = A(kAccent, light ? 0.22f : 0.30f);
    c[ImGuiCol_Text] = text;
    c[ImGuiCol_TextDisabled] = kDim;
    c[ImGuiCol_WindowBg] = panel; c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0); c[ImGuiCol_PopupBg] = light ? ImVec4(0.99f, 0.99f, 0.99f, 0.98f) : ImVec4(0.17f, 0.17f, 0.17f, 0.98f);
    c[ImGuiCol_Border] = border; c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = ctl; c[ImGuiCol_FrameBgHovered] = ctlHover; c[ImGuiCol_FrameBgActive] = ctlActive;
    c[ImGuiCol_TitleBg] = bg; c[ImGuiCol_TitleBgActive] = bg; c[ImGuiCol_TitleBgCollapsed] = bg; c[ImGuiCol_MenuBarBg] = bg;
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = light ? ImVec4(0, 0, 0, 0.25f) : ImVec4(1, 1, 1, 0.22f);
    c[ImGuiCol_ScrollbarGrabHovered] = light ? ImVec4(0, 0, 0, 0.38f) : ImVec4(1, 1, 1, 0.34f);
    c[ImGuiCol_ScrollbarGrabActive] = light ? ImVec4(0, 0, 0, 0.5f) : ImVec4(1, 1, 1, 0.45f);
    c[ImGuiCol_CheckMark] = kAccentText; c[ImGuiCol_SliderGrab] = kAccent; c[ImGuiCol_SliderGrabActive] = A(kAccent, 0.85f);
    c[ImGuiCol_Button] = ctl; c[ImGuiCol_ButtonHovered] = ctlHover; c[ImGuiCol_ButtonActive] = ctlActive;
    c[ImGuiCol_Header] = sel; c[ImGuiCol_HeaderHovered] = light ? ImVec4(0, 0, 0, 0.045f) : ImVec4(1, 1, 1, 0.06f);
    c[ImGuiCol_HeaderActive] = A(kAccent, light ? 0.30f : 0.40f);
    c[ImGuiCol_Separator] = border; c[ImGuiCol_SeparatorHovered] = A(kAccent, 0.6f); c[ImGuiCol_SeparatorActive] = kAccent;
    c[ImGuiCol_ResizeGrip] = ImVec4(0, 0, 0, 0); c[ImGuiCol_ResizeGripHovered] = A(kAccent, 0.5f); c[ImGuiCol_ResizeGripActive] = kAccent;
    c[ImGuiCol_Tab] = panel; c[ImGuiCol_TabHovered] = ctlHover; c[ImGuiCol_TabSelected] = panel;
    c[ImGuiCol_TabSelectedOverline] = kAccent; c[ImGuiCol_TabDimmed] = panel; c[ImGuiCol_TabDimmedSelected] = panel;
    c[ImGuiCol_TabDimmedSelectedOverline] = kAccent;
    c[ImGuiCol_DockingPreview] = A(kAccent, 0.5f); c[ImGuiCol_DockingEmptyBg] = bg;
    c[ImGuiCol_TableHeaderBg] = light ? ImVec4(0.93f, 0.93f, 0.93f, 1) : ImVec4(0.19f, 0.19f, 0.19f, 1);
    c[ImGuiCol_TableRowBgAlt] = light ? ImVec4(0, 0, 0, 0.025f) : ImVec4(1, 1, 1, 0.025f);
    c[ImGuiCol_TableBorderLight] = border; c[ImGuiCol_TableBorderStrong] = border;
    c[ImGuiCol_TextSelectedBg] = A(kAccent, 0.35f);
    c[ImGuiCol_NavCursor] = kAccent;
    c[ImGuiCol_PlotHistogram] = kAccent;
    s.ScaleAllSizes(scale);
}

// ------------------------------------------------------------------ helpers
static std::string Fmt(const char* f, ...) {
    char buf[512];
    va_list a;
    va_start(a, f);
    vsnprintf(buf, sizeof buf, f, a);
    va_end(a);
    return buf;
}

static std::string G(double v) {
    if (std::fabs(v) < 1e-9) v = 0;
    return Fmt("%.4g", v);
}

static float Em(float k) { return ImGui::GetFontSize() * k; }

static void Row(const char* label, const std::string& value, const ImVec4* col = nullptr) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextDisabled("%s", label);
    ImGui::TableNextColumn();
    ImGui::PushTextWrapPos(0);
    if (col) ImGui::TextColored(*col, "%s", value.c_str());
    else ImGui::TextUnformatted(value.c_str());
    ImGui::PopTextWrapPos();
}

// Two-column property table; the label column follows the panel width.
static bool BeginProps(const char* id) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp)) return false;
    float w = std::clamp(ImGui::GetContentRegionAvail().x * 0.42f, Em(6.5f), Em(11.f));
    ImGui::TableSetupColumn("k", ImGuiTableColumnFlags_WidthFixed, w);
    ImGui::TableSetupColumn("v", ImGuiTableColumnFlags_WidthStretch);
    return true;
}

static void Tip(const char* tip) {
    if (tip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tip);
}

static void PushAccentButton() {
    ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, A(kAccent, 0.88f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, A(kAccent, 0.75f));
    ImGui::PushStyleColor(ImGuiCol_Text, kAccentText);
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
}

static bool ToggleButton(const char* label, bool* v, const char* tip) {
    bool on = *v;
    if (on) PushAccentButton();
    bool pressed = ImGui::Button(label);
    if (on) ImGui::PopStyleColor(5);
    if (pressed) *v = !*v;
    Tip(tip);
    return pressed;
}

// Segmented choice: a row of buttons, one active.
static bool Segmented(const char* id, int* v, const char* const* items, int n, const char* const* tips = nullptr) {
    bool changed = false;
    ImGui::PushID(id);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2, 0));
    for (int i = 0; i < n; ++i) {
        if (i) ImGui::SameLine();
        bool on = *v == i;
        if (on) PushAccentButton();
        if (ImGui::Button(items[i])) { *v = i; changed = true; }
        if (on) ImGui::PopStyleColor(5);
        if (tips) Tip(tips[i]);
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    return changed;
}

// SameLine only when an item with this label still fits on the current row.
static void SameLineIfFits(const char* label) {
    float w = ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2;
    float right = ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + w;
    if (right <= ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x) ImGui::SameLine();
}

static ImTextureID TexId(unsigned gl) { return (ImTextureID)(intptr_t)gl; }

static void DrawAlphaChecker(ImDrawList* dl, ImVec2 a, ImVec2 b, float cell) {
    ImU32 c0 = gLight ? IM_COL32(236, 236, 236, 255) : IM_COL32(58, 58, 60, 255);
    ImU32 c1 = gLight ? IM_COL32(214, 214, 214, 255) : IM_COL32(80, 80, 84, 255);
    dl->AddRectFilled(a, b, c0);
    dl->PushClipRect(a, b, true);
    ImVec2 ca = dl->GetClipRectMin(), cb = dl->GetClipRectMax();
    int x0 = std::max(0, (int)((ca.x - a.x) / cell)), y0 = std::max(0, (int)((ca.y - a.y) / cell));
    int nx = std::min((int)((b.x - a.x) / cell) + 1, (int)((cb.x - a.x) / cell) + 1);
    int ny = std::min((int)((b.y - a.y) / cell) + 1, (int)((cb.y - a.y) / cell) + 1);
    if ((size_t)(nx - x0) * (ny - y0) < 40000)
        for (int y = y0; y < ny; ++y)
            for (int x = x0 + ((x0 + y) & 1); x < nx; x += 2)
                dl->AddRectFilled(ImVec2(a.x + x * cell, a.y + y * cell), ImVec2(a.x + (x + 1) * cell, a.y + (y + 1) * cell), c1);
    dl->PopClipRect();
}

// Texture drawn with a channel swizzle (0 RGBA, 1 RGB, 2 R, 3 G, 4 B, 5 A) and optional nearest filtering.
struct SwizzleCmd { unsigned tex; int channel; int nearest; };
static GLint gSavedSwizzle[4], gSavedMag;
static unsigned gSavedTex;
static void CbSwizzleSet(const ImDrawList*, const ImDrawCmd* cmd) {
    const SwizzleCmd* s = (const SwizzleCmd*)cmd->UserCallbackData;
    glBindTexture(GL_TEXTURE_2D, s->tex);
    gSavedTex = s->tex;
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, gSavedSwizzle);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, &gSavedMag);
    GLint sw[4] = {gSavedSwizzle[0], gSavedSwizzle[1], gSavedSwizzle[2], gSavedSwizzle[3]};
    auto ch = [&](int i) { return gSavedSwizzle[i]; };
    switch (s->channel) {
    case 1: sw[3] = GL_ONE; break;
    case 2: sw[0] = sw[1] = sw[2] = ch(0); sw[3] = GL_ONE; break;
    case 3: sw[0] = sw[1] = sw[2] = ch(1); sw[3] = GL_ONE; break;
    case 4: sw[0] = sw[1] = sw[2] = ch(2); sw[3] = GL_ONE; break;
    case 5: sw[0] = sw[1] = sw[2] = ch(3); sw[3] = GL_ONE; break;
    default: break;
    }
    glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, sw);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, s->nearest ? GL_NEAREST : GL_LINEAR);
}
static void CbSwizzleReset(const ImDrawList*, const ImDrawCmd*) {
    glBindTexture(GL_TEXTURE_2D, gSavedTex);
    glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, gSavedSwizzle);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, gSavedMag);
}
static void AddImageView(ImDrawList* dl, unsigned tex, ImVec2 a, ImVec2 b, int channel, bool nearest, ImU32 tint = IM_COL32_WHITE) {
    SwizzleCmd cmd{tex, channel, nearest ? 1 : 0};
    dl->AddCallback(CbSwizzleSet, &cmd, sizeof cmd);
    dl->AddImage(TexId(tex), a, b, ImVec2(0, 0), ImVec2(1, 1), tint);
    dl->AddCallback(CbSwizzleReset, nullptr);
}

static const char* kChannelNames[] = {"RGBA", "RGB", "R", "G", "B", "A"};
static const char* const* ChannelTips() {
    static const char* t[6];
    const char* v[] = {Tr("Колір із прозорістю на шахівниці", "Colour with alpha over a checkerboard"), Tr("Колір без альфи", "Colour without alpha"), Tr("Червоний канал", "Red channel"), Tr("Зелений канал", "Green channel"),
                                     Tr("Синій канал", "Blue channel"), Tr("Альфа-канал", "Alpha channel")};
    for (int i = 0; i < 6; ++i) t[i] = v[i];
    return t;
}

static std::string FileName(const std::string& ref) {
    std::string s = ref;
    size_t p = s.find_last_of("/\\");
    return p == std::string::npos ? s : s.substr(p + 1);
}

static std::string TexLabel(const TextureRecord& t) {
    if (t.embedded) return t.ref[0] == '*' ? "embedded " + t.ref : FileName(t.ref) + " (embedded)";
    return FileName(t.ref);
}

static std::string MetaValue(const aiMetadataEntry& e) {
    switch (e.mType) {
    case AI_BOOL: return *(bool*)e.mData ? "true" : "false";
    case AI_INT32: return std::to_string(*(int32_t*)e.mData);
    case AI_UINT64: return std::to_string(*(uint64_t*)e.mData);
    case AI_FLOAT: return G(*(float*)e.mData);
    case AI_DOUBLE: return G(*(double*)e.mData);
    case AI_AISTRING: return ((aiString*)e.mData)->C_Str();
    case AI_AIVECTOR3D: { auto* v = (aiVector3D*)e.mData; return G(v->x) + ", " + G(v->y) + ", " + G(v->z); }
    case AI_AIMETADATA: return "{…}";
    case AI_INT64: return std::to_string(*(int64_t*)e.mData);
    case AI_UINT32: return std::to_string(*(uint32_t*)e.mData);
    default: return "?";
    }
}

static void MetadataTable(const aiMetadata* md, const char* id) {
    if (!md || !md->mNumProperties) { ImGui::TextDisabled(Tr("немає", "none")); return; }
    if (ImGui::BeginTable(id, 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV)) {
        for (unsigned i = 0; i < md->mNumProperties; ++i) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextDisabled("%s", md->mKeys[i].C_Str());
            ImGui::TableNextColumn(); ImGui::TextWrapped("%s", MetaValue(md->mValues[i]).c_str());
        }
        ImGui::EndTable();
    }
}

// Centimetres per model unit: FBX states it, glTF is metres by spec; for other formats
// 1 unit = 1 m is assumed (Unity's convention), *assumed tells the caller.
static double CmPerUnit(const Model& m, bool* assumed) {
    *assumed = false;
    if (m.unitScale > 0) return m.unitScale;
    if (m.imp.formatName.find("glTF") != std::string::npos) return 100;
    *assumed = true;
    return 100;
}

static std::string SizeStr(const Model& m, vec3 s) {
    bool assumed = false;
    double cm = CmPerUnit(m, &assumed);
    static const char* names[] = {"", " mm", " cm", " m", " in"};
    static const double cmPer[] = {0, 0.1, 1, 100, 2.54};
    if (gUnits >= 1 && gUnits <= 4) {
        double k = cm / cmPer[gUnits];
        std::string r = G(s.x * k) + " × " + G(s.y * k) + " × " + G(s.z * k) + names[gUnits];
        if (assumed) r += Tr(" (1 unit = 1 m?)", " (1 unit = 1 m?)");
        return r;
    }
    // as in file
    std::string u;
    if (!assumed) {
        if (std::fabs(cm - 1) < 1e-6) u = " cm";
        else if (std::fabs(cm - 100) < 1e-4) u = " m";
        else if (std::fabs(cm - 0.1) < 1e-6) u = " mm";
        else if (std::fabs(cm - 2.54) < 1e-4) u = " in";
        else u = " (×" + G(cm) + " cm)";
    } else u = Tr(" units", " units");
    return G(s.x) + " × " + G(s.y) + " × " + G(s.z) + u;
}

static std::string Dims(const Model& m, const Box& b) { return SizeStr(m, b.size()); }

static const char* NoModel() { return Tr("Модель не відкрита", "No model open"); }

// ------------------------------------------------------------------ overview
static void StatCard(const char* label, const std::string& value) {
    ImGui::TextDisabled("%s", label);
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.4f);
    ImGui::TextUnformatted(value.c_str());
    ImGui::PopFont();
}

// ------------------------------------------------------------------ Unity transform
static std::string UF(float v) {
    if (std::fabs(v) < 5e-6f) v = 0;
    std::string s = Fmt("%.6g", v);
    return s == "-0" ? "0" : s;
}

static bool Near(float a, float b, float eps) { return std::fabs(a - b) <= eps; }

static void XyzRow(const char* label, const aiVector3D& v, bool flag) {
    static const ImVec4 axisCol[3] = {ImVec4(0.93f, 0.36f, 0.36f, 1), ImVec4(0.45f, 0.80f, 0.35f, 1), ImVec4(0.38f, 0.60f, 0.98f, 1)};
    static const char* axis[3] = {"X", "Y", "Z"};
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextDisabled("%s", label);
    for (int i = 0; i < 3; ++i) {
        ImGui::TableNextColumn();
        ImGui::TextColored(axisCol[i], "%s", axis[i]);
        ImGui::SameLine(0, Em(0.35f));
        std::string t = UF(v[i]);
        if (flag) ImGui::TextColored(kYellow, "%s", t.c_str());
        else ImGui::TextUnformatted(t.c_str());
    }
}

static void UnityTransformSection(App& app, const Model& m) {
    static const Model* cachedFor = nullptr;
    static std::wstring cachedPath;
    static UnityImport u;
    if (cachedFor != &m || cachedPath != m.path) { u = ComputeUnityImport(m, 1 << 20); cachedFor = &m; cachedPath = m.path; }

    ImGui::SeparatorText("Transform · Unity");
    if (!u.supported) {
        ImGui::TextDisabled(Tr("Трансформи як у Unity рахуються для FBX.", "Unity transforms are computed for FBX."));
        ImGui::Spacing();
        return;
    }
    // The selected object, else the prefab root.
    const UnityXform* x = &u.items[0];
    if (app.selNode >= 0)
        for (auto& it : u.items) if (it.node == app.selNode) { x = &it; break; }
    bool isRoot = x == &u.items[0];
    ImGui::TextUnformatted(x->name.c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%s", isRoot ? Tr("· корінь префаба", "· prefab root") : Tr("· вибраний об'єкт", "· selected object"));

    bool rotOff = !(Near(x->rot.x, 0, 0.01f) && Near(x->rot.y, 0, 0.01f) && Near(x->rot.z, 0, 0.01f));
    bool scaleOff = !(Near(x->scale.x, 1, 1e-4f) && Near(x->scale.y, 1, 1e-4f) && Near(x->scale.z, 1, 1e-4f));
    if (ImGui::BeginTable("unityxf", 4, ImGuiTableFlags_SizingStretchSame)) {
        ImGui::TableSetupColumn("k", ImGuiTableColumnFlags_WidthFixed, Em(5.2f));
        XyzRow("Position", x->pos, false);
        XyzRow("Rotation", x->rot, isRoot && rotOff);
        XyzRow("Scale", x->scale, isRoot && scaleOff);
        ImGui::EndTable();
    }

    // Verdict for the whole file.
    const UnityXform& root = u.items[0];
    bool rootRot = !(Near(root.rot.x, 0, 0.01f) && Near(root.rot.y, 0, 0.01f) && Near(root.rot.z, 0, 0.01f));
    bool rootScale = !(Near(root.scale.x, 1, 1e-4f) && Near(root.scale.y, 1, 1e-4f) && Near(root.scale.z, 1, 1e-4f));
    int scaled = 0, mirrored = 0, axisFix = 0;
    float scaleExample = 1;
    for (size_t i = 1; i < u.items.size(); ++i) {
        const UnityXform& it = u.items[i];
        const NodeData& n = m.nodes[it.node];
        if (n.isBone || n.camera >= 0 || n.light >= 0) continue;
        if (it.scale.x < 0 || it.scale.y < 0 || it.scale.z < 0) ++mirrored;
        else if (!(Near(it.scale.x, 1, 1e-4f) && Near(it.scale.y, 1, 1e-4f) && Near(it.scale.z, 1, 1e-4f))) { if (!scaled) scaleExample = it.scale.x; ++scaled; }
        if (!n.meshes.empty() && Near(std::fabs(it.rot.x), 90, 0.05f) && Near(it.rot.y, 0, 0.05f) && Near(it.rot.z, 0, 0.05f)) ++axisFix;
    }
    bool clean = !rootRot && !rootScale && !mirrored && !axisFix;   // a scaled child is normal, only reported
    if (clean)
        ImGui::TextColored(kGreen, "%s", Tr("✓ Unity отримає модель без зайвого повороту й масштабу", "✓ Unity will get the model with no extra rotation or scale"));
    if (rootRot) {
        std::string t = Tr("Корінь у Unity повернуто: ", "The root is rotated in Unity: ") + UF(root.rot.x) + " / " + UF(root.rot.y) + " / " + UF(root.rot.z) + "°. " +
                        Tr("Експортуйте з Apply Transform (Blender) або увімкніть Bake Axis Conversion в Unity.", "Export with Apply Transform (Blender) or turn on Bake Axis Conversion in Unity.");
        ImGui::PushTextWrapPos(0); ImGui::TextColored(kYellow, "● %s", t.c_str()); ImGui::PopTextWrapPos();
    }
    if (rootScale) {
        std::string t = Tr("Scale кореня ", "Root Scale ") + UF(root.scale.x) + " " + UF(root.scale.y) + " " + UF(root.scale.z) +
                        Tr(": одиниці експорту не збігаються з Unity (Apply Scalings → FBX All у Blender).", ": the export units do not match Unity (Apply Scalings → FBX All in Blender).");
        ImGui::PushTextWrapPos(0); ImGui::TextColored(kYellow, "● %s", t.c_str()); ImGui::PopTextWrapPos();
    }
    if (axisFix) {
        std::string t = std::to_string(axisFix) + Tr(" об'єкт(ів) з Rotation X ±90°: типова ознака експорту без Apply Transform.", " object(s) with Rotation X ±90°: the usual sign of an export without Apply Transform.");
        ImGui::PushTextWrapPos(0); ImGui::TextColored(kYellow, "● %s", t.c_str()); ImGui::PopTextWrapPos();
    }
    if (scaled) {
        std::string t = std::to_string(scaled) + Tr(" об'єкт(ів) зі Scale ≠ 1 (напр. ", " object(s) with Scale ≠ 1 (e.g. ") + UF(scaleExample) + ").";
        ImGui::PushTextWrapPos(0); ImGui::TextColored(kBlue, "● %s", t.c_str()); ImGui::PopTextWrapPos();
    }
    if (mirrored) {
        std::string t = std::to_string(mirrored) + Tr(" об'єкт(ів) з від'ємним Scale (дзеркальні).", " object(s) with negative Scale (mirrored).");
        ImGui::PushTextWrapPos(0); ImGui::TextColored(kYellow, "● %s", t.c_str()); ImGui::PopTextWrapPos();
    }
    std::string units;
    double cm = u.fileScale * 100;
    if (std::fabs(cm - 1) < 1e-6) units = "cm";
    else if (std::fabs(cm - 100) < 1e-4) units = "m";
    else if (std::fabs(cm - 0.1) < 1e-6) units = "mm";
    else if (std::fabs(cm - 2.54) < 1e-4) units = "inch";
    else if (std::fabs(cm - 30.48) < 1e-3) units = "ft";
    std::string info = "File Scale " + UF((float)u.fileScale) + (units.empty() ? "" : " (" + units + ")");
    if (u.axisConverted) info += Tr(" · файл не Y-up, Unity повертає об'єкти верхнього рівня", " · the file is not Y-up, Unity rotates the top-level objects");
    ImGui::PushTextWrapPos(0); ImGui::TextDisabled("%s", info.c_str()); ImGui::PopTextWrapPos();
    ImGui::Spacing();
}

static void PanelOverview(App& app) {
    Model* m = app.model.get();
    if (!m) {
        ImGui::Spacing();
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.3f);
        ImGui::TextUnformatted("Meshlens");
        ImGui::PopFont();
        ImGui::TextWrapped(Tr("Перетягніть файл моделі у вікно або натисніть Ctrl+O.", "Drop a model file into the window or press Ctrl+O."));
        ImGui::Spacing();
        PushAccentButton();
        if (ImGui::Button((std::string(ICON_OPEN) + Tr("  Відкрити модель…", "  Open Model…")).c_str())) app.openDialog();
        ImGui::PopStyleColor(5);
        ImGui::Spacing();
        ImGui::TextDisabled(Tr("Підтримувані формати:", "Supported formats:"));
        static std::string exts;
        if (exts.empty()) {
            exts = SupportedExtensionList();
            std::string out;
            for (char ch : exts) { if (ch == '*') continue; out += ch == ';' ? ' ' : ch; }
            exts = out;
        }
        ImGui::PushTextWrapPos(0);
        ImGui::TextDisabled("%s", exts.c_str());
        ImGui::PopTextWrapPos();
        return;
    }
    std::string fname = fs::path(m->path).filename().u8string();
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.2f);
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(fname.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    ImGui::TextDisabled(Tr("%s · %s · %.2f с", "%s · %s · %.2f s"), m->imp.formatName.c_str(), HumanBytes((double)m->fileSize).c_str(), m->imp.loadSeconds);
    if (!m->generator.empty()) { ImGui::PushTextWrapPos(0); ImGui::TextDisabled("Generator: %s", m->generator.c_str()); ImGui::PopTextWrapPos(); }
    ImGui::Spacing();
    UnityTransformSection(app, *m);

    int cols = ImGui::GetContentRegionAvail().x > Em(24) ? 3 : 2;
    if (ImGui::BeginTable("cards", cols, ImGuiTableFlags_SizingStretchSame)) {
        const SourceStats& src = m->imp.source;
        auto cell = [&](const char* l, const std::string& v) { ImGui::TableNextColumn(); StatCard(l, v); ImGui::Spacing(); };
        cell("Tris", HumanCount(m->totalTris));
        cell("Verts", HumanCount(m->totalVerts));
        cell("Faces", HumanCount(src.faces));
        cell("Meshes", std::to_string(m->meshes.size()));
        cell("Materials", std::to_string(m->materials.size()));
        size_t found = m->textures.size() - m->missingTextures;
        cell("Textures", m->missingTextures ? Fmt("%zu / %zu", found, m->textures.size()) : std::to_string(m->textures.size()));
        cell("Bones", std::to_string(m->bones));
        cell("Animations", std::to_string(m->anims.size()));
        cell("Blend Shapes", std::to_string(m->totalMorphs));
        ImGui::EndTable();
        if (src.quads || src.ngons) ImGui::TextDisabled(Tr("У файлі: Quads %s · N-gons %s", "In file: Quads %s · N-gons %s"), HumanCount(src.quads).c_str(), HumanCount(src.ngons).c_str());
    }
    ImGui::Spacing();
    if (BeginProps("ovr")) {
        Row("Dimensions", Dims(*m, m->bounds));
        bool z = app.rs.zUpOverride >= 0 ? app.rs.zUpOverride == 1 : m->zUp;
        Row("Up Axis", std::string(z ? "Z" : "Y") + (app.rs.zUpOverride < 0 ? Tr(" (авто)", " (auto)") : ""));
        Row("Nodes", std::to_string(m->visibleNodes));
        ImGui::EndTable();
    }

    ImGui::Spacing();
    ImGui::SeparatorText(Tr("Перевірки", "Checks"));
    if (m->warnings.empty()) {
        ImGui::TextColored(kGreen, "✓"); ImGui::SameLine();
        ImGui::TextUnformatted(Tr("Проблем не знайдено", "No issues found"));
    }
    for (auto& w : m->warnings) {
        const ImVec4& col = w.level == 2 ? kRed : w.level == 1 ? kYellow : kBlue;
        ImGui::TextColored(col, w.level == 2 ? "●" : w.level == 1 ? "▲" : "ℹ");
        ImGui::SameLine();
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(w.str().c_str());
        ImGui::PopTextWrapPos();
    }
    if (m->flippedFaces && !app.rs.backfaces) {
        if (ImGui::SmallButton(Tr("Підсвітити Backfaces", "Highlight Backfaces"))) app.rs.backfaces = true;
    }
}

// ------------------------------------------------------------------ hierarchy
static const char* NodeGlyph(const NodeData& n) {
    if (n.isBone) return "◆";
    if (!n.meshes.empty()) return "■";
    if (n.camera >= 0) return "◉";
    if (n.light >= 0) return "✦";
    return "○";
}

static void NodeTree(App& app, int idx) {
    Model& m = *app.model;
    const NodeData& n = m.nodes[idx];
    ImGuiTreeNodeFlags fl = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (n.viewChildren.empty()) fl |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
    if (app.selNode == idx) fl |= ImGuiTreeNodeFlags_Selected;
    if (n.viewDepth < 2) fl |= ImGuiTreeNodeFlags_DefaultOpen;
    ImVec4 col = n.isBone ? kBone : !n.meshes.empty() ? ImGui::GetStyleColorVec4(ImGuiCol_Text) : kDim;
    ImGui::PushStyleColor(ImGuiCol_Text, col);
    std::string label = std::string(NodeGlyph(n)) + "  " + (n.name.empty() ? Tr("(без імені)", "(unnamed)") : n.name);
    bool open = ImGui::TreeNodeEx((void*)(intptr_t)idx, fl, "%s", label.c_str());
    ImGui::PopStyleColor();
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) { app.selNode = idx; app.selMesh = -1; }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) { app.selNode = idx; app.selMesh = -1; app.frameSelection(); }
    if (n.subtreeTris) {
        std::string t = HumanCount(n.subtreeTris);
        float w = ImGui::CalcTextSize(t.c_str()).x;
        ImGui::SameLine(ImGui::GetContentRegionMax().x - w - 4);
        ImGui::TextDisabled("%s", t.c_str());
    }
    if (open && !n.viewChildren.empty()) {
        for (int c : n.viewChildren) NodeTree(app, c);
        ImGui::TreePop();
    }
}

static void Vec3Row(const char* label, const aiVector3D& v) {
    Row(label, G(v.x) + "   " + G(v.y) + "   " + G(v.z));
}

static void PanelHierarchy(App& app) {
    Model* m = app.model.get();
    if (!m) { ImGui::TextDisabled("%s", NoModel()); return; }
    static char filter[128] = "";
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##filter", Tr("Пошук вузла…", "Search nodes…"), filter, sizeof filter);
    std::string f = filter;
    std::transform(f.begin(), f.end(), f.begin(), ::tolower);

    float treeH = ImGui::GetContentRegionAvail().y * 0.55f;
    ImGui::BeginChild("tree", ImVec2(0, treeH), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeY);
    if (!f.empty()) {
        for (size_t i = 0; i < m->nodes.size(); ++i) {
            if (m->nodes[i].helper) continue;
            std::string n = m->nodes[i].name;
            std::transform(n.begin(), n.end(), n.begin(), ::tolower);
            if (n.find(f) == std::string::npos) continue;
            std::string label = std::string(NodeGlyph(m->nodes[i])) + "  " + m->nodes[i].name;
            if (ImGui::Selectable((label + "##" + std::to_string(i)).c_str(), app.selNode == (int)i)) { app.selNode = (int)i; app.selMesh = -1; }
        }
    } else if (!m->nodes.empty()) {
        NodeTree(app, 0);
    }
    ImGui::EndChild();
    ImGui::TextDisabled("■ Mesh  ◆ Bone  ◉ Camera  ✦ Light  ○ Empty");

    if (app.selNode < 0 || app.selNode >= (int)m->nodes.size()) { ImGui::TextDisabled(Tr("Виберіть вузол у дереві", "Select a node in the tree")); return; }
    ImGui::BeginChild("props");
    const NodeData& n = m->nodes[app.selNode];
    ImGui::SeparatorText(n.name.empty() ? Tr("(без імені)", "(unnamed)") : n.name.c_str());
    if (BeginProps("node")) {
        std::string type = n.isBone ? "Bone" : !n.meshes.empty() ? "Mesh" : n.camera >= 0 ? "Camera" : n.light >= 0 ? "Light" : "Empty";
        Row("Type", type);
        Row("Parent", n.viewParent >= 0 ? m->nodes[n.viewParent].name : "—");
        Row("Children", std::to_string(n.viewChildren.size()));
        Row("Tris", HumanCount(n.subtreeTris) + Tr(" (з дочірніми)", " (incl. children)"));
        aiVector3D s, r, p;
        n.viewLocal.Decompose(s, r, p);
        const float rd = 57.2957795f;
        Vec3Row("Location", p);
        Row("Rotation, °", G(r.x * rd) + "   " + G(r.y * rd) + "   " + G(r.z * rd));
        Vec3Row("Scale", s);
        Row("World Location", G(n.world.a4) + "   " + G(n.world.b4) + "   " + G(n.world.c4));
        if (n.negativeScale) Row(Tr("Увага", "Warning"), Tr("Negative Scale (дзеркальний)", "Negative Scale (mirrored)"), &kYellow);
        ImGui::EndTable();
    }
    if (!n.meshes.empty()) {
        ImGui::SeparatorText("Meshes");
        for (unsigned mi : n.meshes) {
            const MeshData& md = m->meshes[mi];
            std::string l = md.name + Fmt("  ·  %s tris##m%u", HumanCount(md.tris.size() / 3).c_str(), mi);
            if (ImGui::Selectable(l.c_str(), app.selMesh == (int)mi)) { app.selMesh = (int)mi; app.focusTab = 2; }
        }
    }
    if (n.camera >= 0) {
        const aiCamera* c = m->scene()->mCameras[n.camera];
        ImGui::SeparatorText("Camera");
        if (BeginProps("cam")) {
            Row("Horizontal FOV, °", G(c->mHorizontalFOV * 57.2958f));
            Row("Clip Start / End", G(c->mClipPlaneNear) + " / " + G(c->mClipPlaneFar));
            Row("Aspect Ratio", G(c->mAspect));
            ImGui::EndTable();
        }
    }
    if (n.light >= 0) {
        const aiLight* l = m->scene()->mLights[n.light];
        const char* types[] = {"?", "Directional", "Point", "Spot", "Ambient", "Area"};
        ImGui::SeparatorText("Light");
        if (BeginProps("light")) {
            Row("Type", l->mType <= 5 ? types[l->mType] : "?");
            Row("Color", G(l->mColorDiffuse.r) + ", " + G(l->mColorDiffuse.g) + ", " + G(l->mColorDiffuse.b));
            if (l->mType == aiLightSource_SPOT) Row("Spot Angle, °", G(l->mAngleOuterCone * 57.2958f));
            ImGui::EndTable();
        }
    }
    ImGui::SeparatorText("Custom Properties");
    MetadataTable(n.src->mMetaData, "meta");
    if (app.selNode == 0 && m->scene()->mMetaData) {
        ImGui::SeparatorText("File Metadata");
        MetadataTable(m->scene()->mMetaData, "smeta");
    }
    ImGui::EndChild();
}

// ------------------------------------------------------------------ meshes
static void PanelMeshes(App& app) {
    Model* m = app.model.get();
    if (!m) { ImGui::TextDisabled("%s", NoModel()); return; }
    static std::vector<int> order;
    static const Model* orderFor = nullptr;
    if (orderFor != m || order.size() != m->meshes.size()) {
        order.resize(m->meshes.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = (int)i;
        orderFor = m;
    }
    float tableH = std::min(ImGui::GetContentRegionAvail().y * 0.5f, (m->meshes.size() + 1.5f) * ImGui::GetFrameHeight());
    ImGuiTableFlags tf = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Sortable | ImGuiTableFlags_Resizable |
                         ImGuiTableFlags_BordersOuter | ImGuiTableFlags_SizingStretchProp;
    if (ImGui::BeginTable("meshes", 4, tf, ImVec2(0, std::max(tableH, ImGui::GetFrameHeight() * 4)))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Mesh", ImGuiTableColumnFlags_WidthStretch, 3.f);
        ImGui::TableSetupColumn("Tris", ImGuiTableColumnFlags_WidthStretch | ImGuiTableColumnFlags_PreferSortDescending, 1.2f);
        ImGui::TableSetupColumn("Verts", ImGuiTableColumnFlags_WidthStretch | ImGuiTableColumnFlags_PreferSortDescending, 1.2f);
        ImGui::TableSetupColumn("Material", ImGuiTableColumnFlags_WidthStretch, 2.f);
        ImGui::TableHeadersRow();
        if (ImGuiTableSortSpecs* ss = ImGui::TableGetSortSpecs(); ss && ss->SpecsDirty && ss->SpecsCount) {
            int col = ss->Specs[0].ColumnIndex;
            bool asc = ss->Specs[0].SortDirection == ImGuiSortDirection_Ascending;
            std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
                const MeshData &x = m->meshes[a], &y = m->meshes[b];
                int c = 0;
                if (col == 0) c = x.name.compare(y.name);
                else if (col == 1) c = (x.tris.size() < y.tris.size()) ? -1 : x.tris.size() > y.tris.size();
                else if (col == 2) c = (x.verts.size() < y.verts.size()) ? -1 : x.verts.size() > y.verts.size();
                else c = (x.material < y.material) ? -1 : x.material > y.material;
                return asc ? c < 0 : c > 0;
            });
            ss->SpecsDirty = false;
        }
        for (int i : order) {
            const MeshData& md = m->meshes[i];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            bool warn = md.flippedFaces || md.degenerateFaces;
            if (warn) ImGui::PushStyleColor(ImGuiCol_Text, kYellow);
            if (ImGui::Selectable((md.name + "##" + std::to_string(i)).c_str(), app.selMesh == i, ImGuiSelectableFlags_SpanAllColumns)) {
                app.selMesh = i;
                if (!md.nodes.empty()) app.selNode = md.nodes[0];
            }
            if (warn) ImGui::PopStyleColor();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(HumanCount(md.tris.size() / 3).c_str());
            ImGui::TableNextColumn(); ImGui::TextUnformatted(HumanCount(md.verts.size()).c_str());
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", md.material < m->materials.size() ? m->materials[md.material].name.c_str() : "—");
        }
        ImGui::EndTable();
    }
    if (app.selMesh < 0 || app.selMesh >= (int)m->meshes.size()) { ImGui::TextDisabled(Tr("Виберіть меш, щоб побачити деталі", "Select a mesh to see details")); return; }
    const MeshData& md = m->meshes[app.selMesh];
    ImGui::BeginChild("meshprops");
    ImGui::SeparatorText(md.name.c_str());
    if (BeginProps("mesh")) {
        Row("Tris", HumanCount(md.tris.size() / 3));
        Row("Verts", HumanCount(md.verts.size()));
        if (!md.lines.empty()) Row("Edges (lines)", HumanCount(md.lines.size() / 2));
        if (md.points) Row("Points", HumanCount(md.points));
        Row("Material", md.material < m->materials.size() ? m->materials[md.material].name : "—");
        Row("Instances", std::to_string(md.nodes.size()));
        Row("Normals", md.src->HasNormals() ? Tr("так", "yes") : Tr("ні", "no"));
        Row("Tangents", md.fileTangents ? Tr("так", "yes") : Tr("ні", "no"));
        std::string uv;
        for (int c = 0; c < 8; ++c) if (md.src->HasTextureCoords(c)) uv += (uv.empty() ? "" : ", ") + Fmt("UV%d (%uD)", c, md.uvComponents[c]);
        Row("UV Sets", uv.empty() ? Tr("немає", "none") : uv, uv.empty() ? &kYellow : nullptr);
        Row("Vertex Colors", md.colorChannels ? std::to_string(md.colorChannels) : Tr("немає", "none"));
        Row("Bones", md.boneNames.empty() ? Tr("немає", "none") : std::to_string(md.boneNames.size()));
        if (!md.boneNames.empty()) Row("Max Influences", std::to_string(md.maxInfluences));
        Row("Blend Shapes", std::to_string(md.morphNames.size()));
        vec3 s = md.box.size();
        Row("Size (local)", SizeStr(*m, s));
        if (md.src->HasTextureCoords(0)) Row("UV0 Bounds", Fmt("u %.3g…%.3g, v %.3g…%.3g", md.uvMin[0], md.uvMax[0], md.uvMin[1], md.uvMax[1]));
        ImGui::EndTable();
    }
    ImGui::SeparatorText(Tr("Перевірки", "Checks"));
    bool any = false;
    if (md.flippedFaces) { ImGui::TextColored(kRed, "● Flipped Normals: %s tris", HumanCount(md.flippedFaces).c_str()); any = true; }
    if (md.degenerateFaces) { ImGui::TextColored(kYellow, "▲ Degenerate Tris: %s", HumanCount(md.degenerateFaces).c_str()); any = true; }
    if (md.uvOutside) { ImGui::TextColored(kBlue, Tr("ℹ UV поза 0–1: %s verts", "ℹ UV outside 0–1: %s verts"), HumanCount(md.uvOutside).c_str()); any = true; }
    if (!any) ImGui::TextColored(kGreen, Tr("✓ Проблем не знайдено", "✓ No issues found"));
    if (md.uvChannels && ImGui::Button(Tr("Відкрити в UV", "Open in UV"))) { app.uvMesh = app.selMesh; app.focusTab = 4; }
    if (!md.boneNames.empty() && ImGui::CollapsingHeader(Fmt("Bones (%zu)", md.boneNames.size()).c_str())) {
        for (size_t b = 0; b < md.boneNames.size(); ++b) {
            if (ImGui::Selectable((md.boneNames[b] + "##b" + std::to_string(b)).c_str(), app.selNode == md.boneNode[b]) && md.boneNode[b] >= 0)
                app.selNode = md.boneNode[b];
        }
    }
    if (!md.morphNames.empty() && ImGui::CollapsingHeader(Fmt("Blend Shapes (%zu)", md.morphNames.size()).c_str())) {
        for (auto& n : md.morphNames) ImGui::BulletText("%s", n.c_str());
    }
    ImGui::EndChild();
}

// ------------------------------------------------------------------ materials
static std::string PropValue(const aiMaterialProperty* p) {
    switch (p->mType) {
    case aiPTI_String: {
        if (p->mDataLength < 5) return "";
        uint32_t len; memcpy(&len, p->mData, 4);
        return std::string(p->mData + 4, std::min<size_t>(len, p->mDataLength - 4));
    }
    case aiPTI_Float: {
        std::string s;
        size_t n = p->mDataLength / 4;
        for (size_t i = 0; i < n && i < 16; ++i) { float f; memcpy(&f, p->mData + i * 4, 4); s += (i ? ", " : "") + G(f); }
        return s;
    }
    case aiPTI_Double: {
        std::string s;
        size_t n = p->mDataLength / 8;
        for (size_t i = 0; i < n && i < 16; ++i) { double f; memcpy(&f, p->mData + i * 8, 8); s += (i ? ", " : "") + G(f); }
        return s;
    }
    case aiPTI_Integer: {
        std::string s;
        size_t n = p->mDataLength / 4;
        for (size_t i = 0; i < n && i < 16; ++i) { int v; memcpy(&v, p->mData + i * 4, 4); s += (i ? ", " : "") + std::to_string(v); }
        return s;
    }
    default: return Fmt("buffer, %u B", p->mDataLength);
    }
}

static void TextureThumb(App& app, int ti, float size) {
    Model& m = *app.model;
    const TextureRecord& t = m.textures[ti];
    ImVec2 a = ImGui::GetCursorScreenPos();
    ImVec2 b(a.x + size, a.y + size);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    DrawAlphaChecker(dl, a, b, size / 4);
    if (t.glTex) dl->AddImage(TexId(t.glTex), a, b);
    else dl->AddText(ImVec2(a.x + size * 0.32f, a.y + size * 0.3f), ImGui::GetColorU32(kRed), "?");
    dl->AddRect(a, b, ImGui::GetColorU32(ImGuiCol_Border), 3);
    ImGui::InvisibleButton(("thumb" + std::to_string(ti)).c_str(), ImVec2(size, size));
    if (ImGui::IsItemClicked()) app.viewTexture = ti;
    if (ImGui::IsItemHovered() && t.glTex) {
        ImGui::BeginTooltip();
        ImGui::Image(TexId(t.glTex), ImVec2(Em(14), Em(14)));
        ImGui::TextDisabled(Tr("Клік — відкрити", "Click to open"));
        ImGui::EndTooltip();
    }
}

static std::string TexInfo(const TextureRecord& t) {
    if (!t.found) return Tr("не знайдено", "not found");
    if (!t.decoded) return Tr("помилка: ", "error: ") + t.error;
    std::string s = Fmt("%d×%d · %s", t.width, t.height, t.format.c_str());
    if (t.channels) s += Fmt(" · %d ch", t.channels);
    if (t.bits != 8) s += Fmt(" · %d bit", t.bits);
    if (t.mips > 1) s += Fmt(" · %d mips", t.mips);
    return s;
}

static void PanelMaterials(App& app) {
    Model* m = app.model.get();
    if (!m) { ImGui::TextDisabled("%s", NoModel()); return; }
    if (app.selMaterial >= (int)m->materials.size()) app.selMaterial = -1;
    if (app.selMaterial < 0 && app.selMesh >= 0 && app.selMesh < (int)m->meshes.size()) app.selMaterial = m->meshes[app.selMesh].material;
    if (ImGui::BeginTabBar("mattabs")) {
        if (ImGui::BeginTabItem(Fmt("Materials (%zu)###mats", m->materials.size()).c_str())) {
            float listH = std::min(ImGui::GetContentRegionAvail().y * 0.35f, (m->materials.size() + 0.5f) * ImGui::GetFrameHeightWithSpacing());
            ImGui::BeginChild("matlist", ImVec2(0, std::max(listH, ImGui::GetFrameHeight() * 2)), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeY);
            for (size_t i = 0; i < m->materials.size(); ++i) {
                const MaterialInfo& mi = m->materials[i];
                ImGui::ColorButton(("##c" + std::to_string(i)).c_str(), ImVec4(mi.baseColor[0], mi.baseColor[1], mi.baseColor[2], 1),
                                   ImGuiColorEditFlags_NoTooltip, ImVec2(ImGui::GetFontSize(), ImGui::GetFontSize()));
                ImGui::SameLine();
                std::string l = mi.name + Fmt("##mat%zu", i);
                std::string cnt = Fmt("%zu meshes", mi.meshes.size());
                if (ImGui::Selectable(l.c_str(), app.selMaterial == (int)i)) { app.selMaterial = (int)i; app.matFlash = (int)i; app.matFlashT = ImGui::GetTime(); }
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) { app.matFlash = (int)i; app.matFlashT = ImGui::GetTime(); }
                ImGui::SameLine(ImGui::GetContentRegionMax().x - ImGui::CalcTextSize(cnt.c_str()).x);
                ImGui::TextDisabled("%s", cnt.c_str());
            }
            ImGui::EndChild();
            if (app.selMaterial >= 0) {
                const MaterialInfo& mi = m->materials[app.selMaterial];
                const aiMaterial* am = m->scene()->mMaterials[app.selMaterial];
                ImGui::BeginChild("matprops");
                ImGui::SeparatorText(mi.name.c_str());
                if (BeginProps("mat")) {
                    if (!mi.shadingModel.empty()) Row("Shading Model", mi.shadingModel);
                    ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextDisabled("Base Color"); ImGui::TableNextColumn();
                    ImGui::ColorButton("##bc", ImVec4(mi.baseColor[0], mi.baseColor[1], mi.baseColor[2], mi.baseColor[3]), ImGuiColorEditFlags_AlphaPreviewHalf, ImVec2(ImGui::GetFontSize() * 2, ImGui::GetFontSize()));
                    ImGui::SameLine(); ImGui::Text("%.3f, %.3f, %.3f, %.3f", mi.baseColor[0], mi.baseColor[1], mi.baseColor[2], mi.baseColor[3]);
                    Row("Metallic", G(mi.metallic));
                    Row("Roughness", G(mi.roughness));
                    if (mi.emissive[0] + mi.emissive[1] + mi.emissive[2] > 0) Row("Emission", G(mi.emissive[0]) + ", " + G(mi.emissive[1]) + ", " + G(mi.emissive[2]));
                    const char* am_[] = {"Opaque", "Alpha Clip", "Alpha Blend"};
                    Row("Blend Mode", am_[mi.alphaMode] + (mi.alphaMode == 1 ? " (cutoff " + G(mi.alphaCutoff) + ")" : std::string()));
                    Row("Backface Culling", mi.doubleSided ? Tr("вимкнено (double sided)", "off (double sided)") : Tr("увімкнено", "on"));
                    Row("UV Set (Base Color)", Fmt("UV%d", mi.uvBase));
                    Row("Meshes", std::to_string(mi.meshes.size()));
                    ImGui::EndTable();
                }
                ImGui::SeparatorText(Fmt("Texture Maps (%zu)", mi.slots.size()).c_str());
                if (mi.slots.empty()) ImGui::TextDisabled(Tr("немає", "none"));
                float th = ImGui::GetFontSize() * 3.2f;
                for (auto& sl : mi.slots) {
                    ImGui::PushID(&sl);
                    TextureThumb(app, sl.tex, th);
                    ImGui::SameLine();
                    ImGui::BeginGroup();
                    const TextureRecord& t = m->textures[sl.tex];
                    ImGui::Text("%s%s", TextureTypeName(sl.type), sl.index ? Fmt(" #%u", sl.index).c_str() : "");
                    ImGui::SameLine(); ImGui::TextDisabled("UV%u", sl.uvChannel);
                    ImGui::TextUnformatted(TexLabel(t).c_str());
                    ImGui::TextColored(t.found && t.decoded ? kDim : kRed, "%s", TexInfo(t).c_str());
                    ImGui::EndGroup();
                    ImGui::PopID();
                }
                if (ImGui::CollapsingHeader(Fmt(Tr("Усі властивості (%u)", "All Properties (%u)"), am->mNumProperties).c_str())) {
                    if (ImGui::BeginTable("rawprops", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV)) {
                        for (unsigned i = 0; i < am->mNumProperties; ++i) {
                            const aiMaterialProperty* p = am->mProperties[i];
                            ImGui::TableNextRow();
                            ImGui::TableNextColumn();
                            if (p->mSemantic) ImGui::TextDisabled("%s [%s %u]", p->mKey.C_Str(), TextureTypeName((aiTextureType)p->mSemantic), p->mIndex);
                            else ImGui::TextDisabled("%s", p->mKey.C_Str());
                            ImGui::TableNextColumn();
                            ImGui::TextWrapped("%s", PropValue(p).c_str());
                        }
                        ImGui::EndTable();
                    }
                }
                ImGui::EndChild();
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(Fmt("Textures (%zu)###texs", m->textures.size()).c_str())) {
            size_t gpu = 0, disk = 0;
            for (auto& t : m->textures) { gpu += t.gpuBytes; disk += t.fileBytes; }
            ImGui::TextDisabled(Tr("На диску %s · VRAM ≈%s", "On disk %s · VRAM ≈%s"), HumanBytes((double)disk).c_str(), HumanBytes((double)gpu).c_str());
            float th = ImGui::GetFontSize() * 2.6f;
            if (ImGui::BeginTable("textab", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp)) {
                ImGui::TableSetupColumn("img", ImGuiTableColumnFlags_WidthFixed, th);
                ImGui::TableSetupColumn("info", ImGuiTableColumnFlags_WidthStretch);
                for (size_t i = 0; i < m->textures.size(); ++i) {
                    const TextureRecord& t = m->textures[i];
                    ImGui::TableNextRow();
                    ImGui::TableNextColumn();
                    TextureThumb(app, (int)i, th);
                    ImGui::TableNextColumn();
                    ImGui::TextUnformatted(TexLabel(t).c_str());
                    ImGui::TextColored(t.found && t.decoded ? kDim : kRed, "%s%s", TexInfo(t).c_str(),
                                       t.fileBytes ? (" · " + HumanBytes((double)t.fileBytes)).c_str() : "");
                    std::set<std::string> uses;
                    for (auto& u : t.usedBy) uses.insert(TextureTypeName(u.second));
                    std::string us;
                    for (auto& u : uses) us += (us.empty() ? "" : ", ") + u;
                    if (!us.empty()) ImGui::TextDisabled("%s · %zu materials", us.c_str(), t.usedBy.size());
                    if (!t.found && !t.embedded) {
                        ImGui::PushTextWrapPos(0);
                        ImGui::TextDisabled(Tr("шлях у файлі: %s", "path in file: %s"), t.ref.c_str());
                        ImGui::PopTextWrapPos();
                    }
                }
                ImGui::EndTable();
            }
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}

// ------------------------------------------------------------------ UV editor
static int UvBackgroundTex(const App& app, const Model& m, const MeshData& md) {
    const MaterialInfo* mat = md.material < m.materials.size() ? &m.materials[md.material] : nullptr;
    return app.uvBackground == -2 ? (mat ? mat->texBase : -1) : app.uvBackground;
}

static void UVControls(App& app, Model& m, MeshData& md, bool wide) {
    float full = ImGui::GetContentRegionAvail().x;
    float spacing = ImGui::GetStyle().ItemSpacing.x;
    // mesh + UV set to show
    ImGui::SetNextItemWidth(wide ? Em(16) : full - Em(5.5f) - spacing);
    if (ImGui::BeginCombo("##uvmesh", md.name.c_str())) {
        for (size_t i = 0; i < m.meshes.size(); ++i) {
            if (!m.meshes[i].uvChannels) continue;
            if (ImGui::Selectable((m.meshes[i].name + "##" + std::to_string(i)).c_str(), app.uvMesh == (int)i)) { app.uvMesh = (int)i; app.selMesh = (int)i; }
        }
        ImGui::EndCombo();
    }
    Tip(Tr("Меш, розгортку якого показано", "Mesh whose unwrap is shown"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(Em(5.5f));
    if (ImGui::BeginCombo("##uvch", Fmt("UV%d", app.uvChannel).c_str())) {
        for (int c = 0; c < 8; ++c) if (md.src->HasTextureCoords(c) && ImGui::Selectable(Fmt("UV%d", c).c_str(), app.uvChannel == c)) app.uvChannel = c;
        ImGui::EndCombo();
    }
    Tip(Tr("UV Set, який показано на полотні", "UV Set shown on the canvas"));
    if (wide) ImGui::SameLine();

    // background texture
    const MaterialInfo* mat = md.material < m.materials.size() ? &m.materials[md.material] : nullptr;
    int bgTex = UvBackgroundTex(app, m, md);
    std::string bgName = app.uvBackground == -3 ? Fmt("UV Checker %dK", app.rs.checkerRes / 1024) : bgTex >= 0 ? TexLabel(m.textures[bgTex]) : Tr("Без текстури", "No Texture");
    if (app.uvBackground == -3 && app.rs.checkerRes < 1024) bgName = Fmt("UV Checker %d", app.rs.checkerRes);
    if (app.uvBackground == -2) bgName = "Base Color: " + bgName;
    ImGui::SetNextItemWidth(wide ? Em(18) : full);
    if (ImGui::BeginCombo("##uvbg", bgName.c_str(), ImGuiComboFlags_HeightLarge)) {
        if (ImGui::Selectable(Tr("Base Color матеріалу (авто)", "Material Base Color (auto)"), app.uvBackground == -2)) app.uvBackground = -2;
        if (ImGui::Selectable(Tr("Без текстури", "No Texture"), app.uvBackground == -1)) app.uvBackground = -1;
        if (ImGui::Selectable("UV Checker", app.uvBackground == -3)) app.uvBackground = -3;
        if (mat && !mat->slots.empty()) {
            ImGui::SeparatorText(Tr("Карти матеріалу", "Material Maps"));
            for (auto& sl : mat->slots)
                if (ImGui::Selectable((std::string(TextureTypeName(sl.type)) + ": " + TexLabel(m.textures[sl.tex]) + "##s" + std::to_string(sl.tex)).c_str(), app.uvBackground == sl.tex))
                    app.uvBackground = sl.tex;
        }
        if (!m.textures.empty()) {
            ImGui::SeparatorText(Tr("Усі текстури", "All Textures"));
            for (size_t i = 0; i < m.textures.size(); ++i)
                if (ImGui::Selectable((TexLabel(m.textures[i]) + "##t" + std::to_string(i)).c_str(), app.uvBackground == (int)i)) app.uvBackground = (int)i;
        }
        ImGui::EndCombo();
    }
    Tip(Tr("Текстура під розгорткою", "Texture under the unwrap"));
    if (wide) ImGui::SameLine();
    Segmented("ch", &app.uvView, kChannelNames, 6, ChannelTips());

    // render settings that belong to UVs
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled(Tr("Текстури з", "Textures from"));
    ImGui::SameLine();
    // one button per UV set present in the model
    int nSets = 1;
    for (auto& mm : m.meshes) for (int c = 0; c < 8; ++c) if (mm.src->HasTextureCoords(c)) nSets = std::max(nSets, c + 1);
    const char* sets[] = {Tr("Авто", "Auto"), "UV0", "UV1", "UV2", "UV3", "UV4", "UV5", "UV6", "UV7"};
    const char* setTips[] = {Tr("UV Set як указано у файлі (glTF texCoord)", "UV Set as specified in the file (glTF texCoord)"), Tr("Усі текстури на моделі з UV0", "All textures on the model use UV0"), Tr("Усі текстури на моделі з UV1", "All textures on the model use UV1"),
                                    Tr("Усі текстури на моделі з UV2", "All textures on the model use UV2"), Tr("Усі текстури на моделі з UV3", "All textures on the model use UV3"), Tr("Усі текстури на моделі з UV4", "All textures on the model use UV4"),
                                    Tr("Усі текстури на моделі з UV5", "All textures on the model use UV5"), Tr("Усі текстури на моделі з UV6", "All textures on the model use UV6"), Tr("Усі текстури на моделі з UV7", "All textures on the model use UV7")};
    if (app.rs.uvSet >= nSets) app.rs.uvSet = -1;
    int uvSet = app.rs.uvSet + 1;
    if (Segmented("uvset", &uvSet, sets, nSets + 1, setTips)) {
        app.rs.uvSet = uvSet - 1;
        if (app.rs.uvSet >= 0 && md.src->HasTextureCoords(app.rs.uvSet)) app.uvChannel = app.rs.uvSet;   // canvas follows
    }
    if (wide || nSets <= 2) ImGui::SameLine();
    bool checkerOn = app.rs.mode == Shade_UVChecker;
    if (ToggleButton("Checker", &checkerOn, Tr("UV Checker на моделі (6)", "UV Checker on the model (6)"))) app.rs.mode = checkerOn ? Shade_UVChecker : Shade_Render;
    ImGui::SameLine();
    static const int kRes[] = {256, 512, 1024, 2048, 4096};
    static const char* kResN[] = {"256", "512", "1K", "2K", "4K"};
    int ri = 2;
    for (int i = 0; i < 5; ++i) if (kRes[i] == app.rs.checkerRes) ri = i;
    ImGui::SetNextItemWidth(Em(4.2f));
    if (ImGui::BeginCombo("##chkres", kResN[ri], ImGuiComboFlags_NoArrowButton)) {
        for (int i = 0; i < 5; ++i) if (ImGui::Selectable(Fmt("%s  (%d×%d)", kResN[i], kRes[i], kRes[i]).c_str(), ri == i)) app.rs.checkerRes = kRes[i];
        ImGui::EndCombo();
    }
    Tip(Tr("Роздільність UV Checker: дрібні квадрати = 16 текселів, видно щільність текселів", "UV Checker resolution: small squares = 16 texels, shows texel density"));
    SameLineIfFits(ICON_FIT);
    if (ImGui::Button(ICON_FIT)) app.uvZoom = 0;
    Tip(Tr("Вписати розгортку", "Fit unwrap"));
    SameLineIfFits(ICON_SETTINGS);
    if (ImGui::Button(ICON_SETTINGS)) ImGui::OpenPopup("uvopts");
    Tip(Tr("Вигляд полотна", "Canvas display"));
    if (ImGui::BeginPopup("uvopts")) {
        ImGui::SetNextItemWidth(Em(9));
        ImGui::SliderFloat(Tr("Каркас", "Wireframe"), &app.uvWireAlpha, 0.05f, 1.f, "%.2f");
        ImGui::SetNextItemWidth(Em(9));
        ImGui::SliderFloat(Tr("Яскравість текстури", "Texture brightness"), &app.uvTexDim, 0.1f, 1.f, "%.2f");
        ImGui::Checkbox(Tr("Заливка островів", "Fill islands"), &app.uvFill);
        ImGui::Checkbox(Tr("Усі меші цього матеріалу", "All meshes with this material"), &app.uvAllOfMaterial);
        ImGui::EndPopup();
    }
    if (!wide) {
        SameLineIfFits(ICON_EXPAND);
        if (ImGui::Button(ICON_EXPAND)) app.uvExpanded = true;
        Tip(Tr("Розгорнути на весь в'юпорт", "Expand to the whole viewport"));
    }
}

static void UVCanvas(App& app, Model& m, MeshData& md, ImVec2 size) {
    static int fitMesh = -1, fitCh = -1;
    static const Model* fitModel = nullptr;
    static ImVec2 lastSize(0, 0);
    static float bx0 = 0, by0 = 0, bx1 = 1, by1 = 1;   // bounds of the shown UV set (v down)
    bool refit = fitMesh != app.uvMesh || fitCh != app.uvChannel || fitModel != &m || app.uvZoom <= 0;
    ImVec2 c0 = ImGui::GetCursorScreenPos();
    ImVec2 c1(c0.x + size.x, c0.y + size.y);
    ImGui::InvisibleButton("uvcanvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    bool hovered = ImGui::IsItemHovered();
    ImGuiIO& io = ImGui::GetIO();
    float base = std::min(size.x, size.y) * 0.92f;    // pixels of the 0-1 tile at zoom 1
    if (lastSize.x != size.x || lastSize.y != size.y) { if (lastSize.x > 0 && !refit) { app.uvPanX *= size.x / lastSize.x; app.uvPanY *= size.y / lastSize.y; } lastSize = size; }
    if (refit) {
        fitMesh = app.uvMesh; fitCh = app.uvChannel; fitModel = &m;
        const aiVector3D* tc = md.src->mTextureCoords[app.uvChannel];
        float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
        for (unsigned i = 0; i < md.src->mNumVertices; ++i) {
            x0 = std::min(x0, tc[i].x); x1 = std::max(x1, tc[i].x);
            y0 = std::min(y0, tc[i].y); y1 = std::max(y1, tc[i].y);
        }
        if (x0 > x1) { x0 = y0 = 0; x1 = y1 = 1; }
        bx0 = x0; by0 = y0; bx1 = x1; by1 = y1;
        float e = std::max(x1 - x0, y1 - y0) * 1.04f;
        app.uvZoom = std::clamp(1.f / std::max(e, 1e-3f), 0.05f, 256.f);
        float u = base * app.uvZoom;
        app.uvPanX = u * (0.5f - (x0 + x1) * 0.5f);
        app.uvPanY = u * (0.5f - (y0 + y1) * 0.5f);
    }
    float unit = base * app.uvZoom;
    ImVec2 origin(c0.x + size.x * 0.5f - unit * 0.5f + app.uvPanX, c0.y + size.y * 0.5f - unit * 0.5f + app.uvPanY);
    if (hovered && io.MouseWheel != 0) {
        float old = app.uvZoom;
        app.uvZoom = std::clamp(app.uvZoom * std::pow(1.2f, io.MouseWheel), 0.05f, 256.f);
        ImVec2 mp = io.MousePos;
        float k = app.uvZoom / old;
        ImVec2 newOrigin(mp.x - (mp.x - origin.x) * k, mp.y - (mp.y - origin.y) * k);
        float newUnit = base * app.uvZoom;
        app.uvPanX = newOrigin.x - (c0.x + size.x * 0.5f - newUnit * 0.5f);
        app.uvPanY = newOrigin.y - (c0.y + size.y * 0.5f - newUnit * 0.5f);
        unit = newUnit; origin = newOrigin;
    }
    if (ImGui::IsItemActive() && (ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1) || ImGui::IsMouseDragging(ImGuiMouseButton_Right, 1) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 1))) {
        app.uvPanX += io.MouseDelta.x; app.uvPanY += io.MouseDelta.y;
        origin.x += io.MouseDelta.x; origin.y += io.MouseDelta.y;
    }
    if (hovered && ImGui::IsMouseDoubleClicked(0)) app.uvZoom = 0;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(c0, c1, true);
    dl->AddRectFilled(c0, c1, gLight ? IM_COL32(228, 228, 230, 255) : IM_COL32(26, 26, 28, 255), 4);
    ImVec2 t0 = origin, t1(origin.x + unit, origin.y + unit);
    int bgTex = UvBackgroundTex(app, m, md);
    unsigned bgGl = app.uvBackground == -3 ? app.renderer.checkerTexture(app.rs.checkerRes) : (bgTex >= 0 ? m.textures[bgTex].glTex : 0);
    int texW = app.uvBackground == -3 ? app.rs.checkerRes : (bgTex >= 0 ? m.textures[bgTex].width : 0);
    bool nearest = texW > 0 && unit / texW > 3.f;     // zoomed into texels: show them crisp
    if (bgGl) {
        // no repeats: the texture is drawn once per UV tile the unwrap occupies (normally just 0-1)
        int u0 = (int)std::floor(bx0 + 1e-4f), u1 = std::max(u0 + 1, (int)std::ceil(bx1 - 1e-4f));
        int v0 = (int)std::floor(by0 + 1e-4f), v1 = std::max(v0 + 1, (int)std::ceil(by1 - 1e-4f));
        if ((u1 - u0) * (v1 - v0) > 16) { u0 = v0 = 0; u1 = v1 = 1; }
        int lum = (int)(255 * app.uvTexDim);
        for (int ty = v0; ty < v1; ++ty)
            for (int tx = u0; tx < u1; ++tx) {
                ImVec2 a(origin.x + tx * unit, origin.y + ty * unit), b(a.x + unit, a.y + unit);
                if (app.uvView == 0) DrawAlphaChecker(dl, a, b, std::max(6.f, unit / 32));
                AddImageView(dl, bgGl, a, b, app.uvView, nearest, IM_COL32(lum, lum, lum, 255));
            }
    }
    // tile grid: 0-1 frame + tenths when zoomed in
    ImU32 gridMajor = gLight ? IM_COL32(0, 0, 0, 60) : IM_COL32(255, 255, 255, 55);
    ImU32 gridMinor = gLight ? IM_COL32(0, 0, 0, 20) : IM_COL32(255, 255, 255, 16);
    for (int i = -20; i <= 21; ++i) {
        dl->AddLine(ImVec2(origin.x + i * unit, c0.y), ImVec2(origin.x + i * unit, c1.y), gridMajor);
        dl->AddLine(ImVec2(c0.x, origin.y + i * unit), ImVec2(c1.x, origin.y + i * unit), gridMajor);
    }
    if (unit > Em(25))
        for (int i = 1; i < 10; ++i) {
            dl->AddLine(ImVec2(origin.x + i * unit / 10, t0.y), ImVec2(origin.x + i * unit / 10, t1.y), gridMinor);
            dl->AddLine(ImVec2(t0.x, origin.y + i * unit / 10), ImVec2(t1.x, origin.y + i * unit / 10), gridMinor);
        }
    dl->AddRect(t0, t1, ImGui::GetColorU32(A(kAccent, 0.9f)), 0, 0, 1.5f);
    // wireframe (with a dark halo so it reads on any texture)
    std::vector<int> meshes;
    if (app.uvAllOfMaterial) { for (size_t i = 0; i < m.meshes.size(); ++i) if (m.meshes[i].material == md.material && m.meshes[i].src->HasTextureCoords(app.uvChannel)) meshes.push_back((int)i); }
    else meshes.push_back(app.uvMesh);
    // unwrap: translucent island fill, dark halo, then light edges, so it reads on any texture
    size_t limit = 200000, total = 0;
    float a = app.uvWireAlpha;
    ImVec4 ac = kAccent;
    ImU32 fillCol = IM_COL32((int)(ac.x * 255), (int)(ac.y * 255), (int)(ac.z * 255), (int)(70 * a));
    for (int pass = 0; pass < 3; ++pass) {
        if (pass == 0 && !app.uvFill) continue;
        size_t drawn = 0;
        for (int mi : meshes) {
            const MeshData& mm = m.meshes[mi];
            const aiVector3D* uv = mm.src->mTextureCoords[app.uvChannel];
            size_t triCount = mm.tris.size() / 3;
            if (pass == 2) total += triCount;
            bool main = mi == app.uvMesh;
            ImU32 col = pass == 0 ? fillCol
                      : pass == 1 ? IM_COL32(0, 0, 0, (int)(90 * a * (main ? 1.f : 0.5f)))
                                  : (main ? IM_COL32(245, 250, 255, (int)(200 * a)) : IM_COL32(200, 200, 205, (int)(110 * a)));
            float w = pass == 1 ? 2.2f : 1.0f;
            for (size_t t = 0; t < triCount && drawn < limit; ++t, ++drawn) {
                ImVec2 p[3];
                for (int k = 0; k < 3; ++k) {
                    const aiVector3D& q = uv[mm.tris[t * 3 + k]];
                    p[k] = ImVec2(origin.x + q.x * unit, origin.y + q.y * unit); // q.y already flipped (v down)
                }
                if (pass == 0) dl->AddTriangleFilled(p[0], p[1], p[2], col);
                else dl->AddTriangle(p[0], p[1], p[2], col, w);
            }
        }
    }
    dl->PopClipRect();
    // status line
    std::string st;
    if (hovered) {
        float u = (io.MousePos.x - origin.x) / unit, v = 1.f - (io.MousePos.y - origin.y) / unit;
        st = Fmt("u %.4f  v %.4f", u, v);
        if (texW > 0) {
            int th = app.uvBackground == -3 ? app.rs.checkerRes : m.textures[bgTex].height;
            float fu = u - std::floor(u), fv = 1.f - (v - std::floor(v));
            st += Fmt("  ·  texel %d, %d", (int)(fu * texW), (int)(fv * th));
        }
        st += "  ·  ";
    }
    if (texW > 0) st += Fmt("%.0f%%  ·  ", unit / texW * 100);
    st += Fmt("UV: u %.3g…%.3g, v %.3g…%.3g", md.uvMin[0], md.uvMax[0], md.uvMin[1], md.uvMax[1]);
    if (md.uvOutside) st += Fmt(Tr(" · поза 0–1: %s verts", " · outside 0–1: %s verts"), HumanCount(md.uvOutside).c_str());
    ImGui::TextDisabled("%s", st.c_str());
    if (total > limit) { ImGui::SameLine(); ImGui::TextColored(kYellow, Tr("· показано %s tris", "· showing %s tris"), HumanCount(limit).c_str()); }
}

static MeshData* UVMesh(App& app, Model& m) {
    if (app.selMesh >= 0 && app.uvMesh != app.selMesh && app.selMesh < (int)m.meshes.size() && m.meshes[app.selMesh].uvChannels)
        app.uvMesh = app.selMesh;
    if (app.uvMesh < 0 || app.uvMesh >= (int)m.meshes.size() || !m.meshes[app.uvMesh].uvChannels) {
        app.uvMesh = -1;
        for (size_t i = 0; i < m.meshes.size(); ++i) if (m.meshes[i].uvChannels) { app.uvMesh = (int)i; break; }
    }
    if (app.uvMesh < 0) return nullptr;
    MeshData& md = m.meshes[app.uvMesh];
    if (app.uvChannel >= 8 || !md.src->HasTextureCoords(app.uvChannel)) app.uvChannel = 0;
    return &md;
}

static void PanelUV(App& app) {
    Model* m = app.model.get();
    if (!m) { ImGui::TextDisabled("%s", NoModel()); return; }
    MeshData* md = UVMesh(app, *m);
    if (!md) { ImGui::TextColored(kYellow, Tr("У моделі немає UV-розгортки", "The model has no UV unwrap")); return; }
    if (app.uvExpanded) {
        ImGui::TextDisabled(Tr("Розгортку відкрито на весь в'юпорт.", "The unwrap is open in the whole viewport."));
        if (ImGui::Button(Tr("Повернути в панель", "Back to panel"))) app.uvExpanded = false;
        return;
    }
    UVControls(app, *m, *md, false);
    ImVec2 avail = ImGui::GetContentRegionAvail();
    float status = ImGui::GetTextLineHeightWithSpacing() + 2;
    UVCanvas(app, *m, *md, ImVec2(avail.x, std::max(Em(8), avail.y - status)));
}

static void UVExpandedWindow(App& app) {
    if (!app.uvExpanded) return;
    Model* m = app.model.get();
    MeshData* md = m ? UVMesh(app, *m) : nullptr;
    if (!md) { app.uvExpanded = false; return; }
    ImGui::SetNextWindowPos(ImVec2(app.vpX, app.vpY));
    ImGui::SetNextWindowSize(ImVec2(app.vpW, app.vpH));
    bool open = true;
    ImGuiWindowFlags fl = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::Begin(("UV — " + md->name + "###uvbig").c_str(), &open, fl)) {
        UVControls(app, *m, *md, true);
        ImVec2 avail = ImGui::GetContentRegionAvail();
        float status = ImGui::GetTextLineHeightWithSpacing() + 2;
        UVCanvas(app, *m, *md, ImVec2(avail.x, std::max(Em(8), avail.y - status)));
        if (ImGui::IsWindowFocused() && ImGui::IsKeyPressed(ImGuiKey_Escape)) open = false;
    }
    ImGui::End();
    if (!open) app.uvExpanded = false;
}

// ------------------------------------------------------------------ animation
static void PanelAnimation(App& app) {
    Model* m = app.model.get();
    if (!m) { ImGui::TextDisabled("%s", NoModel()); return; }
    if (m->anims.empty() && m->totalMorphs == 0 && m->bones == 0) { ImGui::TextDisabled(Tr("Немає Animations, Bones і Blend Shapes", "No Animations, Bones or Blend Shapes")); return; }
    if (!m->anims.empty()) {
        ImGui::SeparatorText(Fmt("Animations (%zu)", m->anims.size()).c_str());
        float h = std::min((m->anims.size() + 1.5f) * ImGui::GetFrameHeight(), ImGui::GetContentRegionAvail().y * 0.4f);
        if (ImGui::BeginTable("clips", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersOuter, ImVec2(0, h))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            ImGui::TableSetupColumn("Clip", ImGuiTableColumnFlags_WidthStretch, 3);
            ImGui::TableSetupColumn("Sec", ImGuiTableColumnFlags_WidthStretch, 1);
            ImGui::TableSetupColumn("FPS", ImGuiTableColumnFlags_WidthStretch, 1);
            ImGui::TableSetupColumn("Channels", ImGuiTableColumnFlags_WidthStretch, 1.3f);
            ImGui::TableHeadersRow();
            for (size_t i = 0; i < m->anims.size(); ++i) {
                const AnimInfo& a = m->anims[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (ImGui::Selectable((a.name + "##a" + std::to_string(i)).c_str(), app.anim.clip == (int)i, ImGuiSelectableFlags_SpanAllColumns)) app.setClip((int)i);
                ImGui::TableNextColumn(); ImGui::Text("%.2f", a.seconds);
                ImGui::TableNextColumn(); if (a.fps > 0) ImGui::Text("%.0f", a.fps); else ImGui::TextDisabled("—");
                ImGui::TableNextColumn(); ImGui::Text("%u", a.animatedNodes + a.src->mNumMorphMeshChannels + a.src->mNumMeshChannels);
            }
            ImGui::EndTable();
        }
        if (app.anim.clip >= 0) {
            const AnimInfo& a = m->anims[app.anim.clip];
            if (BeginProps("clip")) {
                Row("Ticks / sec", G(a.tps));
                Row("Duration", Fmt(Tr("%.3f с (%.0f ticks)", "%.3f s (%.0f ticks)"), a.seconds, a.durationTicks));
                Row("Node Channels", std::to_string(a.animatedNodes));
                Row("Morph Channels", std::to_string(a.src->mNumMorphMeshChannels));
                Row("Keyframes", HumanCount(a.keys));
                if (a.fps > 0) Row("Key Rate", Fmt("≈%.0f FPS (%u keys)", a.fps, a.maxKeys));
                size_t unmatched = 0;
                for (int n : a.channelNode) if (n < 0) unmatched++;
                if (unmatched) Row(Tr("Без вузла", "No node"), std::to_string(unmatched) + " channels", &kYellow);
                ImGui::EndTable();
            }
            if (ImGui::Button((app.anim.playing ? std::string(ICON_PAUSE) + Tr("  Пауза", "  Pause") : std::string(ICON_PLAY) + Tr("  Відтворити", "  Play")).c_str())) app.anim.playing = !app.anim.playing;
            ImGui::SameLine();
            if (ImGui::Button(Tr("Стоп", "Stop"))) { app.anim.playing = false; app.anim.time = 0; app.poseDirty = true; }
            ImGui::SameLine();
            ImGui::Checkbox("Loop", &app.anim.loop);
            float t = (float)app.anim.time;
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::SliderFloat("##time", &t, 0, (float)std::max(a.seconds, 1e-3), Tr("%.3f с", "%.3f s"))) { app.anim.time = t; app.poseDirty = true; }
            ImGui::SetNextItemWidth(Em(10));
            ImGui::SliderFloat("Speed", &app.anim.speed, 0.05f, 4.f, "×%.2f", ImGuiSliderFlags_Logarithmic);
        }
        if (app.anim.clip >= 0 && ImGui::Button("Bind Pose")) app.setClip(-1);
    }
    if (m->bones) {
        ImGui::SeparatorText("Skeleton");
        if (BeginProps("skel")) {
            Row("Bones", std::to_string(m->bones));
            Row("Max Influences", std::to_string(m->imp.source.maxInfluences), m->imp.source.maxInfluences > 4 ? &kYellow : nullptr);
            size_t skinned = 0;
            for (auto& md : m->meshes) if (!md.influence.empty()) skinned++;
            Row("Skinned Meshes", std::to_string(skinned));
            ImGui::EndTable();
        }
        ToggleButton("Bones (B)", &app.rs.skeleton, Tr("Показати скелет", "Show skeleton"));
    }
    if (m->totalMorphs) {
        ImGui::SeparatorText(Fmt("Blend Shapes (%zu)", m->totalMorphs).c_str());
        if (app.anim.clip >= 0 && app.anim.playing) ImGui::TextDisabled(Tr("Під час відтворення ваги задає анімація", "While playing, weights come from the animation"));
        for (size_t i = 0; i < m->meshes.size(); ++i) {
            MeshData& md = m->meshes[i];
            if (md.morphNames.empty()) continue;
            ImGui::PushID((int)i);
            if (ImGui::CollapsingHeader(Fmt("%s (%zu)", md.name.c_str(), md.morphNames.size()).c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
                if (ImGui::SmallButton(Tr("Скинути", "Reset"))) { std::fill(md.morphDefault.begin(), md.morphDefault.end(), 0.f); app.poseDirty = true; }
                for (size_t k = 0; k < md.morphNames.size(); ++k) {
                    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
                    if (ImGui::SliderFloat((md.morphNames[k] + "##" + std::to_string(k)).c_str(), &md.morphDefault[k], 0, 1, "%.2f")) app.poseDirty = true;
                }
            }
            ImGui::PopID();
        }
    }
}

// ------------------------------------------------------------------ texture viewer
static void TextureViewer(App& app) {
    Model* m = app.model.get();
    if (!m || app.viewTexture < 0 || app.viewTexture >= (int)m->textures.size()) { app.viewTexture = -1; return; }
    const TextureRecord& t = m->textures[app.viewTexture];
    bool open = true;
    ImGui::SetNextWindowSize(ImVec2(std::min(app.vpW * 0.9f, Em(42)), std::min(app.vpH * 0.92f, Em(46))), ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImVec2(app.vpX + app.vpW * 0.5f, app.vpY + app.vpH * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::Begin((TexLabel(t) + "###texview").c_str(), &open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextUnformatted(TexInfo(t).c_str());
        if (t.fileBytes) { ImGui::SameLine(); ImGui::TextDisabled("· %s", HumanBytes((double)t.fileBytes).c_str()); }
        if (!t.path.empty()) { ImGui::PushTextWrapPos(0); ImGui::TextDisabled("%s", WideToUtf8(t.path).c_str()); ImGui::PopTextWrapPos(); }
        std::string uses;
        for (auto& u : t.usedBy) uses += (uses.empty() ? "" : ", ") + m->materials[u.first].name + " (" + TextureTypeName(u.second) + ")";
        if (!uses.empty()) { ImGui::PushTextWrapPos(0); ImGui::TextDisabled(Tr("Використовують: %s", "Used by: %s"), uses.c_str()); ImGui::PopTextWrapPos(); }
        Segmented("tch", &app.texChannel, kChannelNames, 6, ChannelTips());
        static float zoom = 1;
        static ImVec2 pan(0, 0);
        static int last = -1;
        if (last != app.viewTexture) { zoom = 1; pan = ImVec2(0, 0); last = app.viewTexture; }
        ImGui::SameLine();
        if (ImGui::Button("1:1") && t.width) zoom = -1;   // resolved below once the fit size is known
        Tip(Tr("Піксель у піксель", "Pixel to pixel"));
        ImGui::SameLine();
        if (ImGui::Button(ICON_FIT)) { zoom = 1; pan = ImVec2(0, 0); }
        Tip(Tr("Вписати", "Fit"));
        ImVec2 avail = ImGui::GetContentRegionAvail();
        avail.y -= ImGui::GetTextLineHeightWithSpacing();
        ImVec2 c0 = ImGui::GetCursorScreenPos(), c1(c0.x + avail.x, c0.y + avail.y);
        ImGui::InvisibleButton("texcanvas", ImVec2(std::max(avail.x, 1.f), std::max(avail.y, 1.f)));
        ImGuiIO& io = ImGui::GetIO();
        float aspect = t.height ? (float)t.width / t.height : 1;
        float fitW = std::min(avail.x, avail.y * aspect), fitH = fitW / aspect;
        if (zoom < 0) { zoom = t.width / std::max(fitW, 1.f); pan = ImVec2(0, 0); }
        ImVec2 sz(fitW * zoom, fitH * zoom);
        ImVec2 a(c0.x + (avail.x - sz.x) * 0.5f + pan.x, c0.y + (avail.y - sz.y) * 0.5f + pan.y);
        if (ImGui::IsItemHovered() && io.MouseWheel != 0) {
            float nz = std::clamp(zoom * std::pow(1.2f, io.MouseWheel), 0.1f, 128.f);
            ImVec2 mp = io.MousePos;
            float k = nz / zoom;
            ImVec2 na(mp.x - (mp.x - a.x) * k, mp.y - (mp.y - a.y) * k);   // keep the pixel under the cursor
            zoom = nz;
            sz = ImVec2(fitW * zoom, fitH * zoom);
            pan = ImVec2(na.x - (c0.x + (avail.x - sz.x) * 0.5f), na.y - (c0.y + (avail.y - sz.y) * 0.5f));
            a = na;
        }
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(0, 1)) { pan.x += io.MouseDelta.x; pan.y += io.MouseDelta.y; a.x += io.MouseDelta.x; a.y += io.MouseDelta.y; }
        if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) { zoom = 1; pan = ImVec2(0, 0); }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->PushClipRect(c0, c1, true);
        ImVec2 b(a.x + sz.x, a.y + sz.y);
        if (app.texChannel == 0) DrawAlphaChecker(dl, a, b, 12);
        bool nearest = t.width > 0 && sz.x / t.width > 3.f;
        if (t.glTex) AddImageView(dl, t.glTex, a, b, app.texChannel, nearest);
        else dl->AddText(ImVec2(a.x + 10, a.y + 10), ImGui::GetColorU32(kRed), t.found ? Tr("Не вдалося прочитати", "Could not read") : Tr("Файл не знайдено", "File not found"));
        dl->PopClipRect();
        std::string st = Fmt("%.0f%%", t.width ? sz.x / t.width * 100 : 100.f);
        if (ImGui::IsItemHovered() && t.width) {
            int px = (int)((io.MousePos.x - a.x) / sz.x * t.width), py = (int)((io.MousePos.y - a.y) / sz.y * t.height);
            if (px >= 0 && py >= 0 && px < t.width && py < t.height) st += Fmt("  ·  pixel %d, %d", px, py);
        }
        ImGui::TextDisabled(Tr("%s  ·  колесо — масштаб, перетягування — зсув, подвійний клік — вписати", "%s  ·  wheel zooms, drag pans, double-click fits"), st.c_str());
    }
    ImGui::End();
    if (!open) app.viewTexture = -1;
}

// ------------------------------------------------------------------ viewport overlays
static void ViewportToolbar(App& app) {
    ImGuiWindowFlags fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                          ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking;
    float pad = Em(0.6f);
    ImGui::SetNextWindowPos(ImVec2(app.vpX + pad, app.vpY + pad));
    ImGui::SetNextWindowBgAlpha(0.88f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Em(0.35f), Em(0.35f)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Em(0.25f), Em(0.25f)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, Em(0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    if (ImGui::Begin("##toolbar", nullptr, fl)) {
        // flow layout: wrap to the next row when the item would not fit in the viewport
        float maxX = app.vpW - pad * 2 - ImGui::GetStyle().WindowPadding.x;
        auto flow = [&](const char* label, float gap = -1) {
            float w = ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2;
            float g = gap < 0 ? ImGui::GetStyle().ItemSpacing.x : gap;
            float cur = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
            if (cur + g + w <= maxX) ImGui::SameLine(0, g);
        };
        if (ImGui::Button(ICON_OPEN)) app.openDialog();
        Tip(Tr("Відкрити (Ctrl+O)\n← → — попередній / наступний файл у теці", "Open (Ctrl+O)\n← → previous / next file in folder"));
        ImGui::SameLine(0, Em(0.6f));
        // shading spheres
        static const int sphereModes[4] = {Shade_Wire, Shade_Matcap, Shade_Color, Shade_Render};
        float isz = ImGui::GetFrameHeight() - ImGui::GetStyle().FramePadding.y * 2 + Em(0.25f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(Em(0.22f), (ImGui::GetFrameHeight() - isz) * 0.5f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Em(0.12f), 0));
        for (int i = 0; i < 4; ++i) {
            if (i) ImGui::SameLine();
            bool on = app.rs.mode == sphereModes[i];
            ImGui::PushStyleColor(ImGuiCol_Button, on ? A(kAccent, 0.55f) : ImVec4(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, on ? A(kAccent, 0.65f) : ImGui::GetStyleColorVec4(ImGuiCol_ButtonHovered));
            ImGui::PushStyleColor(ImGuiCol_Border, on ? A(kAccent, 0.9f) : ImVec4(0, 0, 0, 0));
            ImVec4 tint = gLight && i == 0 ? ImVec4(0.25f, 0.25f, 0.28f, 1) : ImVec4(1, 1, 1, 1);   // white wire icon on a light bar
            if (ImGui::ImageButton(ModeName(sphereModes[i]), TexId(app.renderer.icon(i)), ImVec2(isz, isz), ImVec2(0, 0), ImVec2(1, 1), ImVec4(0, 0, 0, 0), tint))
                app.rs.mode = sphereModes[i];
            ImGui::PopStyleColor(3);
            Tip(Fmt("%s  (%d)", ModeName(sphereModes[i]), i + 1).c_str());
        }
        ImGui::PopStyleVar(2);
        ImGui::SameLine();
        // extra modes
        bool extra = app.rs.mode == Shade_Normals || app.rs.mode == Shade_UVChecker || app.rs.mode == Shade_VertexColor;
        if (extra) {   // whole combo (preview field + arrow) on the accent fill, so its text stays readable
            PushAccentButton();
            ImGui::PushStyleColor(ImGuiCol_FrameBg, kAccent);
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, A(kAccent, 0.88f));
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive, A(kAccent, 0.75f));
        }
        ImGui::SetNextItemWidth(Em(extra ? 7.2f : 1.6f));
        bool openCombo = ImGui::BeginCombo("##more", extra ? ModeName(app.rs.mode) : "", extra ? 0 : ImGuiComboFlags_NoPreview);
        if (extra) ImGui::PopStyleColor(8);
        if (openCombo) {
            for (int k = 4; k < 7; ++k)
                if (ImGui::Selectable(Fmt("%s\t%d", ModeName(kModeByKey[k]), k + 1).c_str(), app.rs.mode == kModeByKey[k])) app.rs.mode = kModeByKey[k];
            ImGui::EndCombo();
        }
        Tip(Tr("Інші режими: Normals (5), UV Checker (6), Vertex Color (7)", "More modes: Normals (5), UV Checker (6), Vertex Color (7)"));
        flow("Wire Overlay", Em(0.6f)); ToggleButton("Wire Overlay", &app.rs.wireframe, Tr("Каркас поверх Matcap / Base Color / Render (W)", "Wireframe over Matcap / Base Color / Render (W)"));
        flow("Backfaces"); ToggleButton("Backfaces", &app.rs.backfaces, Tr("Підсвічувати зворотні / вивернуті грані червоним (K)", "Highlight back / flipped faces in red (K)"));
        flow("Bones"); ToggleButton("Bones", &app.rs.skeleton, Tr("Скелет (B)", "Skeleton (B)"));
        flow("Normals"); ToggleButton("Normals", &app.rs.normals, Tr("Нормалі вершин (N)", "Vertex normals (N)"));
        flow("Grid"); ToggleButton("Grid", &app.rs.grid, Tr("Сітка підлоги (G)", "Floor grid (G)"));
        flow("Shadows"); ToggleButton("Shadows", &app.rs.shadows, Tr("М'які тіні (T)", "Soft shadows (T)"));
        flow("Bounds"); ToggleButton("Bounds", &app.rs.bbox, Tr("Габаритна рамка", "Bounding box"));
        flow(ICON_FIT, Em(0.6f));
        if (ImGui::Button(ICON_FIT)) app.frameSelection();
        Tip(Tr("Показати вибране або всю модель (F)", "Frame selection or whole model (F)"));
        flow(ICON_SETTINGS);
        if (ImGui::Button(ICON_SETTINGS) || app.openSettings) { ImGui::OpenPopup("settings"); app.openSettings = false; }
        Tip(Tr("Налаштування перегляду", "View settings"));
        if (ImGui::BeginPopup("settings")) {
            ImGui::SetNextItemWidth(Em(10));
            ImGui::SliderFloat("Exposure", &app.rs.exposure, 0.2f, 3.f, "%.2f");
            ImGui::SetNextItemWidth(Em(10));
            float deg = app.rs.lightYaw * 57.2958f;
            if (ImGui::SliderFloat("Light Rotation", &deg, -180, 180, "%.0f°")) app.rs.lightYaw = deg / 57.2958f;
            ImGui::Checkbox(Tr("Світлий фон", "Light background"), &app.rs.lightBackground);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", Tr("Мова", "Language"));
            ImGui::SameLine();
            const char* langs[] = {"Українська", "English"};
            Segmented("lang", &gLang, langs, 2);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s", Tr("Одиниці", "Units"));
            ImGui::SameLine();
            const char* units[] = {Tr("Як у файлі", "As in file"), "mm", "cm", "m", "in"};
            Segmented("units", &gUnits, units, 5);
            Tip(Tr("Одиниці для Dimensions і Size. FBX указує свої одиниці, glTF завжди в метрах; для інших форматів вважається 1 unit = 1 m, як у Unity.",
                   "Units for Dimensions and Size. FBX states its units, glTF is always metres; other formats assume 1 unit = 1 m, as in Unity."));
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("Up Axis");
            ImGui::SameLine();
            int ax = app.rs.zUpOverride + 1;
            const char* axes[] = {Tr("Авто", "Auto"), "Y", "Z"};
            if (Segmented("upaxis", &ax, axes, 3)) app.rs.zUpOverride = ax - 1;
            ImGui::Separator();
            ImGui::TextDisabled(Tr("ЛКМ — обертання, СКМ — зсув, колесо — масштаб,\nподвійний клік — кадр, Shift+ЛКМ — поворот світла.\nПКМ — політ: WASD, Q / E вниз / вгору,\nShift швидше, колесо — швидкість.",
                                   "LMB orbit, MMB pan, wheel zoom,\ndouble-click frame, Shift+LMB rotate light.\nRMB fly: WASD, Q / E down / up,\nShift faster, wheel speed."));
            ImGui::Separator();
            {
                // a few registry reads; refreshed while the menu is open, so a choice made in Settings shows up
                static AssocState as;
                static double asTime = -10;
                if (ImGui::GetTime() - asTime > 1.5) { as = QueryAssoc(); asTime = ImGui::GetTime(); }
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("%s", Tr("Типовий переглядач", "Default viewer"));
                ImGui::SameLine();
                if (as.ours == as.total && as.total > 0) ImGui::TextColored(ImVec4(0.35f, 0.75f, 0.4f, 1), Tr("✓ для всіх форматів", "✓ for all formats"));
                else ImGui::Text(Tr("%d з %d форматів", "%d of %d formats"), as.ours, as.total);
                ImGui::BeginDisabled(!as.registered || as.ours == as.total);
                if (ImGui::Button(Tr("Зробити Meshlens типовим…", "Make Meshlens the default…"))) { as = MakeDefault(true); asTime = ImGui::GetTime(); }
                ImGui::EndDisabled();
                Tip(as.registered
                    ? Tr("Вільні формати Meshlens бере одразу. Ті, що ви раніше віддали іншій програмі, Windows дозволяє змінити лише в Параметрах: відкриється сторінка Meshlens у «Програми за замовчуванням».",
                         "Free formats are taken at once. Formats you gave to another program can only be changed in Settings: Meshlens's page in Default apps opens.")
                    : Tr("Доступно у встановленій версії (через Meshlens-Setup).", "Available in the installed version (through Meshlens-Setup)."));
            }
            ImGui::Separator();
            ImGui::TextDisabled("Meshlens %s %s", Tr("версія", "version"), MESHLENS_VERSION);
            ImGui::EndPopup();
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(4);
}

static void ViewportTimeline(App& app) {
    Model* m = app.model.get();
    if (!m || m->anims.empty() || app.uvExpanded) return;
    ImGuiWindowFlags fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                          ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking;
    float pad = Em(0.6f);
    float h = ImGui::GetFrameHeight() + Em(0.7f);
    ImGui::SetNextWindowPos(ImVec2(app.vpX + pad, app.vpY + app.vpH - pad - h));
    ImGui::SetNextWindowSize(ImVec2(app.vpW - pad * 2, h));
    ImGui::SetNextWindowBgAlpha(0.88f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(Em(0.35f), Em(0.35f)));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(Em(0.4f), Em(0.25f)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, Em(0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    if (ImGui::Begin("##timeline", nullptr, fl)) {
        if (ImGui::Button(app.anim.playing ? ICON_PAUSE : ICON_PLAY, ImVec2(ImGui::GetFrameHeight() * 1.3f, 0))) {
            if (app.anim.clip < 0) app.setClip(0);
            app.anim.playing = !app.anim.playing;
        }
        Tip(Tr("Пробіл", "Space"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(Em(11));
        const char* cur = app.anim.clip >= 0 ? m->anims[app.anim.clip].name.c_str() : "Bind Pose";
        if (ImGui::BeginCombo("##clip", cur)) {
            if (ImGui::Selectable("Bind Pose", app.anim.clip < 0)) app.setClip(-1);
            for (size_t i = 0; i < m->anims.size(); ++i)
                if (ImGui::Selectable((m->anims[i].name + "##" + std::to_string(i)).c_str(), app.anim.clip == (int)i)) app.setClip((int)i);
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        double len = app.anim.clip >= 0 ? m->anims[app.anim.clip].seconds : 0;
        double fps = app.anim.clip >= 0 ? m->anims[app.anim.clip].fps : 0;
        std::string lbl = fps > 0 ? Fmt(Tr("%.2f / %.2f с · frame %.0f", "%.2f / %.2f s · frame %.0f"), app.anim.time, len, std::floor(app.anim.time * fps + 1e-6))
                                  : Fmt(Tr("%.2f / %.2f с", "%.2f / %.2f s"), app.anim.time, len);
        float lw = ImGui::CalcTextSize(lbl.c_str()).x;
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - lw - Em(0.6f));
        float t = (float)app.anim.time;
        ImGui::BeginDisabled(app.anim.clip < 0);
        if (ImGui::SliderFloat("##t", &t, 0, (float)std::max(len, 1e-3), "")) { app.anim.time = t; app.poseDirty = true; }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextDisabled("%s", lbl.c_str());
    }
    ImGui::End();
    ImGui::PopStyleVar(4);
}

static void ViewportStatus(App& app) {
    if (!app.isLoading() && app.loadError.empty()) return;
    ImGuiWindowFlags fl = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                          ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking;
    ImGui::SetNextWindowPos(ImVec2(app.vpX + app.vpW * 0.5f, app.vpY + app.vpH * 0.5f), 0, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowBgAlpha(0.95f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.f);
    if (ImGui::Begin("##status", nullptr, fl)) {
        if (app.isLoading()) {
            const char* dots[] = {"", ".", "..", "..."};
            ImGui::Text(Tr("Завантаження%s", "Loading%s"), dots[(int)(ImGui::GetTime() * 3) % 4]);
            ImGui::TextDisabled("%s", fs::path(app.loadingPath).filename().u8string().c_str());
        } else {
            ImGui::TextColored(kRed, Tr("Не вдалося відкрити файл", "Could not open the file"));
            ImGui::PushTextWrapPos(Em(30));
            ImGui::TextUnformatted(app.loadError.c_str());
            ImGui::PopTextWrapPos();
            if (ImGui::Button("OK")) app.loadError.clear();
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

// ------------------------------------------------------------------ root
static const char* PanelName(int i) {
    static std::string names[6];
    const char* v[] = {Tr("Огляд", "Overview"), Tr("Ієрархія", "Hierarchy"), Tr("Меші", "Meshes"), Tr("Матеріали", "Materials"), "UV", Tr("Анімація", "Animation")};
    names[i] = std::string(v[i]) + "###panel" + std::to_string(i);
    return names[i].c_str();
}

void DrawUI(App& app) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGuiID dockId = ImGui::GetID("MainDock");
    static ImGuiID rightId = 0;
    static float userW = 0, lastSet = 0;
    float fs = ImGui::GetFontSize();
    float W = vp->WorkSize.x;
    // Sidebar width: about a quarter of the window, never narrower than the content needs
    // nor wider than 45 % of the window; a width set by dragging the splitter is kept.
    float tabsW = ImGui::GetStyle().WindowPadding.x * 2;   // all panel tabs visible without scroll arrows
    for (int i = 0; i < 6; ++i) tabsW += ImGui::CalcTextSize(PanelName(i), nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2 + ImGui::GetStyle().ItemInnerSpacing.x + 2;
    float minW = std::min(std::max(fs * 21.f, tabsW), W * 0.5f), maxW = std::max(minW, W * 0.45f);
    if (userW <= 0) userW = std::clamp(W * 0.26f, fs * 24.f, fs * 32.f);
    if (!rightId) {
        ImGui::DockBuilderRemoveNode(dockId);
        ImGui::DockBuilderAddNode(dockId, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockId, vp->WorkSize);
        ImGuiID main;
        float target = std::clamp(userW, minW, maxW);
        ImGui::DockBuilderSplitNode(dockId, ImGuiDir_Right, target / std::max(W, 1.f), &rightId, &main);
        for (int i = 0; i < 6; ++i) ImGui::DockBuilderDockWindow(PanelName(i), rightId);
        ImGui::DockBuilderFinish(dockId);
        lastSet = target;
    }
    ImGui::DockSpaceOverViewport(dockId, vp, ImGuiDockNodeFlags_PassthruCentralNode | ImGuiDockNodeFlags_NoDockingOverCentralNode |
                                                 ImGuiDockNodeFlags_NoUndocking);
    if (ImGuiDockNode* rn = ImGui::DockBuilderGetNode(rightId)) {
        float cur = rn->Size.x;
        bool mouse = ImGui::IsMouseDown(ImGuiMouseButton_Left);
        if (mouse && std::fabs(cur - lastSet) > 0.5f) { userW = cur; lastSet = cur; }   // user drags the splitter
        float target = std::clamp(userW, minW, maxW);
        if (!mouse && std::fabs(cur - target) > 1.f) {
            ImGui::DockBuilderSetNodeSize(rightId, ImVec2(target, rn->Size.y));
            lastSet = target;
        }
    }
    if (ImGuiDockNode* central = ImGui::DockBuilderGetCentralNode(dockId)) {
        app.vpX = central->Pos.x; app.vpY = central->Pos.y;
        app.vpW = central->Size.x; app.vpH = central->Size.y;
    }

    void (*fns[])(App&) = {PanelOverview, PanelHierarchy, PanelMeshes, PanelMaterials, PanelUV, PanelAnimation};
    // a focus request is repeated for a few frames: on the first frames the tabs are still being docked
    static int pendingFocus = -1, focusFrames = 0;
    if (app.focusTab >= 0) { pendingFocus = app.focusTab; focusFrames = 3; }
    app.focusTab = -1;
    int focus = focusFrames-- > 0 ? pendingFocus : -1;
    for (int i = 0; i < 6; ++i) {
        if (focus == i) ImGui::SetNextWindowFocus();
        if (ImGui::Begin(PanelName(i))) fns[i](app);
        ImGui::End();
    }
    ViewportToolbar(app);
    ViewportTimeline(app);
    ViewportStatus(app);
    UVExpandedWindow(app);
    TextureViewer(app);
}

} // namespace ml
