// nplus-nx (2026-12-07): the updater's network and SD card side on the Switch (nplus_update_net.h). libnx's nifm says
// whether the console is online; devkitPro's switch-curl fetches over HTTPS through the console's ssl service, which
// checks GitHub's certificate against the console's own trusted roots (curl's defaults: peer and host verified).
// No SDK header here: switch.h clashes with them.
#include "nplus_update_net.h"

#include <switch.h>
#include <curl/curl.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

extern "C" char** __system_argv;  // libnx: the homebrew loader's arguments (filesystem_posix.cpp reads it too)

namespace nplus::update::net {

namespace {

bool g_nifm = false;
bool g_sockets = false;  // ours to close: false when the sockets were open already (the network log)
bool g_curl = false;

constexpr const char* kUserAgent = "nplus-nx-updater (Nintendo Switch homebrew)";

std::string HexOf(const uint8_t* bytes, size_t n) {
  static const char kHex[] = "0123456789abcdef";
  std::string s;
  s.reserve(n * 2);
  for (size_t i = 0; i < n; ++i) {
    s += kHex[bytes[i] >> 4];
    s += kHex[bytes[i] & 15];
  }
  return s;
}

void CommonOptions(CURL* c, const std::string& url) {
  curl_easy_setopt(c, CURLOPT_URL, url.c_str());
  curl_easy_setopt(c, CURLOPT_USERAGENT, kUserAgent);
  curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);  // release assets redirect to GitHub's download host
  curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
  curl_easy_setopt(c, CURLOPT_PROTOCOLS, long(CURLPROTO_HTTPS));  // never plain http, redirects included
  curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS, long(CURLPROTO_HTTPS));
  curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
  curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
  curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);  // 4xx / 5xx are failures (rate limit, missing asset)
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 8L);
}

std::string CurlWhy(CURLcode rc, const char* errbuf) {
  std::string why = curl_easy_strerror(rc);
  if (errbuf && errbuf[0]) why += std::string(" (") + errbuf + ")";
  return why;
}

struct TextSink {
  std::string* body;
  size_t max;
  bool too_big = false;
};

size_t WriteText(char* data, size_t size, size_t n, void* user) {
  auto* sink = static_cast<TextSink*>(user);
  const size_t bytes = size * n;
  if (sink->body->size() + bytes > sink->max) {
    sink->too_big = true;
    return 0;
  }
  sink->body->append(data, bytes);
  return bytes;
}

struct FileSink {
  FILE* f = nullptr;
  Sha256Context sha;
  uint64_t bytes = 0;
  std::atomic<bool>* cancel = nullptr;
  const std::function<void(uint64_t, uint64_t)>* progress = nullptr;
  uint64_t last_report = 0;
};

size_t WriteFile(char* data, size_t size, size_t n, void* user) {
  auto* sink = static_cast<FileSink*>(user);
  const size_t bytes = size * n;
  if (std::fwrite(data, 1, bytes, sink->f) != bytes) return 0;  // the SD card is full: curl stops (CURLE_WRITE_ERROR)
  sha256ContextUpdate(&sink->sha, data, bytes);
  sink->bytes += bytes;
  return bytes;
}

int Progress(void* user, curl_off_t total, curl_off_t done, curl_off_t, curl_off_t) {
  auto* sink = static_cast<FileSink*>(user);
  if (sink->cancel && sink->cancel->load(std::memory_order_relaxed)) return 1;  // CURLE_ABORTED_BY_CALLBACK
  if (sink->progress && *sink->progress && uint64_t(done) != sink->last_report) {
    sink->last_report = uint64_t(done);
    (*sink->progress)(uint64_t(done), total > 0 ? uint64_t(total) : 0);
  }
  return 0;
}

}  // namespace

bool Begin() {
  if (R_FAILED(nifmInitialize(NifmServiceType_User))) return false;
  g_nifm = true;
  NifmInternetConnectionType type;
  u32 strength = 0;
  NifmInternetConnectionStatus status;
  if (R_FAILED(nifmGetInternetConnectionStatus(&type, &strength, &status)) ||
      status != NifmInternetConnectionStatus_Connected) {
    End();
    return false;
  }
  const Result rc = socketInitializeDefault();
  if (R_SUCCEEDED(rc)) {
    g_sockets = true;
  } else if (rc != MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized)) {
    End();
    return false;
  }
  if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {  // switch-curl: sslInitialize and csrngInitialize
    End();
    return false;
  }
  g_curl = true;
  return true;
}

void End() {
  if (g_curl) curl_global_cleanup();
  if (g_sockets) socketExit();
  if (g_nifm) nifmExit();
  g_curl = g_sockets = g_nifm = false;
}

bool HttpGetText(const std::string& url, const std::string& accept, std::string& body, std::string& why,
                 size_t max_bytes) {
  body.clear();
  CURL* c = curl_easy_init();
  if (!c) {
    why = "curl_easy_init failed";
    return false;
  }
  char errbuf[CURL_ERROR_SIZE] = {};
  TextSink sink{&body, max_bytes};
  curl_slist* headers = nullptr;
  if (!accept.empty()) headers = curl_slist_append(headers, ("Accept: " + accept).c_str());
  headers = curl_slist_append(headers, "X-GitHub-Api-Version: 2022-11-28");
  CommonOptions(c, url);
  curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(c, CURLOPT_TIMEOUT, 15L);
  curl_easy_setopt(c, CURLOPT_ERRORBUFFER, errbuf);
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, WriteText);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &sink);
  const CURLcode rc = curl_easy_perform(c);
  curl_slist_free_all(headers);
  curl_easy_cleanup(c);
  if (rc != CURLE_OK) {
    why = sink.too_big ? "the answer is too large" : CurlWhy(rc, errbuf);
    return false;
  }
  return true;
}

bool HttpDownload(const std::string& url, const std::string& path, std::atomic<bool>& cancel,
                  const std::function<void(uint64_t, uint64_t)>& progress, std::string& sha256_hex, uint64_t& bytes,
                  std::string& why) {
  sha256_hex.clear();
  bytes = 0;
  std::remove(path.c_str());
  FileSink sink;
  sink.f = std::fopen(path.c_str(), "wb");
  if (!sink.f) {
    why = "cannot write " + path + ": " + std::strerror(errno);
    return false;
  }
  // The SD card writes much faster in large blocks.
  std::unique_ptr<char[]> buffer(new char[512 * 1024]);
  setvbuf(sink.f, buffer.get(), _IOFBF, 512 * 1024);
  sha256ContextCreate(&sink.sha);
  sink.cancel = &cancel;
  sink.progress = &progress;

  CURL* c = curl_easy_init();
  if (!c) {
    std::fclose(sink.f);
    std::remove(path.c_str());
    why = "curl_easy_init failed";
    return false;
  }
  char errbuf[CURL_ERROR_SIZE] = {};
  CommonOptions(c, url);
  curl_easy_setopt(c, CURLOPT_ERRORBUFFER, errbuf);
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, WriteFile);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &sink);
  curl_easy_setopt(c, CURLOPT_BUFFERSIZE, 256L * 1024L);
  curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, Progress);
  curl_easy_setopt(c, CURLOPT_XFERINFODATA, &sink);
  // No overall timeout (a slow connection may need minutes for the ~50 MB NRO), but a stalled one is given up.
  curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1024L);
  curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
  const CURLcode rc = curl_easy_perform(c);
  curl_easy_cleanup(c);
  const bool closed = std::fclose(sink.f) == 0;
  if (rc != CURLE_OK || !closed) {
    std::remove(path.c_str());
    if (rc == CURLE_ABORTED_BY_CALLBACK) why = "cancelled";
    else if (rc == CURLE_WRITE_ERROR || !closed) why = "the SD card could not take the file (is it full?)";
    else why = CurlWhy(rc, errbuf);
    return false;
  }
  uint8_t hash[SHA256_HASH_SIZE];
  sha256ContextGetHash(&sink.sha, hash);
  sha256_hex = HexOf(hash, sizeof(hash));
  bytes = sink.bytes;
  return true;
}

bool InstallFile(const std::string& downloaded, const std::string& target, const std::string& backup,
                 std::string& why) {
  // FAT renames do not replace an existing file: the old backup goes first, then the running NRO becomes the backup
  // (the homebrew loader read it into memory at start; nothing holds it open), then the download takes its name.
  std::remove(backup.c_str());
  if (std::rename(target.c_str(), backup.c_str()) != 0) {
    why = "cannot move " + target + " aside: " + std::strerror(errno);
    return false;
  }
  if (std::rename(downloaded.c_str(), target.c_str()) != 0) {
    why = "cannot put the new NRO in place: " + std::string(std::strerror(errno));
    if (std::rename(backup.c_str(), target.c_str()) != 0)
      why += "; the old NRO is " + backup + " (rename it back by hand)";
    return false;
  }
  return true;
}

bool PadYDown() {
  // padInitializeAny: handheld and players 1 to 8. Only reads the shared HID state the SDK's input driver set up.
  static PadState pad;
  static bool ready = false;
  if (!ready) {
    padInitializeAny(&pad);
    ready = true;
  }
  padUpdate(&pad);
  return (padGetButtons(&pad) & HidNpadButton_Y) != 0;
}

std::string SelfNroPath() {
  if (!__system_argv || !__system_argv[0]) return {};
  std::string path = __system_argv[0];
  // The homebrew menu gives "sdmc:/switch/.../x.nro". A forwarder or nxlink may give something else: no update then.
  if (path.rfind("sdmc:/", 0) != 0 || path.size() < 5 || path.compare(path.size() - 4, 4, ".nro") != 0) return {};
  FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) return {};
  std::fclose(f);
  return path;
}

}  // namespace nplus::update::net
