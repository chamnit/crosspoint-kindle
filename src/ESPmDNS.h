#pragma once
// Kindle: a minimal mDNS responder (KindleMdns.cpp), replacing the
// simulator's no-op, so http://crosspoint.local/ reaches the file transfer
// page. It answers A queries for "<hostname>.local" with the Kindle's IPv4
// address on UDP 5353 (multicast 224.0.0.251), from a background thread,
// between begin() and end(). The launcher opens UDP 5353 in the firewall.
// Services (addService) are not advertised: browsers need only the name.

#include <atomic>
#include <string>
#include <thread>

class MDNSClass {
public:
  bool begin(const char *hostname);
  void end();
  void addService(const char *, const char *, int) {}
  ~MDNSClass() { end(); }

private:
  void run();
  std::string name_;  // "<hostname>.local", lower case
  std::thread thread_;
  std::atomic<bool> stop_{false};
  int fd_ = -1;
};
extern MDNSClass MDNS;
