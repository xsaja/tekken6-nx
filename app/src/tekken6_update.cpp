// tekken6-nx (2026-12-22, from nfsmw-nx 2.0.0): the updater's thread: the question to GitHub and the download
// (tekken6_update.h). Adapted from nfsmw-nx's nfsmw_actualizacion.cpp (StevensND, GPL-3.0). The connection is
// devkitPro's curl, which uses the console's SSL service (and its root certificates). No UI here: tekken6_update_ui.cpp.
#include "tekken6_update.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>

#if defined(__SWITCH__)
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <switch.h>
#include <sys/statvfs.h>
#endif

#ifndef TEKKEN6_VERSION
#define TEKKEN6_VERSION "0.0.0"
#endif

REXCVAR_DEFINE_BOOL(tekken_update_check, true, "Tekken6/Update",
                    "Looks for a new version of the port when the game reaches its menus (Switch)");
REXCVAR_DEFINE_STRING(tekken_update_skip, "", "Tekken6/Update",
                      "The version whose notice is not shown (\"Don't notify me about this version\")");
REXCVAR_DEFINE_STRING(tekken_update_url, "https://api.github.com/repos/xsaja/tekken6-nx/releases/latest",
                      "Tekken6/Update", "Where the latest version is read from (GitHub's releases API)");

namespace tekken6::update {
namespace {

namespace fs = std::filesystem;

// ---- What the thread and the window share ----
std::mutex g_mutex;  // g_release and the request
Release g_release;
bool g_requested = false;
std::atomic<Phase> g_phase{Phase::kNone};
std::atomic<uint64_t> g_downloaded{0};
std::atomic<bool> g_cancel{false};
std::atomic<bool> g_in_menus{false};

#if defined(__SWITCH__)
// Never destroyed: a joinable std::thread destroyed at exit ends the process with an error.
std::thread* g_thread = nullptr;
fs::path g_config;
std::string g_reference;

constexpr uint64_t kMaximumNro = 300ull << 20;
constexpr int kBootSeconds = 45;   // the logos and the title screen
constexpr int kQuietSeconds = 3;   // without a fighter drawn: in the menus

std::string Hex(const uint8_t* d, size_t n) {
  std::string s;
  char b[3];
  for (size_t i = 0; i < n; ++i) {
    std::snprintf(b, sizeof(b), "%02x", d[i]);
    s += b;
  }
  return s;
}

std::string Sha(Sha256Context& s) {
  uint8_t h[SHA256_HASH_SIZE];
  sha256ContextGetHash(&s, h);
  return Hex(h, sizeof(h));
}

struct Target {
  FILE* file = nullptr;
  std::string* text = nullptr;
  Sha256Context sha{};
  uint64_t bytes = 0, maximum = 0;
  bool count = false, write_failed = false;
};

size_t Receive(char* p, size_t size, size_t n, void* u) {
  auto& d = *static_cast<Target*>(u);
  const size_t t = size * n;
  if (d.bytes + t > d.maximum) return 0;
  if (d.text) d.text->append(p, t);
  if (d.file && std::fwrite(p, 1, t, d.file) != t) {
    d.write_failed = true;
    return 0;
  }
  sha256ContextUpdate(&d.sha, p, t);
  d.bytes += t;
  if (d.count) g_downloaded.store(d.bytes, std::memory_order_relaxed);
  return t;
}

int Progress(void*, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  return g_cancel.load(std::memory_order_relaxed) ? 1 : 0;
}

bool StartNetwork(std::string& error) {
  static bool ok = [] {
    // With the network log already started, socketInitializeDefault only raises the use count.
    const Result r = socketInitializeDefault();
    const CURLcode c = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (R_FAILED(r) || c != CURLE_OK) REXLOG_WARN("[update] no network (sockets 0x{:X}, curl {})", r, int(c));
    return R_SUCCEEDED(r) && c == CURLE_OK;
  }();
  if (!ok) error = "the console's network does not start";
  return ok;
}

bool Fetch(const std::string& url, Target& d, long total_timeout_s, std::string& error) {
  sha256ContextCreate(&d.sha);
  if (!url.empty() && url[0] == '/') {  // a file on the SD card: only to test without a published version
    FILE* f = std::fopen(url.c_str(), "rb");
    if (!f) {
      error = "cannot open " + url;
      return false;
    }
    std::vector<char> b(256 * 1024);
    bool good = true;
    for (size_t n; good && (n = std::fread(b.data(), 1, b.size(), f)) > 0;)
      good = !g_cancel.load(std::memory_order_relaxed) && Receive(b.data(), 1, n, &d) == n;
    std::fclose(f);
    if (!good) error = "the read was cut short";
    return good;
  }
  if (!StartNetwork(error)) return false;
  CURL* c = curl_easy_init();
  if (!c) {
    error = "curl does not start";
    return false;
  }
  curl_easy_setopt(c, CURLOPT_URL, url.c_str());
  curl_easy_setopt(c, CURLOPT_USERAGENT, "tekken6-nx");
  curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
  curl_easy_setopt(c, CURLOPT_PROTOCOLS, long(CURLPROTO_HTTP | CURLPROTO_HTTPS));
  if (url.rfind("https://", 0) == 0) curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS, long(CURLPROTO_HTTPS));
  curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
  if (total_timeout_s) curl_easy_setopt(c, CURLOPT_TIMEOUT, total_timeout_s);
  curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1024L);  // less than 1 KB/s for 30 s: cut
  curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, Receive);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, &d);
  curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, Progress);
  const CURLcode r = curl_easy_perform(c);
  long code = 0;
  curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
  curl_easy_cleanup(c);
  if (r != CURLE_OK) {
    error = d.write_failed ? std::string("cannot write to the SD card")
                           : std::string(curl_easy_strerror(r)) + " (code " + std::to_string(code) + ")";
    return false;
  }
  return true;
}

// ---- The published version ----
std::string Unmarked(std::string s) {
  for (const char* m : {"**", "`"})
    for (size_t p; (p = s.find(m)) != std::string::npos;) s.erase(p, std::strlen(m));
  for (size_t a = 0; (a = s.find('[', a)) != std::string::npos;) {  // [text](link) -> text
    const size_t b = s.find("](", a), c = b == std::string::npos ? b : s.find(')', b);
    if (c == std::string::npos) break;
    s = s.substr(0, a) + s.substr(a + 1, b - a - 1) + s.substr(c + 1);
  }
  return s;
}

void ReadNews(const std::string& text, Release& p) {
  static const char* const kCodes[kLanguages] = {"en", "fr", "de", "it", "es",      "pl",
                                                 "ru", "pt", "ja", "ko", "zh-Hans", "zh-Hant"};
  constexpr const char* kMark = "<!-- tekken6-nx-news";
  constexpr size_t kMaximum = 6;
  const size_t a = text.find(kMark);
  if (a != std::string::npos) {
    const size_t b = a + std::strlen(kMark), c = text.find("-->", b);
    const auto j = nlohmann::json::parse(text.substr(b, c == std::string::npos ? c : c - b), nullptr, false);
    if (j.is_object()) {
      if (const auto s = j.find("shaders"); s != j.end() && s->is_number_integer()) p.shaders = s->get<int>();
      for (int i = 0; i < kLanguages; ++i) {
        const auto it = j.find(kCodes[i]);
        if (it == j.end() || !it->is_array()) continue;
        for (const auto& n : *it)
          if (n.is_string() && p.news[i].size() < kMaximum) p.news[i].push_back(n.get<std::string>());
      }
      if (!p.news[0].empty()) return;
    }
  }
  size_t start = 0;
  while (start < text.size() && p.news[0].size() < kMaximum) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    std::string l = text.substr(start, end - start);
    start = end + 1;
    while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
    if (l.rfind("- ", 0) == 0 || l.rfind("* ", 0) == 0) p.news[0].push_back(Unmarked(l.substr(2)));
  }
}

bool ReadRelease(const std::string& json, Release& p, std::string& error) {
  const auto j = nlohmann::json::parse(json, nullptr, false);
  if (!j.is_object()) {
    error = "the answer is not a release";
    return false;
  }
  auto text = [](const nlohmann::json& o, const char* k) {
    const auto it = o.find(k);
    return it != o.end() && it->is_string() ? it->get<std::string>() : std::string();
  };
  p = Release{};
  p.version = text(j, "tag_name");
  if (!p.version.empty() && (p.version[0] == 'v' || p.version[0] == 'V')) p.version.erase(0, 1);
  const auto assets = j.find("assets");
  if (assets != j.end() && assets->is_array()) {
    for (const auto& a : *assets) {
      if (!a.is_object() || text(a, "name") != "tekken6-nx.nro") continue;
      const std::string sha = text(a, "digest"), url = text(a, "browser_download_url");
      const auto size = a.find("size");
      const uint64_t bytes = size != a.end() && size->is_number_unsigned() ? size->get<uint64_t>() : 0;
      if (sha.rfind("sha256:", 0) != 0 || sha.size() != 7 + 64 || url.empty() || !bytes) continue;
      p.nro_url = url, p.nro_sha = sha.substr(7), p.nro_bytes = bytes;
    }
  }
  ReadNews(text(j, "body"), p);
  return true;
}

// ---- The files ----
fs::path With(const fs::path& p, const char* suffix) { return fs::path(p.string() + suffix); }

bool WriteText(const fs::path& p, const std::string& text) {
  FILE* f = std::fopen(p.string().c_str(), "wb");
  if (!f) return false;
  const bool good = std::fwrite(text.data(), 1, text.size(), f) == text.size();
  return std::fclose(f) == 0 && good;
}

std::string ReadText(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return in ? std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()) : std::string();
}

// fresh -> current, with the current one kept in .old. If the second rename fails, the first is undone.
bool Replace(const fs::path& current, const fs::path& fresh, std::string& error) {
  std::error_code ec;
  const fs::path old = With(current, ".old");
  const bool existed = fs::exists(current, ec);
  if (existed) {
    fs::remove(old, ec);
    fs::rename(current, old, ec);
    if (ec) {
      error = "cannot move " + current.filename().string() + " aside: " + ec.message();
      return false;
    }
  }
  fs::rename(fresh, current, ec);
  if (!ec) return true;
  error = "cannot put " + current.filename().string() + " in place: " + ec.message();
  if (existed) {
    std::error_code ec2;
    fs::rename(old, current, ec2);
  }
  return false;
}

// What was written to the SD card (not only what was received) is the published program.
bool Verify(const fs::path& p, const std::string& sha) {
  FILE* f = std::fopen(p.string().c_str(), "rb");
  if (!f) return false;
  std::vector<uint8_t> b(1 << 20);
  Sha256Context s;
  sha256ContextCreate(&s);
  char magic[4] = {};
  bool first = true;
  for (size_t n; (n = std::fread(b.data(), 1, b.size(), f)) > 0; first = false) {
    if (first && n >= 20) std::memcpy(magic, b.data() + 16, 4);
    sha256ContextUpdate(&s, b.data(), n);
  }
  std::fclose(f);
  return Sha(s) == sha && std::memcmp(magic, "NRO0", 4) == 0;
}

bool DownloadProgram(const Release& p, const fs::path& fresh, std::string& error) {
  Target d;
  d.file = std::fopen(fresh.string().c_str(), "wb");
  if (!d.file) {
    error = "cannot write to the SD card";
    return false;
  }
  std::vector<char> buffer(512 * 1024);
  std::setvbuf(d.file, buffer.data(), _IOFBF, buffer.size());
  d.maximum = p.nro_bytes;
  d.count = true;
  const bool fetched = Fetch(p.nro_url, d, 0, error);
  const bool closed = std::fclose(d.file) == 0;
  if (!fetched) return false;
  if (!closed) {
    error = "cannot write to the SD card";
    return false;
  }
  if (d.bytes != p.nro_bytes || Sha(d.sha) != p.nro_sha) {
    error = "the program does not match the published one (" + std::to_string(d.bytes) + " bytes)";
    return false;
  }
  if (!Verify(fresh, p.nro_sha)) {
    error = "what was written to the SD card is not the published program";
    return false;
  }
  if (g_cancel.load(std::memory_order_relaxed)) {
    error = "cancelled";
    return false;
  }
  return true;
}

bool Update(const Release& p, std::string& error) {
  const fs::path nro = rex::filesystem::GetExecutablePath();
  const fs::path fresh = With(nro, ".new");
  std::error_code ec;
  if (nro.empty() || !fs::exists(nro, ec)) {
    error = "the program's own file is not known";
    return false;
  }
  struct statvfs sd {};
  if (statvfs("sdmc:/", &sd) == 0 && uint64_t(sd.f_bavail) * sd.f_frsize < p.nro_bytes + (16ull << 20)) {
    error = "no room on the SD card";
    return false;
  }
  if (!DownloadProgram(p, fresh, error)) {
    fs::remove(fresh, ec);
    return false;
  }
  // The new version's default toml, read from the verified download before it is moved.
  const std::string defaults = DefaultTomlOfNro(fresh);
  if (!Replace(nro, fresh, error)) {
    fs::remove(fresh, ec);
    return false;
  }
  REXLOG_INFO("[update] {} in place ({} bytes, {}); the previous one in .old", nro.string(), p.nro_bytes, p.nro_sha);
  const std::string mine = ReadText(g_config);
  if (defaults.empty() || g_reference.empty() || mine.empty()) {
    // The old file works with the new version: what it lacks takes its default.
    REXLOG_WARN("[update] {} stays as it was (no default to merge)", g_config.string());
    return true;
  }
  const fs::path fresh_toml = With(g_config, ".new");
  std::string e = "cannot write";
  if (WriteText(fresh_toml, MergeToml(defaults, mine, g_reference)) && Replace(g_config, fresh_toml, e)) {
    REXLOG_INFO("[update] {} renewed with the player's changes", g_config.string());
  } else {
    REXLOG_WARN("[update] {} stays as it was: {}", g_config.string(), e);
  }
  return true;
}

// Once a second: in the menus after the boot and a few seconds without a fighter drawn.
void Tick() {
  static int seconds = 0, quiet = 0;
  std::this_thread::sleep_for(std::chrono::seconds(1));
  ++seconds;
  quiet = g_characters_skinned.exchange(false, std::memory_order_relaxed) ? 0 : quiet + 1;
  g_in_menus.store(seconds >= kBootSeconds && quiet >= kQuietSeconds, std::memory_order_relaxed);
}

void Worker() {
  // Below the game's threads and on the system's core (when the process has it: a forwarder).
  svcSetThreadPriority(CUR_THREAD_HANDLE, 0x3E);
  svcSetThreadCoreMask(CUR_THREAD_HANDLE, 3, 1u << 3);
  while (!g_in_menus.load(std::memory_order_relaxed)) Tick();
  // The running version reached the menus: the previous one (and what an unfinished download left) is not needed.
  const fs::path nro = rex::filesystem::GetExecutablePath();
  for (const fs::path& f : {With(nro, ".old"), With(nro, ".new"), With(g_config, ".new")}) {
    std::error_code ec;
    if (fs::remove(f, ec)) REXLOG_INFO("[update] removed {}", f.string());
  }
  Release p;
  std::string error, json;
  for (int attempt = 0;; ++attempt) {
    Target d;
    json.clear();
    d.text = &json;
    d.maximum = 1 << 20;
    if (Fetch(REXCVAR_GET(tekken_update_url), d, 15, error) && ReadRelease(json, p, error)) break;
    REXLOG_INFO("[update] cannot ask for the latest version: {}", error);
    if (attempt >= 1) return;  // no network: at the next start
    std::this_thread::sleep_for(std::chrono::seconds(20));
  }
  const bool newer = IsLaterVersion(p.version, TEKKEN6_VERSION);
  const bool usable = !p.nro_url.empty() && p.nro_bytes <= kMaximumNro;
  REXLOG_INFO("[update] installed {}, published {}: {}", TEKKEN6_VERSION, p.version,
              !newer    ? "up to date"
              : !usable ? "newer, but without a tekken6-nx.nro that can be verified"
                        : "newer");
  if (!newer || !usable) return;
  {
    std::lock_guard<std::mutex> l(g_mutex);
    g_release = p;
  }
  g_phase.store(Phase::kAvailable, std::memory_order_release);
  for (;;) {
    bool requested = false;
    {
      std::lock_guard<std::mutex> l(g_mutex);
      requested = g_requested;
      g_requested = false;
    }
    if (!requested) {
      Tick();  // a second's wait; it keeps InMenus up to date for the notice
      continue;
    }
    if (p.shaders != kShaders) continue;  // the card does not offer it
    REXLOG_INFO("[update] downloading {} ({} bytes)", p.version, p.nro_bytes);
    error.clear();
    if (Update(p, error)) {
      g_phase.store(Phase::kReady, std::memory_order_release);
      return;
    }
    const bool cancelled = g_cancel.load(std::memory_order_relaxed);
    REXLOG_INFO("[update] {}: {}", cancelled ? "cancelled" : "failed", error);
    g_phase.store(cancelled ? Phase::kAvailable : Phase::kFailed, std::memory_order_release);
  }
}
#endif  // __SWITCH__

}  // namespace

void Start(std::filesystem::path config, std::string reference) {
#if defined(__SWITCH__)
  if (!REXCVAR_GET(tekken_update_check) || g_thread) return;
  g_config = std::move(config);
  g_reference = std::move(reference);
  g_thread = new std::thread(Worker);
#else
  (void)config;
  (void)reference;
#endif
}

Phase CurrentPhase() { return g_phase.load(std::memory_order_acquire); }

Release CurrentRelease() {
  std::lock_guard<std::mutex> l(g_mutex);
  return g_release;
}

bool NoticeSkipped() {  // asked at every present: no copy of the release
  std::lock_guard<std::mutex> l(g_mutex);
  return REXCVAR_GET(tekken_update_skip) == g_release.version;
}

bool InMenus() { return g_in_menus.load(std::memory_order_relaxed); }
uint64_t DownloadedBytes() { return g_downloaded.load(std::memory_order_relaxed); }
const char* BuildVersion() { return TEKKEN6_VERSION; }
void Cancel() { g_cancel.store(true, std::memory_order_relaxed); }

void Download() {
  g_cancel.store(false, std::memory_order_relaxed);
  g_downloaded.store(0, std::memory_order_relaxed);
  g_phase.store(Phase::kDownloading, std::memory_order_release);
  {
    std::lock_guard<std::mutex> l(g_mutex);
    g_requested = true;
  }
}

}  // namespace tekken6::update
