#pragma once
// The PlatformIO env this firmware was built for (platformio.ini), e.g. "heltec_v3".
// A firmware update file names the env it was built for, and a board only takes an
// update made for its own env (update.h). Keep this list in step with platformio.ini.
#if defined(FH_BOARD_ENV)
// set by the build
#elif defined(BOARD_HELTEC_V3)
#define FH_BOARD_ENV "heltec_v3"
#elif defined(BOARD_HELTEC_V2)
#define FH_BOARD_ENV "heltec_v2"
#elif defined(BOARD_TBEAM_SUPREME)
#define FH_BOARD_ENV "tbeam_supreme"
#elif defined(BOARD_TBEAM) && defined(TBEAM_SX1262) && defined(BAND_70CM_ONLY)
#define FH_BOARD_ENV "tbeam_sx1262_433"
#elif defined(BOARD_TBEAM) && defined(TBEAM_SX1262)
#define FH_BOARD_ENV "tbeam_sx1262"
#elif defined(BOARD_TBEAM) && defined(BAND_70CM_ONLY)
#define FH_BOARD_ENV "tbeam_433"
#elif defined(BOARD_TBEAM)
#define FH_BOARD_ENV "tbeam"
#elif defined(BOARD_XIAO_S3_WIO) && defined(XIAO_VOICE)
#define FH_BOARD_ENV "xiao_s3_wio_voice"
#elif defined(BOARD_XIAO_S3_WIO)
#define FH_BOARD_ENV "xiao_s3_wio"
#elif defined(BOARD_RAK4631)
#define FH_BOARD_ENV "rak4631"
#elif defined(BOARD_RAK3401_1W)
#define FH_BOARD_ENV "rak3401_1w"
#elif defined(BOARD_E77)
#define FH_BOARD_ENV "e77_400m"
#elif defined(BOARD_E22_ESP32)
#define FH_BOARD_ENV "e22_400m_esp32"
#else
#define FH_BOARD_ENV "lora32_v21"
#endif
