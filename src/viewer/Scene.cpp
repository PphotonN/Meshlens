#include "Scene.h"
#include "Textures.h"
#include <glad/glad.h>
#include <assimp/GltfMaterial.h>
#include <filesystem>
#include <future>
#include <set>
#include <functional>
#include <algorithm>
#include <cstring>
#include <cstdio>

namespace fs = std::filesystem;

namespace ml {

std::string HumanBytes(double b) {
    const char* u[] = {Tr("Б", "B"), Tr("КБ", "KB"), Tr("МБ", "MB"), Tr("ГБ", "GB")};
    int i = 0;
    while (b >= 1024 && i < 3) { b /= 1024; ++i; }
    char s[64];
    snprintf(s, sizeof s, i == 0 ? "%.0f %s" : "%.1f %s", b, u[i]);
    return s;
}

std::string HumanCount(size_t n) {
    std::string s = std::to_string(n), r;
    int c = 0;
    for (int i = (int)s.size() - 1; i >= 0; --i) {
        r.insert(r.begin(), s[i]);
        if (++c % 3 == 0 && i > 0) r.insert(r.begin(), ' ');
    }
    return r;
}

const char* TextureTypeName(aiTextureType t) {
    switch (t) {
    case aiTextureType_DIFFUSE: return "Diffuse";
    case aiTextureType_SPECULAR: return "Specular";
    case aiTextureType_AMBIENT: return "Ambient";
    case aiTextureType_EMISSIVE: return "Emissive";
    case aiTextureType_HEIGHT: return "Height";
    case aiTextureType_NORMALS: return "Normal";
    case aiTextureType_SHININESS: return "Glossiness";
    case aiTextureType_OPACITY: return "Opacity";
    case aiTextureType_DISPLACEMENT: return "Displacement";
    case aiTextureType_LIGHTMAP: return "Lightmap";
    case aiTextureType_REFLECTION: return "Reflection";
    case aiTextureType_BASE_COLOR: return "Base Color";
    case aiTextureType_NORMAL_CAMERA: return "Normal (Camera)";
    case aiTextureType_EMISSION_COLOR: return "Emission Color";
    case aiTextureType_METALNESS: return "Metallic";
    case aiTextureType_DIFFUSE_ROUGHNESS: return "Roughness";
    case aiTextureType_AMBIENT_OCCLUSION: return "Ambient Occlusion";
    case aiTextureType_SHEEN: return "Sheen";
    case aiTextureType_CLEARCOAT: return "Clearcoat";
    case aiTextureType_TRANSMISSION: return "Transmission";
    case aiTextureType_MAYA_BASE: return "Maya Base";
    case aiTextureType_MAYA_SPECULAR: return "Maya Specular";
    case aiTextureType_MAYA_SPECULAR_COLOR: return "Maya Specular Color";
    case aiTextureType_MAYA_SPECULAR_ROUGHNESS: return "Maya Specular Roughness";
    case aiTextureType_ANISOTROPY: return "Anisotropy";
    case aiTextureType_GLTF_METALLIC_ROUGHNESS: return "Metallic Roughness";
    case aiTextureType_UNKNOWN: return "Unknown";
    default: return "Other";
    }
}

// ------------------------------------------------------------------ nodes
static void BuildNodes(Model& m, const aiNode* n, int parent, int depth) {
    int idx = (int)m.nodes.size();
    m.nodes.emplace_back();
    NodeData& nd = m.nodes.back();
    nd.src = n;
    nd.name = n->mName.C_Str();
    nd.parent = parent;
    nd.depth = depth;
    nd.local = nd.animLocal = n->mTransformation;
    nd.meshes.assign(n->mMeshes, n->mMeshes + n->mNumMeshes);
    if (!m.nodeByName.count(nd.name)) m.nodeByName[nd.name] = idx;
    if (parent >= 0) m.nodes[parent].children.push_back(idx);
    for (unsigned i = 0; i < n->mNumChildren; ++i) BuildNodes(m, n->mChildren[i], idx, depth + 1);
}

static bool EndsWith(const std::string& s, const char* t) {
    size_t n = strlen(t);
    return s.size() >= n && s.compare(s.size() - n, n, t) == 0;
}

// Geometric Translation / Rotation / Scaling apply to the node's own mesh only; the matching inverse
// helpers under the node cancel them for its children. Neither belongs to the node's own transform.
static bool IsGeometricHelper(const std::string& s) {
    return s.find("_$AssimpFbx$_Geometric") != std::string::npos;
}

static void BuildView(Model& m) {
    const std::string tag = "_$AssimpFbx$_";
    for (auto& n : m.nodes) n.helper = n.name.find(tag) != std::string::npos;
    m.visibleNodes = 0;
    for (int i = 0; i < (int)m.nodes.size(); ++i) {
        NodeData& n = m.nodes[i];
        if (n.helper) continue;
        ++m.visibleNodes;
        aiMatrix4x4 acc = n.local;
        int p = n.parent;
        while (p >= 0 && m.nodes[p].helper) {
            if (!IsGeometricHelper(m.nodes[p].name)) acc = m.nodes[p].local * acc;
            p = m.nodes[p].parent;
        }
        n.viewLocal = acc;
        n.viewParent = p;
        if (p >= 0) {
            m.nodes[p].viewChildren.push_back(i);
            n.viewDepth = m.nodes[p].viewDepth + 1;   // parents come first in the array
        }
    }
}

static void ComputeWorld(Model& m) {
    for (auto& n : m.nodes)
        n.world = n.parent >= 0 ? m.nodes[n.parent].world * n.animLocal : n.animLocal;
}

// ------------------------------------------------------------------ Unity view
static aiVector3D UnityEuler(const aiMatrix4x4& r) {
    // Unity: R = Ry * Rx * Rz. Unity keeps a float quaternion and converts it to Euler angles in
    // float, which is where the familiar -89.98 instead of -90 comes from; do the same.
    aiMatrix3x3 r3(r);
    aiQuaternion q(r3);
    q.Normalize();
    aiMatrix3x3 f = q.GetMatrix();
    const float rd = 57.29578f;
    float sx = std::clamp(-f.b3, -1.f, 1.f);
    aiVector3D e;
    e.x = std::asin(sx) * rd;
    if (std::fabs(sx) > 0.9999999f) {   // gimbal lock: Unity puts the whole turn into Y
        e.y = std::atan2(-f.c1, f.a1) * rd;
        e.z = 0;
    } else {
        e.y = std::atan2(f.a3, f.c3) * rd;
        e.z = std::atan2(f.b1, f.b2) * rd;
    }
    for (float* v : {&e.x, &e.y, &e.z}) { if (std::fabs(*v) < 5e-6f) *v = 0; }
    return e;
}

// post: extra rotation Unity applies to cameras / lights (their FBX forward axis differs from Unity's +Z)
static void UnityDecompose(const aiMatrix4x4& m, UnityXform& x, const aiMatrix4x4* post) {
    x.pos = aiVector3D(m.a4, m.b4, m.c4);
    aiVector3D col[3] = {{m.a1, m.b1, m.c1}, {m.a2, m.b2, m.c2}, {m.a3, m.b3, m.c3}};
    aiVector3D s(col[0].Length(), col[1].Length(), col[2].Length());
    float det = (col[0] ^ col[1]) * col[2];
    if (det < 0) {   // mirrored: put the minus on the axis that leaves the simplest rotation
        int flip = 0;
        float best = -1e9f;
        for (int k = 0; k < 3; ++k) {
            float tr = 0;
            for (int j = 0; j < 3; ++j) tr += (j == k ? -1.f : 1.f) * col[j][j] / std::max(s[j], 1e-20f);
            if (tr > best) { best = tr; flip = k; }
        }
        s[flip] = -s[flip];
    }
    aiMatrix4x4 r;
    for (int j = 0; j < 3; ++j) {
        aiVector3D c = col[j] / (std::fabs(s[j]) > 1e-20f ? s[j] : 1.f);
        r[0][j] = c.x; r[1][j] = c.y; r[2][j] = c.z;
    }
    if (post) r = r * *post;
    x.scale = s;
    x.rot = UnityEuler(r);
}

static bool EndsWithStr(const std::string& s, const char* t) {
    size_t n = strlen(t);
    return s.size() >= n && s.compare(s.size() - n, n, t) == 0;
}

UnityImport ComputeUnityImport(const Model& m, int maxDepth) {
    UnityImport u;
    if (!m.isFbx || m.nodes.empty()) return u;
    u.supported = true;
    u.fileScale = m.unitScale > 0 ? m.unitScale / 100.0 : 0.01;
    u.axisConverted = !m.fbxAxis.IsIdentity();
    const float k = (float)u.fileScale;
    const size_t N = m.nodes.size();

    // Animated properties: Unity shows their value at the start of the first take.
    std::vector<aiMatrix4x4> L(N);
    for (size_t i = 0; i < N; ++i) L[i] = m.nodes[i].local;
    if (!m.anims.empty()) {
        const AnimInfo& ai = m.anims[0];
        const aiAnimation* an = ai.src;
        for (unsigned c = 0; c < an->mNumChannels; ++c) {
            int ni = ai.channelNode[c];
            if (ni < 0) continue;
            const aiNodeAnim* ch = an->mChannels[c];
            aiVector3D bs, bp;
            aiQuaternion br;
            m.nodes[ni].local.Decompose(bs, br, bp);
            if (ch->mNumPositionKeys) bp = ch->mPositionKeys[0].mValue;
            if (ch->mNumRotationKeys) br = ch->mRotationKeys[0].mValue;
            if (ch->mNumScalingKeys) bs = ch->mScalingKeys[0].mValue;
            L[ni] = aiMatrix4x4(bs, br, bp);
        }
    }

    // Per real node: its own transform (pivot helpers folded in, mesh-only Geometric parts left out)
    // and its rotation pivot point in its own frame; Unity moves the object's origin to that point.
    std::vector<aiMatrix4x4> own(N);
    std::vector<aiVector3D> pivot(N);
    for (size_t i = 0; i < N; ++i) {
        if (m.nodes[i].helper) continue;
        aiMatrix4x4 acc = L[i], afterPivot = L[i];
        bool pivotSeen = false;
        for (int p = m.nodes[i].parent; p >= 0 && m.nodes[p].helper; p = m.nodes[p].parent) {
            const std::string& nm = m.nodes[p].name;
            if (nm.find("_$AssimpFbx$_Geometric") != std::string::npos) continue;
            if (EndsWithStr(nm, "_$AssimpFbx$_RotationPivot")) {
                pivotSeen = true;
                aiMatrix4x4 inv = afterPivot;
                inv.Inverse();
                pivot[i] = aiVector3D(inv.a4, inv.b4, inv.c4);
            }
            acc = L[p] * acc;
            if (!pivotSeen) afterPivot = L[p] * afterPivot;
        }
        own[i] = acc;
    }
    aiMatrix4x4 mirror;
    mirror.a1 = -1;
    aiMatrix4x4 camPost, lightPost;
    aiMatrix4x4::RotationY(-1.57079632679f, camPost);
    aiMatrix4x4::RotationX(1.57079632679f, lightPost);

    auto unityLocal = [&](int n, bool top) {
        aiMatrix4x4 l = own[n];
        aiMatrix4x4 t;
        aiMatrix4x4::Translation(pivot[n], t);
        l = l * t;
        int vp = m.nodes[n].viewParent;
        if (vp >= 0) { aiMatrix4x4::Translation(-pivot[vp], t); l = t * l; }
        if (top) l = m.fbxAxis * L[0] * l;
        l.a4 *= k; l.b4 *= k; l.c4 *= k;
        return mirror * l * mirror;
    };
    auto post = [&](int n) -> const aiMatrix4x4* {
        if (m.nodes[n].camera >= 0) return &camPost;
        if (m.nodes[n].light >= 0) return &lightPost;
        return nullptr;
    };
    std::string stem = fs::path(m.path).stem().u8string();
    std::function<void(int, int)> walk = [&](int n, int depth) {
        UnityXform x;
        x.node = n; x.name = m.nodes[n].name; x.depth = depth;
        UnityDecompose(unityLocal(n, m.nodes[n].viewParent == 0), x, post(n));
        u.items.push_back(x);
        if (depth < maxDepth) for (int c : m.nodes[n].viewChildren) walk(c, depth + 1);
    };
    const auto& top = m.nodes[0].viewChildren;
    if (top.size() == 1) {
        // Unity folds a single top-level object into the prefab root, keeping its transform.
        UnityXform x;
        x.node = top[0]; x.name = stem; x.depth = 0;
        UnityDecompose(unityLocal(top[0], true), x, post(top[0]));
        u.items.push_back(x);
        if (maxDepth >= 1) for (int c : m.nodes[top[0]].viewChildren) walk(c, 1);
    } else {
        UnityXform root;
        root.name = stem; root.scale = aiVector3D(1, 1, 1);
        u.items.push_back(root);
        if (maxDepth >= 1) for (int c : top) walk(c, 1);
    }
    return u;
}

static int FindNode(const Model& m, const std::string& name) {
    auto it = m.nodeByName.find(name);
    return it == m.nodeByName.end() ? -1 : it->second;
}

// ------------------------------------------------------------------ meshes
static void BuildMesh(Model& m, const aiMesh* am, MeshData& md) {
    md.src = am;
    md.name = am->mName.length ? am->mName.C_Str() : Tr("(без імені)", "(unnamed)");
    md.material = am->mMaterialIndex;
    const unsigned nv = am->mNumVertices;
    md.verts.resize(nv);
    for (int c = 0; c < AI_MAX_NUMBER_OF_TEXTURECOORDS; ++c)
        if (am->HasTextureCoords(c)) { md.uvChannels++; md.uvComponents[c] = am->mNumUVComponents[c]; }
    for (int c = 0; c < AI_MAX_NUMBER_OF_COLOR_SETS; ++c)
        if (am->HasVertexColors(c)) md.colorChannels++;
    md.fileTangents = am->HasTangentsAndBitangents();

    float umin = 1e30f, vmin_ = 1e30f, umax = -1e30f, vmax_ = -1e30f;
    for (unsigned i = 0; i < nv; ++i) {
        Vertex& v = md.verts[i];
        const aiVector3D& p = am->mVertices[i];
        v.pos[0] = p.x; v.pos[1] = p.y; v.pos[2] = p.z;
        md.box.add(vec3(p));
        aiVector3D n = am->HasNormals() ? am->mNormals[i] : aiVector3D(0, 1, 0);
        v.nrm[0] = n.x; v.nrm[1] = n.y; v.nrm[2] = n.z;
        if (am->HasTangentsAndBitangents()) {
            aiVector3D t = am->mTangents[i], b = am->mBitangents[i];
            vec3 c = cross(vec3(n), vec3(t));
            v.tan[0] = t.x; v.tan[1] = t.y; v.tan[2] = t.z;
            v.tan[3] = dot(c, vec3(b)) < 0 ? -1.f : 1.f;
        } else { v.tan[0] = 1; v.tan[1] = v.tan[2] = 0; v.tan[3] = 1; }
        if (am->HasTextureCoords(0)) {
            v.uv0[0] = am->mTextureCoords[0][i].x; v.uv0[1] = am->mTextureCoords[0][i].y;
            float u = v.uv0[0], vv = 1.f - v.uv0[1];
            umin = std::min(umin, u); umax = std::max(umax, u);
            vmin_ = std::min(vmin_, vv); vmax_ = std::max(vmax_, vv);
            if (u < -1e-4f || u > 1.0001f || vv < -1e-4f || vv > 1.0001f) md.uvOutside++;
        } else v.uv0[0] = v.uv0[1] = 0;
        if (am->HasTextureCoords(1)) { v.uv1[0] = am->mTextureCoords[1][i].x; v.uv1[1] = am->mTextureCoords[1][i].y; }
        else { v.uv1[0] = v.uv0[0]; v.uv1[1] = v.uv0[1]; }
        if (am->HasVertexColors(0)) {
            const aiColor4D& c = am->mColors[0][i];
            v.col[0] = c.r; v.col[1] = c.g; v.col[2] = c.b; v.col[3] = c.a;
        } else v.col[0] = v.col[1] = v.col[2] = v.col[3] = 1;
    }
    if (am->HasTextureCoords(0) && nv) {
        md.uvMin[0] = umin; md.uvMin[1] = vmin_; md.uvMax[0] = umax; md.uvMax[1] = vmax_;
    }

    const float diag = std::max(md.box.radius() * 2, 1e-12f);
    const float areaEps = diag * diag * 1e-12f;
    for (unsigned f = 0; f < am->mNumFaces; ++f) {
        const aiFace& face = am->mFaces[f];
        if (face.mNumIndices == 3) {
            uint32_t a = face.mIndices[0], b = face.mIndices[1], c = face.mIndices[2];
            md.tris.push_back(a); md.tris.push_back(b); md.tris.push_back(c);
            vec3 p0(am->mVertices[a]), p1(am->mVertices[b]), p2(am->mVertices[c]);
            vec3 g = cross(p1 - p0, p2 - p0);
            float area2 = length(g);
            if (area2 <= areaEps) { md.degenerateFaces++; continue; }
            if (am->HasNormals()) {
                vec3 nn = vec3(am->mNormals[a]) + vec3(am->mNormals[b]) + vec3(am->mNormals[c]);
                if (dot(g, nn) < 0) md.flippedFaces++;
            }
        } else if (face.mNumIndices == 2) {
            md.lines.push_back(face.mIndices[0]); md.lines.push_back(face.mIndices[1]);
        } else if (face.mNumIndices == 1) md.points++;
    }

    // Morph targets (stored as deltas from the base shape).
    for (unsigned a = 0; a < am->mNumAnimMeshes; ++a) {
        const aiAnimMesh* an = am->mAnimMeshes[a];
        std::string nm = an->mName.length ? an->mName.C_Str() : ("Shape " + std::to_string(a));
        md.morphNames.push_back(nm);
        std::vector<vec3> dp(nv), dn;
        if (an->mVertices && an->mNumVertices == nv)
            for (unsigned i = 0; i < nv; ++i) dp[i] = vec3(an->mVertices[i]) - vec3(am->mVertices[i]);
        if (an->mNormals && an->mNumVertices == nv && am->HasNormals()) {
            dn.resize(nv);
            for (unsigned i = 0; i < nv; ++i) dn[i] = vec3(an->mNormals[i]) - vec3(am->mNormals[i]);
        }
        md.morphPos.push_back(std::move(dp));
        md.morphNrm.push_back(std::move(dn));
        md.morphDefault.push_back(an->mWeight);
    }
    md.morphWeights = md.morphDefault;
    m.totalMorphs += am->mNumAnimMeshes;

    // Skin: keep the four strongest influences, normalised.
    if (am->mNumBones) {
        md.influence.resize(nv);
        std::vector<int> count(nv, 0);
        for (unsigned b = 0; b < am->mNumBones; ++b) {
            const aiBone* bone = am->mBones[b];
            md.boneNames.push_back(bone->mName.C_Str());
            md.boneNode.push_back(FindNode(m, bone->mName.C_Str()));
            md.boneOffset.push_back(bone->mOffsetMatrix);
            for (unsigned w = 0; w < bone->mNumWeights; ++w) {
                const aiVertexWeight& vw = bone->mWeights[w];
                if (vw.mVertexId >= nv || vw.mWeight <= 0) continue;
                auto& inf = md.influence[vw.mVertexId];
                count[vw.mVertexId]++;
                int slot = 0;
                for (int k = 1; k < 4; ++k) if (inf.w[k] < inf.w[slot]) slot = k;
                if (vw.mWeight > inf.w[slot]) { inf.w[slot] = vw.mWeight; inf.bone[slot] = (int)b; }
            }
        }
        for (unsigned i = 0; i < nv; ++i) {
            md.maxInfluences = std::max(md.maxInfluences, count[i]);
            auto& inf = md.influence[i];
            float s = inf.w[0] + inf.w[1] + inf.w[2] + inf.w[3];
            if (s > 0) for (float& w : inf.w) w /= s;
        }
        for (int bn : md.boneNode) if (bn >= 0) m.nodes[bn].isBone = true;
    }
    md.dynamic = !md.influence.empty() || !md.morphNames.empty();
    if (md.dynamic) md.deformed = md.verts;
}

// ------------------------------------------------------------------ materials
static int AddTexture(Model& m, std::map<std::string, int>& index, const std::string& ref, const aiScene* sc) {
    auto it = index.find(ref);
    if (it != index.end()) return it->second;
    TextureRecord t;
    t.ref = ref;
    const aiTexture* emb = sc->GetEmbeddedTexture(ref.c_str());
    t.embedded = emb != nullptr;
    if (!t.embedded) {
        t.path = ResolveTexturePath(m.path, ref);
        t.found = !t.path.empty();
    } else t.found = true;
    int id = (int)m.textures.size();
    m.textures.push_back(std::move(t));
    index[ref] = id;
    return id;
}

static void BuildMaterial(Model& m, std::map<std::string, int>& texIndex, const aiMaterial* am, MaterialInfo& mi, int matIdx) {
    const aiScene* sc = m.scene();
    aiString s;
    mi.name = am->Get(AI_MATKEY_NAME, s) == AI_SUCCESS ? s.C_Str() : Tr("(без імені)", "(unnamed)");
    int shading = 0;
    if (am->Get(AI_MATKEY_SHADING_MODEL, shading) == AI_SUCCESS) {
        const char* names[] = {"", "Flat", "Gouraud", "Phong", "Blinn", "Toon", "Oren-Nayar", "Minnaert",
                               "Cook-Torrance", "NoShading", "Fresnel", "PBR"};
        mi.shadingModel = (shading >= 1 && shading <= 11) ? names[shading] : std::to_string(shading);
    }
    aiColor4D c;
    if (am->Get(AI_MATKEY_BASE_COLOR, c) == AI_SUCCESS || am->Get(AI_MATKEY_COLOR_DIFFUSE, c) == AI_SUCCESS) {
        mi.baseColor[0] = c.r; mi.baseColor[1] = c.g; mi.baseColor[2] = c.b; mi.baseColor[3] = c.a;
    }
    float opacity = 1;
    if (am->Get(AI_MATKEY_OPACITY, opacity) == AI_SUCCESS && opacity < 1 && opacity >= 0) {
        mi.baseColor[3] = opacity;
        if (opacity < 0.999f) mi.alphaMode = 2;
    }
    float f;
    bool pbr = false;
    if (am->Get(AI_MATKEY_METALLIC_FACTOR, f) == AI_SUCCESS) { mi.metallic = f; pbr = true; }
    if (am->Get(AI_MATKEY_ROUGHNESS_FACTOR, f) == AI_SUCCESS) { mi.roughness = f; pbr = true; }
    if (!pbr) {
        float shin = 0;
        if (am->Get(AI_MATKEY_SHININESS, shin) == AI_SUCCESS && shin > 0)
            mi.roughness = std::clamp(std::sqrt(2.f / (shin + 2.f)), 0.08f, 1.f);
    }
    aiColor3D e;
    if (am->Get(AI_MATKEY_COLOR_EMISSIVE, e) == AI_SUCCESS) {
        float k = 1;
        am->Get(AI_MATKEY_EMISSIVE_INTENSITY, k);
        mi.emissive[0] = e.r * k; mi.emissive[1] = e.g * k; mi.emissive[2] = e.b * k;
    }
    int two = 0;
    if (am->Get(AI_MATKEY_TWOSIDED, two) == AI_SUCCESS) mi.doubleSided = two != 0;
    if (am->Get(AI_MATKEY_GLTF_ALPHAMODE, s) == AI_SUCCESS) {
        std::string mode = s.C_Str();
        mi.alphaMode = mode == "MASK" ? 1 : mode == "BLEND" ? 2 : 0;
    }
    am->Get(AI_MATKEY_GLTF_ALPHACUTOFF, mi.alphaCutoff);

    for (int t = aiTextureType_DIFFUSE; t <= AI_TEXTURE_TYPE_MAX; ++t) {
        aiTextureType tt = (aiTextureType)t;
        unsigned cnt = am->GetTextureCount(tt);
        for (unsigned i = 0; i < cnt; ++i) {
            aiString path;
            unsigned uv = 0;
            if (am->GetTexture(tt, i, &path, nullptr, &uv) != AI_SUCCESS) continue;
            TextureSlot slot;
            slot.type = tt; slot.index = i; slot.uvChannel = uv; slot.ref = path.C_Str();
            slot.tex = AddTexture(m, texIndex, slot.ref, sc);
            m.textures[slot.tex].usedBy.push_back({matIdx, tt});
            mi.slots.push_back(slot);
            if (i != 0) continue;
            switch (tt) {
            case aiTextureType_BASE_COLOR: mi.texBase = slot.tex; mi.uvBase = uv; break;
            case aiTextureType_DIFFUSE: if (mi.texBase < 0) { mi.texBase = slot.tex; mi.uvBase = uv; } break;
            case aiTextureType_NORMALS: case aiTextureType_NORMAL_CAMERA: if (mi.texNormal < 0) mi.texNormal = slot.tex; break;
            case aiTextureType_GLTF_METALLIC_ROUGHNESS: mi.texMR = slot.tex; break;
            case aiTextureType_DIFFUSE_ROUGHNESS: mi.texRough = slot.tex; break;
            case aiTextureType_METALNESS: mi.texMetal = slot.tex; break;
            case aiTextureType_AMBIENT_OCCLUSION: case aiTextureType_LIGHTMAP: if (mi.texAO < 0) mi.texAO = slot.tex; break;
            case aiTextureType_EMISSIVE: case aiTextureType_EMISSION_COLOR: if (mi.texEmissive < 0) mi.texEmissive = slot.tex; break;
            case aiTextureType_OPACITY: mi.texOpacity = slot.tex; break;
            default: break;
            }
        }
    }
    // glTF importers expose metallic-roughness as both METALNESS and ROUGHNESS pointing at one file.
    if (mi.texMR < 0 && mi.texRough >= 0 && mi.texRough == mi.texMetal) { mi.texMR = mi.texRough; mi.texRough = mi.texMetal = -1; }
    if (mi.texEmissive >= 0 && mi.emissive[0] + mi.emissive[1] + mi.emissive[2] == 0)
        mi.emissive[0] = mi.emissive[1] = mi.emissive[2] = 1;
}

static void DecodeTexture(const aiScene* sc, TextureRecord& t) {
    std::vector<uint8_t> bytes;
    if (t.embedded) {
        const aiTexture* et = sc->GetEmbeddedTexture(t.ref.c_str());
        if (!et) { t.error = "embedded texture missing"; return; }
        if (et->mHeight == 0) {
            bytes.assign((const uint8_t*)et->pcData, (const uint8_t*)et->pcData + et->mWidth);
            t.fileBytes = et->mWidth;
        } else {
            t.img.width = et->mWidth; t.img.height = et->mHeight;
            t.img.channels = 4; t.img.format = "RAW BGRA";
            t.img.rgba.resize((size_t)et->mWidth * et->mHeight * 4);
            for (size_t i = 0; i < (size_t)et->mWidth * et->mHeight; ++i) {
                const aiTexel& tx = et->pcData[i];
                uint8_t* o = &t.img.rgba[i * 4];
                o[0] = tx.r; o[1] = tx.g; o[2] = tx.b; o[3] = tx.a;
            }
            t.fileBytes = t.img.rgba.size();
            t.format = t.img.format; t.width = t.img.width; t.height = t.img.height; t.channels = 4;
            t.decoded = true;
            return;
        }
    } else {
        if (!t.found) return;
        if (!ReadWholeFile(t.path, bytes)) { t.error = "cannot read"; return; }
        t.fileBytes = bytes.size();
    }
    if (bytes.size() >= 4 && !memcmp(bytes.data(), "DDS ", 4)) {
        DdsInfo info;
        std::string err;
        t.format = "DDS";
        if (ParseDds(bytes.data(), bytes.size(), info, &err)) {
            t.format = "DDS " + info.format;
            t.width = info.width; t.height = info.height; t.mips = info.mipCount;
            t.channels = info.format.rfind("BC4", 0) == 0 ? 1 : info.format.rfind("BC5", 0) == 0 ? 2 : 4;
            t.dds = std::move(bytes);
            t.decoded = true;
        } else t.error = err;
        return;
    }
    std::string err;
    if (DecodeImage(bytes.data(), bytes.size(), t.img, &err)) {
        t.decoded = true;
        t.format = t.img.format;
        t.width = t.img.width; t.height = t.img.height;
        t.channels = t.img.channels; t.bits = t.img.bitsPerChannel;
    } else {
        t.format = t.img.format;
        t.error = err;
    }
}

// ------------------------------------------------------------------ load
std::unique_ptr<Model> LoadModel(const std::wstring& path) {
    auto mp = std::make_unique<Model>();
    Model& m = *mp;
    m.path = path;
    std::error_code ec;
    m.fileSize = fs::file_size(path, ec);
    m.imp = ImportFile(path, ImportMode::Viewer);
    const aiScene* sc = m.imp.scene;
    if (!sc) { m.error = m.imp.error.empty() ? Tr("Не вдалося прочитати файл", "Could not read the file") : m.imp.error; return mp; }

    m.zUp = GuessZUp(sc, path);
    if (sc->mMetaData) {
        double us = 0; float usf = 0;
        if (sc->mMetaData->Get("UnitScaleFactor", us)) m.unitScale = us;
        else if (sc->mMetaData->Get("UnitScaleFactor", usf)) m.unitScale = usf;
        m.isFbx = m.imp.formatName.find("FBX") != std::string::npos;
        if (m.isFbx) {
            int up = 1, upS = 1, fr = 2, frS = 1, co = 0, coS = 1;
            sc->mMetaData->Get("UpAxis", up); sc->mMetaData->Get("UpAxisSign", upS);
            sc->mMetaData->Get("FrontAxis", fr); sc->mMetaData->Get("FrontAxisSign", frS);
            sc->mMetaData->Get("CoordAxis", co); sc->mMetaData->Get("CoordAxisSign", coS);
            if (up >= 0 && up < 3 && fr >= 0 && fr < 3 && co >= 0 && co < 3 && up != fr && up != co && fr != co) {
                aiMatrix4x4 c;   // rows: target X / Y / Z expressed in file axes
                for (int k = 0; k < 3; ++k) c[0][k] = c[1][k] = c[2][k] = 0;
                c[0][co] = (float)(coS < 0 ? -1 : 1);
                c[1][up] = (float)(upS < 0 ? -1 : 1);
                c[2][fr] = (float)(frS < 0 ? -1 : 1);
                m.fbxAxis = c;
            }
        }
        aiString g;
        if (sc->mMetaData->Get("SourceAsset_Generator", g)) m.generator = g.C_Str();
        else if (sc->mMetaData->Get("Original_ApplicationName", g)) m.generator = g.C_Str();
    }

    BuildNodes(m, sc->mRootNode, -1, 0);
    for (unsigned i = 0; i < sc->mNumCameras; ++i) { int n = FindNode(m, sc->mCameras[i]->mName.C_Str()); if (n >= 0) m.nodes[n].camera = (int)i; }
    for (unsigned i = 0; i < sc->mNumLights; ++i) { int n = FindNode(m, sc->mLights[i]->mName.C_Str()); if (n >= 0) m.nodes[n].light = (int)i; }

    m.meshes.resize(sc->mNumMeshes);
    for (unsigned i = 0; i < sc->mNumMeshes; ++i) {
        BuildMesh(m, sc->mMeshes[i], m.meshes[i]);
        m.totalVerts += m.meshes[i].verts.size();
        m.totalTris += m.meshes[i].tris.size() / 3;
        m.totalLines += m.meshes[i].lines.size() / 2;
        m.totalPoints += m.meshes[i].points;
        m.flippedFaces += m.meshes[i].flippedFaces;
        m.degenerateFaces += m.meshes[i].degenerateFaces;
        m.maxInfluences = std::max(m.maxInfluences, m.meshes[i].maxInfluences);
    }
    for (size_t n = 0; n < m.nodes.size(); ++n)
        for (unsigned mi : m.nodes[n].meshes) if (mi < m.meshes.size()) m.meshes[mi].nodes.push_back((int)n);

    std::map<std::string, int> texIndex;
    m.materials.resize(sc->mNumMaterials);
    for (unsigned i = 0; i < sc->mNumMaterials; ++i) BuildMaterial(m, texIndex, sc->mMaterials[i], m.materials[i], (int)i);
    for (size_t i = 0; i < m.meshes.size(); ++i)
        if (m.meshes[i].material < m.materials.size()) m.materials[m.meshes[i].material].meshes.push_back((int)i);
    // Embedded textures nobody references still deserve a row.
    for (unsigned i = 0; i < sc->mNumTextures; ++i) AddTexture(m, texIndex, "*" + std::to_string(i), sc);

    {   // decode textures in parallel
        std::vector<std::future<void>> jobs;
        for (auto& t : m.textures) jobs.push_back(std::async(std::launch::async, [sc, &t] { DecodeTexture(sc, t); }));
        for (auto& j : jobs) j.get();
    }
    for (auto& t : m.textures) if (!t.found) m.missingTextures++;

    for (unsigned a = 0; a < sc->mNumAnimations; ++a) {
        const aiAnimation* an = sc->mAnimations[a];
        AnimInfo ai;
        ai.src = an;
        ai.name = an->mName.length ? an->mName.C_Str() : ("Animation " + std::to_string(a + 1));
        ai.tps = an->mTicksPerSecond > 0 ? an->mTicksPerSecond : 25.0;
        ai.durationTicks = an->mDuration;
        ai.seconds = ai.durationTicks / ai.tps;
        std::set<std::string> animated;
        for (unsigned c = 0; c < an->mNumChannels; ++c) {
            const aiNodeAnim* ch = an->mChannels[c];
            ai.channelNode.push_back(FindNode(m, ch->mNodeName.C_Str()));
            std::string base = ch->mNodeName.C_Str();
            size_t h = base.find("_$AssimpFbx$_");
            animated.insert(h == std::string::npos ? base : base.substr(0, h));
            ai.keys += ch->mNumPositionKeys + ch->mNumRotationKeys + ch->mNumScalingKeys;
            ai.maxKeys = std::max({ai.maxKeys, ch->mNumPositionKeys, ch->mNumRotationKeys, ch->mNumScalingKeys});
        }
        ai.animatedNodes = (unsigned)animated.size();
        for (unsigned c = 0; c < an->mNumMorphMeshChannels; ++c) {
            const aiMeshMorphAnim* ch = an->mMorphMeshChannels[c];
            std::string nm = ch->mName.C_Str();
            size_t star = nm.find('*');
            if (star != std::string::npos) nm = nm.substr(0, star);
            std::vector<int> targets;
            int node = FindNode(m, nm);
            if (node >= 0) for (unsigned mi : m.nodes[node].meshes) targets.push_back((int)mi);
            if (targets.empty())
                for (size_t mi = 0; mi < m.meshes.size(); ++mi) if (m.meshes[mi].name == nm) targets.push_back((int)mi);
            ai.morphChannelMeshes.push_back(targets);
            ai.keys += ch->mNumKeys;
            ai.maxKeys = std::max(ai.maxKeys, ch->mNumKeys);
        }
        if (ai.seconds > 0 && ai.maxKeys > 1) ai.fps = std::round((ai.maxKeys - 1) / ai.seconds);
        m.anims.push_back(std::move(ai));
    }

    std::set<int> boneNodes;
    for (auto& md : m.meshes) for (int b : md.boneNode) if (b >= 0) boneNodes.insert(b);
    m.bones = boneNodes.size();

    ComputeWorld(m);
    BuildView(m);
    for (auto& n : m.nodes) n.negativeScale = Det3(n.world) < 0;
    for (int i = (int)m.nodes.size() - 1; i >= 0; --i) {
        for (unsigned mi : m.nodes[i].meshes) if (mi < m.meshes.size()) m.nodes[i].subtreeTris += m.meshes[mi].tris.size() / 3;
        if (m.nodes[i].parent >= 0) m.nodes[m.nodes[i].parent].subtreeTris += m.nodes[i].subtreeTris;
    }

    // ---------------- warnings
    auto warn = [&](int lvl, std::string uk, std::string en) { m.warnings.push_back({lvl, std::move(uk), std::move(en)}); };
    if (m.meshes.empty()) warn(2, "Модель не містить геометрії (Meshes)", "The model has no geometry (Meshes)");
    if (m.missingTextures) {
        std::string names;
        int k = 0;
        for (auto& t : m.textures) if (!t.found && k++ < 3) names += (names.empty() ? "" : ", ") + fs::path(Utf8ToWide(t.ref)).filename().u8string();
        std::string tail = std::to_string(m.missingTextures) + " (" + names + (m.missingTextures > 3 ? ", …" : "") + ")";
        warn(2, "Не знайдено Textures: " + tail, "Missing Textures: " + tail);
    }
    size_t badDecode = 0;
    for (auto& t : m.textures) if (t.found && !t.decoded) badDecode++;
    if (badDecode) warn(2, "Не вдалося прочитати Textures: " + std::to_string(badDecode), "Unreadable Textures: " + std::to_string(badDecode));
    if (m.flippedFaces) {
        int k = 0;
        for (auto& md : m.meshes) if (md.flippedFaces) ++k;
        warn(2, "Flipped Normals (проти граней): " + HumanCount(m.flippedFaces) + " tris у " + std::to_string(k) + " meshes",
             "Flipped Normals (against faces): " + HumanCount(m.flippedFaces) + " tris in " + std::to_string(k) + " meshes");
    }
    {   // inside-out closed meshes: negative signed volume
        std::string names;
        int k = 0;
        for (auto& md : m.meshes) {
            double vol = 0;
            for (size_t i = 0; i + 2 < md.tris.size(); i += 3) {
                vec3 a(md.verts[md.tris[i]].pos[0], md.verts[md.tris[i]].pos[1], md.verts[md.tris[i]].pos[2]);
                vec3 b(md.verts[md.tris[i + 1]].pos[0], md.verts[md.tris[i + 1]].pos[1], md.verts[md.tris[i + 1]].pos[2]);
                vec3 c(md.verts[md.tris[i + 2]].pos[0], md.verts[md.tris[i + 2]].pos[1], md.verts[md.tris[i + 2]].pos[2]);
                vol += dot(a - md.box.center(), cross(b - md.box.center(), c - md.box.center())) / 6.0;
            }
            vec3 s = md.box.size();
            double boxVol = (double)s.x * s.y * s.z;
            if (boxVol > 0 && vol < -0.05 * boxVol) { if (k++ < 3) names += (names.empty() ? "" : ", ") + md.name; }
        }
        std::string tail = std::to_string(k) + " — " + names + (k > 3 ? ", …" : "");
        if (k) warn(2, "Inside-out Meshes (нормалі всередину): " + tail, "Inside-out Meshes (normals point inward): " + tail);
    }
    {
        int k = 0;
        for (auto& n : m.nodes) if (n.negativeScale && !n.meshes.empty()) ++k;
        if (k) warn(1, "Negative Scale (дзеркальний) у " + std::to_string(k) + " nodes з мешами", "Negative Scale (mirrored) on " + std::to_string(k) + " mesh nodes");
    }
    if (m.imp.source.badNormals)
        warn(2, "Нульові або некоректні Normals у файлі: " + HumanCount(m.imp.source.badNormals) + " verts (перераховано для показу)",
             "Zero or invalid Normals in file: " + HumanCount(m.imp.source.badNormals) + " verts (recomputed for display)");
    if (m.degenerateFaces) warn(1, "Degenerate Tris (нульова площа): " + HumanCount(m.degenerateFaces), "Degenerate Tris (zero area): " + HumanCount(m.degenerateFaces));
    {
        int noUv = 0, noUvTex = 0;
        for (auto& md : m.meshes) {
            if (md.tris.empty() || md.uvChannels) continue;
            ++noUv;
            if (md.material < m.materials.size() && m.materials[md.material].texBase >= 0) ++noUvTex;
        }
        if (noUvTex) warn(2, "Meshes з текстурою, але без UV: " + std::to_string(noUvTex), "Textured Meshes without UV: " + std::to_string(noUvTex));
        else if (noUv) warn(1, "Meshes без UV: " + std::to_string(noUv), "Meshes without UV: " + std::to_string(noUv));
    }
    if (m.imp.source.maxInfluences > 4)
        warn(1, "Max Influences " + std::to_string(m.imp.source.maxInfluences) + " bones на вершину (рушії зазвичай беруть 4)",
             "Max Influences " + std::to_string(m.imp.source.maxInfluences) + " bones per vertex (engines usually take 4)");
    {
        size_t outside = 0;
        for (auto& md : m.meshes) outside += md.uvOutside;
        if (outside) warn(0, "UV поза 0–1: " + HumanCount(outside) + " verts (тайлінг або UDIM)", "UV outside 0–1: " + HumanCount(outside) + " verts (tiling or UDIM)");
    }
    return mp;
}

// ------------------------------------------------------------------ GPU
static void SetupAttribs() {
    GLsizei st = sizeof(Vertex);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void*)offsetof(Vertex, pos));
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, st, (void*)offsetof(Vertex, nrm));
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, st, (void*)offsetof(Vertex, tan));
    glEnableVertexAttribArray(3); glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, st, (void*)offsetof(Vertex, uv0));
    glEnableVertexAttribArray(4); glVertexAttribPointer(4, 2, GL_FLOAT, GL_FALSE, st, (void*)offsetof(Vertex, uv1));
    glEnableVertexAttribArray(5); glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, st, (void*)offsetof(Vertex, col));
}

void UploadModel(Model& m) {
    for (auto& md : m.meshes) {
        glGenVertexArrays(1, &md.vao);
        glBindVertexArray(md.vao);
        glGenBuffers(1, &md.vbo);
        glBindBuffer(GL_ARRAY_BUFFER, md.vbo);
        glBufferData(GL_ARRAY_BUFFER, md.verts.size() * sizeof(Vertex), md.verts.data(), md.dynamic ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
        SetupAttribs();
        if (!md.tris.empty()) {
            glGenBuffers(1, &md.ebo);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, md.ebo);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, md.tris.size() * 4, md.tris.data(), GL_STATIC_DRAW);
        }
        glBindVertexArray(0);
        if (!md.lines.empty()) {
            glGenBuffers(1, &md.lineEbo);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, md.lineEbo);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, md.lines.size() * 4, md.lines.data(), GL_STATIC_DRAW);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        }
        md.deformDirty = md.dynamic;
    }
    for (auto& t : m.textures) UploadTexture(t);
    ResetPose(m);
    UpdateDeformation(m);
    m.bounds = ComputePoseBounds(m);
}

bool SetAltUv(MeshData& md, int ch) {
    if (ch < 0 || ch >= 8 || !md.src || !md.src->HasTextureCoords(ch) || !md.vao) return false;
    if (md.uvAlt == ch) return true;
    const aiVector3D* tc = md.src->mTextureCoords[ch];
    // vertices map 1:1 to the source mesh (same order as md.verts)
    std::vector<float> uv(md.verts.size() * 2, 0.f);
    size_t n = std::min<size_t>(md.verts.size(), md.src->mNumVertices);
    for (size_t i = 0; i < n; ++i) { uv[i * 2] = tc[i].x; uv[i * 2 + 1] = tc[i].y; }
    if (!md.uvAltVbo) glGenBuffers(1, &md.uvAltVbo);
    glBindVertexArray(md.vao);
    glBindBuffer(GL_ARRAY_BUFFER, md.uvAltVbo);
    glBufferData(GL_ARRAY_BUFFER, uv.size() * sizeof(float), uv.data(), GL_STATIC_DRAW);
    glVertexAttribPointer(4, 2, GL_FLOAT, GL_FALSE, 8, nullptr);
    glBindBuffer(GL_ARRAY_BUFFER, md.vbo);
    md.uvAlt = ch;
    return true;
}

void FreeModelGpu(Model& m) {
    for (auto& md : m.meshes) {
        if (md.uvAltVbo) glDeleteBuffers(1, &md.uvAltVbo);
        md.uvAltVbo = 0; md.uvAlt = -1;
        if (md.vao) glDeleteVertexArrays(1, &md.vao);
        GLuint b[3] = {md.vbo, md.ebo, md.lineEbo};
        glDeleteBuffers(3, b);
        md.vao = md.vbo = md.ebo = md.lineEbo = 0;
    }
    for (auto& t : m.textures) if (t.glTex) { glDeleteTextures(1, &t.glTex); t.glTex = 0; }
}

// ------------------------------------------------------------------ animation
template <class K> static unsigned FindKey(const K* keys, unsigned n, double t) {
    if (n <= 1 || t <= keys[0].mTime) return 0;
    unsigned lo = 0, hi = n - 1;
    while (hi - lo > 1) {
        unsigned mid = (lo + hi) / 2;
        if (keys[mid].mTime <= t) lo = mid; else hi = mid;
    }
    return lo;
}

static aiVector3D LerpVec(const aiVectorKey* k, unsigned n, double t, const aiVector3D& def) {
    if (n == 0) return def;
    unsigned i = FindKey(k, n, t);
    if (i + 1 >= n || t <= k[0].mTime) return k[i].mValue;
    double span = k[i + 1].mTime - k[i].mTime;
    float f = span > 0 ? (float)((t - k[i].mTime) / span) : 0.f;
    f = std::clamp(f, 0.f, 1.f);
    return k[i].mValue + (k[i + 1].mValue - k[i].mValue) * f;
}

static aiQuaternion LerpQuat(const aiQuatKey* k, unsigned n, double t, const aiQuaternion& def) {
    if (n == 0) return def;
    unsigned i = FindKey(k, n, t);
    if (i + 1 >= n || t <= k[0].mTime) return k[i].mValue;
    double span = k[i + 1].mTime - k[i].mTime;
    float f = span > 0 ? (float)((t - k[i].mTime) / span) : 0.f;
    aiQuaternion out;
    aiQuaternion::Interpolate(out, k[i].mValue, k[i + 1].mValue, std::clamp(f, 0.f, 1.f));
    return out.Normalize();
}

void ResetPose(Model& m) {
    for (auto& n : m.nodes) n.animLocal = n.local;
    for (auto& md : m.meshes) { md.morphWeights = md.morphDefault; if (md.dynamic) md.deformDirty = true; }
    ComputeWorld(m);
}

void EvaluatePose(Model& m, const AnimState& st) {
    for (auto& n : m.nodes) n.animLocal = n.local;
    for (auto& md : m.meshes) md.morphWeights = md.morphDefault;
    if (st.clip >= 0 && st.clip < (int)m.anims.size()) {
        const AnimInfo& ai = m.anims[st.clip];
        double tick = st.time * ai.tps;
        const aiAnimation* an = ai.src;
        for (unsigned c = 0; c < an->mNumChannels; ++c) {
            int ni = ai.channelNode[c];
            if (ni < 0) continue;
            const aiNodeAnim* ch = an->mChannels[c];
            aiVector3D bs, bp;
            aiQuaternion br;
            m.nodes[ni].local.Decompose(bs, br, bp);
            aiVector3D p = LerpVec(ch->mPositionKeys, ch->mNumPositionKeys, tick, bp);
            aiQuaternion r = LerpQuat(ch->mRotationKeys, ch->mNumRotationKeys, tick, br);
            aiVector3D s = LerpVec(ch->mScalingKeys, ch->mNumScalingKeys, tick, bs);
            aiMatrix4x4 mat(s, r, p);
            m.nodes[ni].animLocal = mat;
        }
        for (unsigned c = 0; c < an->mNumMorphMeshChannels; ++c) {
            const aiMeshMorphAnim* ch = an->mMorphMeshChannels[c];
            if (!ch->mNumKeys) continue;
            unsigned i = FindKey(ch->mKeys, ch->mNumKeys, tick);
            const aiMeshMorphKey& k0 = ch->mKeys[i];
            const aiMeshMorphKey& k1 = ch->mKeys[std::min(i + 1, ch->mNumKeys - 1)];
            double span = k1.mTime - k0.mTime;
            float f = span > 0 ? std::clamp((float)((tick - k0.mTime) / span), 0.f, 1.f) : 0.f;
            for (int mi : ai.morphChannelMeshes[c]) {
                MeshData& md = m.meshes[mi];
                for (float& w : md.morphWeights) w = 0;
                for (unsigned v = 0; v < k0.mNumValuesAndWeights; ++v)
                    if (k0.mValues[v] < md.morphWeights.size()) md.morphWeights[k0.mValues[v]] += (float)k0.mWeights[v] * (1 - f);
                for (unsigned v = 0; v < k1.mNumValuesAndWeights; ++v)
                    if (k1.mValues[v] < md.morphWeights.size()) md.morphWeights[k1.mValues[v]] += (float)k1.mWeights[v] * f;
            }
        }
    }
    ComputeWorld(m);
    for (auto& md : m.meshes) if (md.dynamic) md.deformDirty = true;
}

void UpdateDeformation(Model& m) {
    for (auto& md : m.meshes) {
        if (!md.dynamic || !md.deformDirty) continue;
        md.deformDirty = false;
        const size_t nv = md.verts.size();
        md.deformed = md.verts;
        // morph
        for (size_t t = 0; t < md.morphPos.size(); ++t) {
            float w = md.morphWeights[t];
            if (std::fabs(w) < 1e-5f) continue;
            const auto& dp = md.morphPos[t];
            const auto& dn = md.morphNrm[t];
            for (size_t i = 0; i < nv; ++i) {
                Vertex& v = md.deformed[i];
                v.pos[0] += dp[i].x * w; v.pos[1] += dp[i].y * w; v.pos[2] += dp[i].z * w;
                if (!dn.empty()) { v.nrm[0] += dn[i].x * w; v.nrm[1] += dn[i].y * w; v.nrm[2] += dn[i].z * w; }
            }
        }
        // skin: result in scene (root) space
        if (!md.influence.empty()) {
            std::vector<aiMatrix4x4> bm(md.boneNode.size());
            for (size_t b = 0; b < bm.size(); ++b)
                bm[b] = md.boneNode[b] >= 0 ? m.nodes[md.boneNode[b]].world * md.boneOffset[b] : aiMatrix4x4();
            aiMatrix4x4 fallback = md.nodes.empty() ? aiMatrix4x4() : m.nodes[md.nodes[0]].world;
            for (size_t i = 0; i < nv; ++i) {
                const auto& inf = md.influence[i];
                Vertex& v = md.deformed[i];
                aiMatrix4x4 s;
                if (inf.w[0] + inf.w[1] + inf.w[2] + inf.w[3] <= 0) s = fallback;
                else {
                    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) s[r][c] = 0;
                    for (int k = 0; k < 4; ++k) {
                        if (inf.w[k] <= 0) continue;
                        const aiMatrix4x4& b = bm[inf.bone[k]];
                        for (int r = 0; r < 3; ++r) for (int c = 0; c < 4; ++c) s[r][c] += b[r][c] * inf.w[k];
                    }
                    s.d4 = 1;
                }
                aiVector3D p = s * aiVector3D(v.pos[0], v.pos[1], v.pos[2]);
                aiMatrix3x3 r3(s);
                aiVector3D n = (r3 * aiVector3D(v.nrm[0], v.nrm[1], v.nrm[2])).NormalizeSafe();
                aiVector3D t = (r3 * aiVector3D(v.tan[0], v.tan[1], v.tan[2])).NormalizeSafe();
                v.pos[0] = p.x; v.pos[1] = p.y; v.pos[2] = p.z;
                v.nrm[0] = n.x; v.nrm[1] = n.y; v.nrm[2] = n.z;
                v.tan[0] = t.x; v.tan[1] = t.y; v.tan[2] = t.z;
            }
        }
        if (md.vbo) {
            glBindBuffer(GL_ARRAY_BUFFER, md.vbo);
            glBufferSubData(GL_ARRAY_BUFFER, 0, nv * sizeof(Vertex), md.deformed.data());
        }
    }
}

Box ComputePoseBounds(const Model& m) {
    Box b;
    for (auto& md : m.meshes) {
        if (!md.influence.empty()) {
            for (auto& v : md.deformed) b.add(vec3(v.pos[0], v.pos[1], v.pos[2]));
            continue;
        }
        const auto& vs = md.dynamic ? md.deformed : md.verts;
        for (int ni : md.nodes) {
            mat4 w = FromAi(m.nodes[ni].world);
            for (auto& v : vs) b.add(w.point(vec3(v.pos[0], v.pos[1], v.pos[2])));
        }
    }
    return b;
}

} // namespace ml
