#pragma once

// Kindle: start-up log in RAM (issue #10).
//
// The launcher starts CrossPoint with stdout/stderr on a file in /tmp (tmpfs)
// and passes the real log in CPK_LOG_FILE (/mnt/us/crosspoint/crosspoint.log).
// On the Paperwhite 4 under the stock UI, start-up stopped on or right after a
// write to /mnt/us, and the log on /mnt/us then hid where. Once the first
// frame is shown, CrossPoint copies the start-up lines to the real log and
// writes there from then on. Without CPK_LOG_FILE (tests, PC runs) nothing
// changes.
namespace kindle_start_log {

// Called once, after the first frame. Safe to call when not configured.
void adoptMainLog();

}  // namespace kindle_start_log
