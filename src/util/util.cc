#include "util.hh"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>

#include <glib.h>

namespace aria::util {

std::string trim(const std::string& s) {
  auto a = s.find_first_not_of(" \t\r\n\f\v");
  if (a == std::string::npos) return "";
  auto b = s.find_last_not_of(" \t\r\n\f\v");
  return s.substr(a, b - a + 1);
}

std::string trim_left(const std::string& s) {
  auto a = s.find_first_not_of(" \t\r\n\f\v");
  return a == std::string::npos ? std::string() : s.substr(a);
}

std::string to_lower(const std::string& s) {
  std::string r;
  r.reserve(s.size());
  for (unsigned char c : s) r.push_back(static_cast<char>(g_ascii_tolower(c)));
  return r;
}

bool starts_with(const std::string& s, const std::string& prefix) {
  return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

bool ends_with(const std::string& s, const std::string& suffix) {
  return s.size() >= suffix.size() &&
         s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::vector<std::string> split(const std::string& s, char delim) {
  std::vector<std::string> out;
  std::string cur;
  for (char c : s) {
    if (c == delim) {
      out.push_back(cur);
      cur.clear();
    } else {
      cur.push_back(c);
    }
  }
  out.push_back(cur);
  return out;
}

std::string ensure_valid_utf8(const std::string& s) {
  if (s.empty()) return s;
  if (g_utf8_validate(s.data(), s.size(), nullptr)) return s;
  gchar* v = g_utf8_make_valid(s.data(), s.size());
  std::string r(v);
  g_free(v);
  return r;
}

std::string to_utf8(const std::string& bytes, const std::string& charset) {
  std::string cs = to_lower(trim(charset));
  if (cs.empty() || cs == "utf-8" || cs == "utf8" || cs == "us-ascii" ||
      cs == "ascii") {
    return ensure_valid_utf8(bytes);
  }

  GError* err = nullptr;
  gsize written = 0;
  gchar* out = g_convert(bytes.data(), bytes.size(), "UTF-8", cs.c_str(),
                         nullptr, &written, &err);
  if (out) {
    std::string r(out, written);
    g_free(out);
    return ensure_valid_utf8(r);
  }
  if (err) g_error_free(err);

  // Lossy fallback: replace anything unconvertible with '?'.
  err = nullptr;
  out = g_convert_with_fallback(bytes.data(), bytes.size(), "UTF-8",
                                cs.c_str(), "?", nullptr, &written, &err);
  if (out) {
    std::string r(out, written);
    g_free(out);
    return r;
  }
  if (err) g_error_free(err);

  return ensure_valid_utf8(bytes);
}

namespace {
bool hexval(char c, int& v) {
  if (c >= '0' && c <= '9') { v = c - '0'; return true; }
  if (c >= 'A' && c <= 'F') { v = c - 'A' + 10; return true; }
  if (c >= 'a' && c <= 'f') { v = c - 'a' + 10; return true; }
  return false;
}

std::string decode_q(const std::string& data) {
  std::string out;
  out.reserve(data.size());
  for (size_t i = 0; i < data.size(); ++i) {
    char c = data[i];
    if (c == '_') {
      out.push_back(' ');
    } else if (c == '=' && i + 2 < data.size()) {
      int hi, lo;
      if (hexval(data[i + 1], hi) && hexval(data[i + 2], lo)) {
        out.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
      } else {
        out.push_back(c);
      }
    } else {
      out.push_back(c);
    }
  }
  return out;
}
}  // namespace

std::string decode_encoded_words(const std::string& s) {
  std::string out;
  size_t i = 0, n = s.size();
  while (i < n) {
    if (s[i] == '=' && i + 1 < n && s[i + 1] == '?') {
      size_t p1 = s.find('?', i + 2);      // end of charset
      if (p1 == std::string::npos) { out.push_back(s[i++]); continue; }
      size_t p2 = s.find('?', p1 + 1);    // end of encoding letter
      if (p2 == std::string::npos || p2 != p1 + 2) {
        out.push_back(s[i++]); continue;
      }
      size_t p3 = s.find("?=", p2 + 1);   // end of data
      if (p3 == std::string::npos) { out.push_back(s[i++]); continue; }

      std::string charset = s.substr(i + 2, p1 - (i + 2));
      char enc = static_cast<char>(g_ascii_toupper(static_cast<unsigned char>(s[p1 + 1])));
      std::string data = s.substr(p2 + 1, p3 - (p2 + 1));

      std::string bytes;
      if (enc == 'B') {
        gsize len = 0;
        guchar* dec = g_base64_decode(data.c_str(), &len);
        if (dec) { bytes.assign(reinterpret_cast<const char*>(dec), len); g_free(dec); }
      } else if (enc == 'Q') {
        bytes = decode_q(data);
      } else {
        bytes = data;  // unknown encoding: passthrough
      }
      out += to_utf8(bytes, charset);
      i = p3 + 2;
    } else {
      out.push_back(s[i++]);
    }
  }
  return out;
}

time_t mktime_utc(int day, int month, int year, int hour, int minute,
                  int second, int zone_seconds) {
  if (year < 1970) return 0;
  std::tm tm{};
  tm.tm_sec = second;
  tm.tm_min = minute;
  tm.tm_hour = hour;
  tm.tm_mday = day;
  tm.tm_mon = month - 1;
  tm.tm_year = year - 1900;
  tm.tm_isdst = 0;
  time_t t = timegm(&tm);  // read fields as UTC
  if (t == static_cast<time_t>(-1)) return 0;
  t -= zone_seconds;  // UTC = local time - offset
  return t;
}

namespace {
void append_codepoint(std::string& out, int cp) {
  if (cp < 0) return;
  if (cp < 0x80) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

std::string collapse_ws(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  bool pending_space = false;
  bool at_line_start = true;
  for (char c : s) {
    if (c == '\n') {
      out.push_back('\n');
      pending_space = false;
      at_line_start = true;
    } else if (c == ' ' || c == '\t' || c == '\r') {
      if (!at_line_start) pending_space = true;
    } else {
      if (pending_space) {
        out.push_back(' ');
        pending_space = false;
      }
      out.push_back(c);
      at_line_start = false;
    }
  }
  // Trim a trailing blank line.
  while (!out.empty() && out.back() == '\n') out.pop_back();
  return out;
}
}  // namespace

std::string html_to_text(const std::string& html) {
  std::string out;
  size_t i = 0, n = html.size();
  while (i < n) {
    char c = html[i];
    if (c == '<') {
      size_t end = html.find('>', i);
      if (end == std::string::npos) break;
      std::string raw = html.substr(i + 1, end - (i + 1));
      std::string name = raw;
      if (!name.empty() && name[0] == '/') name.erase(0, 1);
      size_t sp = name.find_first_of(" /\t\r\n");
      if (sp != std::string::npos) name.resize(sp);
      name = to_lower(name);

      if (name == "br") {
        out.push_back('\n');
      } else if (name == "p" || name == "div" || name == "tr" ||
                 name == "li" || name == "h1" || name == "h2" || name == "h3" ||
                 name == "h4" || name == "h5" || name == "h6" || name == "hr" ||
                 name == "table" || name == "blockquote") {
        out.push_back('\n');
      } else if (name == "script" || name == "style") {
        std::string close = "</" + name;
        // case-insensitive search for the matching close tag
        size_t pos = end + 1;
        for (; pos + close.size() <= n; ++pos) {
          bool match = true;
          for (size_t k = 0; k < close.size(); ++k) {
            if (g_ascii_tolower(static_cast<unsigned char>(html[pos + k])) !=
                static_cast<unsigned char>(close[k])) {
              match = false;
              break;
            }
          }
          if (match) break;
        }
        if (pos + close.size() > n) break;
        size_t cend = html.find('>', pos);
        if (cend == std::string::npos) break;
        i = cend + 1;
        continue;
      }
      i = end + 1;
    } else if (c == '&') {
      size_t sc = html.find(';', i);
      if (sc == std::string::npos) {
        out.push_back(c);
        ++i;
        continue;
      }
      std::string e = html.substr(i + 1, sc - (i + 1));
      std::string le = to_lower(e);
      if (!e.empty() && e[0] == '#') {
        int cp = 0;
        if (e.size() > 1 && (e[1] == 'x' || e[1] == 'X'))
          cp = static_cast<int>(strtol(e.substr(2).c_str(), nullptr, 16));
        else
          cp = atoi(e.substr(1).c_str());
        append_codepoint(out, cp);
      } else if (le == "amp") {
        out.push_back('&');
      } else if (le == "lt") {
        out.push_back('<');
      } else if (le == "gt") {
        out.push_back('>');
      } else if (le == "quot") {
        out.push_back('"');
      } else if (le == "apos") {
        out.push_back('\'');
      } else if (le == "nbsp") {
        out.push_back(' ');
      } else {
        out.push_back('&');
        out += e;
        out.push_back(';');
      }
      i = sc + 1;
    } else {
      out.push_back(c);
      ++i;
    }
  }
  return collapse_ws(out);
}

std::string format_date_short(time_t t) {
  if (t == 0) return "";
  std::tm* lt = std::localtime(&t);
  if (!lt) return "";
  char buf[64];
  std::strftime(buf, sizeof(buf), "%a %d %b %H:%M", lt);
  return buf;
}

std::string format_date_full(time_t t) {
  if (t == 0) return "";
  std::tm* lt = std::localtime(&t);
  if (!lt) return "";
  char buf[128];
  std::strftime(buf, sizeof(buf), "%A, %d %B %Y %H:%M", lt);
  return buf;
}

std::string human_size(unsigned long long bytes) {
  const char* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
  double v = static_cast<double>(bytes);
  int i = 0;
  while (v >= 1024.0 && i < 4) {
    v /= 1024.0;
    ++i;
  }
  char buf[64];
  if (i == 0)
    snprintf(buf, sizeof(buf), "%llu B", bytes);
  else
    snprintf(buf, sizeof(buf), "%.1f %s", v, units[i]);
  return buf;
}

int parse_int(const std::string& s, int fallback) {
  try {
    size_t pos = 0;
    int v = std::stoi(trim(s), &pos);
    (void)pos;
    return v;
  } catch (...) {
    return fallback;
  }
}

}  // namespace aria::util