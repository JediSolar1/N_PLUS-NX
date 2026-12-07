// nplus-nx (2026-12-07): the in-game updater (nplus_updater.h): the check's thread and the window over the game.
#include "nplus_updater.h"

#include <rex/cvar.h>

REXCVAR_DEFINE_BOOL(update_check, true, "Update",
                    "nplus-nx: at start, ask GitHub whether a newer NRO has been released and, if so, offer it (nothing "
                    "is downloaded unless the player says yes). false: no check, no network use");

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

#include <imgui.h>

#include <rex/kernel/xam/module.h>  // rex::kernel::xam::SwitchLoadNroAndExit
#include <rex/logging.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>

#include "renut_engine/gpu/banjo_renut_deko3d.h"  // the "Preparing shaders" screen goes first
#include "nplus_update_logic.h"
#include "nplus_update_net.h"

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

enum class Choice { kNone, kDownload, kDownloadKeepBackup, kNotNow, kSkip, kCancel, kRestart, kLater, kDismiss };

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

  void Run() {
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
    stage.store(Stage::kInstalled);
    if (WaitAnswer() == Choice::kRestart) {
      stage.store(Stage::kIdle);
      REXLOG_INFO("[update] restarting into {}", rel.tag);
      restart_requested_.store(true);
      return;
    }
    stage.store(Stage::kIdle);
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
      // On the UI thread, after the window closed: the homebrew loader loads the new NRO.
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

    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.6f);
    const ImVec2 size(io.DisplaySize.x * 0.62f, 0.0f);  // height 0: fitted to the text at every frame
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.94f);
    if (ImGui::Begin("N+ update##nplus_update", nullptr,
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav)) {
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + size.x - ImGui::GetStyle().WindowPadding.x * 2);
      switch (s) {
        case Stage::kPrompt: DrawPrompt(); break;
        case Stage::kDownloading: DrawDownloading(); break;
        case Stage::kInstalled: DrawInstalled(); break;
        case Stage::kFailed: DrawFailed(); break;
        default: break;
      }
      ImGui::PopTextWrapPos();
    }
    ImGui::End();
    ImGui::PopFont();
  }

 private:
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

  void DrawPrompt() {
    const ReleaseInfo rel = g_updater->release();
    ImGui::Text("A new version of N+ is available.");
    ImGui::Spacing();
    ImGui::Text("Installed: %s", g_updater->current_version().c_str());
    ImGui::Text("Latest: %s%s%s", rel.version.c_str(), rel.name.empty() || rel.name == rel.tag ? "" : "  -  ",
                rel.name.empty() || rel.name == rel.tag ? "" : rel.name.c_str());
    if (rel.size) ImGui::TextDisabled("Download: %s from GitHub", Megabytes(rel.size).c_str());
    ImGui::Spacing();
    ImGui::TextWrapped("Download and install it?");
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Text("(A) Install (replaces this version)");
    ImGui::Text("(Y) Install and keep this version as a backup");
    ImGui::Text("(B) Not now    (X) Skip this version");
    if (Pressed(kA, ImGuiKey_Enter)) g_updater->Reply(Choice::kDownload);
    else if (YPressed()) g_updater->Reply(Choice::kDownloadKeepBackup);
    else if (Pressed(kB, ImGuiKey_Escape)) g_updater->Reply(Choice::kNotNow);
    else if (Pressed(kX)) g_updater->Reply(Choice::kSkip);
  }

  void DrawDownloading() {
    const uint64_t d = g_updater->done.load(), t = g_updater->total.load();
    ImGui::Text("Downloading N+ %s...", g_updater->release().version.c_str());
    ImGui::Spacing();
    const float frac = t ? std::min(1.0f, float(double(d) / double(t))) : 0.0f;
    const std::string label = t ? Megabytes(d) + " of " + Megabytes(t) : Megabytes(d);
    ImGui::ProgressBar(frac, ImVec2(-1.0f, 0.0f), label.c_str());
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Text("(B) Cancel");
    if (Pressed(kB, ImGuiKey_Escape)) g_updater->Reply(Choice::kCancel);
  }

  void DrawInstalled() {
    ImGui::Text("N+ %s is installed.", g_updater->release().version.c_str());
    ImGui::Spacing();
    if (g_updater->kept_backup())
      ImGui::TextWrapped("Restart now to play it? Progress not yet saved by the game is lost. The previous NRO is "
                         "kept next to it as %s.",
                         g_updater->backup_name().c_str());
    else
      ImGui::TextWrapped("Restart now to play it? Progress not yet saved by the game is lost.");
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Text("(A) Restart now    (B) Later (used at the next start)");
    if (Pressed(kA, ImGuiKey_Enter)) g_updater->Reply(Choice::kRestart);
    else if (Pressed(kB, ImGuiKey_Escape)) g_updater->Reply(Choice::kLater);
  }

  void DrawFailed() {
    ImGui::Text("The update was not installed.");
    ImGui::Spacing();
    ImGui::TextWrapped("%s", g_updater->message().c_str());
    ImGui::TextWrapped("The current version stays as it is.");
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Text("(A) OK");
    if (Pressed(kA, ImGuiKey_Enter) || Pressed(kB, ImGuiKey_Escape)) g_updater->Reply(Choice::kDismiss);
  }

  bool blocking_ = false;  // this window has the controllers (rex::ui::SetGameInputBlocked)
  bool armed_ = false;     // every button was up since it opened
  bool y_was_down_ = true; // Y held when the window came up is not a press
};

}  // namespace

void RegisterUpdater(rex::ui::ImGuiDrawer* drawer) {
  if (g_updater) return;
  if (!REXCVAR_GET(update_check)) {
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
