#pragma once
#include <assimp/scene.h>
#include <cstdint>
#include <string>
#include <vector>

namespace ml {

// Renders the scene in bind pose to a size x size image: BGRA, premultiplied alpha,
// top-down rows, transparent background. modelPath (optional) lets external textures resolve.
bool RenderThumbnail(const aiScene* scene, const std::wstring& modelPath, bool zUp, int size,
                     std::vector<uint8_t>& bgra);

} // namespace ml
