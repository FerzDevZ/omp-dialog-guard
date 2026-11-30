// Shared policy parsing for both adapters. Header-only so the component and the
// legacy plugin read guard.ini with the same rules.
#pragma once

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

namespace guard {

struct Settings {
  double max_age_ms = 300000.0;
  bool allow_unknown = true;
  int reject_limit = 5;
  bool kick_on_reject = false;
  bool log_rejects = true;
};

inline std::string TrimCopy(std::string text) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
  while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
  return text.substr(begin, end - begin);
}

inline bool ParseBoolValue(const std::string& value, bool* out) {
  if (value == "1" || value == "true" || value == "yes" || value == "on") { *out = true; return true; }
  if (value == "0" || value == "false" || value == "no" || value == "off") { *out = false; return true; }
  return false;
}

// Reads the [guard] section. Unknown keys and bad values are reported with a
// line number and skipped; the default for that key stays in effect.
inline Settings LoadSettings(const std::string& path, std::vector<std::string>* errors) {
  Settings settings;
  std::ifstream file(path);
  if (!file) return settings;

  std::string line;
  std::string section;
  int line_no = 0;

  while (std::getline(file, line)) {
    ++line_no;
    line = TrimCopy(line);
    if (line.empty() || line[0] == '#' || line[0] == ';') continue;

    if (line.front() == '[') {
      const std::size_t close = line.find(']');
      section = close == std::string::npos ? line.substr(1) : line.substr(1, close - 1);
      continue;
    }

    const std::size_t eq = line.find('=');
    if (eq == std::string::npos || section != "guard") continue;

    const std::string key = TrimCopy(line.substr(0, eq));
    const std::string value = TrimCopy(line.substr(eq + 1));
    const std::string prefix = "line " + std::to_string(line_no) + ": ";

    auto bad = [&](const char* why) {
      if (errors) errors->push_back(prefix + key + " " + why);
    };

    if (key == "max_age_ms") {
      char* end = nullptr;
      const double parsed = std::strtod(value.c_str(), &end);
      if (end == value.c_str() || *end != '\0' || parsed < 0.0) { bad("is not a positive number"); continue; }
      settings.max_age_ms = parsed;
    } else if (key == "allow_unknown") {
      if (!ParseBoolValue(value, &settings.allow_unknown)) bad("is not a boolean");
    } else if (key == "reject_limit") {
      char* end = nullptr;
      const long parsed = std::strtol(value.c_str(), &end, 10);
      if (end == value.c_str() || *end != '\0' || parsed < 0) { bad("is not a positive integer"); continue; }
      settings.reject_limit = static_cast<int>(parsed);
    } else if (key == "on_reject") {
      if (value == "kick") settings.kick_on_reject = true;
      else if (value == "log") settings.kick_on_reject = false;
      else bad("must be log or kick");
    } else {
      bad("is an unknown key");
    }
  }

  return settings;
}

}  // namespace guard
