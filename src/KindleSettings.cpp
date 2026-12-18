// Kindle one-time steps at start-up (called from the patched main.cpp right
// after the settings load). Each runs once, guarded by a marker file in the
// working folder (/mnt/us/crosspoint on the Kindle):
//
// .kindle-library-3  Rebuild the Library index once, so an index made by an
//                    earlier build picks up the current folder exclusions
//                    (Kindle system and jailbreak folders, dot files; see
//                    tools/build.py). Bump the number when they change.
// .kindle-defaults-1 Switch both page-turn gestures to "tap and swipe" and the
//                    reader menu to a tap. CrossPoint's defaults (swipe only)
//                    suit button devices. Later changes in Settings are kept.
//                    Page taps work even if the settings are reset later: the
//                    build patches gestureAllowsTap() to always allow them.

#include <cstdio>
#include <cstdlib>

#include "CrossPointSettings.h"
#include "LibraryBuilder.h"

static bool firstTime(const char* marker, const char* note) {
  if (FILE* f = std::fopen(marker, "r")) {
    std::fclose(f);
    return false;
  }
  if (FILE* f = std::fopen(marker, "w")) {
    std::fputs(note, f);
    std::fclose(f);
  }
  return true;
}

void kindleApplySettingsDefaultsOnce() {
  // The Library's Kindle exclusions changed (system folders instead of all
  // .txt/.md files): rebuild an index made by an earlier build.
  if (firstTime(".kindle-library-3", "Library rebuilt without Kindle system and jailbreak folders\n")) {
    std::fprintf(stderr, "[kindle] marking the library index for a rebuild\n");  // issue #10 trace
    library::markLibraryIndexDirty();
    std::fprintf(stderr, "[kindle] library index marked for rebuild\n");
  }
  // One front light, shared with the Kindle: every launch starts from the
  // Kindle's current level (CPK_KINDLE_LIGHT, 0..CPK_KINDLE_LIGHT_MAX, from
  // the launcher), and the launcher leaves CrossPoint's level in place at
  // exit. Unset afterwards so the restart after a wake keeps changes made in
  // CrossPoint. Not numeric (no front light: powerd has no flIntensity): skip.
  if (const char* level = std::getenv("CPK_KINDLE_LIGHT"); level && *level) {
    char* end = nullptr;
    const long l = std::strtol(level, &end, 10);
    long max = 24;
    if (const char* m = std::getenv("CPK_KINDLE_LIGHT_MAX"); m && std::strtol(m, nullptr, 10) > 0)
      max = std::strtol(m, nullptr, 10);
    if (end != level && l >= 0) {
      SETTINGS.frontlightOn = l > 0 ? 1 : 0;
      if (l > 0) {
        const long percent = (l * 100 + max / 2) / max;
        SETTINGS.frontlightBrightness = static_cast<uint8_t>(percent < 1 ? 1 : percent > 100 ? 100 : percent);
      }
      SETTINGS.saveToFile();
      std::fprintf(stderr, "[kindle] front light follows the Kindle: level %ld of %ld\n", l, max);
    }
    unsetenv("CPK_KINDLE_LIGHT");
  }
  static const char* const kMarker = ".kindle-defaults-1";  // in /mnt/us/crosspoint
  if (FILE* f = std::fopen(kMarker, "r")) {
    std::fclose(f);
    return;
  }
  SETTINGS.pageTurnGesture = CrossPointSettings::TAP_AND_SWIPE;
  SETTINGS.previousPageGesture = CrossPointSettings::TAP_AND_SWIPE;
  SETTINGS.showReaderMenu = CrossPointSettings::READER_MENU_TAP;
  std::fprintf(stderr, "[kindle] saving Kindle default settings\n");  // issue #10 trace
  SETTINGS.saveToFile();
  if (FILE* f = std::fopen(kMarker, "w")) {
    std::fputs("CrossPoint Kindle defaults applied (tap page turns)\n", f);
    std::fclose(f);
  }
  std::fprintf(stderr, "[kindle] applied Kindle default settings (tap page turns)\n");
}
