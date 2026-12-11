// nplus-nx (2026-12-07): the in-game updater (nplus_updater.h): the check's thread and the window over the game.
#include "nplus_updater.h"

#include <rex/cvar.h>

REXCVAR_DEFINE_BOOL(update_check, true, "Update",
                    "nplus-nx: at start, ask GitHub whether a newer NRO has been released and, if so, offer it (nothing "
                    "is downloaded unless the player says yes). false: no check, no network use");
REXCVAR_DEFINE_BOOL(update_ui_preview, false, "Update",
                    "nplus-nx (tests): show the update popup at start with a made-up newer release, with no network "
                    "use; its buttons only close it (A and Y show the download and installed screens first)");

#if defined(__SWITCH__) && defined(NPLUS_UPDATER)

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <imgui.h>

#include <rex/kernel/xam/module.h>  // rex::kernel::xam::SwitchLoadNroAndExit
#include <rex/logging.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>

#include "renut_engine/gpu/banjo_renut_deko3d.h"  // the "Preparing shaders" screen goes first
#include "nplus_update_logic.h"
#include "nplus_update_net.h"
#include "nplus_ui_font.h"

#ifndef NPLUS_VERSION
#error "NPLUS_VERSION (the NRO's version, app/CMakeLists.txt) is not defined"
#endif
#ifndef NPLUS_UPDATE_REPO
#define NPLUS_UPDATE_REPO "JediSolar1/N_PLUS-NX"
#endif
#ifndef NPLUS_UPDATE_ASSET
#define NPLUS_UPDATE_ASSET "nplus-nx.nro"
#endif

namespace nplus::update {

namespace {

enum class Stage {
  kIdle,         // checking, or nothing to show
  kPrompt,       // a newer release: download it?
  kDownloading,  // with its progress
  kInstalled,    // restart now or later?
  kFailed,       // the download or the install failed: a message, dismissed
};

enum class Choice { kNone, kDownload, kDownloadKeepBackup, kNotNow, kSkip, kCancel, kDismiss };

class Updater {
 public:
  std::atomic<Stage> stage{Stage::kIdle};
  std::atomic<uint64_t> done{0}, total{0};
  std::atomic<bool> cancel{false};

  // The thread is kept, never detached: on the Switch a detach of a thread that has already ended (an offline or
  // skipped check ends at once) did not return, and the boot stopped there (Ryujinx, 2026-12-07). The Updater is never
  // freed, so neither is the std::thread.
  void Start() {
    thread_ = std::thread([this] { Run(); });
  }

  void Reply(Choice a) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      answer_ = a;
    }
    if (a == Choice::kCancel) cancel.store(true);
    cv_.notify_all();
  }

  // Read by the window (the UI thread).
  std::string current_version() const { return NPLUS_VERSION; }
  ReleaseInfo release() {
    std::lock_guard<std::mutex> lock(mutex_);
    return release_;
  }
  std::string message() {
    std::lock_guard<std::mutex> lock(mutex_);
    return message_;
  }
  std::string backup_name() {
    std::lock_guard<std::mutex> lock(mutex_);
    return backup_name_;
  }
  bool kept_backup() {
    std::lock_guard<std::mutex> lock(mutex_);
    return kept_backup_;
  }
  std::string nro_path() {
    std::lock_guard<std::mutex> lock(mutex_);
    return nro_path_;
  }

 private:
  Choice WaitAnswer() {
    std::unique_lock<std::mutex> lock(mutex_);
    cv_.wait(lock, [this] { return answer_ != Choice::kNone; });
    const Choice a = answer_;
    answer_ = Choice::kNone;
    return a;
  }

  void Fail(const std::string& why) {
    REXLOG_WARN("[update] {}", why);
    {
      std::lock_guard<std::mutex> lock(mutex_);
      message_ = why;
    }
    stage.store(Stage::kFailed);
    WaitAnswer();
    stage.store(Stage::kIdle);
  }

  static std::string ReadSkipped(const std::string& file) {
    std::ifstream in(file);
    std::string tag;
    std::getline(in, tag);
    while (!tag.empty() && (tag.back() == '\r' || tag.back() == ' ')) tag.pop_back();
    return tag;
  }

  // update_ui_preview: the screens with a made-up release one patch newer, nothing downloaded or installed.
  void RunPreview() {
    ReleaseInfo rel;
    std::vector<uint32_t> parts;
    if (!ParseVersion(NPLUS_VERSION, parts)) parts = {0, 0, 0};
    while (parts.size() < 3) parts.push_back(0);
    parts.back() += 1;
    for (size_t i = 0; i < parts.size(); ++i) rel.version += (i ? "." : "") + std::to_string(parts[i]);
    rel.tag = "release-" + rel.version;
    rel.size = 52874143;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      release_ = rel;
    }
    REXLOG_INFO("[update] update_ui_preview: showing the popup for a made-up {}", rel.tag);
    stage.store(Stage::kPrompt);
    const Choice a = WaitAnswer();
    if (a == Choice::kDownload || a == Choice::kDownloadKeepBackup) {
      {
        std::lock_guard<std::mutex> lock(mutex_);
        kept_backup_ = a == Choice::kDownloadKeepBackup;
      }
      total.store(rel.size);
      cancel.store(false);
      stage.store(Stage::kDownloading);
      for (int i = 0; i <= 60 && !cancel.load(); ++i) {
        done.store(rel.size * uint64_t(i) / 60);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
      }
      if (!cancel.load()) {
        stage.store(Stage::kInstalled);
        std::this_thread::sleep_for(std::chrono::milliseconds(1800));
      }
    }
    stage.store(Stage::kIdle);
  }

  void Run() {
    if (REXCVAR_GET(update_ui_preview)) {
      RunPreview();
      return;
    }
    const std::string self = net::SelfNroPath();
    if (self.empty()) {
      REXLOG_INFO("[update] not started from an NRO on the SD card (argv[0]): no update check");
      return;
    }
    const std::string folder = FolderOf(self);
    const std::string skip_file = folder + "update_skip.txt";
    if (!net::Begin()) {
      REXLOG_INFO("[update] offline (or the network services would not open): no update check");
      return;
    }
    const auto started = std::chrono::steady_clock::now();
    std::string body, why;
    ReleaseInfo rel;
    const std::string api = "https://api.github.com/repos/" NPLUS_UPDATE_REPO "/releases/latest";
    if (!net::HttpGetText(api, "application/vnd.github+json", body, why)) {
      REXLOG_INFO("[update] the release check failed: {}", why);
      net::End();
      return;
    }
    if (!ParseLatestRelease(body, NPLUS_UPDATE_ASSET, rel, why)) {
      REXLOG_INFO("[update] no update offered: {}", why);
      net::End();
      return;
    }
    const int cmp = CompareVersions(rel.version, NPLUS_VERSION);
    std::vector<uint32_t> parts;
    if (!ParseVersion(rel.version, parts) || cmp <= 0) {
      REXLOG_INFO("[update] up to date: this NRO is {}, the latest release is {} ({} ms)", NPLUS_VERSION, rel.tag,
                  std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started)
                      .count());
      net::End();
      return;
    }
    if (ReadSkipped(skip_file) == rel.tag) {
      REXLOG_INFO("[update] {} is available, skipped by the player (update_skip.txt)", rel.tag);
      net::End();
      return;
    }
    if (rel.sha256.empty()) {
      // No digest from GitHub: the installer's manifest committed at the release's tag.
      const std::string manifest = "https://raw.githubusercontent.com/" NPLUS_UPDATE_REPO "/" + rel.tag +
                                   "/installer/release/manifest.json";
      if (!net::HttpGetText(manifest, "", body, why) || !ParseManifestSha256(body, NPLUS_UPDATE_ASSET, rel.sha256)) {
        REXLOG_WARN("[update] {} has no SHA-256 to check a download against: not offered", rel.tag);
        net::End();
        return;
      }
    }
    REXLOG_INFO("[update] {} is available (this NRO is {}); asking the player", rel.tag, NPLUS_VERSION);
    {
      std::lock_guard<std::mutex> lock(mutex_);
      release_ = rel;
      nro_path_ = self;
      backup_name_ = self.substr(folder.size()) + ".bak";
    }
    stage.store(Stage::kPrompt);
    const Choice a = WaitAnswer();
    if (a == Choice::kSkip) {
      std::ofstream(skip_file, std::ios::trunc) << rel.tag << "\n";
      REXLOG_INFO("[update] the player skipped {}", rel.tag);
    }
    // The owner's choice (2026-12-07): A installs and deletes the old NRO; Y installs and keeps it as nplus-nx.nro.bak.
    const bool keep_backup = a == Choice::kDownloadKeepBackup;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      kept_backup_ = keep_backup;
    }
    if (a != Choice::kDownload && !keep_backup) {
      if (a == Choice::kNotNow) REXLOG_INFO("[update] the player said not now");
      stage.store(Stage::kIdle);
      net::End();
      return;
    }

    total.store(rel.size);
    done.store(0);
    cancel.store(false);
    stage.store(Stage::kDownloading);
    const std::string temp = self + ".download";
    std::string sha;
    uint64_t bytes = 0;
    const bool ok = net::HttpDownload(
        rel.nro_url, temp, cancel,
        [this](uint64_t d, uint64_t t) {
          done.store(d);
          if (t) total.store(t);
        },
        sha, bytes, why);
    net::End();
    if (!ok) {
      if (why == "cancelled") {
        REXLOG_INFO("[update] the player cancelled the download");
        stage.store(Stage::kIdle);
        return;
      }
      Fail("The download failed: " + why);
      return;
    }
    if (rel.size && bytes != rel.size) {
      std::remove(temp.c_str());
      Fail("The download is " + std::to_string(bytes) + " bytes, the release's NRO is " + std::to_string(rel.size) +
           ": not installed.");
      return;
    }
    if (sha != rel.sha256) {
      std::remove(temp.c_str());
      Fail("The download's SHA-256 does not match the release's: not installed.");
      REXLOG_WARN("[update] expected {}, got {}", rel.sha256, sha);
      return;
    }
    if (!net::InstallFile(temp, self, self + ".bak", why)) {
      std::remove(temp.c_str());
      Fail("The new NRO could not be installed: " + why);
      return;
    }
    std::remove(skip_file.c_str());
    // The swap always goes through the backup (a failed rename puts the old NRO back); with A it is deleted after.
    if (!keep_backup) std::remove((self + ".bak").c_str());
    REXLOG_INFO("[update] {} installed at {} (SHA-256 {}); the old NRO {}", rel.tag, self, sha,
                keep_backup ? "is " + self + ".bak" : std::string("was deleted"));
    // 0.1.2 (the owner's popup: "INSTALL & RESTART"): the installed screen shows for a moment, then the new NRO loads.
    stage.store(Stage::kInstalled);
    std::this_thread::sleep_for(std::chrono::milliseconds(1800));
    REXLOG_INFO("[update] restarting into {}", rel.tag);
    restart_requested_.store(true);
  }

 public:
  std::atomic<bool> restart_requested_{false};

 private:
  std::thread thread_;

 private:
  std::mutex mutex_;
  std::condition_variable cv_;
  Choice answer_ = Choice::kNone;
  ReleaseInfo release_;
  std::string message_, backup_name_, nro_path_;
  bool kept_backup_ = false;
};

Updater* g_updater = nullptr;  // made once, never freed (its thread is never joined)

const ImGuiKey kButtons[] = {ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceUp,
                             ImGuiKey_GamepadFaceLeft, ImGuiKey_GamepadStart,     ImGuiKey_GamepadBack,
                             ImGuiKey_GamepadL1,       ImGuiKey_GamepadR1,        ImGuiKey_Enter,
                             ImGuiKey_Escape};

// The Switch's buttons as the SDK's ImGui input has them (switch_imgui_input.h): A is the right face button, B the
// bottom one, X the top one, whatever the game's own layout.
constexpr ImGuiKey kA = ImGuiKey_GamepadFaceRight;
constexpr ImGuiKey kB = ImGuiKey_GamepadFaceDown;
constexpr ImGuiKey kX = ImGuiKey_GamepadFaceUp;
// Y is not one of the SDK's ImGui keys on the Switch (switch_imgui_input.h leaves it to the game), so it is read from
// the controllers directly (net::PadYDown) and taken when it goes down.

class UpdaterDialog final : public rex::ui::ImGuiDialog {
 public:
  explicit UpdaterDialog(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}

  bool WantsFrame() const override {
    const Stage s = g_updater->stage.load(std::memory_order_relaxed);
    return s != Stage::kIdle || blocking_ || g_updater->restart_requested_.load(std::memory_order_relaxed);
  }

 protected:
  void OnDraw(ImGuiIO& io) override {
    if (g_updater->restart_requested_.load()) {
      // On the UI thread: the homebrew loader loads the new NRO.
      const std::string path = g_updater->nro_path();
      rex::kernel::xam::SwitchLoadNroAndExit(path.c_str());
    }
    const Stage s = g_updater->stage.load();
    if (s == Stage::kIdle) {
      // The game gets the controllers back once the button that closed the window is up.
      if (blocking_ && !AnyButtonDown()) {
        rex::ui::SetGameInputBlocked(false);
        blocking_ = false;
      }
      return;
    }
    if (!blocking_) {
      // Not over the "Preparing shaders" screen, and not while the game menu has the controllers.
      if (banjo::renut_gpu::deko3d::ShaderPrep().active.load(std::memory_order_relaxed)) return;
      if (rex::ui::GameInputBlocked()) return;
      rex::ui::SetGameInputBlocked(true);
      blocking_ = true;
      armed_ = false;
    }
    // A button held when the window came up (the player was playing) is not an answer: all up first.
    if (!armed_ && !AnyButtonDown()) armed_ = true;

    // 0.1.2 (the owner's mock-up, in N+'s own look): a dark panel with a light frame, a yellow title bar with a running
    // figure, the release in large type, four bevelled buttons with the Switch's coloured button letters, and a footer
    // strip. Drawn on the foreground draw list in the mock-up's units (788 x 452), scaled to the screen.
    const float w = std::min(io.DisplaySize.x * 0.66f, io.DisplaySize.y * 1.16f);
    const float u = w / 788.0f;
    Panel p{ImGui::GetForegroundDrawList(), ImVec2((io.DisplaySize.x - w) * 0.5f, (io.DisplaySize.y - 452.0f * u) * 0.5f),
            u, nplus::ui::UiFont()};
    // The game shows through, darkened.
    p.dl->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 140));
    p.Frame();
    switch (s) {
      case Stage::kPrompt: DrawPrompt(p); break;
      case Stage::kDownloading: DrawDownloading(p); break;
      case Stage::kInstalled: DrawInstalled(p); break;
      case Stage::kFailed: DrawFailed(p); break;
      default: break;
    }
  }

 private:
  // ---- The look ----------------------------------------------------------------------------------------------------
  static constexpr ImU32 kYellow = IM_COL32(245, 208, 0, 255);
  static constexpr ImU32 kInk = IM_COL32(20, 20, 20, 255);
  static constexpr ImU32 kPanel = IM_COL32(40, 40, 40, 250);
  static constexpr ImU32 kFrame = IM_COL32(196, 196, 196, 255);
  static constexpr ImU32 kText = IM_COL32(226, 226, 226, 255);
  static constexpr ImU32 kDim = IM_COL32(168, 168, 168, 255);
  static constexpr ImU32 kStrip = IM_COL32(62, 62, 62, 255);
  static constexpr ImU32 kStripText = IM_COL32(150, 150, 150, 255);

  struct Badge {
    const char* letter;
    ImU32 fill, letter_col;
  };
  static constexpr Badge kBadgeA{"A", IM_COL32(30, 110, 40, 255), kYellow};
  static constexpr Badge kBadgeB{"B", IM_COL32(222, 64, 64, 255), kInk};
  static constexpr Badge kBadgeX{"X", IM_COL32(58, 118, 222, 255), kInk};
  static constexpr Badge kBadgeY{"Y", kYellow, kInk};

  // Where the middle of a capital letter sits, as a share of the font size below the text's top (N+'s font).
  static constexpr float kCapMid = 0.77f;

  struct Panel {
    ImDrawList* dl;
    ImVec2 o;  // the panel's top left
    float u;   // pixels per mock-up unit
    ImFont* font;

    ImVec2 P(float x, float y) const { return ImVec2(o.x + x * u, o.y + y * u); }
    ImVec2 Size(const char* t, float size) const {
      return font->CalcTextSizeA(size * u, FLT_MAX, 0.0f, t);
    }
    void Text(float x, float y, float size, ImU32 col, const char* t) const {
      dl->AddText(font, size * u, P(x, y), col, t);
    }
    // Centred between x0 and x1. A "\xE2\x80\xA2" (bullet) is drawn as a square dot: N+'s font has no bullet.
    void Centred(float y, float size, ImU32 col, const char* t, float x0 = 0, float x1 = 788) const {
      static const std::string kBullet = "\xE2\x80\xA2";
      std::vector<std::string> parts;
      std::string text = t;
      for (size_t at; (at = text.find(kBullet)) != std::string::npos;) {
        parts.push_back(text.substr(0, at));
        text.erase(0, at + kBullet.size());
      }
      parts.push_back(text);
      const float gap = size * 0.7f;
      float tw = gap * float(parts.size() - 1);
      for (const auto& part : parts) tw += Size(part.c_str(), size).x / u;
      float x = x0 + (x1 - x0 - tw) * 0.5f;
      for (size_t i = 0; i < parts.size(); ++i) {
        if (i) {
          const float d = size * 0.22f, cy = y + size * kCapMid;
          dl->AddRectFilled(P(x + (gap - d) * 0.5f, cy - d * 0.5f), P(x + (gap + d) * 0.5f, cy + d * 0.5f), col);
          x += gap;
        }
        Text(x, y, size, col, parts[i].c_str());
        x += Size(parts[i].c_str(), size).x / u;
      }
    }
    // A box with its top-right and bottom-left corners cut, N+'s bevel.
    void Bevel(float x0, float y0, float x1, float y1, float cut, ImU32 fill, ImU32 line, float thick) const {
      const ImVec2 pts[6] = {P(x0, y0), P(x1 - cut, y0), P(x1, y0 + cut), P(x1, y1), P(x0 + cut, y1), P(x0, y1 - cut)};
      if (fill) dl->AddConvexPolyFilled(pts, 6, fill);
      if (line) dl->AddPolyline(pts, 6, line, ImDrawFlags_Closed, thick * u);
    }
    void Frame() const {
      Bevel(0, 0, 788, 452, 22, kPanel, 0, 0);
      Bevel(8, 8, 780, 444, 18, 0, kFrame, 3);
    }
    void Header(const char* title) const {
      Bevel(26, 20, 764, 80, 16, kYellow, 0, 0);
      Text(44, 26, 44, kInk, title);
      Runner(690, 30, 5.0f);
    }
    // A small running figure with speed lines (pixel art, drawn as rectangles).
    void Runner(float x, float y, float px) const {
      static const char* kSprite[] = {
          "......##..", "......##..", "....#####.", "...#.##..#", ".....##...", "....#..#..", "...#....#.", "..#......#",
      };
      for (int r = 0; r < 8; ++r)
        for (int c = 0; c < 10; ++c)
          if (kSprite[r][c] == '#')
            dl->AddRectFilled(P(x + c * px, y + r * px), P(x + (c + 1) * px, y + (r + 1) * px), kInk);
      dl->AddRectFilled(P(x - 44, y + 3 * px), P(x - 12, y + 4 * px), kInk);
      dl->AddRectFilled(P(x - 58, y + 6 * px), P(x - 20, y + 7 * px), kInk);
    }
    void Button(float x0, float y0, float x1, float y1, const Badge& b, const char* label, bool primary) const {
      Bevel(x0, y0, x1, y1, 14, primary ? kYellow : 0, primary ? 0 : kFrame, 2.5f);
      const float mid = (y0 + y1) * 0.5f;
      const ImVec2 c = P(x0 + 34, mid);
      dl->AddCircleFilled(c, 15 * u, b.fill, 24);
      dl->AddCircle(c, 15 * u, kInk, 24, 2.0f * u);
      const ImVec2 ls = Size(b.letter, 22);
      dl->AddText(font, 22 * u, P(x0 + 34 - ls.x / u * 0.5f, mid - 22 * kCapMid), b.letter_col, b.letter);
      // Shrink a label that is wider than the room right of the badge.
      const float room = x1 - x0 - 62 - 18;
      float size = 24;
      const float width = Size(label, size).x / u;
      if (width > room) size = 24 * room / width;
      Text(x0 + 62, mid - size * kCapMid, size, primary ? kInk : kText, label);
    }
    void Footer(const char* t) const {
      dl->AddRectFilled(P(10, 404), P(778, 442), kStrip);
      for (int i = 0; i < 4; ++i) {
        Text(44 + i * 34, 410, 24, kStripText, "+");
        Text(616 + i * 34, 410, 24, kStripText, "+");
      }
      Centred(412, 20, kStripText, t);
    }
  };

  // ---- The screens -------------------------------------------------------------------------------------------------
  void DrawPrompt(const Panel& p) {
    const ReleaseInfo rel = g_updater->release();
    p.Header("UPDATE AVAILABLE");
    const std::string title = "N+ v" + rel.version + " is ready";
    p.Centred(98, 52, kText, title.c_str());
    const std::string sub = "Verified download \xE2\x80\xA2 " + Megabytes(rel.size) + "   (you have v" +
                            g_updater->current_version() + ")";
    p.Centred(166, 26, kDim, sub.c_str());
    p.Centred(204, 32, kText, "Install now?");
    p.Button(26, 262, 388, 320, kBadgeA, "INSTALL & RESTART", true);
    p.Button(400, 262, 764, 320, kBadgeY, "INSTALL + KEEP BACKUP", false);
    p.Button(26, 332, 388, 390, kBadgeB, "NOT NOW", false);
    p.Button(400, 332, 764, 390, kBadgeX, "SKIP VERSION", false);
    p.Footer("SHA-256 VERIFIED \xE2\x80\xA2 HTTPS");
    if (Pressed(kA, ImGuiKey_Enter)) g_updater->Reply(Choice::kDownload);
    else if (YPressed()) g_updater->Reply(Choice::kDownloadKeepBackup);
    else if (Pressed(kB, ImGuiKey_Escape)) g_updater->Reply(Choice::kNotNow);
    else if (Pressed(kX)) g_updater->Reply(Choice::kSkip);
  }

  void DrawDownloading(const Panel& p) {
    const uint64_t d = g_updater->done.load(), t = g_updater->total.load();
    p.Header("DOWNLOADING");
    const std::string title = "N+ v" + g_updater->release().version;
    p.Centred(98, 52, kText, title.c_str());
    const std::string sub = t ? Megabytes(d) + " of " + Megabytes(t) : Megabytes(d);
    p.Centred(166, 26, kDim, sub.c_str());
    p.Centred(204, 32, kText, "Please wait...");
    // The bar: N+'s yellow in a bevelled frame.
    const float frac = t ? std::min(1.0f, float(double(d) / double(t))) : 0.0f;
    p.Bevel(26, 262, 764, 320, 14, 0, kFrame, 2.5f);
    if (frac > 0) p.dl->AddRectFilled(p.P(34, 270), p.P(34 + (756 - 34) * frac, 312), kYellow);
    p.Button(26, 332, 388, 390, kBadgeB, "CANCEL", false);
    p.Footer("SHA-256 VERIFIED \xE2\x80\xA2 HTTPS");
    if (Pressed(kB, ImGuiKey_Escape)) g_updater->Reply(Choice::kCancel);
  }

  void DrawInstalled(const Panel& p) {
    p.Header("UPDATE INSTALLED");
    const std::string title = "N+ v" + g_updater->release().version + " installed";
    p.Centred(98, 52, kText, title.c_str());
    p.Centred(166, 26, kDim,
              g_updater->kept_backup() ? "Old version kept as nplus-nx.nro.bak" : "Old version removed");
    p.Centred(220, 32, kText, "Restarting...");
    p.Footer("SHA-256 VERIFIED \xE2\x80\xA2 HTTPS");
  }

  void DrawFailed(const Panel& p) {
    p.Header("UPDATE FAILED");
    p.Centred(98, 52, kText, "Not installed");
    // The reason, wrapped to the panel.
    const std::string why = g_updater->message();
    p.dl->AddText(p.font, 24 * p.u, p.P(60, 168), kDim, why.c_str(), nullptr, 668 * p.u);
    p.Button(26, 332, 388, 390, kBadgeA, "OK", true);
    p.Footer("YOUR CURRENT VERSION IS UNCHANGED");
    if (Pressed(kA, ImGuiKey_Enter) || Pressed(kB, ImGuiKey_Escape)) g_updater->Reply(Choice::kDismiss);
  }

  // ---- Input -------------------------------------------------------------------------------------------------------
  bool AnyButtonDown() const {
    for (ImGuiKey k : kButtons)
      if (ImGui::IsKeyDown(k)) return true;
    return false;
  }
  bool YPressed() {
    const bool down = net::PadYDown();
    const bool pressed = armed_ && down && !y_was_down_;
    y_was_down_ = down;
    return pressed;
  }
  bool Pressed(ImGuiKey pad, ImGuiKey key = ImGuiKey_None) const {
    return armed_ && (ImGui::IsKeyPressed(pad, false) || (key != ImGuiKey_None && ImGui::IsKeyPressed(key, false)));
  }
  static std::string Megabytes(uint64_t bytes) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.1f MB", double(bytes) / (1024.0 * 1024.0));
    return text;
  }

  bool blocking_ = false;  // this window has the controllers (rex::ui::SetGameInputBlocked)
  bool armed_ = false;     // every button was up since it opened
  bool y_was_down_ = true; // Y held when the window came up is not a press
};

}  // namespace

void RegisterUpdater(rex::ui::ImGuiDrawer* drawer) {
  if (g_updater) return;
  if (!REXCVAR_GET(update_check) && !REXCVAR_GET(update_ui_preview)) {
    REXLOG_INFO("[update] update_check = false: no update check");
    return;
  }
  g_updater = new Updater();
  drawer->AddDialog(new UpdaterDialog(drawer));
  g_updater->Start();
}

}  // namespace nplus::update

#else

namespace rex::ui {
class ImGuiDrawer;
}
namespace nplus::update {
void RegisterUpdater(rex::ui::ImGuiDrawer*) {}
}  // namespace nplus::update

#endif
