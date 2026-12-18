#pragma once
#include "Scene.h"

namespace ml {
void UploadTexture(TextureRecord& t);   // frees CPU pixels after upload
unsigned MakeSolidTexture(uint8_t r, uint8_t g, uint8_t b, uint8_t a);
unsigned MakeCheckerTexture(int size);
}
