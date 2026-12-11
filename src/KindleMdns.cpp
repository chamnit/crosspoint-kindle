// Kindle: minimal mDNS responder (RFC 6762) for "<hostname>.local" A
// records. See ESPmDNS.h.

#include "ESPmDNS.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr uint16_t kPort = 5353;
constexpr const char *kGroup = "224.0.0.251";
constexpr uint16_t kTypeA = 1, kTypeAny = 255, kClassIn = 1;

// The Kindle's IPv4 address: wlan0 if it has one, else the first other
// non-loopback interface (also lets the host test run on eth0).
bool localAddress(in_addr &out) {
  ifaddrs *list = nullptr;
  if (getifaddrs(&list) != 0) return false;
  bool found = false;
  for (int pass = 0; pass < 2 && !found; ++pass) {
    for (ifaddrs *i = list; i; i = i->ifa_next) {
      if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP) ||
          (i->ifa_flags & IFF_LOOPBACK))
        continue;
      if (pass == 0 && std::strcmp(i->ifa_name, "wlan0") != 0) continue;
      out = reinterpret_cast<sockaddr_in *>(i->ifa_addr)->sin_addr;
      found = true;
      break;
    }
  }
  freeifaddrs(list);
  return found;
}

// Reads a (possibly compressed) DNS name at `pos` as "a.b.c", lower case.
// Advances `pos` past the name in the original position. False if malformed.
bool readName(const uint8_t *msg, size_t len, size_t &pos, std::string &name) {
  name.clear();
  size_t p = pos;
  bool jumped = false;
  for (int hops = 0; hops < 16; ++hops) {
    if (p >= len) return false;
    const uint8_t n = msg[p];
    if (n == 0) {
      if (!jumped) pos = p + 1;
      return true;
    }
    if ((n & 0xC0) == 0xC0) {
      if (p + 1 >= len) return false;
      if (!jumped) pos = p + 2;
      p = static_cast<size_t>((n & 0x3F) << 8 | msg[p + 1]);
      jumped = true;
      continue;
    }
    if (p + 1 + n > len) return false;
    if (!name.empty()) name += '.';
    for (size_t k = 0; k < n; ++k) name += static_cast<char>(std::tolower(msg[p + 1 + k]));
    p += 1 + n;
  }
  return false;
}

void putName(std::vector<uint8_t> &out, const std::string &name) {
  size_t start = 0;
  while (start <= name.size()) {
    const size_t dot = name.find('.', start);
    const size_t end = dot == std::string::npos ? name.size() : dot;
    out.push_back(static_cast<uint8_t>(end - start));
    out.insert(out.end(), name.begin() + static_cast<long>(start), name.begin() + static_cast<long>(end));
    if (dot == std::string::npos) break;
    start = dot + 1;
  }
  out.push_back(0);
}

void put16(std::vector<uint8_t> &out, uint16_t v) {
  out.push_back(static_cast<uint8_t>(v >> 8));
  out.push_back(static_cast<uint8_t>(v));
}

void put32(std::vector<uint8_t> &out, uint32_t v) {
  put16(out, static_cast<uint16_t>(v >> 16));
  put16(out, static_cast<uint16_t>(v));
}

// A response with one A record. Legacy unicast (the asker's port is not
// 5353) echoes the id and question and uses a short TTL (RFC 6762 6.7).
std::vector<uint8_t> buildAnswer(const std::string &name, in_addr ip, bool legacy, uint16_t id) {
  std::vector<uint8_t> out;
  put16(out, legacy ? id : 0);
  put16(out, 0x8400);  // response, authoritative
  put16(out, legacy ? 1 : 0);
  put16(out, 1);
  put16(out, 0);
  put16(out, 0);
  if (legacy) {
    putName(out, name);
    put16(out, kTypeA);
    put16(out, kClassIn);
  }
  putName(out, name);
  put16(out, kTypeA);
  put16(out, legacy ? kClassIn : static_cast<uint16_t>(0x8000 | kClassIn));  // cache-flush on multicast
  put32(out, legacy ? 10 : 120);
  put16(out, 4);
  const uint8_t *b = reinterpret_cast<const uint8_t *>(&ip.s_addr);
  out.insert(out.end(), b, b + 4);
  return out;
}

}  // namespace

bool MDNSClass::begin(const char *hostname) {
  end();
  if (!hostname || !*hostname) return false;
  name_ = hostname;
  for (char &c : name_) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  name_ += ".local";

  fd_ = socket(AF_INET, SOCK_DGRAM, 0);
  if (fd_ < 0) {
    std::perror("[kindle] mDNS socket");
    return false;
  }
  const int one = 1;
  setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
#ifdef SO_REUSEPORT
  setsockopt(fd_, SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one));
#endif
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(kPort);
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(fd_, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
    std::perror("[kindle] mDNS bind");
    close(fd_);
    fd_ = -1;
    return false;
  }
  ip_mreq group{};
  inet_pton(AF_INET, kGroup, &group.imr_multiaddr);
  group.imr_interface.s_addr = htonl(INADDR_ANY);
  if (setsockopt(fd_, IPPROTO_IP, IP_ADD_MEMBERSHIP, &group, sizeof(group)) != 0)
    std::perror("[kindle] mDNS multicast join (unicast queries still answered)");
  const unsigned char ttl = 255;
  setsockopt(fd_, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
  timeval tv{0, 500 * 1000};  // wake twice a second to notice end()
  setsockopt(fd_, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

  stop_ = false;
  thread_ = std::thread(&MDNSClass::run, this);
  std::fprintf(stderr, "[kindle] mDNS: answering %s\n", name_.c_str());
  return true;
}

void MDNSClass::end() {
  stop_ = true;
  if (thread_.joinable()) thread_.join();
  if (fd_ >= 0) {
    close(fd_);
    fd_ = -1;
  }
}

void MDNSClass::run() {
  sockaddr_in group{};
  group.sin_family = AF_INET;
  group.sin_port = htons(kPort);
  inet_pton(AF_INET, kGroup, &group.sin_addr);

  // Announce once, so caches pick the name up without asking.
  in_addr ip{};
  if (localAddress(ip)) {
    const auto msg = buildAnswer(name_, ip, false, 0);
    sendto(fd_, msg.data(), msg.size(), 0, reinterpret_cast<sockaddr *>(&group), sizeof(group));
  }

  uint8_t buf[1500];
  while (!stop_) {
    sockaddr_in from{};
    socklen_t fromLen = sizeof(from);
    const ssize_t n = recvfrom(fd_, buf, sizeof(buf), 0, reinterpret_cast<sockaddr *>(&from), &fromLen);
    if (n < 12) continue;  // timeout, error or too short
    const size_t len = static_cast<size_t>(n);
    const uint16_t id = static_cast<uint16_t>(buf[0] << 8 | buf[1]);
    const uint16_t flags = static_cast<uint16_t>(buf[2] << 8 | buf[3]);
    const uint16_t questions = static_cast<uint16_t>(buf[4] << 8 | buf[5]);
    if (flags & 0x8000) continue;  // a response, not a query
    size_t pos = 12;
    bool asked = false, unicastWanted = false;
    for (uint16_t q = 0; q < questions; ++q) {
      std::string qname;
      if (!readName(buf, len, pos, qname) || pos + 4 > len) break;
      const uint16_t type = static_cast<uint16_t>(buf[pos] << 8 | buf[pos + 1]);
      const uint16_t cls = static_cast<uint16_t>(buf[pos + 2] << 8 | buf[pos + 3]);
      pos += 4;
      if (qname == name_ && (type == kTypeA || type == kTypeAny) && (cls & 0x7FFF) == kClassIn) {
        asked = true;
        unicastWanted = unicastWanted || (cls & 0x8000);
      }
    }
    if (!asked || !localAddress(ip)) continue;
    const bool legacy = ntohs(from.sin_port) != kPort;
    const auto msg = buildAnswer(name_, ip, legacy, id);
    const sockaddr_in &to = (legacy || unicastWanted) ? from : group;
    sendto(fd_, msg.data(), msg.size(), 0, reinterpret_cast<const sockaddr *>(&to), sizeof(to));
  }
}
