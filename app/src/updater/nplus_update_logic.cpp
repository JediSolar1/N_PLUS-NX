// nplus-nx (2026-12-07): the updater's platform-free part (nplus_update_logic.h).
#include "nplus_update_logic.h"

#include <cctype>
#include <cstdlib>

namespace nplus::update {

namespace {

// ---- A small JSON reader: enough for GitHub's release object and the installer's manifest ---------------------------

struct Value {
  enum Kind { kNull, kBool, kNumber, kString, kArray, kObject } kind = kNull;
  bool b = false;
  double number = 0;
  std::string text;
  std::vector<Value> items;
  std::vector<std::string> keys;  // an object's members: keys[i] names values[i]
  std::vector<Value> values;

  const Value* Get(std::string_view key) const {
    if (kind != kObject) return nullptr;
    for (size_t i = 0; i < keys.size(); ++i)
      if (keys[i] == key) return &values[i];
    return nullptr;
  }
  std::string String(std::string_view key) const {
    const Value* v = Get(key);
    return v && v->kind == kString ? v->text : std::string();
  }
  bool Bool(std::string_view key) const {
    const Value* v = Get(key);
    return v && v->kind == kBool && v->b;
  }
};

class Parser {
 public:
  explicit Parser(std::string_view s) : s_(s) {}

  bool Parse(Value& out) {
    if (!ParseValue(out, 0)) return false;
    SkipSpace();
    return pos_ == s_.size();
  }

 private:
  static constexpr int kMaxDepth = 64;

  void SkipSpace() {
    while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\n' || s_[pos_] == '\r')) ++pos_;
  }
  bool Literal(std::string_view word) {
    if (s_.substr(pos_, word.size()) != word) return false;
    pos_ += word.size();
    return true;
  }
  static void AppendUtf8(std::string& out, uint32_t c) {
    if (c < 0x80) {
      out += char(c);
    } else if (c < 0x800) {
      out += char(0xC0 | (c >> 6));
      out += char(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
      out += char(0xE0 | (c >> 12));
      out += char(0x80 | ((c >> 6) & 0x3F));
      out += char(0x80 | (c & 0x3F));
    } else {
      out += char(0xF0 | (c >> 18));
      out += char(0x80 | ((c >> 12) & 0x3F));
      out += char(0x80 | ((c >> 6) & 0x3F));
      out += char(0x80 | (c & 0x3F));
    }
  }
  bool Hex4(uint32_t& v) {
    if (pos_ + 4 > s_.size()) return false;
    v = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = s_[pos_++];
      v <<= 4;
      if (c >= '0' && c <= '9') v |= uint32_t(c - '0');
      else if (c >= 'a' && c <= 'f') v |= uint32_t(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') v |= uint32_t(c - 'A' + 10);
      else return false;
    }
    return true;
  }
  bool ParseString(std::string& out) {
    if (pos_ >= s_.size() || s_[pos_] != '"') return false;
    ++pos_;
    while (pos_ < s_.size()) {
      const char c = s_[pos_++];
      if (c == '"') return true;
      if (static_cast<unsigned char>(c) < 0x20) return false;
      if (c != '\\') {
        out += c;
        continue;
      }
      if (pos_ >= s_.size()) return false;
      const char e = s_[pos_++];
      switch (e) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': {
          uint32_t c1;
          if (!Hex4(c1)) return false;
          if (c1 >= 0xD800 && c1 < 0xDC00 && s_.substr(pos_, 2) == "\\u") {
            pos_ += 2;
            uint32_t c2;
            if (!Hex4(c2) || c2 < 0xDC00 || c2 >= 0xE000) return false;
            c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
          }
          AppendUtf8(out, c1);
          break;
        }
        default: return false;
      }
    }
    return false;
  }
  bool ParseNumber(Value& out) {
    const size_t start = pos_;
    if (pos_ < s_.size() && s_[pos_] == '-') ++pos_;
    while (pos_ < s_.size() && (std::isdigit(static_cast<unsigned char>(s_[pos_])) || s_[pos_] == '.' ||
                                s_[pos_] == 'e' || s_[pos_] == 'E' || s_[pos_] == '+' || s_[pos_] == '-'))
      ++pos_;
    if (pos_ == start) return false;
    const std::string text(s_.substr(start, pos_ - start));
    char* end = nullptr;
    out.kind = Value::kNumber;
    out.number = std::strtod(text.c_str(), &end);
    return end && *end == '\0';
  }
  bool ParseValue(Value& out, int depth) {
    if (depth > kMaxDepth) return false;
    SkipSpace();
    if (pos_ >= s_.size()) return false;
    const char c = s_[pos_];
    if (c == '{') {
      ++pos_;
      out.kind = Value::kObject;
      SkipSpace();
      if (pos_ < s_.size() && s_[pos_] == '}') {
        ++pos_;
        return true;
      }
      for (;;) {
        SkipSpace();
        std::string key;
        if (!ParseString(key)) return false;
        SkipSpace();
        if (pos_ >= s_.size() || s_[pos_++] != ':') return false;
        Value v;
        if (!ParseValue(v, depth + 1)) return false;
        out.keys.push_back(std::move(key));
        out.values.push_back(std::move(v));
        SkipSpace();
        if (pos_ >= s_.size()) return false;
        if (s_[pos_] == ',') {
          ++pos_;
          continue;
        }
        if (s_[pos_] == '}') {
          ++pos_;
          return true;
        }
        return false;
      }
    }
    if (c == '[') {
      ++pos_;
      out.kind = Value::kArray;
      SkipSpace();
      if (pos_ < s_.size() && s_[pos_] == ']') {
        ++pos_;
        return true;
      }
      for (;;) {
        Value v;
        if (!ParseValue(v, depth + 1)) return false;
        out.items.push_back(std::move(v));
        SkipSpace();
        if (pos_ >= s_.size()) return false;
        if (s_[pos_] == ',') {
          ++pos_;
          continue;
        }
        if (s_[pos_] == ']') {
          ++pos_;
          return true;
        }
        return false;
      }
    }
    if (c == '"') {
      out.kind = Value::kString;
      return ParseString(out.text);
    }
    if (Literal("true")) {
      out.kind = Value::kBool;
      out.b = true;
      return true;
    }
    if (Literal("false")) {
      out.kind = Value::kBool;
      return true;
    }
    if (Literal("null")) {
      out.kind = Value::kNull;
      return true;
    }
    return ParseNumber(out);
  }

  std::string_view s_;
  size_t pos_ = 0;
};

}  // namespace

bool ParseVersion(std::string_view text, std::vector<uint32_t>& parts) {
  parts.clear();
  if (!text.empty() && (text[0] == 'v' || text[0] == 'V')) text.remove_prefix(1);
  if (text.empty()) return false;
  uint64_t n = 0;
  bool digit = false;
  for (size_t i = 0; i <= text.size(); ++i) {
    if (i == text.size() || text[i] == '.') {
      if (!digit || parts.size() >= 4) return false;
      parts.push_back(uint32_t(n));
      n = 0;
      digit = false;
      continue;
    }
    if (!std::isdigit(static_cast<unsigned char>(text[i]))) return false;
    n = n * 10 + uint64_t(text[i] - '0');
    if (n > 0xFFFFFFFFull) return false;
    digit = true;
  }
  return !parts.empty();
}

int CompareVersions(std::string_view a, std::string_view b) {
  std::vector<uint32_t> pa, pb;
  if (!ParseVersion(a, pa) || !ParseVersion(b, pb)) return 0;
  const size_t n = pa.size() > pb.size() ? pa.size() : pb.size();
  for (size_t i = 0; i < n; ++i) {
    const uint32_t x = i < pa.size() ? pa[i] : 0, y = i < pb.size() ? pb[i] : 0;
    if (x != y) return x < y ? -1 : 1;
  }
  return 0;
}

std::string VersionFromTag(std::string_view tag, std::string_view prefix) {
  if (!prefix.empty() && tag.substr(0, prefix.size()) == prefix) tag.remove_prefix(prefix.size());
  return std::string(tag);
}

bool NormalizeSha256(std::string_view text, std::string& out) {
  if (text.size() != 64) return false;
  out.clear();
  for (char c : text) {
    if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    out += char(std::tolower(static_cast<unsigned char>(c)));
  }
  return true;
}

bool ParseLatestRelease(const std::string& json, std::string_view asset_name, ReleaseInfo& out, std::string& why) {
  out = ReleaseInfo{};
  Value root;
  if (!Parser(json).Parse(root) || root.kind != Value::kObject) {
    why = "the answer is not a JSON object";
    return false;
  }
  if (root.Bool("draft") || root.Bool("prerelease")) {
    why = "the latest release is a draft or a prerelease";
    return false;
  }
  out.tag = root.String("tag_name");
  if (out.tag.empty()) {
    why = "the release has no tag_name";
    return false;
  }
  out.version = VersionFromTag(out.tag);
  out.name = root.String("name");
  const Value* assets = root.Get("assets");
  if (!assets || assets->kind != Value::kArray) {
    why = "the release has no assets";
    return false;
  }
  for (const Value& a : assets->items) {
    if (a.String("name") != asset_name) continue;
    out.nro_url = a.String("browser_download_url");
    const Value* size = a.Get("size");
    if (size && size->kind == Value::kNumber && size->number > 0) out.size = uint64_t(size->number);
    const std::string digest = a.String("digest");
    if (digest.rfind("sha256:", 0) == 0 && !NormalizeSha256(std::string_view(digest).substr(7), out.sha256))
      out.sha256.clear();
    if (out.nro_url.rfind("https://", 0) != 0) {
      why = "the asset's download address is not https";
      return false;
    }
    return true;
  }
  why = "the release has no asset named " + std::string(asset_name);
  return false;
}

bool ParseManifestSha256(const std::string& json, std::string_view nro_name, std::string& sha256) {
  Value root;
  if (!Parser(json).Parse(root) || root.kind != Value::kObject) return false;
  const Value* builds = root.Get("builds");
  if (!builds || builds->kind != Value::kArray) return false;
  for (const Value& b : builds->items) {
    if (b.String("nro") != nro_name) continue;
    if (NormalizeSha256(b.String("nro_sha256"), sha256)) return true;
  }
  return false;
}

std::string FolderOf(std::string_view path) {
  const size_t slash = path.find_last_of('/');
  return slash == std::string_view::npos ? std::string() : std::string(path.substr(0, slash + 1));
}

}  // namespace nplus::update
