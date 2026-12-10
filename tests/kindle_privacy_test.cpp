// Unit test for KindlePrivacy.cpp: firmware log lines that carry personal
// data come out without it; other lines are unchanged.
//   g++ -std=c++17 -Isrc tests/kindle_privacy_test.cpp src/KindlePrivacy.cpp -o /tmp/kpt && /tmp/kpt
#include "KindlePrivacy.h"

#include <cstdio>
#include <cstring>
#include <string>

static int failures = 0;

static void expect(const char* in, const char* want) {
  std::string line = in;
  kindle_privacy::scrubLogLine(line);
  if (line != want) {
    std::printf("FAIL\n  in:   %s\n  got:  %s\n  want: %s\n", in, line.c_str(), want);
    ++failures;
  }
}

int main() {
  // Wi-Fi network names, addresses, host names (firmware log formats).
  expect("[1] [DBG] [WEB] Updated Wi-Fi network at index 2 (SSID: Smith Family 5G)",
         "[1] [DBG] [WEB] Updated Wi-Fi network at index 2 (SSID: <network>)");
  expect("[1] [DBG] [WEB] Added Wi-Fi network: Smith Family 5G", "[1] [DBG] [WEB] Added Wi-Fi network: <network>");
  expect("[1] [DBG] [WEBACT] SSID: Home Net", "[1] [DBG] [WEBACT] SSID: <network>");
  expect("[1] [DBG] [WEBACT] IP: 192.168.1.37", "[1] [DBG] [WEBACT] IP: <ip>");
  expect("[1] [DBG] [WEBACT] mDNS started: http://crosspoint-a1b2.local/",
         "[1] [DBG] [WEBACT] mDNS started: http://<host>.local/");
  expect("[1] [DBG] [WIFI] Connected BSSID: a4:2b:b0:12:34:56, channel: 6, RSSI: -50 dBm",
         "[1] [DBG] [WIFI] Connected BSSID: <mac>, channel: 6, RSSI: -50 dBm");
  expect("[1] [DBG] [WiFi] Using saved password for Smith Family 5G, length: 12",
         "[1] [DBG] [WiFi] Using saved password for <network>, length: 12");
  expect("[1] [DBG] [WiFi] Using saved password for hidden network Hidden Net",
         "[1] [DBG] [WiFi] Using saved password for hidden network <network>");
  expect("[1] [DBG] [WIFI] Attempting saved network: Home Net", "[1] [DBG] [WIFI] Attempting saved network: <network>");
  expect("[1] [DBG] [WIFI] Saved network failed: Home Net", "[1] [DBG] [WIFI] Saved network failed: <network>");
  expect("[1] [INF] [SLP] Joining Home Net", "[1] [INF] [SLP] Joining <network>");
  expect("[1] [INF] [SLP] Join of Home Net timed out (status 6)", "[1] [INF] [SLP] Join of <network> timed out (status 6)");
  expect("[1] [ERR] [WCS] Discarding corrupted password for Home Net (invalid length)",
         "[1] [ERR] [WCS] Discarding corrupted password for <network> (invalid length)");
  expect("[1] [ERR] [WCS] Discarding oversized password for Home Net",
         "[1] [ERR] [WCS] Discarding oversized password for <network>");
  expect("[1] [DBG] [WCS] Added credentials for: Home Net", "[1] [DBG] [WCS] Added credentials for: <network>");
  // Accounts, logins and tokens.
  expect("[1] [DBG] [KRS] Set credentials for user: jane.doe", "[1] [DBG] [KRS] Set credentials for user: <user>");
  expect("[1] [DBG] [HTTP] Fetching: https://jane:s3cret@opds.example.com/catalog?token=abc123&page=2",
         "[1] [DBG] [HTTP] Fetching: https://<user>@opds.example.com/catalog?token=<redacted>&page=2");
  expect("[1] [INF] [LCPDEV] Enrolled as 4f9a-device-77", "[1] [INF] [LCPDEV] Enrolled as <id>");
  expect("[1] [DBG] [OPS] Added server: Jane's library", "[1] [DBG] [OPS] Added server: <server>");
  expect("[1] [DBG] [OPS] Removed server: Jane's library", "[1] [DBG] [OPS] Removed server: <server>");
  expect("[1] [DBG] [WEB] Added new OPDS server: Jane's library", "[1] [DBG] [WEB] Added new OPDS server: <server>");
  // Sync and catalog log lines that carry no user name stay as they are.
  expect("[1] [DBG] [KOSync] Create user response: 201", "[1] [DBG] [KOSync] Create user response: 201");
  expect("[1] [ERR] [OPDS] Server requires login but no credentials are configured",
         "[1] [ERR] [OPDS] Server requires login but no credentials are configured");
  // Lines without personal data stay exactly as they are.
  const char* const kept[] = {
      "[1] [DBG] [KOSync] Authenticating: https://sync.koreader.rocks/users/auth (heap: 1048576)",
      "[1] [DBG] [HTTP] Downloading: https://example.com/book.epub -> /Books/book.epub",
      "[1] [DBG] [MAIN] Starting CrossPoint version kindle-0.3.0",
      "Linux version 4.9.77-lab126 (gcc version 4.9.4 (Linaro GCC 4.9-2017.01) ) #1 SMP",
      "[1] [DBG] [ERS] Page render (tiled): prewarm=5ms bw_render=149ms total=2001ms",
  };
  for (const char* line : kept) expect(line, line);
  // Whole buffers keep their newlines.
  const char buf[] = "[1] [DBG] [WEBACT] IP: 10.0.0.5\n[2] [DBG] [MAIN] ok\n";
  if (kindle_privacy::scrub(buf, std::strlen(buf)) != "[1] [DBG] [WEBACT] IP: <ip>\n[2] [DBG] [MAIN] ok\n") {
    std::printf("FAIL buffer\n");
    ++failures;
  }
  std::puts(failures ? "FAILED" : "ALL PASS");
  return failures ? 1 : 0;
}
