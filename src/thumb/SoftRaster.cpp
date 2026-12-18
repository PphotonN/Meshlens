#include "SoftRaster.h"
#include "Import.h"
#include "Image.h"
#include <assimp/material.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

namespace ml {

namespace {

struct V3 {
    float x = 0, y = 0, z = 0;
    V3() = default;
    V3(float a, float b, float c) : x(a), y(b), z(c) {}
    V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(float s) const { return {x * s, y * s, z * s}; }
};
inline float Dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 Cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline V3 Norm(const V3& a) { float l = std::sqrt(Dot(a, a)); return l > 1e-20f ? a * (1.f / l) : V3(0, 1, 0); }

struct Mat {
    float color[4] = {0.75f, 0.75f, 0.75f, 1};
    float rough = 0.6f, metal = 0;
    const Image* tex = nullptr;
};

struct Tri {
    V3 p[3], n[3];
    float uv[3][2];
    float col[3][3];
    int mat;
    bool vcol;
};

float g_srgb[256];
struct LutInit { LutInit() { for (int i = 0; i < 256; ++i) g_srgb[i] = std::pow(i / 255.f, 2.2f); } } g_lutInit;

void Gather(const aiScene* sc, const aiNode* node, const aiMatrix4x4& parent, bool zUp, std::vector<Tri>& out, size_t stride) {
    aiMatrix4x4 w = parent * node->mTransformation;
    aiMatrix3x3 nm = aiMatrix3x3(w);
    nm.Inverse().Transpose();
    for (unsigned k = 0; k < node->mNumMeshes; ++k) {
        const aiMesh* m = sc->mMeshes[node->mMeshes[k]];
        if (!(m->mPrimitiveTypes & aiPrimitiveType_TRIANGLE)) continue;
        bool uv = m->HasTextureCoords(0), vc = m->HasVertexColors(0);
        for (unsigned f = 0; f < m->mNumFaces; f += (unsigned)stride) {
            const aiFace& face = m->mFaces[f];
            if (face.mNumIndices != 3) continue;
            Tri t;
            t.mat = (int)m->mMaterialIndex;
            t.vcol = vc;
            for (int i = 0; i < 3; ++i) {
                unsigned vi = face.mIndices[i];
                aiVector3D p = w * m->mVertices[vi];
                aiVector3D n = m->HasNormals() ? (nm * m->mNormals[vi]) : aiVector3D(0, 1, 0);
                if (zUp) { p = aiVector3D(p.x, p.z, -p.y); n = aiVector3D(n.x, n.z, -n.y); }
                t.p[i] = V3(p.x, p.y, p.z);
                t.n[i] = Norm(V3(n.x, n.y, n.z));
                t.uv[i][0] = uv ? m->mTextureCoords[0][vi].x : 0;
                t.uv[i][1] = uv ? m->mTextureCoords[0][vi].y : 0;
                if (vc) {
                    const aiColor4D& c = m->mColors[0][vi];
                    t.col[i][0] = c.r; t.col[i][1] = c.g; t.col[i][2] = c.b;
                } else t.col[i][0] = t.col[i][1] = t.col[i][2] = 1;
            }
            out.push_back(t);
        }
    }
    for (unsigned c = 0; c < node->mNumChildren; ++c) Gather(sc, node->mChildren[c], w, zUp, out, stride);
}

size_t CountTris(const aiScene* sc, const aiNode* n) {
    size_t c = 0;
    for (unsigned k = 0; k < n->mNumMeshes; ++k) c += sc->mMeshes[n->mMeshes[k]]->mNumFaces;
    for (unsigned i = 0; i < n->mNumChildren; ++i) c += CountTris(sc, n->mChildren[i]);
    return c;
}

std::unique_ptr<Image> LoadTex(const aiScene* sc, const std::wstring& modelPath, const std::string& ref) {
    auto img = std::make_unique<Image>();
    std::vector<uint8_t> bytes;
    if (const aiTexture* et = sc->GetEmbeddedTexture(ref.c_str())) {
        if (et->mHeight == 0) bytes.assign((const uint8_t*)et->pcData, (const uint8_t*)et->pcData + et->mWidth);
        else {
            img->width = et->mWidth; img->height = et->mHeight;
            img->rgba.resize((size_t)et->mWidth * et->mHeight * 4);
            for (size_t i = 0; i < (size_t)et->mWidth * et->mHeight; ++i) {
                img->rgba[i * 4 + 0] = et->pcData[i].r; img->rgba[i * 4 + 1] = et->pcData[i].g;
                img->rgba[i * 4 + 2] = et->pcData[i].b; img->rgba[i * 4 + 3] = et->pcData[i].a;
            }
            return img;
        }
    } else {
        if (modelPath.empty()) return nullptr;
        std::wstring p = ResolveTexturePath(modelPath, ref);
        if (p.empty() || !ReadWholeFile(p, bytes)) return nullptr;
    }
    if (bytes.empty() || bytes.size() > (256u << 20)) return nullptr;
    if (!DecodeImage(bytes.data(), bytes.size(), *img)) return nullptr;
    return img;
}

} // namespace

bool RenderThumbnail(const aiScene* sc, const std::wstring& modelPath, bool zUp, int size, std::vector<uint8_t>& bgra) {
    if (!sc || !sc->mRootNode || size <= 0) return false;
    size_t total = CountTris(sc, sc->mRootNode);
    size_t stride = std::max<size_t>(1, total / 3000000 + 1);
    std::vector<Tri> tris;
    tris.reserve(std::min<size_t>(total / stride + 16, 4000000));
    Gather(sc, sc->mRootNode, aiMatrix4x4(), zUp, tris, stride);
    if (tris.empty()) return false;

    // materials
    std::vector<Mat> mats(std::max(1u, sc->mNumMaterials));
    std::map<std::string, std::unique_ptr<Image>> texCache;
    for (unsigned i = 0; i < sc->mNumMaterials; ++i) {
        const aiMaterial* am = sc->mMaterials[i];
        Mat& m = mats[i];
        aiColor4D c;
        if (am->Get(AI_MATKEY_BASE_COLOR, c) == AI_SUCCESS || am->Get(AI_MATKEY_COLOR_DIFFUSE, c) == AI_SUCCESS) {
            m.color[0] = c.r; m.color[1] = c.g; m.color[2] = c.b; m.color[3] = c.a;
        }
        float f;
        if (am->Get(AI_MATKEY_ROUGHNESS_FACTOR, f) == AI_SUCCESS) m.rough = f;
        if (am->Get(AI_MATKEY_METALLIC_FACTOR, f) == AI_SUCCESS) m.metal = f;
        aiString path;
        if (am->GetTexture(aiTextureType_BASE_COLOR, 0, &path) == AI_SUCCESS || am->GetTexture(aiTextureType_DIFFUSE, 0, &path) == AI_SUCCESS) {
            std::string ref = path.C_Str();
            auto it = texCache.find(ref);
            if (it == texCache.end()) it = texCache.emplace(ref, LoadTex(sc, modelPath, ref)).first;
            m.tex = it->second.get();
            if (m.tex && !m.tex->valid()) m.tex = nullptr;
        }
        // Black / missing diffuse with a texture that failed: keep it readable.
        if (!m.tex && m.color[0] + m.color[1] + m.color[2] < 0.02f) m.color[0] = m.color[1] = m.color[2] = 0.6f;
    }

    // camera: three-quarter view from front-right, slightly above, orthographic, fitted tightly
    const float yaw = 0.62f, pitch = 0.38f;
    V3 d(std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)); // towards camera
    V3 r = Norm(Cross(V3(0, 1, 0), d));
    V3 u = Cross(d, r);
    float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
    for (auto& t : tris)
        for (auto& p : t.p) {
            float x = Dot(p, r), y = Dot(p, u);
            x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
        }
    float ext = std::max(x1 - x0, y1 - y0);
    if (!(ext > 0) || !std::isfinite(ext)) return false;

    const int ss = size <= 512 ? 2 : 1;
    const int R = size * ss;
    const float margin = 0.06f;
    const float scale = R * (1 - 2 * margin) / ext;
    const float cx = (x0 + x1) * 0.5f, cy = (y0 + y1) * 0.5f;
    std::vector<float> depth((size_t)R * R, -1e30f);
    std::vector<float> color((size_t)R * R * 3, 0.f);
    std::vector<uint8_t> cover((size_t)R * R, 0);

    V3 L = Norm(r * -0.55f + u * 0.75f + d * 0.65f);
    V3 F = Norm(r * 0.8f + u * 0.15f + d * 0.4f);
    V3 H = Norm(L + d);

    for (const Tri& t : tris) {
        float sx[3], sy[3], sz[3];
        for (int i = 0; i < 3; ++i) {
            sx[i] = R * 0.5f + (Dot(t.p[i], r) - cx) * scale;
            sy[i] = R * 0.5f - (Dot(t.p[i], u) - cy) * scale;
            sz[i] = Dot(t.p[i], d);
        }
        float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
        if (std::fabs(area) < 1e-12f) continue;
        int bx0 = std::max(0, (int)std::floor(std::min({sx[0], sx[1], sx[2]})));
        int bx1 = std::min(R - 1, (int)std::ceil(std::max({sx[0], sx[1], sx[2]})));
        int by0 = std::max(0, (int)std::floor(std::min({sy[0], sy[1], sy[2]})));
        int by1 = std::min(R - 1, (int)std::ceil(std::max({sy[0], sy[1], sy[2]})));
        if (bx0 > bx1 || by0 > by1) continue;
        float ia = 1.f / area;
        const Mat& mat = mats[std::min<size_t>(t.mat, mats.size() - 1)];
        // geometric normal decides which side the viewer sees
        V3 gn = Cross(t.p[1] - t.p[0], t.p[2] - t.p[0]);
        bool facingAway = Dot(gn, d) < 0;
        for (int y = by0; y <= by1; ++y) {
            float py = y + 0.5f;
            for (int x = bx0; x <= bx1; ++x) {
                float px = x + 0.5f;
                float w0 = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) * ia;
                float w1 = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) * ia;
                float w2 = 1 - w0 - w1;
                if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                float z = w0 * sz[0] + w1 * sz[1] + w2 * sz[2];
                size_t idx = (size_t)y * R + x;
                if (z <= depth[idx]) continue;
                float base[3] = {mat.color[0], mat.color[1], mat.color[2]};
                if (mat.tex) {
                    float tu = w0 * t.uv[0][0] + w1 * t.uv[1][0] + w2 * t.uv[2][0];
                    float tv = w0 * t.uv[0][1] + w1 * t.uv[1][1] + w2 * t.uv[2][1];
                    tu -= std::floor(tu); tv -= std::floor(tv);
                    int ix = std::min(mat.tex->width - 1, (int)(tu * mat.tex->width));
                    int iy = std::min(mat.tex->height - 1, (int)(tv * mat.tex->height));
                    const uint8_t* tx = &mat.tex->rgba[((size_t)iy * mat.tex->width + ix) * 4];
                    if (tx[3] < 90) continue; // cutout
                    base[0] *= g_srgb[tx[0]]; base[1] *= g_srgb[tx[1]]; base[2] *= g_srgb[tx[2]];
                }
                if (t.vcol)
                    for (int k = 0; k < 3; ++k) base[k] *= w0 * t.col[0][k] + w1 * t.col[1][k] + w2 * t.col[2][k];
                V3 n = Norm(t.n[0] * w0 + t.n[1] * w1 + t.n[2] * w2);
                if (facingAway || Dot(n, d) < 0) n = n * -1.f;
                float ndl = std::max(0.f, Dot(n, L));
                float ndf = std::max(0.f, Dot(n, F));
                float hemi = 0.55f + 0.45f * Dot(n, u);
                float rim = std::pow(1.f - std::max(0.f, Dot(n, d)), 3.f) * 0.25f;
                float spec = std::pow(std::max(0.f, Dot(n, H)), 8.f + (1.f - mat.rough) * 90.f) * (0.15f + (1 - mat.rough) * 0.5f);
                float diffK = 1.f - mat.metal * 0.7f;
                float* o = &color[idx * 3];
                for (int k = 0; k < 3; ++k) {
                    float c = base[k] * diffK * (0.32f * hemi + 0.95f * ndl + 0.28f * ndf) + spec * (mat.metal > 0.5f ? base[k] : 1.f) + rim * 0.6f;
                    o[k] = c;
                }
                depth[idx] = z;
                cover[idx] = 1;
            }
        }
    }

    // resolve: tone map, gamma, box filter, premultiply
    bgra.assign((size_t)size * size * 4, 0);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            float acc[3] = {0, 0, 0};
            int n = 0;
            for (int sy2 = 0; sy2 < ss; ++sy2)
                for (int sx2 = 0; sx2 < ss; ++sx2) {
                    size_t idx = (size_t)(y * ss + sy2) * R + (x * ss + sx2);
                    if (!cover[idx]) continue;
                    for (int k = 0; k < 3; ++k) {
                        float c = color[idx * 3 + k];
                        c = c / (1.f + c * 0.25f) * 1.12f;       // soft shoulder
                        acc[k] += std::pow(std::clamp(c, 0.f, 1.f), 1.f / 2.2f);
                    }
                    ++n;
                }
            if (!n) continue;
            float a = (float)n / (ss * ss);
            uint8_t* o = &bgra[((size_t)y * size + x) * 4];
            // acc/n is the straight colour; premultiplied = acc / (ss*ss)
            o[0] = (uint8_t)std::lround(acc[2] / (ss * ss) * 255);
            o[1] = (uint8_t)std::lround(acc[1] / (ss * ss) * 255);
            o[2] = (uint8_t)std::lround(acc[0] / (ss * ss) * 255);
            o[3] = (uint8_t)std::lround(a * 255);
        }
    return true;
}

} // namespace ml
