#pragma once
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <string>
#include <vector>
#include <memory>

namespace ml {

// Geometry statistics of the file as stored, before triangulation / welding.
struct SourceStats {
    size_t vertices = 0, faces = 0;
    size_t points = 0, lines = 0, triangles = 0, quads = 0, ngons = 0;
    int maxInfluences = 0;
    size_t badNormals = 0;     // zero-length or NaN normals stored in the file     // bone weights per vertex, before limiting to 4
};

struct ImportResult {
    std::unique_ptr<Assimp::Importer> importer;
    const aiScene* scene = nullptr;
    SourceStats source;
    std::string error;
    std::string formatName;   // importer description, e.g. "Autodesk FBX Importer"
    double loadSeconds = 0;
};

enum class ImportMode { Viewer, Thumbnail };

ImportResult ImportFile(const std::wstring& path, ImportMode mode);
ImportResult ImportMemory(const void* data, size_t size, const std::string& extHint, ImportMode mode);

// Semicolon separated "*.fbx;*.glb;..." list of every extension the importer accepts.
std::string SupportedExtensionList();
bool IsSupportedExtension(const std::wstring& ext);

// Finds a texture referenced by a model: absolute, relative, by file name next to
// the model, in "textures"-like folders. Returns empty string when not found.
std::wstring ResolveTexturePath(const std::wstring& modelPath, const std::string& texRef);

// Z-up guess from file metadata (FBX UpAxis) or the format's convention.
bool GuessZUp(const aiScene* scene, const std::wstring& path);

std::wstring Utf8ToWide(const std::string& s);
std::string WideToUtf8(const std::wstring& s);

} // namespace ml
