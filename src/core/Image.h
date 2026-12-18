#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ml {

// Decoded 8-bit RGBA image (row 0 = top).
struct Image {
    int width = 0, height = 0;
    int channels = 0;          // channels in the source file
    int bitsPerChannel = 8;    // 8, 16 or 32 (float HDR) in the source
    std::string format;        // "PNG", "JPEG", "TGA", ...
    std::vector<uint8_t> rgba;
    bool valid() const { return width > 0 && height > 0 && !rgba.empty(); }
};

bool DecodeImage(const void* data, size_t size, Image& out, std::string* err = nullptr);
bool LoadImageFile(const std::wstring& path, Image& out, std::string* err = nullptr);
bool ReadWholeFile(const std::wstring& path, std::vector<uint8_t>& out);

// DDS container: compressed (BC1..BC7) or uncompressed payload, uploaded to the GPU as is.
struct DdsInfo {
    int width = 0, height = 0, mipCount = 1;
    bool cubemap = false;
    std::string format;        // "BC1", "BC3", "BC7", "RGBA8", ...
    unsigned glInternalFormat = 0; // GL enum, 0 if unsupported
    bool compressed = false;
    int blockBytes = 0;        // compressed: bytes per 4x4 block; uncompressed: bytes per pixel
    bool bgra = false;         // uncompressed BGRA layout
    size_t dataOffset = 0;
};
bool ParseDds(const uint8_t* data, size_t size, DdsInfo& info, std::string* err = nullptr);

// CPU decode of DDS mip 0 to RGBA8 (BC1/BC2/BC3/BC4/BC5 and uncompressed); used for thumbnails.
bool DecodeDds(const uint8_t* data, size_t size, Image& out, std::string* err = nullptr);

} // namespace ml
