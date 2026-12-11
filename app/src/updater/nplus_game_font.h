// nplus-nx (2026-12-11, the owner: the updater's popup "uses the N+ game style for the UI and same font"): N+'s own UI
// font, "uni 05_53" (a bitmap font), read at run time from the player's game files: Data0.zip's
// Loc/<language>/uni 05_53_s24.font (glyph table) and uni 05_53_s24_0.png (1024 x 1024 texture). Nothing of the game's
// is in the NRO or the repository. No libnx, no SDK: tools/tests/nplus_game_font_test.cpp runs it on the PC.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nplus::ui {

struct BitmapGlyph {
  uint32_t code = 0;
  int x = 0, y = 0, w = 0, h = 0;  // the glyph's rectangle in the texture, in pixels
  float y_offset = 0;              // the rectangle's top relative to the baseline (-24 at size 24)
  float advance = 0;
};

struct BitmapFont {
  int size = 0;  // the font's pixel size (24 or 12)
  int line_height = 0;
  std::vector<BitmapGlyph> glyphs;
  int tex_w = 0, tex_h = 0;
  std::vector<uint8_t> alpha;  // the texture's coverage, one byte per pixel

  const BitmapGlyph* Find(uint32_t code) const;
};

// Reads the whole zip at zip_path and decodes <entry_base>.font and <entry_base>_0.png from it, e.g. entry_base
// "Loc/English/uni 05_53_s24". False with why when anything is missing or malformed.
bool LoadGameFont(const std::string& zip_path, const std::string& entry_base, BitmapFont& out, std::string& why);

// The same from the two files' bytes (tests).
bool ParseGameFont(const std::vector<uint8_t>& font_file, const std::vector<uint8_t>& png_file, BitmapFont& out,
                   std::string& why);

// One stored or deflated entry of a zip held in memory.
bool ReadZipEntry(const std::vector<uint8_t>& zip, const std::string& name, std::vector<uint8_t>& out,
                  std::string& why);

}  // namespace nplus::ui
