// nplus-nx (2026-12-07): the updater's network and SD card side (nplus_update_net_switch.cpp: libnx, devkitPro's
// switch-curl, whose TLS is the console's own ssl service and its trusted certificates). Kept apart from the SDK's
// headers: libnx's switch.h clashes with them, so this header names no libnx type.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace nplus::update::net {

// The network side opened (sockets, curl) and closed again. Begin is false, quietly, when the console is offline
// (nifm: no internet connection) or the services would not open: the updater then does nothing.
bool Begin();
void End();

// GET of a small text answer (the releases API, the manifest), at most max_bytes. A User-Agent is always sent
// (GitHub's API refuses requests without one). Short timeouts: a slow network never holds anything up.
bool HttpGetText(const std::string& url, const std::string& accept, std::string& body, std::string& why,
                 size_t max_bytes = 1 << 20);

// Downloads url into path (written from scratch), hashing as it goes. progress(done, total) is called now and then
// (total 0 when unknown); cancel set stops it. On success sha256_hex is the file's SHA-256 in lower-case hex. On any
// failure the partial file is deleted.
bool HttpDownload(const std::string& url, const std::string& path, std::atomic<bool>& cancel,
                  const std::function<void(uint64_t done, uint64_t total)>& progress, std::string& sha256_hex,
                  uint64_t& bytes, std::string& why);

// Replaces target with downloaded: target -> backup (an older backup removed first), downloaded -> target. If the
// second step fails the backup is put back. False with why when the target is left as it was.
bool InstallFile(const std::string& downloaded, const std::string& target, const std::string& backup,
                 std::string& why);

// Whether Y is held on any controller (handheld or any player), read from HID: the SDK's ImGui input has no Y.
bool PadYDown();

// This NRO's path as the homebrew loader gave it (argv[0]), empty when it is not a file on the SD card.
std::string SelfNroPath();

}  // namespace nplus::update::net
