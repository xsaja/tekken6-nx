// tekken6-nx (2026-12-22, from nfsmw-nx 2.0.0): what the updater does with texts (tekken6_update.h): merge the two
// tomls, find the default toml inside an NRO and compare versions. Adapted from nfsmw-nx's
// nfsmw_actualizacion_toml.cpp (StevensND, GPL-3.0).
#include "tekken6_update.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <sstream>

namespace tekken6::update {
namespace {

std::string Trim(const std::string& s) {
  const size_t a = s.find_first_not_of(" \t\r\n");
  if (a == std::string::npos) return {};
  return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

struct Line {
  std::string text, key, value;  // empty key: a comment, a blank line...
};

// The keys at the top (before the first table) and, apart, the tables as they are.
void Read(const std::string& text, std::vector<Line>& lines, std::string& tables) {
  std::istringstream in(text);
  std::string l;
  bool in_tables = false;
  while (std::getline(in, l)) {
    if (!l.empty() && l.back() == '\r') l.pop_back();
    const std::string t = Trim(l);
    if (!t.empty() && t[0] == '[') in_tables = true;
    if (in_tables) {
      tables += l + "\n";
      continue;
    }
    Line x;
    x.text = l;
    const size_t equals = t.find('=');
    if (!t.empty() && t[0] != '#' && equals != std::string::npos) {
      x.key = Trim(t.substr(0, equals));
      x.value = Trim(t.substr(equals + 1));
    }
    lines.push_back(std::move(x));
  }
}

// The value without quotes, without its trailing comment and with numbers in one form ("0.06" and "0.060000").
std::string Normal(const std::string& v) {
  if (!v.empty() && (v[0] == '"' || v[0] == '\'')) {
    const size_t end = v.find(v[0], 1);
    return "s" + v.substr(1, end == std::string::npos ? std::string::npos : end - 1);
  }
  const std::string bare = Trim(v.substr(0, v.find('#')));
  char* end = nullptr;
  const double n = std::strtod(bare.c_str(), &end);
  if (!bare.empty() && end && !*end) {
    std::ostringstream o;
    o << "n" << n;
    return o.str();
  }
  return "x" + bare;
}

bool Parts(const std::string& v, int (&n)[3]) {
  const char* p = v.c_str();
  if (*p == 'v' || *p == 'V') ++p;
  for (int i = 0; i < 3; ++i) {
    if (*p < '0' || *p > '9') return false;
    char* end = nullptr;
    const long x = std::strtol(p, &end, 10);
    if (x > 100000) return false;
    n[i] = int(x);
    p = end;
    if (i < 2) {
      if (*p == 0 && i == 1) {  // "1.2" is 1.2.0
        n[2] = 0;
        return true;
      }
      if (*p++ != '.') return false;
    }
  }
  return *p == 0;  // not "1.1.0-beta" nor anything after it
}

}  // namespace

bool IsLaterVersion(const std::string& a, const std::string& b) {
  int x[3], y[3];
  if (!Parts(a, x) || !Parts(b, y)) return false;
  for (int i = 0; i < 3; ++i)
    if (x[i] != y[i]) return x[i] > y[i];
  return false;
}

std::string MergeToml(const std::string& latest, const std::string& installed, const std::string& reference) {
  std::vector<Line> n, i, r;
  std::string tn, ti, tr;
  Read(latest, n, tn);
  Read(installed, i, ti);
  Read(reference, r, tr);
  std::map<std::string, std::string> vi, vr, vn;
  for (const Line& x : i)
    if (!x.key.empty()) vi[x.key] = x.value;
  for (const Line& x : r)
    if (!x.key.empty()) vr[x.key] = x.value;
  for (const Line& x : n)
    if (!x.key.empty()) vn[x.key] = x.value;
  // What the player has that differs from how their version shipped (or that did not come with it) is theirs.
  auto theirs = [&](const std::string& key) {
    const auto a = vi.find(key);
    if (a == vi.end()) return false;
    const auto b = vr.find(key);
    return b == vr.end() || Normal(a->second) != Normal(b->second);
  };
  std::string out;
  for (const Line& x : n) {
    if (x.key.empty()) {
      out += x.text + "\n";
    } else if (theirs(x.key)) {
      out += x.key + " = " + vi[x.key] + "\n";
    } else {
      // The menu removes some lines when the player goes back to the default: if the new version ships the same value
      // as theirs did, such a line stays removed.
      const auto b = vr.find(x.key);
      if (!vi.count(x.key) && b != vr.end() && Normal(b->second) == Normal(x.value)) continue;
      out += x.text + "\n";
    }
  }
  for (const Line& x : i)
    if (!x.key.empty() && !vn.count(x.key) && theirs(x.key)) out += x.key + " = " + x.value + "\n";
  out += ti.empty() ? tn : ti;  // the player's controllers (input_p1...)
  return out;
}

// app/katamari_switch.toml is compiled into the NRO as one raw string: found by its first comment line and its last one.
// Both markers are put together at run time, so that this function's own constants do not match.
std::string DefaultTomlOfNro(const std::filesystem::path& nro) {
  std::string first = "# Tekken 6 for the Switch ";
  first += "(tekken6-nx): your options";
  std::string last = "# tekken6.toml: ";
  last += "end of the default";
  std::FILE* f = std::fopen(nro.string().c_str(), "rb");
  if (!f) return {};
  constexpr size_t kChunk = 1u << 20, kKeep = 64u << 10;  // the toml is a few KB
  std::string window, found;
  std::vector<char> chunk(kChunk);
  for (size_t got; found.empty() && (got = std::fread(chunk.data(), 1, chunk.size(), f)) > 0;) {
    window.append(chunk.data(), got);
    for (size_t end = window.find(last); end != std::string::npos; end = window.find(last, end + 1)) {
      const size_t begin = window.rfind(first, end);
      if (begin == std::string::npos) continue;
      const std::string text = window.substr(begin, end + last.size() - begin);
      if (text.find('\0') == std::string::npos) {
        found = text + "\n";
        break;
      }
    }
    if (window.size() > kKeep) window.erase(0, window.size() - kKeep);
  }
  std::fclose(f);
  return found;
}

}  // namespace tekken6::update
