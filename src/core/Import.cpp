#include "Import.h"
#include <assimp/postprocess.h>
#include <assimp/config.h>
#include <assimp/BaseImporter.h>
#include <windows.h>
#include <chrono>
#include <cmath>
#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;

namespace ml {

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

static void Configure(Assimp::Importer& imp, ImportMode mode) {
    imp.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, true);   // exact FBX transforms; helpers are hidden in the UI
    imp.SetPropertyInteger(AI_CONFIG_PP_LBW_MAX_WEIGHTS, 4);
    imp.SetPropertyFloat(AI_CONFIG_PP_GSN_MAX_SMOOTHING_ANGLE, 80.f);
    imp.SetPropertyInteger(AI_CONFIG_PP_SBP_REMOVE, 0);
    if (mode == ImportMode::Thumbnail) {
        imp.SetPropertyBool(AI_CONFIG_IMPORT_FBX_READ_ANIMATIONS, false);
        imp.SetPropertyBool(AI_CONFIG_IMPORT_NO_SKELETON_MESHES, true);
    }
}

static unsigned PostFlags(ImportMode mode) {
    unsigned f = aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_SortByPType |
                 aiProcess_FlipUVs | aiProcess_FindInvalidData;
    if (mode == ImportMode::Viewer)
        f |= aiProcess_JoinIdenticalVertices | aiProcess_LimitBoneWeights | aiProcess_CalcTangentSpace |
             aiProcess_PopulateArmatureData | aiProcess_GenBoundingBoxes;
    return f;
}

static SourceStats Collect(const aiScene* s) {
    SourceStats st;
    if (!s) return st;
    for (unsigned i = 0; i < s->mNumMeshes; ++i) {
        const aiMesh* m = s->mMeshes[i];
        st.vertices += m->mNumVertices;
        st.faces += m->mNumFaces;
        if (m->mNormals)
            for (unsigned v = 0; v < m->mNumVertices; ++v) {
                const aiVector3D& n = m->mNormals[v];
                float l = n.SquareLength();
                if (!(l > 1e-12f) || !std::isfinite(l)) st.badNormals++;
            }
        for (unsigned f = 0; f < m->mNumFaces; ++f) {
            unsigned n = m->mFaces[f].mNumIndices;
            if (n == 1) st.points++;
            else if (n == 2) st.lines++;
            else if (n == 3) st.triangles++;
            else if (n == 4) st.quads++;
            else st.ngons++;
        }
        if (m->mNumBones) {
            std::vector<unsigned char> cnt(m->mNumVertices, 0);
            for (unsigned b = 0; b < m->mNumBones; ++b)
                for (unsigned w = 0; w < m->mBones[b]->mNumWeights; ++w) {
                    const aiVertexWeight& vw = m->mBones[b]->mWeights[w];
                    if (vw.mVertexId < cnt.size() && vw.mWeight > 0 && cnt[vw.mVertexId] < 255)
                        st.maxInfluences = std::max<int>(st.maxInfluences, ++cnt[vw.mVertexId]);
                }
        }
    }
    return st;
}

static std::string FormatName(Assimp::Importer& imp, const std::string& ext) {
    size_t idx = imp.GetImporterIndex(ext.c_str());
    if (idx == (size_t)-1) return ext;
    const aiImporterDesc* d = imp.GetImporterInfo(idx);
    return d && d->mName ? d->mName : ext;
}

static void Finish(ImportResult& r, const std::string& ext, ImportMode mode,
                   std::chrono::steady_clock::time_point t0) {
    if (!r.scene) { r.error = r.importer->GetErrorString(); return; }
    r.source = Collect(r.scene);
    r.scene = r.importer->ApplyPostProcessing(PostFlags(mode));
    if (!r.scene) r.error = r.importer->GetErrorString();
    r.formatName = FormatName(*r.importer, ext);
    r.loadSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

ImportResult ImportFile(const std::wstring& path, ImportMode mode) {
    ImportResult r;
    r.importer = std::make_unique<Assimp::Importer>();
    Configure(*r.importer, mode);
    auto t0 = std::chrono::steady_clock::now();
    std::string ext = WideToUtf8(fs::path(path).extension().wstring());
    if (!ext.empty() && ext[0] == '.') ext.erase(0, 1);
    r.scene = r.importer->ReadFile(WideToUtf8(path), 0);
    Finish(r, ext, mode, t0);
    return r;
}

ImportResult ImportMemory(const void* data, size_t size, const std::string& extHint, ImportMode mode) {
    ImportResult r;
    r.importer = std::make_unique<Assimp::Importer>();
    Configure(*r.importer, mode);
    auto t0 = std::chrono::steady_clock::now();
    r.scene = r.importer->ReadFileFromMemory(data, size, 0, extHint.c_str());
    Finish(r, extHint, mode, t0);
    return r;
}

std::string SupportedExtensionList() {
    Assimp::Importer imp;
    std::string s;
    imp.GetExtensionList(s);
    return s;
}

bool IsSupportedExtension(const std::wstring& ext) {
    Assimp::Importer imp;
    std::string e = WideToUtf8(ext);
    if (!e.empty() && e[0] != '.') e = "." + e;
    return imp.IsExtensionSupported(e);
}

bool GuessZUp(const aiScene* sc, const std::wstring& path) {
    std::wstring ext = fs::path(path).extension().wstring();
    for (auto& ch : ext) ch = (wchar_t)towlower(ch);
    bool z = ext == L".stl" || ext == L".3ds" || ext == L".ply" || ext == L".3mf" || ext == L".blend" ||
             ext == L".lwo" || ext == L".off" || ext == L".amf";
    int up = 0;
    if (sc && sc->mMetaData && sc->mMetaData->Get("UpAxis", up)) z = (up == 2);
    return z;
}

static std::wstring Lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), ::towlower);
    return s;
}

std::wstring ResolveTexturePath(const std::wstring& modelPath, const std::string& texRef) {
    if (texRef.empty() || texRef[0] == '*') return {};
    std::error_code ec;
    std::string ref = texRef;
    std::replace(ref.begin(), ref.end(), '\\', '/');
    fs::path refPath = fs::path(Utf8ToWide(ref));
    fs::path dir = fs::path(modelPath).parent_path();

    auto ok = [&](const fs::path& p) { return !p.empty() && fs::is_regular_file(p, ec); };
    if (refPath.is_absolute() && ok(refPath)) return refPath.wstring();
    if (ok(dir / refPath)) return (dir / refPath).lexically_normal().wstring();

    fs::path name = refPath.filename();
    const wchar_t* subdirs[] = {L"", L"textures", L"Textures", L"texture", L"tex", L"maps", L"images",
                                L"../textures", L"../Textures", L"..", L"../texture", L"../images"};
    for (auto* sd : subdirs) {
        fs::path p = dir / sd / name;
        if (ok(p)) return p.lexically_normal().wstring();
    }
    // Case-insensitive search, also accepting a different image extension (e.g. .tga -> .png / .dds).
    std::wstring want = Lower(name.wstring());
    std::wstring wantStem = Lower(name.stem().wstring());
    fs::path bestStem;
    for (auto* sd : subdirs) {
        fs::path d = dir / sd;
        if (!fs::is_directory(d, ec)) continue;
        for (auto& e : fs::directory_iterator(d, ec)) {
            if (!e.is_regular_file(ec)) continue;
            std::wstring fn = Lower(e.path().filename().wstring());
            if (fn == want) return e.path().lexically_normal().wstring();
            if (bestStem.empty() && Lower(e.path().stem().wstring()) == wantStem) {
                std::wstring x = Lower(e.path().extension().wstring());
                if (x == L".png" || x == L".jpg" || x == L".jpeg" || x == L".tga" || x == L".dds" ||
                    x == L".bmp" || x == L".psd" || x == L".tif" || x == L".tiff")
                    bestStem = e.path();
            }
        }
    }
    return bestStem.empty() ? std::wstring() : bestStem.lexically_normal().wstring();
}

} // namespace ml
