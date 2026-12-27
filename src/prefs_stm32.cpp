// Preferences in internal flash (STM32WLE5 only, see prefs.h). The settings
// namespace lives in the last two 2 KB flash pages, written in turn: a save goes
// to the older page (data first, header last), so a reset mid-write keeps the
// previous settings. The build keeps code out of those pages (platformio.ini:
// board_upload.maximum_size). Other namespaces are kept in RAM only (the update
// state, which this board doesn't use).
#include "prefs.h"
#if PLAT_STM32

static const uint32_t PAGE_SIZE = 2048;
static const uint32_t PAGE_A = 126, PAGE_B = 127;  // of 128 in the 256 KB flash
static const uint32_t MAGIC = 0x31504846;          // "FHP1"

struct Header {
  uint32_t magic;
  uint32_t seq;
  uint16_t len;
  uint16_t sum;   // 16-bit Fletcher of the data
  uint32_t nsum;  // ~seq, so an all-zero or half-written header never passes
};
static_assert(sizeof(Header) == 16, "header is two flash double words");

static inline const uint8_t* pageAddr(uint32_t page) { return (const uint8_t*)(FLASH_BASE + page * PAGE_SIZE); }

static uint16_t fletcher(const uint8_t* p, size_t n) {
  uint16_t a = 0, b = 0;
  while (n--) {
    a = (a + *p++) % 255;
    b = (b + a) % 255;
  }
  return (uint16_t)(b << 8 | a);
}

// The page's saved sequence number, or -1 when it holds nothing valid.
static int64_t pageSeq(uint32_t page) {
  const Header* h = (const Header*)pageAddr(page);
  if (h->magic != MAGIC || h->nsum != ~h->seq || h->len > PAGE_SIZE - sizeof(Header)) return -1;
  if (fletcher(pageAddr(page) + sizeof(Header), h->len) != h->sum) return -1;
  return h->seq;
}

static bool isSettings(const char* ns) { return !strcmp(ns, "fhtdma"); }

bool Preferences::begin(const char* ns, bool readOnly) {
  if (m_open) end();
  snprintf(m_path, sizeof(m_path), "%s", ns);
  m_len = 0;
  m_ro = readOnly;
  m_dirty = false;
  m_open = true;
  if (!isSettings(ns)) return true;
  int64_t a = pageSeq(PAGE_A), b = pageSeq(PAGE_B);
  if (a < 0 && b < 0) return true;
  uint32_t page = a >= b ? PAGE_A : PAGE_B;
  const Header* h = (const Header*)pageAddr(page);
  m_len = h->len > CAP ? CAP : h->len;
  memcpy(m_buf, pageAddr(page) + sizeof(Header), m_len);
  trimTorn();
  return true;
}

static bool program(uint32_t addr, const uint8_t* p, size_t n) {
  for (size_t o = 0; o < n; o += 8) {
    uint64_t dw = ~0ull;
    memcpy(&dw, p + o, n - o >= 8 ? 8 : n - o);
    if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, addr + o, dw) != HAL_OK) return false;
  }
  return true;
}

void Preferences::end() {
  if (m_open && !m_ro && m_dirty && isSettings(m_path)) {
    int64_t a = pageSeq(PAGE_A), b = pageSeq(PAGE_B);
    int64_t newest = a > b ? a : b;
    uint32_t page = a >= 0 && a >= b ? PAGE_B : PAGE_A;  // overwrite the older (or empty) page
    Header h = {MAGIC, (uint32_t)(newest + 1), (uint16_t)m_len, fletcher(m_buf, m_len), 0};
    h.nsum = ~h.seq;
    // The CPU stalls while a page erases (~20 ms): this node can miss a slot or two.
    HAL_FLASH_Unlock();
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_ALL_ERRORS);
    FLASH_EraseInitTypeDef er = {};
    er.TypeErase = FLASH_TYPEERASE_PAGES;
    er.Page = page;
    er.NbPages = 1;
    uint32_t bad = 0;
    uint32_t base = FLASH_BASE + page * PAGE_SIZE;
    if (HAL_FLASHEx_Erase(&er, &bad) == HAL_OK && program(base + sizeof(Header), m_buf, m_len))
      program(base, (const uint8_t*)&h, sizeof(h));  // header last: the page counts only once it is whole
    HAL_FLASH_Lock();
  }
  m_open = false;
  m_dirty = false;
}

#endif  // PLAT_STM32
