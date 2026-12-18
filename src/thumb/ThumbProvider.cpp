// Explorer thumbnail handler (IThumbnailProvider) for every format Assimp reads.
// Runs in the isolated thumbnail process (dllhost), initialised with a stream.
#include <windows.h>
#include <shlwapi.h>
#include <thumbcache.h>
#include <propsys.h>
#include <new>
#include <string>
#include <vector>
#include <filesystem>
#include "Import.h"
#include "SoftRaster.h"

// {615551DF-79AD-4C22-9EBF-56C1D568ABE9}
static const CLSID CLSID_MeshlensThumb = {0x615551df, 0x79ad, 0x4c22, {0x9e, 0xbf, 0x56, 0xc1, 0xd5, 0x68, 0xab, 0xe9}};

static LONG g_refs = 0;
static HINSTANCE g_inst = nullptr;

namespace {

const ULONGLONG kMaxBytes = 1024ull << 20; // ignore files above 1 GB

class ThumbProvider final : public IThumbnailProvider, public IInitializeWithStream {
public:
    ThumbProvider() { InterlockedIncrement(&g_refs); }
    ~ThumbProvider() { InterlockedDecrement(&g_refs); }

    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        static const QITAB qit[] = {
            QITABENT(ThumbProvider, IInitializeWithStream),
            QITABENT(ThumbProvider, IThumbnailProvider),
            {nullptr, 0},
        };
        return QISearch(this, qit, riid, ppv);
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return InterlockedIncrement(&ref_); }
    IFACEMETHODIMP_(ULONG) Release() override {
        ULONG r = InterlockedDecrement(&ref_);
        if (!r) delete this;
        return r;
    }

    IFACEMETHODIMP Initialize(IStream* stream, DWORD) override {
        if (!stream) return E_INVALIDARG;
        if (!data_.empty()) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        STATSTG st{};
        if (SUCCEEDED(stream->Stat(&st, STATFLAG_DEFAULT))) {
            if (st.pwcsName) { name_ = st.pwcsName; CoTaskMemFree(st.pwcsName); }
            if (st.cbSize.QuadPart > kMaxBytes) return E_FAIL;
        }
        LARGE_INTEGER zero{};
        stream->Seek(zero, STREAM_SEEK_SET, nullptr);
        std::vector<uint8_t> buf;
        const ULONG chunk = 1 << 20;
        for (;;) {
            size_t off = buf.size();
            buf.resize(off + chunk);
            ULONG got = 0;
            HRESULT hr = stream->Read(buf.data() + off, chunk, &got);
            buf.resize(off + got);
            if (FAILED(hr)) return hr;
            if (got == 0 || hr == S_FALSE) break;
            if (buf.size() > kMaxBytes) return E_FAIL;
        }
        if (buf.empty()) return E_FAIL;
        data_.swap(buf);
        return S_OK;
    }

    IFACEMETHODIMP GetThumbnail(UINT cx, HBITMAP* phbmp, WTS_ALPHATYPE* alpha) override {
        if (!phbmp || !alpha) return E_POINTER;
        *phbmp = nullptr;
        if (data_.empty()) return E_UNEXPECTED;
        int size = (int)std::clamp<UINT>(cx, 16, 1024);
        std::vector<uint8_t> px;
        if (!SafeRender(size, px)) return E_FAIL;
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = size;
        bi.bmiHeader.biHeight = -size; // top-down
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bmp) return E_OUTOFMEMORY;
        memcpy(bits, px.data(), px.size());
        *phbmp = bmp;
        *alpha = WTSAT_ARGB;
        return S_OK;
    }

private:
    bool Render(int size, std::vector<uint8_t>& px) {
        namespace fs = std::filesystem;
        std::error_code ec;
        std::wstring ext = fs::path(name_).extension().wstring();
        std::string hint = ml::WideToUtf8(ext.size() > 1 ? ext.substr(1) : ext);
        ml::ImportResult r;
        std::wstring path;
        // A full path lets glTF .bin files and external textures resolve.
        if (fs::path(name_).is_absolute() && fs::is_regular_file(name_, ec)) {
            path = name_;
            r = ml::ImportFile(path, ml::ImportMode::Thumbnail);
        }
        if (!r.scene) r = ml::ImportMemory(data_.data(), data_.size(), hint, ml::ImportMode::Thumbnail);
        if (!r.scene) return false;
        return ml::RenderThumbnail(r.scene, path, ml::GuessZUp(r.scene, name_), size, px);
    }

    // A malformed file must not take the thumbnail host down with an access violation.
    static int Filter(unsigned code) {
        return code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_STACK_OVERFLOW || code == EXCEPTION_INT_DIVIDE_BY_ZERO
                   ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
    }
    static bool RenderTrampoline(ThumbProvider* self, int size, std::vector<uint8_t>* px) {
        try { return self->Render(size, *px); } catch (...) { return false; }
    }
    bool SafeRender(int size, std::vector<uint8_t>& px) {
        __try { return RenderTrampoline(this, size, &px); }
        __except (Filter(GetExceptionCode())) { return false; }
    }

    LONG ref_ = 1;
    std::vector<uint8_t> data_;
    std::wstring name_;
};

class Factory final : public IClassFactory {
public:
    IFACEMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        static const QITAB qit[] = {QITABENT(Factory, IClassFactory), {nullptr, 0}};
        return QISearch(this, qit, riid, ppv);
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return 2; }
    IFACEMETHODIMP_(ULONG) Release() override { return 1; }
    IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
        if (outer) return CLASS_E_NOAGGREGATION;
        auto* p = new (std::nothrow) ThumbProvider();
        if (!p) return E_OUTOFMEMORY;
        HRESULT hr = p->QueryInterface(riid, ppv);
        p->Release();
        return hr;
    }
    IFACEMETHODIMP LockServer(BOOL lock) override {
        if (lock) InterlockedIncrement(&g_refs); else InterlockedDecrement(&g_refs);
        return S_OK;
    }
};

Factory g_factory;

} // namespace

BOOL APIENTRY DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { g_inst = inst; DisableThreadLibraryCalls(inst); }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (clsid != CLSID_MeshlensThumb) return CLASS_E_CLASSNOTAVAILABLE;
    return g_factory.QueryInterface(riid, ppv);
}

STDAPI DllCanUnloadNow() { return g_refs == 0 ? S_OK : S_FALSE; }
