#pragma once

namespace ml {

extern int gLang;   // 0 Українська (default), 1 English
extern int gUnits;  // display units for sizes: 0 as in file, 1 mm, 2 cm, 3 m, 4 in

// Picks the string for the current UI language.
inline const char* Tr(const char* uk, const char* en) { return gLang == 1 ? en : uk; }

} // namespace ml
