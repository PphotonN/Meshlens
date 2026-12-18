// Calls MeshlensThumb.dll exactly like Explorer does (stream -> IThumbnailProvider) and
// writes the result as PNG, composited over a light and a dark background.
// usage: MeshlensThumbTest <model> <out.png> [size]
#include <windows.h>
#include <shlwapi.h>
#include <thumbcache.h>
#include <cstdio>
#include <chrono>
#include <vector>
#include <string>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#include "Import.h"

static const CLSID CLSID_MeshlensThumb = {0x615551df, 0x79ad, 0x4c22, {0x9e, 0xbf, 0x56, 0xc1, 0xd5, 0x68, 0xab, 0xe9}};
typedef HRESULT(STDAPICALLTYPE* GetClassObjectFn)(REFCLSID, REFIID, void**);

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { fwprintf(stderr, L"usage: %s model out.png [size]\n", argv[0]); return 2; }
    int size = argc > 3 ? _wtoi(argv[3]) : 256;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    wchar_t dll[MAX_PATH];
    GetModuleFileNameW(nullptr, dll, MAX_PATH);
    PathRemoveFileSpecW(dll);
    PathAppendW(dll, L"MeshlensThumb.dll");
    HMODULE mod = LoadLibraryW(dll);
    if (!mod) { fprintf(stderr, "cannot load dll\n"); return 1; }
    auto get = (GetClassObjectFn)GetProcAddress(mod, "DllGetClassObject");
    IClassFactory* cf = nullptr;
    if (FAILED(get(CLSID_MeshlensThumb, IID_PPV_ARGS(&cf)))) { fprintf(stderr, "no class\n"); return 1; }
    IThumbnailProvider* tp = nullptr;
    cf->CreateInstance(nullptr, IID_PPV_ARGS(&tp));
    IInitializeWithStream* init = nullptr;
    tp->QueryInterface(IID_PPV_ARGS(&init));
    IStream* st = nullptr;
    if (FAILED(SHCreateStreamOnFileEx(argv[1], STGM_READ | STGM_SHARE_DENY_WRITE, 0, FALSE, nullptr, &st))) { fprintf(stderr, "no file\n"); return 1; }
    STATSTG ss{};
    st->Stat(&ss, STATFLAG_DEFAULT);
    printf("stream name: %ls\n", ss.pwcsName ? ss.pwcsName : L"(none)");
    CoTaskMemFree(ss.pwcsName);
    auto t0 = std::chrono::steady_clock::now();
    HRESULT hr = init->Initialize(st, STGM_READ);
    HBITMAP bmp = nullptr;
    WTS_ALPHATYPE at;
    if (SUCCEEDED(hr)) hr = tp->GetThumbnail(size, &bmp, &at);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    printf("hr=0x%08lx time=%.0f ms\n", (unsigned long)hr, ms);
    if (FAILED(hr) || !bmp) {
        std::vector<uint8_t> bytes;
        FILE* f = _wfopen(argv[1], L"rb");
        if (f) { fseek(f, 0, SEEK_END); bytes.resize(ftell(f)); fseek(f, 0, SEEK_SET); fread(bytes.data(), 1, bytes.size(), f); fclose(f); }
        std::wstring e = PathFindExtensionW(argv[1]);
        auto r = ml::ImportMemory(bytes.data(), bytes.size(), ml::WideToUtf8(e.substr(1)), ml::ImportMode::Thumbnail);
        printf("memory import: %s\n", r.scene ? "ok" : r.error.c_str());
        return 1;
    }
    DIBSECTION ds{};
    GetObject(bmp, sizeof ds, &ds);
    int w = ds.dsBm.bmWidth, h = ds.dsBm.bmHeight;
    const uint8_t* src = (const uint8_t*)ds.dsBm.bmBits;
    std::vector<uint8_t> out((size_t)w * 2 * h * 3);
    const uint8_t bgs[2] = {243, 32};
    for (int b = 0; b < 2; ++b)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const uint8_t* p = src + ((size_t)y * w + x) * 4;
                uint8_t* o = &out[((size_t)y * w * 2 + b * w + x) * 3];
                float a = p[3] / 255.f;
                o[0] = (uint8_t)std::min(255.f, p[2] + bgs[b] * (1 - a));
                o[1] = (uint8_t)std::min(255.f, p[1] + bgs[b] * (1 - a));
                o[2] = (uint8_t)std::min(255.f, p[0] + bgs[b] * (1 - a));
            }
    stbi_write_png(ml::WideToUtf8(argv[2]).c_str(), w * 2, h, 3, out.data(), w * 2 * 3);
    DeleteObject(bmp);
    init->Release(); tp->Release(); st->Release(); cf->Release();
    return 0;
}
