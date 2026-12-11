#include "KindlePrivacy.h"

#include <algorithm>
#include <cstring>
#include <regex>
#include <utility>
#include <vector>

namespace kindle_privacy {
namespace {

struct Rule {
  std::regex pattern;
  const char* replacement;
};

// Each rule matches a value the firmware logs (see the log calls in
// WifiSelectionActivity, CrossPointWebServer(Activity), WifiCredentialStore,
// main.cpp's sleep sync, KOReaderCredentialStore, LcpDevice, HttpDownloader).
const std::vector<Rule>& rules() {
  static const std::vector<Rule> r = [] {
    const auto e = std::regex::ECMAScript | std::regex::optimize;
    std::vector<Rule> v;
    v.push_back({std::regex(R"(\b(\d{1,3}\.){3}\d{1,3}\b)", e), "<ip>"});
    v.push_back({std::regex(R"(([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2})", e), "<mac>"});
    v.push_back({std::regex(R"(\(SSID: [^)]*\))", e), "(SSID: <network>)"});
    v.push_back({std::regex(R"(\] SSID: .*$)", e), "] SSID: <network>"});
    v.push_back({std::regex(R"((Added Wi-Fi network: |Attempting saved network: |Saved network failed: |)"
                            R"(Added credentials for: |Updated credentials for: |Removed credentials for: |)"
                            R"(\[SLP\] Joining ).*$)",
                            e),
                 "$1<network>"});
    v.push_back({std::regex(R"(Join of .*( timed out))", e), "Join of <network>$1"});
    v.push_back({std::regex(R"((Using saved password for (hidden network )?)[^,]*)", e), "$1<network>"});
    v.push_back({std::regex(R"((password for )[^(]*( \())", e), "$1<network>$2"});
    v.push_back({std::regex(R"((oversized password for )[^(]*$)", e), "$1<network>"});
    v.push_back({std::regex(R"((https?://)[^ /]*(\.local))", e), "$1<host>$2"});
    v.push_back({std::regex(R"((://)[^/@ ]*@)", e), "$1<user>@"});
    v.push_back({std::regex(R"(([?&](token|key|apikey|api_key|password|pass|auth|user|username|email)=)[^& ]*)", e),
                 "$1<redacted>"});
    v.push_back({std::regex(R"((credentials for user: ).*$)", e), "$1<user>"});
    v.push_back({std::regex(R"((Enrolled as ).*$)", e), "$1<id>"});
    // OPDS catalog names are typed by the user ("Jane's library").
    v.push_back({std::regex(R"(((Added|Updated|Removed) server: |Added new OPDS server: ).*$)", e), "$1<server>"});
    return v;
  }();
  return r;
}

// Cheap test first: most lines (rendering, layout) contain none of these, so
// they skip the regexes.
bool mayContainPersonalData(const std::string& line) {
  static const char* const kWords[] = {"SSID", "network", "password", "credentials", "Joining", "Join of",
                                       "Enrolled", "://", "server: "};
  for (const char* w : kWords)
    if (line.find(w) != std::string::npos) return true;
  if (std::count(line.begin(), line.end(), '.') >= 3) return true;  // an IPv4 address
  if (std::count(line.begin(), line.end(), ':') >= 5) return true;  // a MAC address
  return false;
}

}  // namespace

void scrubLogLine(std::string& line) {
  if (!mayContainPersonalData(line)) return;
  for (const Rule& rule : rules()) line = std::regex_replace(line, rule.pattern, rule.replacement);
}

std::string scrub(const char* data, size_t size) {
  std::string out;
  out.reserve(size + 16);
  size_t start = 0;
  while (start < size) {
    const char* nl = static_cast<const char*>(std::memchr(data + start, '\n', size - start));
    const size_t end = nl ? static_cast<size_t>(nl - data) : size;
    std::string line(data + start, end - start);
    scrubLogLine(line);
    out += line;
    if (nl) out += '\n';
    start = end + (nl ? 1 : 0);
  }
  return out;
}

}  // namespace kindle_privacy
