// Preferences over the internal flash file system (nRF52840 only, see prefs.h).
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
    // Drop a torn tail (power lost mid-write): keep whole records only.
    size_t o = 0;
    while (o < m_len) {
      size_t kl = m_buf[o];
      if (o + 1 + kl + 2 > m_len) break;
      size_t vl = m_buf[o + 1 + kl] | (size_t)m_buf[o + 2 + kl] << 8;
      if (o + 3 + kl + vl > m_len) break;
      o += 3 + kl + vl;
    }
    m_len = o;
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

int Preferences::find(const char* key) {
  size_t kl = strlen(key);
  size_t o = 0;
  while (o < m_len) {
    size_t rk = m_buf[o];
    size_t vl = m_buf[o + 1 + rk] | (size_t)m_buf[o + 2 + rk] << 8;
    if (rk == kl && !memcmp(m_buf + o + 1, key, kl)) return (int)o;
    o += 3 + rk + vl;
  }
  return -1;
}

bool Preferences::remove(const char* key) {
  if (!m_open || m_ro) return false;
  int o = find(key);
  if (o < 0) return false;
  size_t rk = m_buf[o];
  size_t vl = m_buf[o + 1 + rk] | (size_t)m_buf[o + 2 + rk] << 8;
  size_t rl = 3 + rk + vl;
  memmove(m_buf + o, m_buf + o + rl, m_len - o - rl);
  m_len -= rl;
  m_dirty = true;
  return true;
}

bool Preferences::clear() {
  if (!m_open || m_ro) return false;
  m_len = 0;
  m_dirty = true;
  return true;
}

bool Preferences::set(const char* key, const void* v, size_t len) {
  if (!m_open || m_ro) return false;
  size_t kl = strlen(key);
  if (kl > 15 || len > 512) return false;
  int o = find(key);
  if (o >= 0) {
    size_t vl = m_buf[o + 1 + kl] | (size_t)m_buf[o + 2 + kl] << 8;
    if (vl == len && !memcmp(m_buf + o + 3 + kl, v, len)) return true;  // unchanged: no flash write
    remove(key);
  }
  if (m_len + 3 + kl + len > CAP) return false;
  uint8_t* p = m_buf + m_len;
  p[0] = (uint8_t)kl;
  memcpy(p + 1, key, kl);
  p[1 + kl] = (uint8_t)len;
  p[2 + kl] = (uint8_t)(len >> 8);
  memcpy(p + 3 + kl, v, len);
  m_len += 3 + kl + len;
  m_dirty = true;
  return true;
}

size_t Preferences::getBytes(const char* key, void* buf, size_t max) {
  int o = m_open ? find(key) : -1;
  if (o < 0) return 0;
  size_t kl = m_buf[o];
  size_t vl = m_buf[o + 1 + kl] | (size_t)m_buf[o + 2 + kl] << 8;
  if (vl > max) return 0;
  memcpy(buf, m_buf + o + 3 + kl, vl);
  return vl;
}

size_t Preferences::getString(const char* key, char* buf, size_t max) {
  // Like the ESP32's: leaves buf alone when the key is missing or too long.
  int o = m_open ? find(key) : -1;
  if (o < 0 || !max) return 0;
  size_t kl = m_buf[o];
  size_t vl = m_buf[o + 1 + kl] | (size_t)m_buf[o + 2 + kl] << 8;
  if (vl > max) return 0;
  memcpy(buf, m_buf + o + 3 + kl, vl);
  buf[vl ? vl - 1 : 0] = 0;
  return vl;
}

#endif  // PLAT_NRF52
