// nplus-nx (2026-12-11): the updater's reader of N+'s UI font (app/src/updater/nplus_game_font.cpp) on the PC.
// Build: clang++ -std=c++20 -I app/src/updater tools/tests/nplus_game_font_test.cpp
//        app/src/updater/nplus_game_font.cpp -o nplus_game_font_test
// Run: nplus_game_font_test <Data0.zip> [out.pgm]   (the player's own Data0.zip; nothing of it is kept)
// Prints the font's size and glyph count and writes "N+ v0.1.2 is ready" drawn with it at 2x to out.pgm, to look at.
#include "nplus_game_font.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("usage: %s <Data0.zip> [out.pgm]\n", argv[0]);
    return 2;
  }
  int failures = 0;
  for (const char* base : {"Loc/English/uni 05_53_s24", "Loc/English/uni 05_53_s12"}) {
    nplus::ui::BitmapFont font;
    std::string why;
    if (!nplus::ui::LoadGameFont(argv[1], base, font, why)) {
      std::printf("FAIL %s: %s\n", base, why.c_str());
      ++failures;
      continue;
    }
    const auto* a = font.Find('A');
    std::printf("%s: size %d, %zu glyphs, texture %dx%d, line %d; 'A' at %d,%d %dx%d yoff %.1f adv %.1f\n", base,
                font.size, font.glyphs.size(), font.tex_w, font.tex_h, font.line_height, a->x, a->y, a->w, a->h,
                a->y_offset, a->advance);
    if (font.size != 24 || argc < 3) continue;
    // A sample line at 2x, nearest neighbour (as the updater's font loader scales it).
    const std::string text = "N+ v0.1.2 is ready - INSTALL & RESTART";
    const int scale = 2, pad = 8;
    int width = pad * 2;
    for (char c : text)
      if (const auto* g = font.Find(uint32_t(c))) width += int(std::lround(g->advance * scale));
    const int height = font.line_height * scale + pad * 2;
    std::vector<unsigned char> img(size_t(width) * height, 30);
    float pen = pad;
    for (char c : text) {
      const auto* g = font.Find(uint32_t(c));
      if (!g) continue;
      const int top = pad + int((font.size + g->y_offset) * scale);
      for (int y = 0; y < g->h * scale; ++y)
        for (int x = 0; x < g->w * scale; ++x) {
          const int px = int(pen) + x, py = top + y;
          if (px < 0 || py < 0 || px >= width || py >= height) continue;
          const unsigned char a8 = font.alpha[size_t(g->y + y / scale) * font.tex_w + g->x + x / scale];
          img[size_t(py) * width + px] = std::max<unsigned char>(img[size_t(py) * width + px], a8);
        }
      pen += g->advance * scale;
    }
    if (FILE* f = std::fopen(argv[2], "wb")) {
      std::fprintf(f, "P5\n%d %d\n255\n", width, height);
      std::fwrite(img.data(), 1, img.size(), f);
      std::fclose(f);
      std::printf("wrote %s (%dx%d)\n", argv[2], width, height);
    }
  }
  std::printf("%s\n", failures ? "FAILED" : "ok");
  return failures ? 1 : 0;
}
