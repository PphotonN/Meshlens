#include "Textures.h"
#include <glad/glad.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace ml {

static void Params(bool mips) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    if (GLAD_GL_EXT_texture_filter_anisotropic || GLAD_GL_ARB_texture_filter_anisotropic) {
        float mx = 1;
        glGetFloatv(0x84FF /*MAX_TEXTURE_MAX_ANISOTROPY*/, &mx);
        glTexParameterf(GL_TEXTURE_2D, 0x84FE /*TEXTURE_MAX_ANISOTROPY*/, std::min(mx, 8.f));
    }
}

void UploadTexture(TextureRecord& t) {
    if (!t.decoded || t.glTex) return;
    if (!t.dds.empty()) {
        DdsInfo info;
        if (!ParseDds(t.dds.data(), t.dds.size(), info)) { t.error = "DDS"; t.dds.clear(); return; }
        bool bptc = info.glInternalFormat >= 0x8E8C && info.glInternalFormat <= 0x8E8F;
        bool s3tc = info.glInternalFormat >= 0x83F1 && info.glInternalFormat <= 0x83F3;
        if ((bptc && !GLAD_GL_ARB_texture_compression_bptc) || (s3tc && !GLAD_GL_EXT_texture_compression_s3tc)) {
            t.error = "формат не підтримується відеокартою";
            t.dds.clear();
            return;
        }
        glGenTextures(1, &t.glTex);
        glBindTexture(GL_TEXTURE_2D, t.glTex);
        const uint8_t* p = t.dds.data() + info.dataOffset;
        const uint8_t* end = t.dds.data() + t.dds.size();
        int w = info.width, h = info.height, levels = 0;
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        for (int lvl = 0; lvl < info.mipCount && w > 0 && h > 0; ++lvl) {
            size_t sz = info.compressed ? (size_t)((w + 3) / 4) * ((h + 3) / 4) * info.blockBytes
                                        : (size_t)w * h * info.blockBytes;
            if (p + sz > end) break;
            if (info.compressed) glCompressedTexImage2D(GL_TEXTURE_2D, lvl, info.glInternalFormat, w, h, 0, (GLsizei)sz, p);
            else {
                GLenum fmt = info.blockBytes == 3 ? (info.bgra ? GL_BGR : GL_RGB) : (info.bgra ? GL_BGRA : GL_RGBA);
                glTexImage2D(GL_TEXTURE_2D, lvl, GL_RGBA8, w, h, 0, fmt, GL_UNSIGNED_BYTE, p);
            }
            t.gpuBytes += sz;
            p += sz;
            ++levels;
            w = std::max(1, w / 2); h = std::max(1, h / 2);
        }
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, std::max(0, levels - 1));
        Params(levels > 1);
        if (info.format.rfind("BC4", 0) == 0) {
            GLint sw[4] = {GL_RED, GL_RED, GL_RED, GL_ONE};
            glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, sw);
        }
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        t.dds.clear();
        t.dds.shrink_to_fit();
        return;
    }
    if (!t.img.valid()) return;
    glGenTextures(1, &t.glTex);
    glBindTexture(GL_TEXTURE_2D, t.glTex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, t.img.width, t.img.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, t.img.rgba.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glGenerateMipmap(GL_TEXTURE_2D);
    Params(true);
    t.gpuBytes = (size_t)t.img.width * t.img.height * 4 * 4 / 3;
    t.img.rgba.clear();
    t.img.rgba.shrink_to_fit();
}

unsigned MakeSolidTexture(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    GLuint id;
    uint8_t px[4] = {r, g, b, a};
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    Params(false);
    return id;
}

// 5x7 glyphs for the cell labels (A-H, 1-8)
static const uint8_t kGlyphs[16][7] = {
    {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30}, {14, 17, 16, 16, 16, 17, 14}, {30, 17, 17, 17, 17, 17, 30},
    {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16}, {14, 17, 16, 23, 17, 17, 15}, {17, 17, 17, 31, 17, 17, 17},
    {4, 12, 4, 4, 4, 4, 14},      {14, 17, 1, 2, 4, 8, 31},     {30, 1, 1, 14, 1, 1, 30},     {2, 6, 10, 18, 31, 2, 2},
    {31, 16, 30, 1, 1, 17, 14},   {6, 8, 16, 30, 17, 17, 14},   {31, 1, 2, 4, 8, 8, 8},       {14, 17, 17, 14, 17, 17, 14}};

// UV checker in the usual 8x8 layout: every cell has its own tint and a label (A1 top-left ... H8),
// so rotated / mirrored islands are obvious. Inside a cell the small checks are 16 texels wide,
// which makes the texel density of the chosen resolution visible on the model.
unsigned MakeCheckerTexture(int size) {
    std::vector<uint8_t> px((size_t)size * size * 4);
    int big = std::max(1, size / 8);
    int small = std::max(2, std::min(16, big / 2));
    int scale = std::max(1, big / 40);              // label pixel size
    for (int y = 0; y < size; ++y) {
        int cy = std::min(7, y / big);
        for (int x = 0; x < size; ++x) {
            int cx = std::min(7, x / big);
            float hue = (cx + cy * 3) % 8 / 8.f;
            // hue -> rgb
            float h6 = hue * 6.f;
            float rr = std::clamp(std::fabs(h6 - 3.f) - 1.f, 0.f, 1.f);
            float gg = std::clamp(2.f - std::fabs(h6 - 2.f), 0.f, 1.f);
            float bb = std::clamp(2.f - std::fabs(h6 - 4.f), 0.f, 1.f);
            bool chk = (((x % big) / small) + ((y % big) / small)) & 1;
            float k = chk ? 0.92f : 0.70f;
            float sat = 0.55f;
            float r = (1 - sat + sat * rr) * k, g = (1 - sat + sat * gg) * k, b = (1 - sat + sat * bb) * k;
            uint8_t* o = &px[((size_t)y * size + x) * 4];
            int lx = x % big, ly = y % big;
            bool edge = lx == 0 || ly == 0 || (big >= 128 && (lx == 1 || ly == 1));
            // label in the top-left corner of the cell
            int gx = (lx - scale * 2) / scale, gy = (ly - scale * 2) / scale;
            bool ink = false;
            if (lx >= scale * 2 && ly >= scale * 2 && gy < 7) {
                if (gx >= 0 && gx < 5) ink = (kGlyphs[cx][gy] >> (4 - gx)) & 1;
                else if (gx >= 6 && gx < 11) ink = (kGlyphs[8 + cy][gy] >> (10 - gx)) & 1;
            }
            if (ink) r = g = b = 0.08f;
            else if (edge) r = g = b = 0.12f;
            o[0] = uint8_t(r * 255); o[1] = uint8_t(g * 255); o[2] = uint8_t(b * 255); o[3] = 255;
        }
    }
    GLuint id;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glGenerateMipmap(GL_TEXTURE_2D);
    Params(true);
    return id;
}

} // namespace ml
