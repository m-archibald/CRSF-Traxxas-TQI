#pragma once

#include <Arduino.h>
#include <stdint.h>
#include <stddef.h>

/* ── STM8S207S8 SWIM Flasher via ESP32-C3 (UM0470 + RM0016) ─────────────── */
// Uses GPIO4 (SWIM, open-drain) & GPIO3 (NRST, open-drain).
// Pins are strictly returned to INPUT / Hi-Z whenever idle so ST-LINK can share the header.

struct SwimProbeInfo {
    bool     ok       = false;
    uint32_t sync_ns  = 0;     // measured 16 x f_SWIM sync pulse width (ns)
    uint8_t  swim_csr = 0;     // 0x7F80
    uint8_t  dm_csr2  = 0;     // 0x7F99
    uint8_t  rop      = 0;     // 0x4800 (0xAA = read-out protected)
    uint8_t  optbl    = 0;     // 0x487E (0x55 = ROM bootloader enabled)
    uint8_t  noptbl   = 0;     // 0x487F (0xAA = complement)
    uint8_t  uid[12]  = {0};   // 0x48CD..0x48D8
    const char *err   = "";
};

struct SwimFlashResult {
    bool     ok          = false;
    bool     verified    = false;
    uint32_t bytes       = 0;
    uint32_t blocks      = 0;
    uint32_t elapsed_ms  = 0;
    const char *err      = "";
};

class Stm8Swim {
public:
    static constexpr int      PIN_SWIM        = 4;       // GPIO4 <-> TQi Header Pin 5
    static constexpr int      PIN_NRST        = 3;       // GPIO3  -> TQi Header Pin 6
    static constexpr uint32_t FLASH_START     = 0x08000; // STM8S207S8 Flash base
    static constexpr uint32_t FLASH_SIZE      = 65536;   // 64 KB
    static constexpr uint16_t BLOCK_SIZE      = 128;     // 128 B/block

    // Release both pins to Hi-Z INPUT (safe idle state)
    void releasePins();

    // Pulse NRST LOW briefly then release to Hi-Z
    void hardwareReset(uint32_t hold_ms = 10);

    // Connect over SWIM, stall CPU, read ID/ROP/OPTBL/UID, then release
    SwimProbeInfo probe();

    // Connect over SWIM, stall CPU, read arbitrary address, release & reset
    bool dumpAddr(uint32_t addr, uint8_t *buf, size_t len);

    // Hot-attach WITHOUT resetting target (reads live running regs + PC)
    bool dumpLive(uint32_t addr, uint8_t *buf, size_t len, uint8_t dm_regs[10]);

    // Raw memory read via ROTF (up to arbitrary length, chunked <=255 B)
    bool readMem(uint32_t addr, uint8_t *buf, size_t len);

    // Parse Intel HEX (.ihx/.hex) or raw .bin file from LittleFS and flash + verify STM8S207S8
    SwimFlashResult flashFile(const char *path, bool is_hex);

    // Standalone Intel HEX line parser (public so unit/host checks match logic)
    static bool parseHexIntoImage(const char *text, size_t text_len,
                                  uint8_t *img, uint32_t img_size, uint32_t base_addr,
                                  uint32_t &min_off, uint32_t &max_off);

private:
    bool enterSwim(uint32_t &sync_cyc_out, bool with_reset = true);
    bool connectAndStall(uint32_t &sync_cyc_out);
    void exitSwimAndReset(uint32_t hold_ms = 10, bool do_reset = true);
    bool writeMem(uint32_t addr, const uint8_t *buf, size_t len);
    bool writeByte(uint32_t addr, uint8_t val);
    bool readByte(uint32_t addr, uint8_t &val);
    bool srst();

    bool flashUnlock();
    void flashLock();
    bool writeFlashBlock128(uint32_t addr, const uint8_t block[BLOCK_SIZE]);

    // Low-level UM0470 RZ bit primitives (called inside short critical sections)
    // Last bit before target ACK/data: do not sleep the full 2.5 us tail after releasing,
    // otherwise we can miss the target's immediate 0.25 us ACK pulse!
    void IRAM_ATTR txBit(uint8_t bit, bool wait_tail = true);
    bool IRAM_ATTR rxBit(uint8_t &bit, uint32_t timeout_cyc);
    bool IRAM_ATTR txHeader(uint8_t cmd3);
    bool IRAM_ATTR txDataByte(uint8_t b);
    bool IRAM_ATTR rxDataByte(uint8_t &b);

    uint32_t _last_low_cyc = 0;
    uint32_t _dbg_lows[12] = {0};
    int      _dbg_low_n = 0;
    uint32_t _dbg_sync_ns = 0;
    uint8_t  _last_err_bit = 0;
    uint8_t  _last_err_stage = 0;
    uint8_t  _last_byte_raw = 0;
    uint8_t  _last_start_bit = 0;
    uint8_t  _last_par_bit = 0;
    uint32_t _short_cyc  = 80;    // 2 / f_SWIM (~0.25 us @ 8 MHz, 160 MHz CPU = 40 cyc; tuned from sync)
    uint32_t _long_cyc   = 800;   // 20 / f_SWIM (~2.50 us)
    uint32_t _thresh_cyc = 400;   // 10 / f_SWIM (~1.25 us threshold)
    uint32_t _wait_cyc   = 4800;  // ~30 us bit timeout
    portMUX_TYPE _mux    = portMUX_INITIALIZER_UNLOCKED;
};
