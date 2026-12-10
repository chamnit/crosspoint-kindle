#pragma once
// Kindle: keep personal data out of crosspoint.log, which people attach to
// public bug reports. The firmware's own log lines name Wi-Fi networks, the
// IP address, the router's BSSID, the mDNS host name, the sync user name,
// and URLs that can carry a login or a token. Every firmware log line passes
// through HWCDC::write (HardwareSerial.h) on its way to stderr; scrubLogLine
// removes those values there, so they are never written anywhere.

#include <string>

namespace kindle_privacy {

// Replaces personal values in one log line (no trailing newline) with
// <ip>, <mac>, <network>, <host>, <user>, <server>, <redacted> or <id>.
void scrubLogLine(std::string& line);

// The same for a buffer of whole or partial lines; keeps the newlines.
std::string scrub(const char* data, size_t size);

}  // namespace kindle_privacy
