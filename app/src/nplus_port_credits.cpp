// nplus-nx (2026-12-11): the port's credit line (nplus_port_credits.h). Top right, in N+'s own font (white with a dark
// shadow), from the game's first frame after any "Preparing shaders" screen for kShownSeconds (the title screen and the
// first menus), fading out over the last second and a half. Hidden while a full-screen menu (the game menu, the
// updater) has the controllers. Then no ImGui frame is asked for again.
#include "nplus_port_credits.h"

#include <algorithm>
#include <chrono>

#include <imgui.h>

#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>

#include "updater/nplus_ui_font.h"
#if defined(__SWITCH__)
#include "renut_engine/gpu/banjo_renut_deko3d.h"
#endif

namespace nplus {

namespace {

constexpr float kShownSeconds = 60.0f;
constexpr float kFadeSeconds = 1.5f;
constexpr const char* kText = "Port Credits: JediSolar1 (Github)";

class PortCreditsDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit PortCreditsDialog(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}

  bool WantsFrame() const override { return !done_; }

 protected:
  void OnDraw(ImGuiIO& io) override {
    if (done_) return;
#if defined(__SWITCH__)
    if (banjo::renut_gpu::deko3d::ShaderPrep().active.load(std::memory_order_relaxed)) return;
#endif
    const auto now = std::chrono::steady_clock::now();
    if (!started_) {
      started_ = true;
      start_ = now;
    }
    const float t = std::chrono::duration<float>(now - start_).count();
    if (t >= kShownSeconds) {
      done_ = true;
      return;
    }
    if (rex::ui::GameInputBlocked()) return;
    const float alpha = std::clamp((kShownSeconds - t) / kFadeSeconds, 0.0f, 1.0f);
    const float scale = std::max(1.0f, io.DisplaySize.y / 720.0f);
    ImFont* font = nplus::ui::UiFont();
    const float size = 24.0f * scale;
    const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, 0.0f, kText);
    const float margin = 14.0f * scale;
    const ImVec2 pos(io.DisplaySize.x - ts.x - margin, margin);
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const float sh = 2.0f * scale;
    dl->AddText(font, size, ImVec2(pos.x + sh, pos.y + sh), IM_COL32(0, 0, 0, int(200 * alpha)), kText);
    dl->AddText(font, size, pos, IM_COL32(255, 255, 255, int(235 * alpha)), kText);
  }

 private:
  bool started_ = false, done_ = false;
  std::chrono::steady_clock::time_point start_;
};

}  // namespace

void RegisterPortCredits(rex::ui::ImGuiDrawer* drawer) { drawer->AddDialog(new PortCreditsDialog(drawer)); }

}  // namespace nplus
