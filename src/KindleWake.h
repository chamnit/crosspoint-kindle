#pragma once

// Kindle: wakes the main loop when the web server has work for it.
//
// The firmware's file transfer and Calibre screens ask the main loop not to
// pause (skipLoopDelay), and each pass calls handleClient() 80-500 times: on
// the ESP32 that is how requests get served quickly. This port's web server
// and WebSocket server already read the network on their own threads and only
// queue work for the main loop, so the spinning found nothing to do and cost
// 50-65% CPU (Kindle 7th gen log, issue #9). Instead the main loop waits for
// this notifier, input or a short timeout (HalGPIO.cpp kindleServerWait).
namespace kindle_wake {

// An eventfd that becomes readable after notify(); -1 if unavailable.
int fd();
// Called by the server threads after queueing a request or WebSocket event.
void notify();
// Clears the readable state before the main loop handles the queues.
void drain();
// Counts web servers (HTTP or WebSocket) that are running.
void serverStarted();
void serverStopped();
bool serverRunning();

}  // namespace kindle_wake
