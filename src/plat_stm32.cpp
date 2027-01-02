// STM32WLE5 side of plat.h (Ebyte E77). Nothing here builds for the other processors.
#include "plat.h"
#if PLAT_STM32
#include "wdt.h"

// ---------------------------------------------------------------------------
// System clock. The STM32 core's default runs the CPU from the internal MSI
// oscillator, which is only good to about 1 %: far too loose for 120 ms slots.
// The E77 has the radio's 32 MHz reference on the chip's HSE input: a TCXO on
// newer modules (serial number 3202995 and up), a plain crystal on older ones.
// Run everything from it through the PLL: 32 / 2 * 6 / 2 = 48 MHz.
// Try the TCXO first, then the crystal, then fall back to MSI.

static uint8_t s_clk = 0;  // 1 = TCXO, 2 = crystal, 0 = MSI only

static bool clockFromHse(uint32_t hseState) {
  RCC_OscInitTypeDef osc = {};
  osc.OscillatorType = RCC_OSCILLATORTYPE_HSE | RCC_OSCILLATORTYPE_HSI;
  osc.HSEState = hseState;
  osc.HSEDiv = RCC_HSE_DIV1;
  osc.HSIState = RCC_HSI_ON;  // the terminal's LPUART runs from HSI (as in the core's default)
  osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  osc.PLL.PLLState = RCC_PLL_ON;
  osc.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  osc.PLL.PLLM = RCC_PLLM_DIV2;
  osc.PLL.PLLN = 6;
  osc.PLL.PLLP = RCC_PLLP_DIV2;
  osc.PLL.PLLR = RCC_PLLR_DIV2;
  osc.PLL.PLLQ = RCC_PLLQ_DIV2;
  if (HAL_RCC_OscConfig(&osc) != HAL_OK) return false;
  RCC_ClkInitTypeDef clk = {};
  clk.ClockType = RCC_CLOCKTYPE_HCLK3 | RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 |
                  RCC_CLOCKTYPE_PCLK2;
  clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
  clk.APB1CLKDivider = RCC_HCLK_DIV1;
  clk.APB2CLKDivider = RCC_HCLK_DIV1;
  clk.AHBCLK3Divider = RCC_SYSCLK_DIV1;
  return HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2) == HAL_OK;
}

static void clockFromMsi() {
  RCC_OscInitTypeDef osc = {};
  osc.OscillatorType = RCC_OSCILLATORTYPE_MSI | RCC_OSCILLATORTYPE_HSI | RCC_OSCILLATORTYPE_HSE;
  osc.HSEState = RCC_HSE_OFF;
  osc.HSIState = RCC_HSI_ON;
  osc.MSIState = RCC_MSI_ON;
  osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  osc.MSICalibrationValue = RCC_MSICALIBRATION_DEFAULT;
  osc.MSIClockRange = RCC_MSIRANGE_11;  // 48 MHz
  osc.PLL.PLLState = RCC_PLL_OFF;
  HAL_RCC_OscConfig(&osc);
  RCC_ClkInitTypeDef clk = {};
  clk.ClockType = RCC_CLOCKTYPE_HCLK3 | RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 |
                  RCC_CLOCKTYPE_PCLK2;
  clk.SYSCLKSource = RCC_SYSCLKSOURCE_MSI;
  clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
  clk.APB1CLKDivider = RCC_HCLK_DIV1;
  clk.APB2CLKDivider = RCC_HCLK_DIV1;
  clk.AHBCLK3Divider = RCC_SYSCLK_DIV1;
  HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_2);
}

// `bootloader` command: a word in a backup register (kept through a reset), then
// a reset. Here, before the clocks are touched, the reset is turned into a jump
// to the ROM bootloader, so it starts from as clean a state as after power-up.
static const uint32_t BOOTLOADER_MAGIC = 0xB007B007;
static const uint32_t SYSMEM_BASE = 0x1FFF0000;  // STM32WL system memory (AN2606)

static void jumpToBootloaderIfAsked() {
  __HAL_RCC_RTCAPB_CLK_ENABLE();
  if (TAMP->BKP0R != BOOTLOADER_MAGIC) return;
  HAL_PWR_EnableBkUpAccess();
  TAMP->BKP0R = 0;
  SysTick->CTRL = 0;
  SysTick->LOAD = 0;
  SysTick->VAL = 0;
  __set_MSP(*(volatile uint32_t*)SYSMEM_BASE);
  ((void (*)(void))(*(volatile uint32_t*)(SYSMEM_BASE + 4)))();
  for (;;) {}
}

extern "C" void SystemClock_Config(void) {
  jumpToBootloaderIfAsked();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
  // Start on MSI so a failed HSE attempt never leaves the CPU without a clock.
  clockFromMsi();
  if (clockFromHse(RCC_HSE_BYPASS_PWR)) {
    s_clk = 1;
    HAL_RCC_EnableCSS();  // should the 32 MHz clock ever stop, fall back to MSI instead of hanging
  } else {
    clockFromMsi();  // HSE off again before trying the other mode
    if (clockFromHse(RCC_HSE_ON)) {
      s_clk = 2;
      HAL_RCC_EnableCSS();
    } else {
      clockFromMsi();
    }
  }
  RCC_PeriphCLKInitTypeDef per = {};
  per.PeriphClockSelection = RCC_PERIPHCLK_LPUART1 | RCC_PERIPHCLK_USART1;
  per.Lpuart1ClockSelection = RCC_LPUART1CLKSOURCE_HSI;
  per.Usart1ClockSelection = RCC_USART1CLKSOURCE_HSI;
  HAL_RCCEx_PeriphCLKConfig(&per);
  SystemCoreClockUpdate();
}

// The clock security system's alarm (the 32 MHz clock stopped; the chip is
// already back on MSI). Without this the core's default handler would hang.
// The radio needs that clock too, so restart cleanly.
extern "C" void NMI_Handler(void) {
  HAL_RCC_NMI_IRQHandler();
  NVIC_SystemReset();
}

// ---------------------------------------------------------------------------
// Microsecond clock: TIM2, 32 bits at 1 MHz, widened to 64 bits in software
// (the same scheme as the nRF52840's TIMER3).

static volatile uint32_t s_hi = 0;    // wraps of the 32-bit counter (every 71.6 min)
static volatile uint32_t s_last = 0;  // last reading, to see a wrap

namespace plat {

void begin() {
  __HAL_RCC_TIM2_CLK_ENABLE();
  TIM2->CR1 = 0;
  TIM2->PSC = (HAL_RCC_GetPCLK1Freq() / 1000000) - 1;  // 48 MHz / 48 = 1 MHz
  TIM2->ARR = 0xFFFFFFFF;
  TIM2->CNT = 0;
  TIM2->EGR = TIM_EGR_UG;  // load the prescaler now
  TIM2->CR1 = TIM_CR1_CEN;
  // Keep the timer running while stopped in a debugger, and the watchdog too.
  // (DBGMCU is harmless without a debugger.)
}

uint64_t chipId() {
  uint32_t w0 = HAL_GetUIDw0(), w1 = HAL_GetUIDw1(), w2 = HAL_GetUIDw2();
  return ((uint64_t)(w2 ^ w1) << 32) | (w0 ^ (w1 >> 16));
}

void restart() { NVIC_SystemReset(); }

void enterBootloader() {
  __HAL_RCC_RTCAPB_CLK_ENABLE();
  HAL_PWR_EnableBkUpAccess();
  TAMP->BKP0R = BOOTLOADER_MAGIC;
  NVIC_SystemReset();
}

const char* clockSource() { return s_clk == 1 ? "TCXO" : s_clk == 2 ? "crystal" : "none (internal MSI)"; }

float tcxoVolts() { return s_clk == 2 ? 0.0f : 1.8f; }  // 1.8 V: what mLRS runs E77 modules at

void seedRandom() {
  uint64_t id = chipId();
  randomSeed((unsigned long)(id ^ (id >> 32) ^ (uint64_t)esp_timer_get_time() * 2654435761u));
}

static void (*s_setup)() = nullptr;
static void (*s_loop)() = nullptr;

static void mainTask(void*) {
  seedRandom();
  s_setup();
  for (;;) s_loop();
}

void startTasks(void (*setupFn)(), void (*loopFn)()) {
  s_setup = setupFn;
  s_loop = loopFn;
  // The setup and loop work: priority 1, like the Arduino loop task on the ESP32.
  xTaskCreate(mainTask, "main", 8192 / 4, nullptr, 1, nullptr);
  vTaskStartScheduler();
  for (;;) {}
}

}  // namespace plat

int64_t esp_timer_get_time() {
  uint32_t pm = __get_PRIMASK();
  __disable_irq();
  uint32_t lo = TIM2->CNT;
  if (lo < s_last) s_hi = s_hi + 1;
  s_last = lo;
  uint32_t hi = s_hi;
  __set_PRIMASK(pm);
  return (int64_t)(((uint64_t)hi << 32) | lo);
}

namespace wdt {
volatile uint8_t g_watched = 0, g_seen = 0;
}

// The C++ library's default terminate handler prints the exception's type and
// pulls in the symbol demangler (~25 KB of a 256 KB flash). Nothing here throws.
namespace __gnu_cxx {
void __verbose_terminate_handler() { abort(); }
}

#endif  // PLAT_STM32
