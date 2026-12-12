// nplus-nx (2026-12-11): N+'s UI font ("uni 05_53", read from the player's Data0.zip: nplus_game_font.h) as an ImGui
// font, for the updater's popup and the port credits. Its glyphs are made on demand at any size by a font loader of its
// own (ImFontLoader), scaled from the game's 24-pixel bitmaps without smoothing.
#pragma once

struct ImFont;
struct ImFontAtlas;

namespace nplus::ui {

// From the app's OnConfigureFonts. Without the game's font (no Data0.zip next to the NRO in game_root/): nothing added.
void AddUiFont(ImFontAtlas* atlas);
// The font, or ImGui's current one when the game's could not be read.
ImFont* UiFont();

}  // namespace nplus::ui
