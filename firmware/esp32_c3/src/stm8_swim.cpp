#include "stm8_swim.h"
#include <LittleFS.h>
#include <soc/gpio_struct.h>
#include <esp_cpu.h>
#include <string.h>
#include <stdlib.h>

namespace {
// UM0470 SWIM command codes (3-bit)
constexpr uint8_t SWIM_CMD_SRST = 0x00;
constexpr uint8_t SWIM_CMD_ROTF = 0x01;
constexpr uint8_t SWIM_CMD_WOTF = 0x02;

// STM8S207S8 registers (RM0016 / UM0470)
constexpr uint32_t REG_SWIM_CSR   = 0x007F80;
constexpr uint32_t REG_DM_CSR2    = 0x007F99;
constexpr uint32_t REG_OPT_ROP    = 0x004800;
constexpr uint32_t REG_OPT_BL     = 0x00487E;
constexpr uint32_t REG_OPT_NBL    = 0x00487F;
constexpr uint32_t REG_UID        = 0x0048CD;

constexpr uint32_t REG_FLASH_CR2   = 0x00505B;
constexpr uint32_t REG_FLASH_NCR2  = 0x00505C;
constexpr uint32_t REG_FLASH_IAPSR = 0x00505F;
constexpr uint32_t REG_FLASH_PUKR  = 0x005062;

constexpr uint8_t  FLASH_CR2_PRG   = 0x01; // Standard 128-byte block erase+program
constexpr uint8_t  FLASH_IAPSR_PUL = 0x02;
constexpr uint8_t  FLASH_IAPSR_EOP = 0x04;
constexpr uint8_t  FLASH_KEY1      = 0x56;
constexpr uint8_t  FLASH_KEY2      = 0xAE;

constexpr uint32_t MASK_SWIM = (1UL << Stm8Swim::PIN_SWIM);
constexpr uint32_t MASK_NRST = (1UL << Stm8Swim::PIN_NRST);

inline void IRAM_ATTR delayCycles(uint32_t cycles) {
    const uint32_t start = esp_cpu_get_ccount();
    while (static_cast<uint32_t>(esp_cpu_get_ccount() - start) < cycles) {
    }
}

inline void IRAM_ATTR swimDriveLow() {
    GPIO.out_w1tc.out_w1tc = MASK_SWIM;
    GPIO.enable_w1ts.enable_w1ts = MASK_SWIM;
}

inline void IRAM_ATTR swimRelease() {
    GPIO.enable_w1tc.enable_w1tc = MASK_SWIM;
}

inline bool IRAM_ATTR swimRead() {
    return (GPIO.in.val & MASK_SWIM) != 0;
}

inline void nrstDriveLow() {
    GPIO.out_w1tc.out_w1tc = MASK_NRST;
    GPIO.enable_w1ts.enable_w1ts = MASK_NRST;
}

inline void nrstRelease() {
    GPIO.enable_w1tc.enable_w1tc = MASK_NRST;
}

inline uint8_t evenParity8(uint8_t b) {
    b ^= (b >> 4);
    b ^= (b >> 2);
    b ^= (b >> 1);
    return b & 1;
}

inline int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

inline bool hexByte(const char *p, uint8_t &out) {
    int hi = hexNibble(p[0]);
    int lo = hexNibble(p[1]);
    if (hi < 0 || lo < 0) return false;
    out = static_cast<uint8_t>((hi << 4) | lo);
    return true;
}
} // namespace

void Stm8Swim::releasePins() {
    swimRelease();
    nrstRelease();
    pinMode(PIN_SWIM, INPUT);
    pinMode(PIN_NRST, INPUT);
}

void Stm8Swim::hardwareReset(uint32_t hold_ms) {
    pinMode(PIN_NRST, INPUT);
    nrstDriveLow();
    delay(hold_ms);
    nrstRelease();
    pinMode(PIN_NRST, INPUT);
}

void IRAM_ATTR Stm8Swim::txBit(uint8_t bit) {
    if (bit) {
        swimDriveLow();
        delayCycles(_short_cyc);
        swimRelease();
        delayCycles(_long_cyc);
    } else {
        swimDriveLow();
        delayCycles(_long_cyc);
        swimRelease();
        delayCycles(_short_cyc);
    }
}

bool IRAM_ATTR Stm8Swim::rxBit(uint8_t &bit, uint32_t timeout_cyc) {
    uint32_t t0 = esp_cpu_get_ccount();
    // Wait for falling edge (target pulls SWIM LOW)
    while (swimRead()) {
        if (static_cast<uint32_t>(esp_cpu_get_ccount() - t0) > timeout_cyc) {
            return false;
        }
    }
    uint32_t fall = esp_cpu_get_ccount();
    // Wait for rising edge (target releases SWIM HIGH)
    while (!swimRead()) {
        if (static_cast<uint32_t>(esp_cpu_get_ccount() - fall) > timeout_cyc) {
            return false;
        }
    }
    uint32_t low_cyc = static_cast<uint32_t>(esp_cpu_get_ccount() - fall);
    bit = (low_cyc < _thresh_cyc) ? 1 : 0;
    return true;
}

bool IRAM_ATTR Stm8Swim::txHeader(uint8_t cmd3) {
    uint8_t ack = 0;
    uint8_t p = evenParity8(cmd3 & 0x07);

    // Header frame (host -> target): start(0) + b2 b1 b0 + even_parity, then target ACK(1)/NACK(0)
    txBit(0);
    txBit((cmd3 >> 2) & 1);
    txBit((cmd3 >> 1) & 1);
    txBit(cmd3 & 1);
    txBit(p);
    if (!rxBit(ack, _wait_cyc)) return false;
    return ack == 1;
}

bool IRAM_ATTR Stm8Swim::txDataByte(uint8_t b) {
    uint8_t ack = 0;
    // Data frame (host -> target): start(0) + b7..b0 + even_parity, then target ACK(1)/NACK(0)
    txBit(0);
    for (int i = 7; i >= 0; --i) {
        txBit((b >> i) & 1);
    }
    txBit(evenParity8(b));
    if (!rxBit(ack, _wait_cyc)) return false;
    return ack == 1;
}

bool IRAM_ATTR Stm8Swim::rxDataByte(uint8_t &b) {
    uint8_t start = 0, bit = 0, par = 0;
    // Target -> host: start(1) + b7..b0 + even_parity, then host sends ACK(1)/NACK(0)
    if (!rxBit(start, _wait_cyc)) return false;
    uint8_t val = 0;
    for (int i = 7; i >= 0; --i) {
        if (!rxBit(bit, _wait_cyc)) return false;
        val = static_cast<uint8_t>((val << 1) | bit);
    }
    if (!rxBit(par, _wait_cyc)) return false;

    const bool ok = (start == 1) && (par == evenParity8(val));
    // Short pause before host ACK so line settles cleanly
    delayCycles(_short_cyc * 2);
    txBit(ok ? 1 : 0);
    if (ok) b = val;
    return ok;
}

bool Stm8Swim::enterSwim(uint32_t &sync_cyc_out) {
    pinMode(PIN_SWIM, INPUT_PULLUP);
    pinMode(PIN_NRST, INPUT);
    swimRelease();
    nrstDriveLow();
    delay(10);

    const uint32_t cpu_mhz = getCpuFrequencyMhz();
    const uint32_t cyc_per_us = cpu_mhz ? cpu_mhz : 160;

    portENTER_CRITICAL(&_mux);
    // UM0470 entry sequence:
    //  1) SWIM LOW for >= 16 us
    swimDriveLow();
    delayCycles(20 * cyc_per_us);

    //  2) 4 pulses @ 1 kHz (500 us H / 500 us L)
    for (int i = 0; i < 4; ++i) {
        swimRelease();
        delayCycles(500 * cyc_per_us);
        swimDriveLow();
        delayCycles(500 * cyc_per_us);
    }
    //  3) 4 pulses @ 2 kHz (250 us H / 250 us L)
    for (int i = 0; i < 4; ++i) {
        swimRelease();
        delayCycles(250 * cyc_per_us);
        swimDriveLow();
        delayCycles(250 * cyc_per_us);
    }
    swimRelease();

    //  4) Wait for target 16 / f_SWIM LOW sync pulse (~2 us @ 8 MHz HSI/2)
    uint32_t t0 = esp_cpu_get_ccount();
    const uint32_t timeout = 250 * cyc_per_us;
    while (swimRead()) {
        if (static_cast<uint32_t>(esp_cpu_get_ccount() - t0) > timeout) {
            portEXIT_CRITICAL(&_mux);
            return false;
        }
    }
    uint32_t fall = esp_cpu_get_ccount();
    while (!swimRead()) {
        if (static_cast<uint32_t>(esp_cpu_get_ccount() - fall) > timeout) {
            portEXIT_CRITICAL(&_mux);
            return false;
        }
    }
    uint32_t sync_cyc = static_cast<uint32_t>(esp_cpu_get_ccount() - fall);
    portEXIT_CRITICAL(&_mux);

    // Validate reasonable sync width (0.5 us .. 20 us covers 1..32 MHz HSI/2)
    const uint32_t min_sync = cyc_per_us / 2;
    const uint32_t max_sync = 20 * cyc_per_us;
    if (sync_cyc < min_sync || sync_cyc > max_sync) {
        return false;
    }

    // Tune low-speed SWIM bit timings straight from measured 16/f_SWIM pulse
    uint32_t t_cyc = sync_cyc / 16;
    if (t_cyc < 2) t_cyc = 2;
    _short_cyc  = t_cyc * 2;   // 2 / f_SWIM (~0.25 us)
    _long_cyc   = t_cyc * 20;  // 20 / f_SWIM (~2.50 us)
    _thresh_cyc = t_cyc * 10;  // 10 / f_SWIM (~1.25 us)
    _wait_cyc   = t_cyc * 240; // ~30 us
    sync_cyc_out = sync_cyc;

    delayMicroseconds(500);
    nrstRelease();
    delay(3);
    return true;
}

bool Stm8Swim::srst() {
    portENTER_CRITICAL(&_mux);
    bool ok = txHeader(SWIM_CMD_SRST);
    portEXIT_CRITICAL(&_mux);
    return ok;
}

bool Stm8Swim::readMem(uint32_t addr, uint8_t *buf, size_t len) {
    size_t off = 0;
    while (off < len) {
        const uint8_t n = static_cast<uint8_t>((len - off > 64) ? 64 : (len - off));
        const uint32_t a = addr + off;
        bool chunk_ok = false;

        for (int attempt = 0; attempt < 5 && !chunk_ok; ++attempt) {
            portENTER_CRITICAL(&_mux);
            bool ok = txHeader(SWIM_CMD_ROTF) &&
                      txDataByte(n) &&
                      txDataByte(static_cast<uint8_t>((a >> 16) & 0xFF)) &&
                      txDataByte(static_cast<uint8_t>((a >> 8) & 0xFF)) &&
                      txDataByte(static_cast<uint8_t>(a & 0xFF));
            if (ok) {
                for (uint8_t i = 0; i < n; ++i) {
                    if (!rxDataByte(buf[off + i])) { ok = false; break; }
                }
            }
            portEXIT_CRITICAL(&_mux);
            if (ok) chunk_ok = true;
            else delayMicroseconds(200);
        }
        if (!chunk_ok) return false;
        off += n;
    }
    return true;
}

bool Stm8Swim::writeMem(uint32_t addr, const uint8_t *buf, size_t len) {
    size_t off = 0;
    while (off < len) {
        const uint8_t n = static_cast<uint8_t>((len - off > 64) ? 64 : (len - off));
        const uint32_t a = addr + off;
        bool chunk_ok = false;

        for (int attempt = 0; attempt < 5 && !chunk_ok; ++attempt) {
            portENTER_CRITICAL(&_mux);
            bool ok = txHeader(SWIM_CMD_WOTF) &&
                      txDataByte(n) &&
                      txDataByte(static_cast<uint8_t>((a >> 16) & 0xFF)) &&
                      txDataByte(static_cast<uint8_t>((a >> 8) & 0xFF)) &&
                      txDataByte(static_cast<uint8_t>(a & 0xFF));
            if (ok) {
                for (uint8_t i = 0; i < n; ++i) {
                    if (!txDataByte(buf[off + i])) { ok = false; break; }
                }
            }
            portEXIT_CRITICAL(&_mux);
            if (ok) chunk_ok = true;
            else delayMicroseconds(200);
        }
        if (!chunk_ok) return false;
        off += n;
    }
    return true;
}

bool Stm8Swim::writeByte(uint32_t addr, uint8_t val) {
    return writeMem(addr, &val, 1);
}

bool Stm8Swim::readByte(uint32_t addr, uint8_t &val) {
    return readMem(addr, &val, 1);
}

bool Stm8Swim::connectAndStall(uint32_t &sync_cyc_out) {
    if (!enterSwim(sync_cyc_out)) {
        return false;
    }
    // Enable SWIM debug module (SAFE_MASK | SWIM_DM = 0xA0) and stall CPU (DM_CSR2.STALL = 0x08)
    if (!writeByte(REG_SWIM_CSR, 0xA0)) return false;
    delayMicroseconds(200);
    if (!writeByte(REG_DM_CSR2, 0x08)) return false;
    return true;
}

SwimProbeInfo Stm8Swim::probe() {
    SwimProbeInfo info;
    uint32_t sync_cyc = 0;
    if (!connectAndStall(sync_cyc)) {
        info.err = "No SWIM sync (check GPIO4/GPIO3 & optional 680-1k pull-up)";
        releasePins();
        return info;
    }
    const uint32_t cpu_mhz = getCpuFrequencyMhz();
    info.sync_ns = (cpu_mhz ? (sync_cyc * 1000UL) / cpu_mhz : 0);

    bool ok = readByte(REG_SWIM_CSR, info.swim_csr) &&
              readByte(REG_DM_CSR2, info.dm_csr2) &&
              readByte(REG_OPT_ROP, info.rop) &&
              readByte(REG_OPT_BL, info.optbl) &&
              readByte(REG_OPT_NBL, info.noptbl) &&
              readMem(REG_UID, info.uid, 12);

    releasePins();
    hardwareReset(5);

    if (!ok) {
        info.err = "SWIM ROTF read failed";
        return info;
    }
    info.ok = true;
    return info;
}

bool Stm8Swim::flashUnlock() {
    if (!writeByte(REG_FLASH_PUKR, FLASH_KEY1)) return false;
    if (!writeByte(REG_FLASH_PUKR, FLASH_KEY2)) return false;
    for (int i = 0; i < 20; ++i) {
        uint8_t iapsr = 0;
        if (readByte(REG_FLASH_IAPSR, iapsr) && (iapsr & FLASH_IAPSR_PUL)) {
            return true;
        }
        delay(1);
    }
    return false;
}

void Stm8Swim::flashLock() {
    uint8_t iapsr = 0;
    if (readByte(REG_FLASH_IAPSR, iapsr)) {
        writeByte(REG_FLASH_IAPSR, static_cast<uint8_t>(iapsr & ~FLASH_IAPSR_PUL));
    }
}

bool Stm8Swim::writeFlashBlock128(uint32_t addr, const uint8_t block[BLOCK_SIZE]) {
    if (!writeByte(REG_FLASH_CR2, FLASH_CR2_PRG)) return false;
    if (!writeByte(REG_FLASH_NCR2, static_cast<uint8_t>(~FLASH_CR2_PRG))) return false;

    // STM8S latches the 128-byte block buffer and auto-programs on the 128th byte
    if (!writeMem(addr, block, BLOCK_SIZE)) return false;

    // Poll EOP (typical ~6 ms for standard erase+program)
    for (int i = 0; i < 30; ++i) {
        uint8_t iapsr = 0;
        if (readByte(REG_FLASH_IAPSR, iapsr) && (iapsr & FLASH_IAPSR_EOP)) {
            return true;
        }
        delay(1);
    }
    return false;
}

bool Stm8Swim::parseHexIntoImage(const char *text, size_t text_len,
                                 uint8_t *img, uint32_t img_size, uint32_t base_addr,
                                 uint32_t &min_off, uint32_t &max_off) {
    uint32_t upper = 0;
    min_off = img_size;
    max_off = 0;
    bool got_eof = false;
    size_t pos = 0;

    while (pos < text_len) {
        while (pos < text_len && (text[pos] == '\r' || text[pos] == '\n' || text[pos] == ' ' || text[pos] == '\t')) {
            pos++;
        }
        if (pos >= text_len) break;
        if (text[pos] != ':') return false;
        pos++;

        size_t line_end = pos;
        while (line_end < text_len && text[line_end] != '\r' && text[line_end] != '\n') line_end++;
        const size_t hex_len = line_end - pos;
        if (hex_len < 10 || (hex_len & 1)) return false;

        uint8_t rec_len = 0, addr_hi = 0, addr_lo = 0, rec_type = 0, sum_byte = 0;
        if (!hexByte(text + pos, rec_len) ||
            !hexByte(text + pos + 2, addr_hi) ||
            !hexByte(text + pos + 4, addr_lo) ||
            !hexByte(text + pos + 6, rec_type)) {
            return false;
        }
        if (hex_len != static_cast<size_t>(rec_len + 5) * 2) return false;

        uint8_t csum = static_cast<uint8_t>(rec_len + addr_hi + addr_lo + rec_type);
        const uint32_t addr = upper + ((static_cast<uint32_t>(addr_hi) << 8) | addr_lo);

        for (uint8_t i = 0; i < rec_len; ++i) {
            uint8_t b = 0;
            if (!hexByte(text + pos + 8 + i * 2, b)) return false;
            csum = static_cast<uint8_t>(csum + b);
            if (rec_type == 0x00) {
                const uint32_t full = addr + i;
                if (full >= base_addr && full < base_addr + img_size) {
                    const uint32_t off = full - base_addr;
                    img[off] = b;
                    if (off < min_off) min_off = off;
                    if (off + 1 > max_off) max_off = off + 1;
                }
            }
        }
        if (!hexByte(text + pos + 8 + rec_len * 2, sum_byte)) return false;
        if (static_cast<uint8_t>(csum + sum_byte) != 0) return false;

        if (rec_type == 0x04 && rec_len == 2) {
            uint8_t uhi = 0, ulo = 0;
            hexByte(text + pos + 8, uhi);
            hexByte(text + pos + 10, ulo);
            upper = (static_cast<uint32_t>(uhi) << 24) | (static_cast<uint32_t>(ulo) << 16);
        } else if (rec_type == 0x02 && rec_len == 2) {
            uint8_t shi = 0, slo = 0;
            hexByte(text + pos + 8, shi);
            hexByte(text + pos + 10, slo);
            upper = ((static_cast<uint32_t>(shi) << 8) | slo) << 4;
        } else if (rec_type == 0x01) {
            got_eof = true;
            break;
        }
        pos = line_end;
    }

    return got_eof && (max_off > min_off);
}

SwimFlashResult Stm8Swim::flashFile(const char *path, bool is_hex) {
    SwimFlashResult res;
    const uint32_t t0 = millis();

    File f = LittleFS.open(path, "r");
    if (!f) {
        res.err = "Cannot open uploaded file";
        return res;
    }
    const size_t file_sz = f.size();
    if (file_sz == 0 || file_sz > (is_hex ? 220000U : FLASH_SIZE)) {
        f.close();
        res.err = "Uploaded file size invalid";
        return res;
    }

    uint8_t *img = static_cast<uint8_t *>(malloc(FLASH_SIZE));
    if (!img) {
        f.close();
        res.err = "Out of heap for 64 KB image";
        return res;
    }
    memset(img, 0x00, FLASH_SIZE); // STM8 erased Flash reads 0x00!

    uint32_t min_off = 0, max_off = 0;
    bool parse_ok = false;

    if (is_hex) {
        char *txt = static_cast<char *>(malloc(file_sz + 1));
        if (!txt) {
            f.close();
            free(img);
            res.err = "Out of heap for HEX buffer";
            return res;
        }
        size_t got = f.readBytes(txt, file_sz);
        txt[got] = '\0';
        f.close();
        parse_ok = parseHexIntoImage(txt, got, img, FLASH_SIZE, FLASH_START, min_off, max_off);
        free(txt);
    } else {
        size_t got = f.read(img, file_sz);
        f.close();
        min_off = 0;
        max_off = static_cast<uint32_t>(got);
        parse_ok = (got > 0);
    }

    if (!parse_ok || max_off <= min_off) {
        free(img);
        res.err = is_hex ? "Invalid Intel HEX file" : "Empty binary";
        return res;
    }

    const uint32_t blk_start = (min_off / BLOCK_SIZE) * BLOCK_SIZE;
    const uint32_t blk_end   = ((max_off + BLOCK_SIZE - 1) / BLOCK_SIZE) * BLOCK_SIZE;

    uint32_t sync_cyc = 0;
    if (!connectAndStall(sync_cyc)) {
        free(img);
        releasePins();
        res.err = "No SWIM sync (check GPIO4/GPIO3 wiring)";
        return res;
    }

    uint8_t rop = 0;
    if (!readByte(REG_OPT_ROP, rop) || rop == 0xAA) {
        free(img);
        releasePins();
        res.err = "STM8 is ROP-locked (0x4800=0xAA)";
        return res;
    }

    if (!flashUnlock()) {
        free(img);
        releasePins();
        res.err = "Flash unlock failed (PUL timeout)";
        return res;
    }

    uint8_t verify_buf[BLOCK_SIZE];
    uint32_t blocks_written = 0;
    bool ok = true;

    for (uint32_t off = blk_start; off < blk_end; off += BLOCK_SIZE) {
        if (!writeFlashBlock128(FLASH_START + off, img + off)) {
            res.err = "Block write failed (EOP timeout)";
            ok = false;
            break;
        }
        blocks_written++;
        yield(); // keep WDT happy during multi-second flashes
    }

    flashLock();

    if (ok) {
        res.verified = true;
        for (uint32_t off = blk_start; off < blk_end; off += BLOCK_SIZE) {
            if (!readMem(FLASH_START + off, verify_buf, BLOCK_SIZE) ||
                memcmp(verify_buf, img + off, BLOCK_SIZE) != 0) {
                res.verified = false;
                res.err = "Readback verify mismatch";
                ok = false;
                break;
            }
            yield();
        }
    }

    free(img);
    releasePins();
    hardwareReset(10);

    res.ok         = ok;
    res.bytes      = blk_end - blk_start;
    res.blocks     = blocks_written;
    res.elapsed_ms = millis() - t0;
    return res;
}
