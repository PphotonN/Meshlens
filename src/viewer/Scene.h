#pragma once
#include "Import.h"
#include "Image.h"
#include "VecMath.h"
#include "Lang.h"
#include <assimp/scene.h>
#include <string>
#include <vector>
#include <map>

namespace ml {

struct Vertex {
    float pos[3];
    float nrm[3];
    float tan[4];
    float uv0[2];
    float uv1[2];
    float col[4];
};

struct TextureRecord {
    std::string ref;            // as written in the file ("*0" for embedded)
    std::wstring path;          // resolved on disk (empty if embedded / missing)
    bool embedded = false, found = false, decoded = false;
    std::string format, error;
    int width = 0, height = 0, channels = 0, bits = 8, mips = 1;
    size_t fileBytes = 0;
    Image img;                  // CPU pixels until uploaded
    std::vector<uint8_t> dds;   // raw DDS bytes until uploaded
    unsigned glTex = 0;
    size_t gpuBytes = 0;
    std::vector<std::pair<int, aiTextureType>> usedBy; // material, slot
};

struct TextureSlot {
    aiTextureType type;
    unsigned index;
    int tex = -1;               // into Model::textures
    unsigned uvChannel = 0;
    std::string ref;
};

struct MaterialInfo {
    std::string name;
    float baseColor[4] = {0.8f, 0.8f, 0.8f, 1};
    float emissive[3] = {0, 0, 0};
    float metallic = 0, roughness = 0.6f;
    bool doubleSided = false;
    int alphaMode = 0;          // 0 opaque, 1 mask, 2 blend
    float alphaCutoff = 0.5f;
    std::string shadingModel;
    int texBase = -1, texNormal = -1, texMR = -1, texRough = -1, texMetal = -1, texAO = -1, texEmissive = -1, texOpacity = -1;
    int uvBase = 0;
    std::vector<TextureSlot> slots;
    std::vector<int> meshes;
};

struct MeshData {
    const aiMesh* src = nullptr;
    std::string name;
    unsigned material = 0;
    std::vector<Vertex> verts;          // bind pose
    std::vector<Vertex> deformed;       // skinned / morphed, when needed
    std::vector<uint32_t> tris;
    std::vector<uint32_t> lines;
    size_t points = 0;
    bool fileNormals = false, fileTangents = false;
    int uvChannels = 0, colorChannels = 0;
    unsigned uvComponents[8] = {};
    // morph targets
    std::vector<std::string> morphNames;
    std::vector<std::vector<vec3>> morphPos, morphNrm;  // deltas
    std::vector<float> morphWeights;
    std::vector<float> morphDefault;
    // skinning
    struct Influence { int bone[4] = {0, 0, 0, 0}; float w[4] = {0, 0, 0, 0}; };
    std::vector<Influence> influence;
    std::vector<int> boneNode;
    std::vector<aiMatrix4x4> boneOffset;
    std::vector<std::string> boneNames;
    int maxInfluences = 0;
    // diagnostics
    size_t flippedFaces = 0, degenerateFaces = 0, uvOutside = 0;
    float uvMin[2] = {0, 0}, uvMax[2] = {0, 0};
    Box box;
    // GPU
    unsigned vao = 0, vbo = 0, ebo = 0, lineEbo = 0;
    unsigned uvAltVbo = 0;              // UV set fed to the shader's second UV slot (attribute 4)
    int uvAlt = -1;
    bool dynamic = false;
    bool deformDirty = false;
    std::vector<int> nodes;             // nodes that reference this mesh
};

struct NodeData {
    const aiNode* src = nullptr;
    std::string name;
    int parent = -1, depth = 0;
    std::vector<int> children;
    std::vector<unsigned> meshes;
    aiMatrix4x4 local, animLocal, world;
    bool isBone = false, negativeScale = false;
    int camera = -1, light = -1;
    size_t subtreeTris = 0;
    // FBX pivot helpers ("Name_$AssimpFbx$_PreRotation" etc.) stay in the node tree so transforms and
    // animation are exact, but the UI shows the tree as authored: helpers hidden, their parts folded in.
    bool helper = false;
    int viewParent = -1, viewDepth = 0;
    std::vector<int> viewChildren;
    aiMatrix4x4 viewLocal;     // transform relative to viewParent, without the mesh-only Geometric parts
};

struct AnimInfo {
    const aiAnimation* src = nullptr;
    std::string name;
    double durationTicks = 0, tps = 25, seconds = 0;
    std::vector<int> channelNode;                 // per mNodeAnim
    std::vector<std::vector<int>> morphChannelMeshes; // per mMorphMeshAnim: affected meshes
    size_t keys = 0;
    unsigned maxKeys = 0;
    unsigned animatedNodes = 0;   // distinct nodes as authored (FBX pivot helpers folded into their node)
    double fps = 0;            // estimated from key density
};

struct Warning {
    int level;                  // 0 info, 1 warning, 2 problem
    std::string text;           // Ukrainian
    std::string textEn;         // English
    const std::string& str() const { return gLang == 1 ? textEn : text; }
};

struct Model {
    ImportResult imp;
    std::wstring path;
    uint64_t fileSize = 0;
    std::vector<NodeData> nodes;
    std::vector<MeshData> meshes;
    std::vector<MaterialInfo> materials;
    std::vector<TextureRecord> textures;
    std::vector<AnimInfo> anims;
    std::map<std::string, int> nodeByName;
    size_t visibleNodes = 0;
    Box bounds;
    size_t totalVerts = 0, totalTris = 0, totalLines = 0, totalPoints = 0, totalMorphs = 0, bones = 0;
    int maxInfluences = 0;
    size_t missingTextures = 0, flippedFaces = 0, degenerateFaces = 0;
    bool zUp = false;
    double unitScale = 0;       // FBX UnitScaleFactor (cm per unit), 0 = unknown
    bool isFbx = false;
    aiMatrix4x4 fbxAxis;        // file axis system -> Y-up right-handed (X right, Z front)
    std::string generator;
    std::vector<Warning> warnings;
    std::string error;
    const aiScene* scene() const { return imp.scene; }
};

// Runs on a worker thread: import + all CPU processing + texture decode.
std::unique_ptr<Model> LoadModel(const std::wstring& path);

// ---- Transforms as Unity's Inspector will show them after importing the file (FBX only).
// Unity reads FBX through the FBX SDK: the file's axis system is converted to Y-up on the top-level
// objects, positions are scaled by File Scale (UnitScaleFactor / 100, "Convert Units"), the scale
// keeps the file's values, and X is mirrored into Unity's left-handed space. A single top-level
// object becomes the prefab root and keeps its transform.
struct UnityXform {
    int node = -1;              // -1: the prefab root Unity adds itself (identity)
    std::string name;
    int depth = 0;
    aiVector3D pos, rot, scale; // rot: Inspector Euler angles, degrees, -180..180
};
struct UnityImport {
    bool supported = false;     // FBX
    double fileScale = 1;       // Unity "File Scale"
    bool axisConverted = false; // file is not Y-up: Unity rotates the top-level objects
    std::vector<UnityXform> items; // prefab root first, then its children (depth 1), ...
};
UnityImport ComputeUnityImport(const Model& m, int maxDepth);

// Main thread, GL context current.
void UploadModel(Model& m);
void FreeModelGpu(Model& m);
// Points the mesh's second UV slot at UV set `ch` (any of the 8 assimp channels); returns false if the mesh has no such set.
bool SetAltUv(MeshData& md, int ch);

// Animation / deformation.
struct AnimState {
    int clip = -1;
    double time = 0;           // seconds
    bool playing = false, loop = true;
    float speed = 1;
};
void EvaluatePose(Model& m, const AnimState& st);   // node world transforms + morph weights
void UpdateDeformation(Model& m);                   // CPU skinning + morph, upload dirty buffers
void ResetPose(Model& m);
Box ComputePoseBounds(const Model& m);

std::string HumanBytes(double b);
std::string HumanCount(size_t n);
const char* TextureTypeName(aiTextureType t);

} // namespace ml
