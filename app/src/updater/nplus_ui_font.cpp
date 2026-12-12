// nplus-nx (2026-12-11): N+'s UI font as an ImGui font (nplus_ui_font.h).
#include "nplus_ui_font.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

#include <imgui.h>
#include <imgui_internal.h>

#include <rex/filesystem.h>
#include <rex/logging.h>

#include "nplus_game_font.h"

namespace nplus::ui {

namespace {

BitmapFont g_font;
ImFont* g_imfont = nullptr;

// Pixels of the game's font per pixel of the requested size.
float ScaleFor(const ImFontBaked* baked) { return baked->Size / float(g_font.size); }

bool SrcInit(ImFontAtlas*, ImFontConfig* src) {
  src->FontLoaderData = &g_font;
  return true;
}

bool ContainsGlyph(ImFontAtlas*, ImFontConfig*, ImWchar codepoint) { return g_font.Find(codepoint) != nullptr; }

bool BakedInit(ImFontAtlas*, ImFontConfig* src, ImFontBaked* baked, void*) {
  if (!src->MergeMode) {
    const float k = ScaleFor(baked);
    baked->Ascent = std::ceil(float(g_font.size) * k);
    baked->Descent = -std::ceil(float(std::max(0, g_font.line_height - g_font.size)) * k);
  }
  return true;
}

bool LoadGlyph(ImFontAtlas* atlas, ImFontConfig* src, ImFontBaked* baked, void*, ImWchar codepoint,
               ImFontGlyph* out_glyph, float* out_advance_x) {
  const BitmapGlyph* g = g_font.Find(codepoint);
  if (!g) return false;
  const float k = ScaleFor(baked);
  const float advance = std::round(g->advance * k);
  if (out_advance_x) {  // metrics only
    *out_advance_x = advance;
    return true;
  }
  out_glyph->Codepoint = codepoint;
  out_glyph->AdvanceX = advance;
  const int w = int(std::lround(g->w * k)), h = int(std::lround(g->h * k));
  if (w <= 0 || h <= 0) return true;  // the space
  const ImFontAtlasRectId pack_id = ImFontAtlasPackAddRect(atlas, w, h);
  if (pack_id == ImFontAtlasRectId_Invalid) return false;
  ImTextureRect* r = ImFontAtlasPackGetRect(atlas, pack_id);
  // Nearest neighbour: the game's pixels stay square-edged at every size.
  ImFontAtlasBuilder* builder = atlas->Builder;
  builder->TempBuffer.resize(w * h);
  unsigned char* pixels = builder->TempBuffer.Data;
  for (int y = 0; y < h; ++y) {
    const int sy = g->y + std::min(g->h - 1, int(float(y) / k));
    for (int x = 0; x < w; ++x) {
      const int sx = g->x + std::min(g->w - 1, int(float(x) / k));
      pixels[y * w + x] = g_font.alpha[size_t(sy) * g_font.tex_w + sx];
    }
  }
  const float top = std::round((float(g_font.size) + g->y_offset) * k);
  out_glyph->X0 = 0.0f;
  out_glyph->Y0 = top;
  out_glyph->X1 = float(r->w);
  out_glyph->Y1 = top + float(r->h);
  out_glyph->Visible = true;
  out_glyph->PackId = pack_id;
  ImFontAtlasBakedSetFontGlyphBitmap(atlas, baked, src, out_glyph, r, pixels, ImTextureFormat_Alpha8, w);
  return true;
}

const ImFontLoader* Loader() {
  static ImFontLoader loader;
  loader.Name = "nplus uni 05_53";
  loader.FontSrcInit = SrcInit;
  loader.FontSrcContainsGlyph = ContainsGlyph;
  loader.FontBakedInit = BakedInit;
  loader.FontBakedLoadGlyph = LoadGlyph;
  return &loader;
}

}  // namespace

void AddUiFont(ImFontAtlas* atlas) {
  if (!atlas) return;
  // Read once; added again whenever the atlas is made again (the game menu's font option rebuilds it).
  static bool tried = false, loaded = false;
  const auto zip = rex::filesystem::GetExecutableFolder() / "game_root" / "Data0.zip";
  if (!tried) {
    tried = true;
    std::string why;
    loaded = LoadGameFont(zip.string(), "Loc/English/uni 05_53_s24", g_font, why);
    if (!loaded) REXLOG_INFO("[ui] N+'s font not loaded ({}): the updater uses ImGui's", why);
  }
  g_imfont = nullptr;
  if (!loaded) return;
  ImFontConfig config;
  config.FontLoader = Loader();
  config.SizePixels = float(g_font.size);
  config.PixelSnapH = true;
  config.PixelSnapV = true;
  std::strncpy(config.Name, "uni 05_53 (N+)", sizeof(config.Name) - 1);
  g_imfont = atlas->AddFont(&config);
  REXLOG_INFO("[ui] N+'s font: {} glyphs at {} px from {}", g_font.glyphs.size(), g_font.size, zip.string());
}

ImFont* UiFont() { return g_imfont ? g_imfont : ImGui::GetFont(); }

}  // namespace nplus::ui
