// nplus-nx (2026-12-07): the in-game updater's platform-free part (app/src/updater/nplus_update_logic.cpp) on the PC.
// Build: g++ -std=c++20 -O1 -I app/src/updater tools/tests/nplus_update_logic_test.cpp
//        app/src/updater/nplus_update_logic.cpp -o /tmp/nplus_update_logic_test
// Run: /tmp/nplus_update_logic_test [releases_latest.json [manifest.json]] (files: a real API answer and manifest,
// e.g. from `gh api repos/JediSolar1/N_PLUS-NX/releases/latest`; checked for an nplus-nx.nro with a SHA-256).
#include "nplus_update_logic.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

using namespace nplus::update;

static int g_failures = 0;
#define CHECK(cond)                                                    \
  do {                                                                 \
    if (!(cond)) {                                                     \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
      ++g_failures;                                                    \
    }                                                                  \
  } while (0)

static std::string ReadFile(const char* path) {
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
  // Versions.
  std::vector<uint32_t> p;
  CHECK(ParseVersion("0.1.0", p) && p.size() == 3 && p[1] == 1);
  CHECK(ParseVersion("v1.2", p) && p.size() == 2);
  CHECK(!ParseVersion("", p));
  CHECK(!ParseVersion("1..2", p));
  CHECK(!ParseVersion("1.2.", p));
  CHECK(!ParseVersion("1.2.3-beta", p));
  CHECK(!ParseVersion("1.2.3.4.5", p));
  CHECK(!ParseVersion("99999999999", p));
  CHECK(CompareVersions("0.1.0", "0.1.0") == 0);
  CHECK(CompareVersions("0.1.0", "0.1") == 0);
  CHECK(CompareVersions("0.2.0", "0.1.9") > 0);
  CHECK(CompareVersions("0.10.0", "0.9.0") > 0);
  CHECK(CompareVersions("1.0.0", "1.0.1") < 0);
  CHECK(CompareVersions("garbage", "0.1.0") == 0);
  CHECK(VersionFromTag("release-0.2.0") == "0.2.0");
  CHECK(VersionFromTag("v0.2.0") == "v0.2.0");

  // SHA-256 text.
  std::string sha;
  CHECK(NormalizeSha256("1DD4AF1429909AA6B1005615EEE6D42BD90AC29C547C04EFEFAA47A995EF09BE", sha) &&
        sha == "1dd4af1429909aa6b1005615eee6d42bd90ac29c547c04efefaa47a995ef09be");
  CHECK(!NormalizeSha256("1dd4", sha));
  CHECK(!NormalizeSha256(std::string(64, 'g'), sha));

  CHECK(FolderOf("sdmc:/switch/nplus-nx/nplus-nx.nro") == "sdmc:/switch/nplus-nx/");
  CHECK(FolderOf("nplus-nx.nro").empty());

  // The API's answer (shaped as GitHub's, trimmed).
  const std::string release = R"({
    "url": "https://api.github.com/repos/JediSolar1/N_PLUS-NX/releases/1",
    "tag_name": "release-0.2.0", "name": "N+ 0.2.0 — \"fixes\"", "draft": false, "prerelease": false,
    "author": {"login": "x", "id": 1, "site_admin": false},
    "assets": [
      {"name": "notes.txt", "size": 10, "digest": null, "browser_download_url": "https://example.invalid/notes.txt"},
      {"name": "nplus-nx.nro", "size": 52411295, "content_type": "application/octet-stream",
       "digest": "sha256:1dd4af1429909aa6b1005615eee6d42bd90ac29c547c04efefaa47a995ef09be",
       "browser_download_url": "https://github.com/JediSolar1/N_PLUS-NX/releases/download/release-0.2.0/nplus-nx.nro"}
    ],
    "body": "line\nline", "reactions": {"total_count": 0}, "score": -1.5e3
  })";
  ReleaseInfo rel;
  std::string why;
  CHECK(ParseLatestRelease(release, "nplus-nx.nro", rel, why));
  CHECK(rel.tag == "release-0.2.0" && rel.version == "0.2.0");
  CHECK(rel.name == "N+ 0.2.0 \xE2\x80\x94 \"fixes\"");
  CHECK(rel.size == 52411295);
  CHECK(rel.sha256 == "1dd4af1429909aa6b1005615eee6d42bd90ac29c547c04efefaa47a995ef09be");
  CHECK(rel.nro_url.rfind("https://github.com/", 0) == 0);
  CHECK(CompareVersions(rel.version, "0.1.0") > 0);

  CHECK(!ParseLatestRelease(release, "other.nro", rel, why));
  CHECK(!ParseLatestRelease("{\"tag_name\": \"x\"", "nplus-nx.nro", rel, why));          // cut short
  CHECK(!ParseLatestRelease("{\"message\": \"API rate limit exceeded\"}", "nplus-nx.nro", rel, why));
  CHECK(!ParseLatestRelease(R"({"tag_name":"release-9.0.0","prerelease":true,"assets":[]})", "nplus-nx.nro", rel,
                            why));
  CHECK(!ParseLatestRelease(R"({"tag_name":"release-9.0.0","assets":[{"name":"nplus-nx.nro",
        "browser_download_url":"http://github.com/a.nro"}]})", "nplus-nx.nro", rel, why));  // not https
  // No digest: parsed, sha256 empty (the manifest is asked).
  CHECK(ParseLatestRelease(R"({"tag_name":"release-0.3.0","assets":[{"name":"nplus-nx.nro","size":5,
        "browser_download_url":"https://github.com/a.nro"}]})", "nplus-nx.nro", rel, why) && rel.sha256.empty());

  // The installer's manifest.
  const std::string manifest = R"({"version": "0.1.0", "builds": [{"edition": "Xbox Live Arcade package",
      "nro": "nplus-nx.nro", "nro_sha256": "1dd4af1429909aa6b1005615eee6d42bd90ac29c547c04efefaa47a995ef09be",
      "game_files": {"Data0.zip": 2279864}, "files": []}]})";
  CHECK(ParseManifestSha256(manifest, "nplus-nx.nro", sha) &&
        sha == "1dd4af1429909aa6b1005615eee6d42bd90ac29c547c04efefaa47a995ef09be");
  CHECK(!ParseManifestSha256(manifest, "other.nro", sha));

  // Real files, when given.
  if (argc > 1) {
    const bool ok = ParseLatestRelease(ReadFile(argv[1]), "nplus-nx.nro", rel, why);
    std::printf("%s: %s tag %s version %s size %llu sha256 %s\n", argv[1], ok ? "ok" : why.c_str(), rel.tag.c_str(),
                rel.version.c_str(), (unsigned long long)rel.size, rel.sha256.c_str());
    CHECK(ok && rel.sha256.size() == 64);
  }
  if (argc > 2) {
    const bool ok = ParseManifestSha256(ReadFile(argv[2]), "nplus-nx.nro", sha);
    std::printf("%s: %s %s\n", argv[2], ok ? "ok" : "no nro_sha256", sha.c_str());
    CHECK(ok && (rel.sha256.empty() || sha == rel.sha256));
  }

  std::printf("%s (%d failures)\n", g_failures ? "FAILED" : "all passed", g_failures);
  return g_failures ? 1 : 0;
}
