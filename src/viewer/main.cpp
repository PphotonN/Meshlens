#include "App.h"
#include <glad/glad.h>
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <filesystem>
#include <algorithm>
#include <vector>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace fs = std::filesystem;

namespace ml {

void App::open(const std::wstring& path) {
    if (isLoading()) return;
    loadError.clear();
    loadingPath = path;
    loadStarted = glfwGetTime();
    loading = std::async(std::launch::async, [path] { return LoadModel(path); });
}

void App::pollLoading() {
    if (!loading.valid()) return;
    if (loading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    std::unique_ptr<Model> m = loading.get();
    if (!m->error.empty()) { loadError = m->error; return; }
    if (model) FreeModelGpu(*model);
    model = std::move(m);
    UploadModel(*model);
    selNode = selMesh = selMaterial = viewTexture = uvMesh = matFlash = -1;
    uvChannel = 0; uvBackground = -2; uvZoom = 1; uvPanX = uvPanY = 0;
    anim = AnimState{};
    rs.zUpOverride = -1;
    cam.yaw = 0.7f; cam.pitch = 0.35f;
    cam.frame(renderer.renderBounds(model.get(), rs));
    std::wstring title = L"Meshlens — " + fs::path(model->path).filename().wstring();
    SetWindowTextW(glfwGetWin32Window(window), title.c_str());
}

void App::openDialog() {
    static std::wstring filter;
    static int filterLang = -1;
    if (filterLang != gLang) {
        filterLang = gLang;
        std::wstring exts = Utf8ToWide(SupportedExtensionList());
        filter = gLang == 1 ? L"3D models" : L"3D-моделі";
        filter.push_back(L'\0');
        filter += exts;
        filter.push_back(L'\0');
        filter += gLang == 1 ? L"All files" : L"Усі файли";
        filter.push_back(L'\0');
        filter += L"*.*";
        filter.push_back(L'\0');
    }
    wchar_t buf[MAX_PATH * 4] = L"";
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = glfwGetWin32Window(window);
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = buf;
    ofn.nMaxFile = (DWORD)std::size(buf);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    std::wstring dir;
    if (model) { dir = fs::path(model->path).parent_path().wstring(); ofn.lpstrInitialDir = dir.c_str(); }
    if (GetOpenFileNameW(&ofn)) open(buf);
}

void App::openSibling(int dir) {
    if (!model || isLoading()) return;
    fs::path cur(model->path);
    std::vector<fs::path> files;
    std::error_code ec;
    for (auto& e : fs::directory_iterator(cur.parent_path(), ec)) {
        if (!e.is_regular_file(ec)) continue;
        std::wstring ext = e.path().extension().wstring();
        if (ext.empty()) continue;
        std::transform(ext.begin(), ext.end(), ext.begin(), ::towlower);
        static const wchar_t* skip[] = {L".mtl", L".bin", L".png", L".jpg", L".jpeg", L".tga", L".dds", L".txt", L".json", L".xml", L".ini", L".bmp", L".psd", L".tif", L".tiff"};
        if (std::any_of(std::begin(skip), std::end(skip), [&](const wchar_t* s) { return ext == s; })) continue;
        if (IsSupportedExtension(ext)) files.push_back(e.path());
    }
    if (files.size() < 2) return;
    std::sort(files.begin(), files.end(), [](const fs::path& a, const fs::path& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    auto it = std::find(files.begin(), files.end(), cur);
    int i = it == files.end() ? 0 : (int)(it - files.begin());
    i = (i + dir + (int)files.size()) % (int)files.size();
    open(files[i].wstring());
}

void App::frameSelection() {
    if (!model) return;
    Box b;
    mat4 C = renderer.rootCorrection(model.get(), rs);
    auto addMesh = [&](int mi, int node) {
        const MeshData& md = model->meshes[mi];
        const auto& vs = md.dynamic ? md.deformed : md.verts;
        mat4 M = (!md.influence.empty() || node < 0) ? C : C * FromAi(model->nodes[node].world);
        for (auto& v : vs) b.add(M.point(vec3(v.pos[0], v.pos[1], v.pos[2])));
    };
    if (selMesh >= 0 && selMesh < (int)model->meshes.size()) {
        const MeshData& md = model->meshes[selMesh];
        if (md.nodes.empty()) addMesh(selMesh, -1);
        for (int n : md.nodes) addMesh(selMesh, n);
    } else if (selNode >= 0) {
        std::vector<int> st{selNode};
        while (!st.empty()) {
            int n = st.back(); st.pop_back();
            for (unsigned mi : model->nodes[n].meshes) addMesh((int)mi, n);
            for (int c : model->nodes[n].children) st.push_back(c);
        }
        if (!b.valid()) {   // empty node / bone: frame around its pivot
            const auto& w = model->nodes[selNode].world;
            vec3 p = C.point(vec3(w.a4, w.b4, w.c4));
            float r = renderer.renderBounds(model.get(), rs).radius() * 0.15f;
            b.add(p - vec3(r, r, r)); b.add(p + vec3(r, r, r));
        }
    }
    if (!b.valid()) b = renderer.renderBounds(model.get(), rs);
    cam.frame(b);
}

void App::setClip(int clip) {
    anim.clip = clip;
    anim.time = 0;
    if (clip < 0) anim.playing = false;
    poseDirty = true;
}

} // namespace ml

using namespace ml;

static App* g_app = nullptr;
static GLFWwindow* g_win = nullptr;

static void OnDrop(GLFWwindow*, int count, const char** paths) {
    if (count > 0 && g_app) g_app->open(Utf8ToWide(paths[0]));
}

static void OnScroll(GLFWwindow* w, double dx, double dy) {
    ImGui_ImplGlfw_ScrollCallback(w, dx, dy);
    if (g_app && g_app->flying) {   // wheel while flying: speed, as in Unity
        g_app->flySpeed = std::clamp(g_app->flySpeed * std::pow(1.25f, (float)dy), 0.02f, 50.f);
        return;
    }
    if (!g_app || ImGui::GetIO().WantCaptureMouse) return;
    g_app->cam.dist *= std::pow(0.88f, (float)dy);
    g_app->cam.dist = std::max(g_app->cam.dist, 1e-5f);
}

// Fly mode (Unity Scene view): hold the right button in the viewport, look with the mouse,
// WASD move, Q / E down / up, Shift faster, wheel changes the speed. The orbit pivot stays
// at the same distance in front of the camera, so orbiting after a flight feels natural.
static bool HandleFly(App& app) {
    ImGuiIO& io = ImGui::GetIO();
    bool rmb = glfwGetMouseButton(g_win, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    static double lastX = 0, lastY = 0;
    if (!app.flying) {
        if (!rmb || !ImGui::IsMouseClicked(ImGuiMouseButton_Right) || io.WantCaptureMouse || !app.model) return false;
        app.flying = true;
        glfwSetInputMode(g_win, GLFW_CURSOR, GLFW_CURSOR_DISABLED);   // endless turning; GLFW puts the cursor back after
        if (glfwRawMouseMotionSupported()) glfwSetInputMode(g_win, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
        glfwGetCursorPos(g_win, &lastX, &lastY);
        io.ConfigFlags |= ImGuiConfigFlags_NoMouse;
        return true;
    }
    if (!rmb) {
        app.flying = false;
        glfwSetInputMode(g_win, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        io.ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
        return false;
    }
    double x, y;
    glfwGetCursorPos(g_win, &x, &y);
    float dx = (float)(x - lastX), dy = (float)(y - lastY);
    lastX = x; lastY = y;

    Camera& c = app.cam;
    vec3 eye = c.eye();
    c.yaw -= dx * 0.0035f;
    c.pitch = std::clamp(c.pitch + dy * 0.0035f, -1.55f, 1.55f);
    float cp = std::cos(c.pitch);
    vec3 back(std::sin(c.yaw) * cp, std::sin(c.pitch), std::cos(c.yaw) * cp);   // from target to eye
    vec3 fwd = back * -1.f;
    vec3 right = normalize(cross(fwd, vec3(0, 1, 0)));

    auto key = [&](int k) { return glfwGetKey(g_win, k) == GLFW_PRESS ? 1.f : 0.f; };
    vec3 move = fwd * (key(GLFW_KEY_W) - key(GLFW_KEY_S)) + right * (key(GLFW_KEY_D) - key(GLFW_KEY_A)) +
                vec3(0, 1, 0) * (key(GLFW_KEY_E) - key(GLFW_KEY_Q));
    float r = std::max(app.renderer.renderBounds(app.model.get(), app.rs).radius(), 1e-4f);
    float speed = r * 0.8f * app.flySpeed * (io.KeyShift ? 3.f : 1.f);
    eye += move * (speed * std::min(io.DeltaTime, 0.1f));
    c.target = eye - back * c.dist;
    return true;
}

static void HandleInput(App& app) {
    ImGuiIO& io = ImGui::GetIO();
    if (HandleFly(app)) return;   // keys belong to the flight while it lasts
    // keyboard shortcuts (not while typing)
    if (!io.WantTextInput) {
        bool ctrl = io.KeyCtrl;
        if (ctrl && ImGui::IsKeyPressed(ImGuiKey_O)) app.openDialog();
        if (!ctrl) {
            if (ImGui::IsKeyPressed(ImGuiKey_F)) app.frameSelection();
            if (ImGui::IsKeyPressed(ImGuiKey_W)) app.rs.wireframe = !app.rs.wireframe;
            if (ImGui::IsKeyPressed(ImGuiKey_K)) app.rs.backfaces = !app.rs.backfaces;
            if (ImGui::IsKeyPressed(ImGuiKey_B)) app.rs.skeleton = !app.rs.skeleton;
            if (ImGui::IsKeyPressed(ImGuiKey_N)) app.rs.normals = !app.rs.normals;
            if (ImGui::IsKeyPressed(ImGuiKey_G)) app.rs.grid = !app.rs.grid;
            if (ImGui::IsKeyPressed(ImGuiKey_T)) app.rs.shadows = !app.rs.shadows;
            for (int i = 0; i < 7; ++i)
                if (ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_1 + i))) app.rs.mode = kModeByKey[i];
            if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                if (app.uvExpanded) app.uvExpanded = false;
                else app.selNode = app.selMesh = -1;
            }
            if (!io.WantCaptureKeyboard || !ImGui::IsAnyItemActive()) {
                if (ImGui::IsKeyPressed(ImGuiKey_Space) && app.model && !app.model->anims.empty()) {
                    if (app.anim.clip < 0) app.setClip(0);
                    app.anim.playing = !app.anim.playing;
                }
                if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, false) && !io.NavActive) app.openSibling(+1);
                if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false) && !io.NavActive) app.openSibling(-1);
            }
        }
    }
    // mouse in viewport
    if (io.WantCaptureMouse) return;
    ImVec2 d = io.MouseDelta;
    float r = app.model ? app.renderer.renderBounds(app.model.get(), app.rs).radius() : 1.f;
    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { app.selNode = app.selMesh = -1; app.frameSelection(); }
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && io.KeyShift) {
        app.rs.lightYaw += d.x * 0.01f;
    } else if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && !io.KeyCtrl) {
        app.cam.yaw -= d.x * 0.008f;
        app.cam.pitch = std::clamp(app.cam.pitch + d.y * 0.008f, -1.55f, 1.55f);
    } else if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) || (ImGui::IsMouseDown(ImGuiMouseButton_Left) && io.KeyCtrl)) {
        mat4 V = app.cam.view();
        vec3 right(V.at(0, 0), V.at(0, 1), V.at(0, 2)), up(V.at(1, 0), V.at(1, 1), V.at(1, 2));
        float k = app.cam.dist * 2.f * std::tan(app.cam.fov * 0.5f) / std::max(app.vpH, 1.f);
        app.cam.target += right * (-d.x * k) + up * (d.y * k);
    }
    (void)r;
}

// System theme: accent colour from the Windows accent palette, light / dark app mode.
struct SystemTheme { float accent[3]; bool light; bool operator!=(const SystemTheme& o) const { return light != o.light || accent[0] != o.accent[0] || accent[1] != o.accent[1] || accent[2] != o.accent[2]; } };

static SystemTheme ReadSystemTheme() {
    SystemTheme t{{0.30f, 0.62f, 1.0f}, false};
    DWORD v = 1, sz = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme",
                     RRF_RT_REG_DWORD, nullptr, &v, &sz) == ERROR_SUCCESS)
        t.light = v != 0;
    BYTE pal[32];
    DWORD psz = sizeof pal;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent", L"AccentPalette",
                     RRF_RT_REG_BINARY, nullptr, pal, &psz) == ERROR_SUCCESS && psz >= 32) {
        // palette: light3, light2, light1, base, dark1, dark2, dark3 (RGBA). Windows uses light2 on dark, dark1 on light.
        const BYTE* c = pal + (t.light ? 4 * 4 : 1 * 4);
        for (int i = 0; i < 3; ++i) t.accent[i] = c[i] / 255.f;
    } else {
        DWORD col = 0;
        BOOL opaque;
        if (SUCCEEDED(DwmGetColorizationColor(&col, &opaque))) {
            t.accent[0] = ((col >> 16) & 255) / 255.f; t.accent[1] = ((col >> 8) & 255) / 255.f; t.accent[2] = (col & 255) / 255.f;
        }
    }
    return t;
}

static void ApplyTheme(GLFWwindow* win, App& app, const SystemTheme& t, float scale) {
    SetupStyle(scale, t.accent, t.light);
    // the outline uses the accent in linear space
    for (int i = 0; i < 3; ++i) {
        float c = t.accent[i];
        app.rs.accent[i] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
    }
    // keep it bright enough to read on the dark viewport
    float mx = std::max({app.rs.accent[0], app.rs.accent[1], app.rs.accent[2], 1e-3f});
    if (mx < 0.6f) for (float& c : app.rs.accent) c = std::min(1.f, c * 0.6f / mx);
    app.rs.uiScale = scale;
    BOOL dark = t.light ? FALSE : TRUE;
    DwmSetWindowAttribute(glfwGetWin32Window(win), 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof dark);
}

static std::wstring ExeDir() {
    wchar_t buf[MAX_PATH];
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return fs::path(buf).parent_path().wstring();
}

// ---- window placement -------------------------------------------------------------
// Windows does not remember where a plain Win32 window was: every app does it itself.
// We keep the last normal rect (screen pixels) and the maximized flag in HKCU\Software\Meshlens.
struct SavedPlacement { RECT rc; DWORD maximized; };

static RECT WorkAreaFor(const RECT& r) {
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &mi);
    return mi.rcWork;
}

// Size limited to the work area, then moved so that the whole window is inside it.
static RECT FitInto(RECT r, const RECT& wa) {
    int w = std::min<int>(r.right - r.left, wa.right - wa.left);
    int h = std::min<int>(r.bottom - r.top, wa.bottom - wa.top);
    int x = std::clamp<int>(r.left, wa.left, wa.right - w);
    int y = std::clamp<int>(r.top, wa.top, wa.bottom - h);
    return {x, y, x + w, y + h};
}

// Another Meshlens window already at this spot (a second file opened): cascade so both show.
static bool MeshlensWindowAt(HWND self, int x, int y) {
    struct Q { HWND self; int x, y; bool hit; } q{self, x, y, false};
    EnumWindows([](HWND h, LPARAM lp) -> BOOL {
        Q& q = *(Q*)lp;
        wchar_t cls[16] = {}, title[16] = {};
        if (h == q.self || !IsWindowVisible(h) || IsIconic(h)) return TRUE;
        GetClassNameW(h, cls, 16);
        GetWindowTextW(h, title, 16);
        if (wcscmp(cls, L"GLFW30") || wcsncmp(title, L"Meshlens", 8)) return TRUE;
        RECT r;
        GetWindowRect(h, &r);
        if (std::abs(r.left - q.x) < 8 && std::abs(r.top - q.y) < 8) { q.hit = true; return FALSE; }
        return TRUE;
    }, (LPARAM)&q);
    return q.hit;
}

// Returns true when the window should open maximized.
static bool PlaceWindow(HWND hwnd, float dpiScale) {
    SavedPlacement sp{};
    DWORD sz = sizeof sp;
    RECT r;
    bool maximized = false;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Meshlens", L"Window", RRF_RT_REG_BINARY, nullptr, &sp, &sz) == ERROR_SUCCESS &&
        sz == sizeof sp && sp.rc.right - sp.rc.left >= 320 && sp.rc.bottom - sp.rc.top >= 240) {
        // where the user left it; a monitor that is gone falls back to the nearest one
        r = FitInto(sp.rc, WorkAreaFor(sp.rc));
        maximized = sp.maximized != 0;
    } else {
        // first start: centred on the monitor under the cursor
        POINT pt;
        GetCursorPos(&pt);
        MONITORINFO mi{sizeof mi};
        GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY), &mi);
        const RECT& wa = mi.rcWork;
        int ww = wa.right - wa.left, wh = wa.bottom - wa.top;
        int w = std::min((int)(1500 * dpiScale), ww * 88 / 100), h = std::min((int)(900 * dpiScale), wh * 88 / 100);
        int x = wa.left + (ww - w) / 2, y = wa.top + (wh - h) / 2;
        r = {x, y, x + w, y + h};
    }
    for (int i = 0; i < 8 && MeshlensWindowAt(hwnd, r.left, r.top); ++i) {
        OffsetRect(&r, 32, 32);
        r = FitInto(r, WorkAreaFor(r));
    }
    // twice: moving onto a monitor with another DPI makes GLFW rescale the window once
    for (int i = 0; i < 2; ++i)
        SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
    return maximized;
}

static void SaveWindowPlacement(HWND hwnd, const RECT& normal) {
    SavedPlacement sp{normal, IsZoomed(hwnd) ? 1u : 0u};
    RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Meshlens", L"Window", REG_BINARY, &sp, sizeof sp);
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    // Test hook: Meshlens.exe --unity-dump model.fbx out.txt  (transforms as Unity will import them)
    if (argc >= 4 && std::wstring(argv[1]) == L"--unity-dump") {
        auto model = LoadModel(argv[2]);
        FILE* f = _wfopen(argv[3], L"wb");
        if (!f) return 2;
        auto num = [](float v) {
            char b[32];
            snprintf(b, sizeof b, "%.5f", std::fabs(v) < 5e-6f ? 0.f : v);
            std::string t = b;
            while (!t.empty() && t.back() == '0') t.pop_back();
            if (!t.empty() && t.back() == '.') t.pop_back();
            return t == "-0" ? std::string("0") : t;
        };
        auto v3 = [&](const aiVector3D& v) { return num(v.x) + " " + num(v.y) + " " + num(v.z); };
        if (model && model->error.empty()) {
            UnityImport u = ComputeUnityImport(*model, 2);
            fprintf(f, "fileScale %s axisConverted %d\n", num((float)u.fileScale).c_str(), (int)u.axisConverted);
            for (auto& x : u.items)
                fprintf(f, "%s%s | P %s | R %s | S %s | #%d\n", std::string(x.depth * 2, ' ').c_str(), x.name.c_str(),
                        v3(x.pos).c_str(), v3(x.rot).c_str(), v3(x.scale).c_str(), x.node);
        } else fprintf(f, "error\n");
        fclose(f);
        return 0;
    }

    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_SAMPLES, 8);
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* win = glfwCreateWindow(1500, 900, "Meshlens", nullptr, nullptr);
    if (!win) {
        glfwWindowHint(GLFW_SAMPLES, 0);
        win = glfwCreateWindow(1500, 900, "Meshlens", nullptr, nullptr);
        if (!win) { MessageBoxW(nullptr, L"Потрібна відеокарта з OpenGL 3.3", L"Meshlens", MB_ICONERROR); return 1; }
    }
    HWND hwnd = glfwGetWin32Window(win);
    if (HICON ic = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1))) {
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)ic);
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)ic);
    }
    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);
    gladLoadGLLoader((GLADloadproc)glfwGetProcAddress);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.IniFilename = nullptr;   // layout is computed from the window size every start
    float xs = 1, ys = 1;
    glfwGetWindowContentScale(win, &xs, &ys);
    float scale = std::max(1.f, xs);
    // fonts are rasterised on demand at the current size (ImGui 1.92), so one source covers every DPI
    ImFont* font = nullptr;
    for (const char* f : {"C:\\Windows\\Fonts\\SegUIVar.ttf", "C:\\Windows\\Fonts\\segoeui.ttf"})
        if (!font && fs::exists(f)) font = io.Fonts->AddFontFromFileTTF(f, 15.f);
    if (font) {
        ImFontConfig cfg;
        cfg.MergeMode = true;
        if (fs::exists("C:\\Windows\\Fonts\\seguisym.ttf")) io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\seguisym.ttf", 15.f, &cfg);
        if (fs::exists("C:\\Windows\\Fonts\\SegoeIcons.ttf")) io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\SegoeIcons.ttf", 15.f, &cfg);
        else if (fs::exists("C:\\Windows\\Fonts\\segmdl2.ttf")) io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segmdl2.ttf", 15.f, &cfg);
    } else io.Fonts->AddFontDefault();
    ImGui_ImplGlfw_InitForOpenGL(win, true);
    ImGui_ImplOpenGL3_Init("#version 330 core");

    App app;
    g_app = &app;
    g_win = win;
    app.window = win;
    app.renderer.init();
    {   // UI language, remembered per user (Ukrainian by default)
        DWORD v = 0, sz = sizeof v;
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Meshlens", L"Language", RRF_RT_REG_DWORD, nullptr, &v, &sz) == ERROR_SUCCESS) gLang = v == 1 ? 1 : 0;
        sz = sizeof v;
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Meshlens", L"Units", RRF_RT_REG_DWORD, nullptr, &v, &sz) == ERROR_SUCCESS && v <= 4) gUnits = (int)v;
    }
    int savedLang = gLang, savedUnits = gUnits;
    SystemTheme theme = ReadSystemTheme();
    ApplyTheme(win, app, theme, scale);
    app.rs.lightBackground = theme.light;
    glfwSetDropCallback(win, OnDrop);
    glfwSetScrollCallback(win, OnScroll);
    std::wstring shotPath;
    int shotFrames = 0;
    std::wstring shotOps;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--shot" && i + 1 < argc) shotPath = argv[++i];
        else if (a == L"--size" && i + 2 < argc) { int w = _wtoi(argv[++i]), h = _wtoi(argv[++i]); glfwSetWindowSize(win, w, h); }
        else if (a == L"--ops" && i + 1 < argc) shotOps = argv[++i];
        else if (!app.isLoading()) app.open(a);
    }
    LocalFree(argv);
    // --ops: test helper, e.g. "tab=3;mode=4;wire;skel;anim=0;t=0.5;node=2;mesh=0;tex=0"
    auto applyOps = [&]() {
        size_t p = 0;
        while (p < shotOps.size()) {
            size_t e = shotOps.find(L';', p);
            std::wstring op = shotOps.substr(p, e == std::wstring::npos ? std::wstring::npos : e - p);
            p = e == std::wstring::npos ? shotOps.size() : e + 1;
            size_t eq = op.find(L'=');
            std::wstring k = op.substr(0, eq);
            double v = eq == std::wstring::npos ? 0 : _wtof(op.c_str() + eq + 1);
            if (k == L"tab") app.focusTab = (int)v;
            else if (k == L"mode") app.rs.mode = kModeByKey[std::clamp((int)v, 1, 7) - 1];
            else if (k == L"uvbig") app.uvExpanded = true;
            else if (k == L"uvbg") app.uvBackground = (int)v;
            else if (k == L"uvview") app.uvView = (int)v;
            else if (k == L"uvset") app.rs.uvSet = (int)v;
            else if (k == L"chk") app.rs.checkerRes = (int)v;
            else if (k == L"dark") app.rs.lightBackground = false;
            else if (k == L"lang") { gLang = (int)v; savedLang = gLang; }   // test only, not remembered
            else if (k == L"units") { gUnits = (int)v; savedUnits = gUnits; }
            else if (k == L"settings") app.openSettings = true;
            else if (k == L"lighttheme") { theme.light = true; ApplyTheme(win, app, theme, scale); app.rs.lightBackground = true; }
            else if (k == L"wire") app.rs.wireframe = true;
            else if (k == L"skel") app.rs.skeleton = true;
            else if (k == L"normals") app.rs.normals = true;
            else if (k == L"anim") app.setClip((int)v);
            else if (k == L"t") { app.anim.time = v; app.poseDirty = true; }
            else if (k == L"node") app.selNode = (int)v;
            else if (k == L"frame") app.frameSelection();
            else if (k == L"mesh") app.selMesh = (int)v;
            else if (k == L"matflash") { app.matFlash = app.selMaterial = (int)v; app.matFlashT = -1; }
            else if (k == L"tex") app.viewTexture = (int)v;
            else if (k == L"light") app.rs.lightBackground = true;
            else if (k == L"yaw") app.cam.yaw = (float)v;
            else if (k == L"pitch") app.cam.pitch = (float)v;
        }
    };

    bool sizeFromArgs = false;
    for (int i = 1; i < argc; ++i) if (std::wstring(argv[i]) == L"--size") sizeFromArgs = true;
    bool startMaximized = !sizeFromArgs && PlaceWindow(hwnd, scale);
    RECT normalRect{};
    GetWindowRect(hwnd, &normalRect);
    if (startMaximized) glfwMaximizeWindow(win);
    glfwShowWindow(win);
    double last = glfwGetTime();
    int idleFrames = 0;
    while (!glfwWindowShouldClose(win)) {
        if (!IsZoomed(hwnd) && !IsIconic(hwnd)) GetWindowRect(hwnd, &normalRect);
        bool busy = app.anim.playing || app.isLoading() || idleFrames < 3 || !shotPath.empty() || app.matFlash >= 0 || app.flying;
        if (busy) glfwPollEvents();
        else { glfwWaitEventsTimeout(0.5); idleFrames = 0; }
        idleFrames++;
        double now = glfwGetTime();
        double dt = std::min(now - last, 0.1);
        last = now;

        bool wasLoading = app.isLoading();
        app.pollLoading();
        if (wasLoading && !app.isLoading()) idleFrames = 0;

        {   // follow DPI and system theme changes (cheap: a registry read when the window regains focus)
            static bool focused = true;
            bool f = glfwGetWindowAttrib(win, GLFW_FOCUSED) != 0;
            float cxs = 1, cys = 1;
            glfwGetWindowContentScale(win, &cxs, &cys);
            float ns = std::max(1.f, cxs);
            bool changed = std::fabs(ns - scale) > 0.01f;
            if (f && !focused) {
                SystemTheme t = ReadSystemTheme();
                if (t != theme) { if (t.light != theme.light) app.rs.lightBackground = t.light; theme = t; changed = true; }
            }
            focused = f;
            if (changed) { scale = ns; ApplyTheme(win, app, theme, scale); }
        }
        if (gUnits != savedUnits) {
            savedUnits = gUnits;
            DWORD v = (DWORD)gUnits;
            RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Meshlens", L"Units", REG_DWORD, &v, sizeof v);
        }
        if (gLang != savedLang) {
            savedLang = gLang;
            DWORD v = (DWORD)gLang;
            RegSetKeyValueW(HKEY_CURRENT_USER, L"Software\\Meshlens", L"Language", REG_DWORD, &v, sizeof v);
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        HandleInput(app);
        DrawUI(app);
        ImGui::Render();

        if (app.model) {
            if (app.anim.playing && app.anim.clip >= 0) {
                const AnimInfo& a = app.model->anims[app.anim.clip];
                app.anim.time += dt * app.anim.speed;
                if (app.anim.time > a.seconds) {
                    if (app.anim.loop && a.seconds > 0) app.anim.time = std::fmod(app.anim.time, a.seconds);
                    else { app.anim.time = a.seconds; app.anim.playing = false; }
                }
                app.poseDirty = true;
            }
            if (app.poseDirty) {
                EvaluatePose(*app.model, app.anim);
                UpdateDeformation(*app.model);
                app.poseDirty = false;
            }
        }

        int fbw, fbh, ww, wh;
        glfwGetFramebufferSize(win, &fbw, &fbh);
        glfwGetWindowSize(win, &ww, &wh);
        glViewport(0, 0, fbw, fbh);
        glClearColor(theme.light ? 0.953f : 0.125f, theme.light ? 0.953f : 0.125f, theme.light ? 0.953f : 0.125f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        float sx = ww ? (float)fbw / ww : 1, sy = wh ? (float)fbh / wh : 1;
        ImVec2 vpos = ImGui::GetMainViewport()->Pos;
        int vx = (int)((app.vpX - vpos.x) * sx), vw = (int)(app.vpW * sx), vh = (int)(app.vpH * sy);
        int vy = fbh - (int)((app.vpY - vpos.y) * sy) - vh;
        // material highlight: full for 0.4 s, then fades out over 1.2 s
        app.rs.flashMaterial = app.matFlash;
        if (app.matFlash >= 0) {
            double t = app.matFlashT < 0 ? 0 : ImGui::GetTime() - app.matFlashT;
            float k = (float)std::clamp((t - 0.4) / 1.2, 0.0, 1.0);
            app.rs.flashAlpha = 1.f - k * k * (3 - 2 * k);
            if (k >= 1) app.matFlash = -1;
        }
        app.renderer.draw(app.model.get(), app.cam, vx, vy, vw, vh, app.rs, app.selNode, app.selMesh);
        glViewport(0, 0, fbw, fbh);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (!shotPath.empty() && !app.isLoading()) {
            if (++shotFrames == 2) applyOps();
            if (shotFrames == 8) {
                std::vector<unsigned char> px((size_t)fbw * fbh * 4);
                glReadBuffer(GL_BACK);
                glReadPixels(0, 0, fbw, fbh, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
                stbi_flip_vertically_on_write(1);
                stbi_write_png(WideToUtf8(shotPath).c_str(), fbw, fbh, 4, px.data(), fbw * 4);
                glfwSetWindowShouldClose(win, 1);
            }
        }
        glfwSwapBuffers(win);
    }
    if (shotPath.empty() && !sizeFromArgs) SaveWindowPlacement(hwnd, normalRect);
    if (app.loading.valid()) app.loading.wait();
    if (app.model) FreeModelGpu(*app.model);
    app.renderer.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(win);
    glfwTerminate();
    return 0;
}
