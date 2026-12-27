// Preferences over the internal flash file system (nRF52840 only, see prefs.h).
// The record handling shared with the STM32 is in prefs_common.cpp.
#include "prefs.h"
#if PLAT_NRF52
#include <Adafruit_LittleFS.h>
#include <InternalFileSystem.h>

using namespace Adafruit_LittleFS_Namespace;

static bool s_fsOk = false;

static bool fsBegin() {
  if (!s_fsOk) s_fsOk = InternalFS.begin();  // formats an empty or broken file system
  return s_fsOk;
}

bool Preferences::begin(const char* ns, bool readOnly) {
  if (m_open) end();
  snprintf(m_path, sizeof(m_path), "/p_%s", ns);
  m_len = 0;
  m_ro = readOnly;
  m_dirty = false;
  m_open = true;
  if (!fsBegin()) return false;
  File f(InternalFS);
  if (f.open(m_path, FILE_O_READ)) {
    int n = f.read(m_buf, CAP);
    f.close();
    m_len = n > 0 ? (size_t)n : 0;
    trimTorn();
  }
  return true;
}

void Preferences::end() {
  if (m_open && !m_ro && m_dirty && fsBegin()) {
    // Write a new file, then swap it in, so a reset mid-write keeps the old settings.
    char tmp[28];
    snprintf(tmp, sizeof(tmp), "%s.n", m_path);
    InternalFS.remove(tmp);
    File f(InternalFS);
    if (f.open(tmp, FILE_O_WRITE)) {
      size_t w = f.write(m_buf, m_len);
      f.close();
      if (w == m_len) {
        InternalFS.remove(m_path);
        InternalFS.rename(tmp, m_path);
      }
    }
  }
  m_open = false;
  m_dirty = false;
}

#endif  // PLAT_NRF52
