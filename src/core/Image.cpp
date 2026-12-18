#include "Image.h"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_WINDOWS_UTF8
#include <stb_image.h>
#include <windows.h>
#include <cstring>
#include <algorithm>

namespace ml {

bool ReadWholeFile(const std::wstring& path, std::vector<uint8_t>& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz{};
    GetFileSizeEx(h, &sz);
    out.resize((size_t)sz.QuadPart);
    DWORD rd = 0;
    size_t off = 0;
    bool ok = true;
    while (off < out.size()) {
        DWORD chunk = (DWORD)std::min<size_t>(out.size() - off, 1u << 30);
        if (!ReadFile(h, out.data() + off, chunk, &rd, nullptr) || rd == 0) { ok = false; break; }
        off += rd;
    }
    CloseHandle(h);
    return ok;
}

static std::string Sniff(const uint8_t* d, size_t n) {
    if (n >= 8 && d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G') return "PNG";
    if (n >= 3 && d[0] == 0xFF && d[1] == 0xD8) return "JPEG";
    if (n >= 2 && d[0] == 'B' && d[1] == 'M') return "BMP";
    if (n >= 4 && !memcmp(d, "8BPS", 4)) return "PSD";
    if (n >= 4 && !memcmp(d, "GIF8", 4)) return "GIF";
    if (n >= 2 && d[0] == '#' && d[1] == '?') return "HDR";
    if (n >= 4 && !memcmp(d, "DDS ", 4)) return "DDS";
    if (n >= 4 && (!memcmp(d, "II*\0", 4) || !memcmp(d, "MM\0*", 4))) return "TIFF";
    if (n >= 12 && !memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WEBP", 4)) return "WEBP";
    if (n >= 12 && !memcmp(d, "\xABKTX", 4)) return "KTX";
    return "TGA";
}

bool DecodeImage(const void* data, size_t size, Image& out, std::string* err) {
    const uint8_t* d = (const uint8_t*)data;
    out = Image{};
    out.format = Sniff(d, size);
    if (out.format == "DDS") return DecodeDds(d, size, out, err);
    if (out.format == "TIFF" || out.format == "WEBP" || out.format == "KTX") {
        if (err) *err = out.format + " is not supported";
        return false;
    }
    int w, h, c;
    if (!stbi_info_from_memory(d, (int)size, &w, &h, &c)) {
        if (err) *err = stbi_failure_reason() ? stbi_failure_reason() : "unknown image format";
        return false;
    }
    out.bitsPerChannel = stbi_is_hdr_from_memory(d, (int)size) ? 32 : stbi_is_16_bit_from_memory(d, (int)size) ? 16 : 8;
    unsigned char* px = stbi_load_from_memory(d, (int)size, &w, &h, &c, 4);
    if (!px) {
        if (err) *err = stbi_failure_reason() ? stbi_failure_reason() : "decode failed";
        return false;
    }
    out.width = w; out.height = h; out.channels = c;
    out.rgba.assign(px, px + (size_t)w * h * 4);
    stbi_image_free(px);
    return true;
}

bool LoadImageFile(const std::wstring& path, Image& out, std::string* err) {
    std::vector<uint8_t> bytes;
    if (!ReadWholeFile(path, bytes)) { if (err) *err = "cannot read file"; return false; }
    return DecodeImage(bytes.data(), bytes.size(), out, err);
}

// ------------------------------------------------------------------ DDS
static uint32_t U32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }
#define FOURCC(a, b, c, d) ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))

bool ParseDds(const uint8_t* d, size_t n, DdsInfo& info, std::string* err) {
    info = DdsInfo{};
    if (n < 128 || memcmp(d, "DDS ", 4)) { if (err) *err = "not a DDS file"; return false; }
    info.height = (int)U32(d + 12);
    info.width = (int)U32(d + 16);
    info.mipCount = std::max(1, (int)U32(d + 28));
    uint32_t pfFlags = U32(d + 80), four = U32(d + 84), bits = U32(d + 88);
    uint32_t rmask = U32(d + 92), amask = U32(d + 104);
    info.cubemap = (U32(d + 112) & 0x200) != 0;
    info.dataOffset = 128;
    auto bc = [&](const char* name, unsigned gl, int bytes) {
        info.format = name; info.glInternalFormat = gl; info.compressed = true; info.blockBytes = bytes;
    };
    if (pfFlags & 0x4) { // DDPF_FOURCC
        switch (four) {
        case FOURCC('D', 'X', 'T', '1'): bc("BC1 (DXT1)", 0x83F1, 8); break;
        case FOURCC('D', 'X', 'T', '2'):
        case FOURCC('D', 'X', 'T', '3'): bc("BC2 (DXT3)", 0x83F2, 16); break;
        case FOURCC('D', 'X', 'T', '4'):
        case FOURCC('D', 'X', 'T', '5'): bc("BC3 (DXT5)", 0x83F3, 16); break;
        case FOURCC('A', 'T', 'I', '1'):
        case FOURCC('B', 'C', '4', 'U'): bc("BC4", 0x8DBB, 8); break;
        case FOURCC('A', 'T', 'I', '2'):
        case FOURCC('B', 'C', '5', 'U'): bc("BC5", 0x8DBD, 16); break;
        case FOURCC('D', 'X', '1', '0'): {
            if (n < 148) { if (err) *err = "truncated DX10 header"; return false; }
            uint32_t dxgi = U32(d + 128);
            info.dataOffset = 148;
            switch (dxgi) {
            case 71: case 72: bc(dxgi == 72 ? "BC1 sRGB" : "BC1", 0x83F1, 8); break;
            case 74: case 75: bc(dxgi == 75 ? "BC2 sRGB" : "BC2", 0x83F2, 16); break;
            case 77: case 78: bc(dxgi == 78 ? "BC3 sRGB" : "BC3", 0x83F3, 16); break;
            case 80: bc("BC4", 0x8DBB, 8); break;
            case 81: bc("BC4 SNORM", 0x8DBC, 8); break;
            case 83: bc("BC5", 0x8DBD, 16); break;
            case 84: bc("BC5 SNORM", 0x8DBE, 16); break;
            case 95: bc("BC6H UF16", 0x8E8F, 16); break;
            case 96: bc("BC6H SF16", 0x8E8E, 16); break;
            case 98: case 99: bc(dxgi == 99 ? "BC7 sRGB" : "BC7", 0x8E8C, 16); break;
            case 28: case 29: info.format = dxgi == 29 ? "RGBA8 sRGB" : "RGBA8"; info.blockBytes = 4; info.glInternalFormat = 0x8058; break;
            case 87: case 91: info.format = "BGRA8"; info.blockBytes = 4; info.bgra = true; info.glInternalFormat = 0x8058; break;
            default: info.format = "DXGI " + std::to_string(dxgi); if (err) *err = "unsupported DXGI format"; return false;
            }
            break;
        }
        default: {
            char s[5] = {char(four), char(four >> 8), char(four >> 16), char(four >> 24), 0};
            info.format = std::string("FourCC ") + s;
            if (err) *err = "unsupported FourCC";
            return false;
        }
        }
    } else if ((pfFlags & 0x40) && (bits == 32 || bits == 24)) { // DDPF_RGB
        info.blockBytes = bits / 8;
        info.bgra = rmask == 0x00FF0000;
        info.format = bits == 32 ? (amask ? (info.bgra ? "BGRA8" : "RGBA8") : (info.bgra ? "BGRX8" : "RGBX8")) : (info.bgra ? "BGR8" : "RGB8");
        info.glInternalFormat = 0x8058;
    } else {
        info.format = "unknown";
        if (err) *err = "unsupported DDS pixel format";
        return false;
    }
    return true;
}

static void Rgb565(uint16_t c, uint8_t* o) {
    o[0] = uint8_t(((c >> 11) & 31) * 255 / 31);
    o[1] = uint8_t(((c >> 5) & 63) * 255 / 63);
    o[2] = uint8_t((c & 31) * 255 / 31);
}

static void ColorBlock(const uint8_t* b, uint8_t out[16][4], bool forceFour) {
    uint16_t c0 = b[0] | (b[1] << 8), c1 = b[2] | (b[3] << 8);
    uint8_t pal[4][4] = {};
    Rgb565(c0, pal[0]); Rgb565(c1, pal[1]);
    pal[0][3] = pal[1][3] = pal[2][3] = 255; pal[3][3] = 255;
    for (int k = 0; k < 3; ++k) {
        if (c0 > c1 || forceFour) {
            pal[2][k] = uint8_t((2 * pal[0][k] + pal[1][k]) / 3);
            pal[3][k] = uint8_t((pal[0][k] + 2 * pal[1][k]) / 3);
        } else {
            pal[2][k] = uint8_t((pal[0][k] + pal[1][k]) / 2);
            pal[3][k] = 0;
        }
    }
    if (!(c0 > c1 || forceFour)) pal[3][3] = 0;
    uint32_t idx = U32(b + 4);
    for (int i = 0; i < 16; ++i) memcpy(out[i], pal[(idx >> (2 * i)) & 3], 4);
}

static void AlphaBlock(const uint8_t* b, uint8_t out[16]) {
    uint8_t a[8] = {b[0], b[1]};
    if (a[0] > a[1]) for (int i = 1; i < 7; ++i) a[i + 1] = uint8_t(((7 - i) * a[0] + i * a[1]) / 7);
    else { for (int i = 1; i < 5; ++i) a[i + 1] = uint8_t(((5 - i) * a[0] + i * a[1]) / 5); a[6] = 0; a[7] = 255; }
    uint64_t bits = 0;
    for (int i = 0; i < 6; ++i) bits |= (uint64_t)b[2 + i] << (8 * i);
    for (int i = 0; i < 16; ++i) out[i] = a[(bits >> (3 * i)) & 7];
}

bool DecodeDds(const uint8_t* d, size_t n, Image& out, std::string* err) {
    DdsInfo info;
    if (!ParseDds(d, n, info, err)) { out.format = "DDS " + info.format; return false; }
    out.format = "DDS " + info.format;
    out.width = info.width; out.height = info.height;
    out.rgba.assign((size_t)info.width * info.height * 4, 255);
    const uint8_t* p = d + info.dataOffset;
    const uint8_t* end = d + n;
    if (!info.compressed) {
        out.channels = info.blockBytes;
        size_t need = (size_t)info.width * info.height * info.blockBytes;
        if ((size_t)(end - p) < need) { if (err) *err = "truncated"; return false; }
        for (size_t i = 0; i < (size_t)info.width * info.height; ++i) {
            const uint8_t* s = p + i * info.blockBytes;
            uint8_t* o = &out.rgba[i * 4];
            o[0] = info.bgra ? s[2] : s[0]; o[1] = s[1]; o[2] = info.bgra ? s[0] : s[2];
            o[3] = info.blockBytes == 4 && info.format.find('X') == std::string::npos ? s[3] : 255;
        }
        return true;
    }
    std::string f = info.format.substr(0, 3);
    if (f != "BC1" && f != "BC2" && f != "BC3" && f != "BC4" && f != "BC5") {
        if (err) *err = info.format + " decoded on GPU only";
        out.rgba.clear();
        return false;
    }
    out.channels = (f == "BC4") ? 1 : (f == "BC5") ? 2 : (f == "BC1") ? 3 : 4;
    int bw = (info.width + 3) / 4, bh = (info.height + 3) / 4;
    if ((size_t)(end - p) < (size_t)bw * bh * info.blockBytes) { if (err) *err = "truncated"; return false; }
    for (int by = 0; by < bh; ++by)
        for (int bx = 0; bx < bw; ++bx) {
            const uint8_t* b = p + ((size_t)by * bw + bx) * info.blockBytes;
            uint8_t px[16][4];
            if (f == "BC1") ColorBlock(b, px, false);
            else if (f == "BC2") {
                ColorBlock(b + 8, px, true);
                for (int i = 0; i < 16; ++i) { int a = (b[i / 2] >> ((i & 1) * 4)) & 15; px[i][3] = uint8_t(a * 17); }
            } else if (f == "BC3") {
                ColorBlock(b + 8, px, true);
                uint8_t a[16]; AlphaBlock(b, a);
                for (int i = 0; i < 16; ++i) px[i][3] = a[i];
            } else if (f == "BC4") {
                uint8_t r[16]; AlphaBlock(b, r);
                for (int i = 0; i < 16; ++i) { px[i][0] = px[i][1] = px[i][2] = r[i]; px[i][3] = 255; }
            } else {
                uint8_t r[16], g[16]; AlphaBlock(b, r); AlphaBlock(b + 8, g);
                for (int i = 0; i < 16; ++i) { px[i][0] = r[i]; px[i][1] = g[i]; px[i][2] = 255; px[i][3] = 255; }
            }
            for (int i = 0; i < 16; ++i) {
                int x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                if (x < info.width && y < info.height) memcpy(&out.rgba[((size_t)y * info.width + x) * 4], px[i], 4);
            }
        }
    return true;
}

} // namespace ml
