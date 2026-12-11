// nplus-nx (2026-12-07, the owner: "an automatic updater built into the game's NRO that checks GitHub for the latest
// NRO and prompts the user to download it"): the updater's platform-free part. Version numbers, the GitHub releases
// API's answer and the installer's manifest, read without libnx or the SDK, so tools/tests/nplus_update_logic_test.cpp
// checks them on the PC.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace nplus::update {

// A release's version: "0.1.0", "1.2", "release-0.1.0" (the tag), "v1.0.3". Numbers only, at most 4 parts; anything
// else (a "-beta" suffix, letters) is not a version and is never offered.
bool ParseVersion(std::string_view text, std::vector<uint32_t>& parts);
// < 0, 0, > 0 as a is older, the same or newer than b ("1.0" == "1.0.0"). Unparsable versions compare as equal.
int CompareVersions(std::string_view a, std::string_view b);
// "release-0.1.0" -> "0.1.0"; a tag without the prefix is returned as it is.
std::string VersionFromTag(std::string_view tag, std::string_view prefix = "release-");

// The NRO a release offers (GET /repos/{owner}/{repo}/releases/latest).
struct ReleaseInfo {
  std::string tag;        // "release-0.2.0"
  std::string version;    // "0.2.0"
  std::string name;       // the release's title, shown in the prompt
  std::string nro_url;    // the asset's browser_download_url
  std::string sha256;     // lower-case hex: the asset's digest ("sha256:..."), empty when GitHub gave none
  uint64_t size = 0;      // the asset's size in bytes
};

// Reads the API's answer. False (with why) when it is not JSON, is a draft or prerelease, or has no asset named
// asset_name. A missing digest is not an error: sha256 stays empty and the caller looks for it in the manifest.
bool ParseLatestRelease(const std::string& json, std::string_view asset_name, ReleaseInfo& out, std::string& why);

// installer/release/manifest.json at the release's tag: the nro_sha256 of the build whose "nro" is nro_name.
bool ParseManifestSha256(const std::string& json, std::string_view nro_name, std::string& sha256);

// 64 hex digits; returns it in lower case in out.
bool NormalizeSha256(std::string_view text, std::string& out);

// The folder of a path ("sdmc:/switch/nplus-nx/nplus-nx.nro" -> "sdmc:/switch/nplus-nx/"), with its slash.
std::string FolderOf(std::string_view path);

}  // namespace nplus::update
