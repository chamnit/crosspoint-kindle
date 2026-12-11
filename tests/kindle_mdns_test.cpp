// Host test for KindleMdns.cpp: the responder answers an A query for
// "crosspoint.local" (sent as a legacy unicast query, as `dig -p 5353` does)
// with this machine's IPv4 address, and ignores other names.
//   g++ -std=c++17 -pthread -Isrc tests/kindle_mdns_test.cpp src/KindleMdns.cpp -o /tmp/kmt && /tmp/kmt
#include "ESPmDNS.h"

#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

MDNSClass MDNS;

static std::vector<uint8_t> query(const char* host) {
  std::vector<uint8_t> q = {0x12, 0x34, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0};
  std::string h = host;
  size_t start = 0;
  while (true) {
    const size_t dot = h.find('.', start);
    const std::string label = h.substr(start, dot == std::string::npos ? std::string::npos : dot - start);
    q.push_back(static_cast<uint8_t>(label.size()));
    q.insert(q.end(), label.begin(), label.end());
    if (dot == std::string::npos) break;
    start = dot + 1;
  }
  q.push_back(0);
  q.insert(q.end(), {0, 1, 0, 1});  // type A, class IN
  return q;
}

// Sends the query to 127.0.0.1:5353; returns the reply length (0 = none).
static ssize_t ask(const char* host, uint8_t* reply, size_t size) {
  const int s = socket(AF_INET, SOCK_DGRAM, 0);
  timeval tv{1, 0};
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons(5353);
  inet_pton(AF_INET, "127.0.0.1", &to.sin_addr);
  const auto q = query(host);
  sendto(s, q.data(), q.size(), 0, reinterpret_cast<sockaddr*>(&to), sizeof(to));
  const ssize_t n = recv(s, reply, size, 0);
  close(s);
  return n < 0 ? 0 : n;
}

int main() {
  if (!MDNS.begin("CrossPoint")) {
    std::puts("FAIL: begin");
    return 1;
  }
  usleep(200 * 1000);
  int failures = 0;
  uint8_t reply[512];
  const ssize_t n = ask("crosspoint.local", reply, sizeof(reply));
  // Legacy unicast reply: same id, response flag, 1 question, 1 answer, and
  // the answer ends with type A, rdlength 4 and the address.
  if (n < 16 || reply[0] != 0x12 || reply[1] != 0x34 || !(reply[2] & 0x80) || reply[5] != 1 || reply[7] != 1 ||
      reply[n - 6] != 0 || reply[n - 5] != 4) {
    std::printf("FAIL: no valid answer for crosspoint.local (%zd bytes)\n", n);
    ++failures;
  } else {
    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, reply + n - 4, ip, sizeof(ip));
    std::printf("crosspoint.local -> %s\n", ip);
  }
  if (ask("someoneelse.local", reply, sizeof(reply)) != 0) {
    std::puts("FAIL: answered another name");
    ++failures;
  }
  MDNS.end();
  std::puts(failures ? "FAILED" : "ALL PASS");
  return failures ? 1 : 0;
}
