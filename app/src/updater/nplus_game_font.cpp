// nplus-nx (2026-12-11): N+'s UI font from the player's Data0.zip (nplus_game_font.h).
#include "nplus_game_font.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#include "../../../sdk/thirdparty/stb/stb_image.h"
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace nplus::ui {

namespace {

uint32_t Le16(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8; }
uint32_t Le32(const uint8_t* p) { return Le16(p) | Le16(p + 2) << 16; }
uint32_t Be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
float BeFloat(const uint8_t* p) {
  const uint32_t u = Be32(p);
  float f;
  std::memcpy(&f, &u, sizeof(f));
  return f;
}

}  // namespace

const BitmapGlyph* BitmapFont::Find(uint32_t code) const {
  for (const BitmapGlyph& g : glyphs)
    if (g.code == code) return &g;
  return nullptr;
}

bool ReadZipEntry(const std::vector<uint8_t>& zip, const std::string& name, std::vector<uint8_t>& out,
                  std::string& why) {
  out.clear();
  // The end of central directory record: the last "PK\5\6" (a comment may follow it).
  if (zip.size() < 22) {
    why = "not a zip";
    return false;
  }
  size_t eocd = std::string::npos;
  const size_t lowest = zip.size() > 22 + 65535 ? zip.size() - 22 - 65535 : 0;
  for (size_t i = zip.size() - 22 + 1; i-- > lowest;) {
    if (Le32(&zip[i]) == 0x06054b50) {
      eocd = i;
      break;
    }
  }
  if (eocd == std::string::npos) {
    why = "no end of central directory";
    return false;
  }
  const uint32_t entries = Le16(&zip[eocd + 10]);
  size_t pos = Le32(&zip[eocd + 16]);
  for (uint32_t e = 0; e < entries; ++e) {
    if (pos + 46 > zip.size() || Le32(&zip[pos]) != 0x02014b50) {
      why = "bad central directory";
      return false;
    }
    const uint32_t method = Le16(&zip[pos + 10]);
    const uint32_t csize = Le32(&zip[pos + 20]);
    const uint32_t usize = Le32(&zip[pos + 24]);
    const uint32_t nlen = Le16(&zip[pos + 28]), xlen = Le16(&zip[pos + 30]), clen = Le16(&zip[pos + 32]);
    const uint32_t local = Le32(&zip[pos + 42]);
    if (pos + 46 + nlen > zip.size()) {
      why = "bad central directory";
      return false;
    }
    std::string entry(reinterpret_cast<const char*>(&zip[pos + 46]), nlen);
    std::replace(entry.begin(), entry.end(), '\\', '/');
    pos += 46 + nlen + xlen + clen;
    if (entry != name) continue;
    if (size_t(local) + 30 > zip.size() || Le32(&zip[local]) != 0x04034b50) {
      why = "bad local header for " + name;
      return false;
    }
    const size_t data = size_t(local) + 30 + Le16(&zip[local + 26]) + Le16(&zip[local + 28]);
    if (data + csize > zip.size() || usize > (64u << 20)) {
      why = "bad sizes for " + name;
      return false;
    }
    if (method == 0) {
      out.assign(zip.begin() + data, zip.begin() + data + csize);
    } else if (method == 8) {
      out.resize(usize);
      const int got = stbi_zlib_decode_noheader_buffer(reinterpret_cast<char*>(out.data()), int(usize),
                                                       reinterpret_cast<const char*>(&zip[data]), int(csize));
      if (got != int(usize)) {
        out.clear();
        why = "cannot inflate " + name;
        return false;
      }
    } else {
      why = "unsupported compression for " + name;
      return false;
    }
    return true;
  }
  why = name + " is not in the zip";
  return false;
}

bool ParseGameFont(const std::vector<uint8_t>& font_file, const std::vector<uint8_t>& png_file, BitmapFont& out,
                   std::string& why) {
  out = BitmapFont{};
  // The glyph table, big-endian: version, pixel size, glyph count, then 60 bytes a glyph: +0 the character, +4 the
  // texture page (0), +8 the quad's corners' normalised u, v (top left, top right, bottom left, bottom right), +40 an x
  // offset (0), +44 the top's offset from the baseline (-24 at size 24), +48 width, +52 height, +56 advance. Checked on
  // every glyph of the English s24 and s12 fonts (2026-12-11).
  if (font_file.size() < 12 || Be32(&font_file[0]) != 1) {
    why = "not a version 1 .font";
    return false;
  }
  out.size = int(Be32(&font_file[4]));
  const uint32_t count = Be32(&font_file[8]);
  if (out.size <= 0 || out.size > 256 || count == 0 || count > 4096 || font_file.size() < 12 + size_t(count) * 60) {
    why = "bad .font header";
    return false;
  }
  int w = 0, h = 0, n = 0;
  stbi_uc* rgba = stbi_load_from_memory(png_file.data(), int(png_file.size()), &w, &h, &n, 4);
  if (!rgba) {
    why = "cannot decode the font's PNG";
    return false;
  }
  out.tex_w = w;
  out.tex_h = h;
  out.alpha.resize(size_t(w) * h);
  bool has_alpha = false;
  for (size_t i = 0; i < out.alpha.size(); ++i)
    if (rgba[i * 4 + 3] != 255) {
      has_alpha = true;
      break;
    }
  for (size_t i = 0; i < out.alpha.size(); ++i) {
    const stbi_uc* p = rgba + i * 4;
    // White glyphs on transparency: the alpha. A texture without alpha: its brightness.
    out.alpha[i] = has_alpha ? p[3] : uint8_t((p[0] * 77 + p[1] * 150 + p[2] * 29) >> 8);
  }
  stbi_image_free(rgba);

  for (uint32_t i = 0; i < count; ++i) {
    const uint8_t* r = &font_file[12 + size_t(i) * 60];
    BitmapGlyph g;
    g.code = Be32(r);
    float xs[4], ys[4];
    for (int c = 0; c < 4; ++c) {
      xs[c] = BeFloat(r + 8 + c * 8);
      ys[c] = BeFloat(r + 12 + c * 8);
    }
    float x0 = *std::min_element(xs, xs + 4), x1 = *std::max_element(xs, xs + 4);
    float y0 = *std::min_element(ys, ys + 4), y1 = *std::max_element(ys, ys + 4);
    if (x1 <= 1.0f && y1 <= 1.0f) {  // normalised coordinates
      x0 *= float(w), x1 *= float(w), y0 *= float(h), y1 *= float(h);
    }
    g.x = int(std::lround(x0));
    g.y = int(std::lround(y0));
    g.y_offset = BeFloat(r + 44);
    g.w = int(Be32(r + 48));
    g.h = int(Be32(r + 52));
    g.advance = BeFloat(r + 56);
    if (g.w < 0 || g.h < 0 || g.w > 512 || g.h > 512 || g.x < 0 || g.y < 0 || g.x + g.w > w || g.y + g.h > h ||
        !(g.advance >= 0 && g.advance < 512)) {
      why = "glyph " + std::to_string(g.code) + " is outside the texture";
      return false;
    }
    out.line_height = std::max(out.line_height, g.h);
    out.glyphs.push_back(g);
  }
  if (!out.Find('A') || !out.Find(' ')) {
    why = "the font has no 'A' or space";
    return false;
  }
  return true;
}

bool LoadGameFont(const std::string& zip_path, const std::string& entry_base, BitmapFont& out, std::string& why) {
  FILE* f = std::fopen(zip_path.c_str(), "rb");
  if (!f) {
    why = "cannot open " + zip_path;
    return false;
  }
  std::vector<uint8_t> zip;
  std::fseek(f, 0, SEEK_END);
  const long size = std::ftell(f);
  std::fseek(f, 0, SEEK_SET);
  if (size > 0 && size < (256L << 20)) {
    zip.resize(size_t(size));
    if (std::fread(zip.data(), 1, zip.size(), f) != zip.size()) zip.clear();
  }
  std::fclose(f);
  if (zip.empty()) {
    why = "cannot read " + zip_path;
    return false;
  }
  std::vector<uint8_t> font_file, png_file;
  if (!ReadZipEntry(zip, entry_base + ".font", font_file, why)) return false;
  if (!ReadZipEntry(zip, entry_base + "_0.png", png_file, why)) return false;
  return ParseGameFont(font_file, png_file, out, why);
}

}  // namespace nplus::ui
