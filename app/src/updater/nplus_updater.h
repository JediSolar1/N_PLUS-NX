// nplus-nx (2026-12-07, the owner: "an automatic updater built into the game's NRO that checks GitHub for the latest
// NRO and prompts the user to download it"): the in-game updater.
//
// At start, on a thread of its own (the boot does not wait for it), the NRO asks GitHub's releases API for the
// repository's latest release (tag release-<version>, asset nplus-nx.nro). When that version is newer than the one
// compiled in (NPLUS_VERSION, app/CMakeLists.txt) a window over the game asks the player:
//   A: install (the old NRO deleted)   Y: install and keep the old NRO as nplus-nx.nro.bak   B: not now
//   X: skip this version (update_skip.txt next to the NRO; asked again for a later one)
// Nothing is downloaded without the A. The download is checked against the release's SHA-256 (the asset's digest from
// GitHub, else installer/release/manifest.json at the release's tag) and its size; a mismatch deletes it. Then the new
// NRO takes the old one's place (the old one kept as nplus-nx.nro.bak with Y), and the player chooses A: restart now
// (the homebrew loader loads the new NRO) or B: later (the next start uses it).
//
// Offline, rate-limited or any other failure before the prompt: a log line and nothing on screen. update_check = false
// in renut.toml turns the check off. Switch builds with devkitPro's switch-curl only (NPLUS_UPDATER); elsewhere
// RegisterUpdater does nothing.
#pragma once

namespace rex::ui {
class ImGuiDrawer;
}

namespace nplus::update {

// From the app's OnCreateDialogs: the updater's window, and the check started when update_check is on.
void RegisterUpdater(rex::ui::ImGuiDrawer* drawer);

}  // namespace nplus::update
