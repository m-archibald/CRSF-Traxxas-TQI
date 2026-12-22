#include "crsf_tx.h"
#include <ctype.h>
#include <string.h>

namespace {
bool strContainsCaseInsensitive(const char *hay, const char *needle) {
    if (!hay || !needle || !*needle) return false;
    for (const char *h = hay; *h; ++h) {
        const char *a = h;
        const char *b = needle;
        while (*a && *b && tolower(static_cast<unsigned char>(*a)) == tolower(static_cast<unsigned char>(*b))) {
            a++; b++;
        }
        if (!*b) return true;
    }
    return false;
}
uint8_t s_crc_lut[256];
bool    s_crc_ready = false;

void ensureCrcLut() {
    if (s_crc_ready) return;
    // CRC-8/DVB-S2 (polynomial 0xD5, init 0x00, non-reflected)
    for (int i = 0; i < 256; ++i) {
        uint8_t c = static_cast<uint8_t>(i);
        for (int b = 0; b < 8; ++b) {
            c = (c & 0x80) ? static_cast<uint8_t>((c << 1) ^ 0xD5) : static_cast<uint8_t>(c << 1);
        }
        s_crc_lut[i] = c;
    }
    s_crc_ready = true;
}
} // namespace

uint32_t CrsfTx::baudFromIndex(uint8_t idx) {
    switch (idx) {
        case CRSF_BAUD_115200: return 115200;
        case CRSF_BAUD_921600: return 921600;
        case CRSF_BAUD_400000:
        default:               return 400000;
    }
}

uint16_t CrsfTx::maxRateForBaud(uint32_t baud) {
    // 26 bytes * 10 bits = 260 bit-times/frame on full-duplex UART0:
    //   115200 -> ~443 fps max (cap 250 Hz for Lua/param headroom)
    //   400000 -> ~1538 fps max (allow 1000 Hz; 921600 recommended for 1000 Hz)
    //   921600 -> ~3544 fps max (allow 1000 Hz with ~72% headroom)
    if (baud <= 115200) return 250;
    return 1000;
}

uint8_t CrsfTx::crc8DvbS2(const uint8_t *data, size_t len) {
    ensureCrcLut();
    uint8_t c = 0;
    for (size_t i = 0; i < len; ++i) {
        c = s_crc_lut[static_cast<uint8_t>(c ^ data[i])];
    }
    return c;
}

uint16_t CrsfTx::txPowerMw(uint8_t idx) {
    static constexpr uint16_t MAP[9] = { 0, 10, 25, 100, 500, 1000, 2000, 250, 50 };
    return (idx < 9) ? MAP[idx] : 0;
}

uint16_t CrsfTx::normToCrsf(int16_t norm) {
    if (norm < -1000) norm = -1000;
    if (norm >  1000) norm =  1000;
    int32_t v;
    if (norm >= 0) {
        // 0 -> 992, +1000 -> 1811
        v = CrsfProto::CH_MID + (static_cast<int32_t>(norm) * 819 + 500) / 1000;
    } else {
        // 0 -> 992, -1000 -> 172
        v = CrsfProto::CH_MID + (static_cast<int32_t>(norm) * 820 - 500) / 1000;
    }
    if (v < CrsfProto::CH_MIN) v = CrsfProto::CH_MIN;
    if (v > CrsfProto::CH_MAX) v = CrsfProto::CH_MAX;
    return static_cast<uint16_t>(v);
}

void CrsfTx::packChannels(const uint16_t ch[16], uint8_t out22[22]) {
    uint32_t acc = 0;
    uint8_t  bits = 0;
    uint8_t  out_idx = 0;
    for (uint8_t i = 0; i < 16; ++i) {
        acc |= (static_cast<uint32_t>(ch[i] & 0x07FFu) << bits);
        bits += 11;
        while (bits >= 8) {
            out22[out_idx++] = static_cast<uint8_t>(acc & 0xFFu);
            acc >>= 8;
            bits -= 8;
        }
    }
}

CrsfTx::CrsfTx(HardwareSerial &serial) : _serial(serial) {}

void CrsfTx::begin(uint8_t baud_idx, uint16_t rate_hz, bool phase_lock, int rx_pin, int tx_pin) {
    ensureCrcLut();

    const uint32_t baud = baudFromIndex(baud_idx);
    if (rate_hz < 50) rate_hz = 50;
    const uint16_t max_rate = maxRateForBaud(baud);
    const uint16_t eff_rate = (rate_hz > max_rate) ? max_rate : rate_hz;

    _stats.phase_lock_en = phase_lock;
    if (!phase_lock) {
        _stats.sync_locked    = false;
        _stats.sync_offset_us = 0;
        _pending_adj_us       = 0;
    }

    // Avoid tearing down UART0 unnecessarily if already running with identical settings
    if (_stats.active && _stats.baud == baud && _stats.eff_rate_hz == eff_rate) {
        _stats.req_rate_hz = rate_hz;
        return;
    }

    if (_stats.active) {
        _serial.end();
    }

    _serial.setRxBufferSize(512);
    _serial.begin(baud, SERIAL_8N1, rx_pin, tx_pin);

    _stats.active           = true;
    _stats.baud             = baud;
    _stats.req_rate_hz      = rate_hz;
    _stats.eff_rate_hz      = eff_rate;
    _stats.sync_locked      = false;
    _stats.sync_interval_us = 0;
    _stats.sync_offset_us   = 0;
    _stats.tx_suppressed    = false;
    _period_us              = 1000000UL / eff_rate;
    _next_tx_us             = micros();
    _pending_adj_us         = 0;
    _rx_pos                 = 0;
    _rx_exp                 = 0;
}

void CrsfTx::end() {
    if (!_stats.active) return;
    _serial.end();
    pinMode(CRSF_PIN_TX, INPUT);
    pinMode(CRSF_PIN_RX, INPUT);
    _stats.active        = false;
    _stats.sync_locked   = false;
    _stats.tx_suppressed = false;
    _stats.link.valid    = false;
    _stats.batt.valid    = false;
    _stats.gps.valid     = false;
    _stats.att.valid     = false;
    _stats.fmode.valid   = false;
    _stats.vario.valid   = false;
    _stats.vario.alt_valid = false;
    _wifi_state            = ELRS_WIFI_IDLE;
    _rx_pos                = 0;
    _rx_exp                = 0;
}

void CrsfTx::sendExtFrame(uint8_t type, uint8_t dest, uint8_t orig,
                          const uint8_t *payload, uint8_t pay_len) {
    if (pay_len > CrsfProto::MAX_FRAME_LEN - 6) return;
    uint8_t frame[CrsfProto::MAX_FRAME_LEN];
    frame[0] = dest;
    frame[1] = static_cast<uint8_t>(4 + pay_len); // type + dest + orig + payload + crc
    frame[2] = type;
    frame[3] = dest;
    frame[4] = orig;
    if (payload && pay_len > 0) memcpy(frame + 5, payload, pay_len);
    const uint8_t crc_idx = static_cast<uint8_t>(5 + pay_len);
    frame[crc_idx] = crc8DvbS2(frame + 2, static_cast<size_t>(3 + pay_len));
    _serial.write(frame, static_cast<size_t>(crc_idx + 1));
    _stats.tx_frames++;
}

void CrsfTx::sendDevicePing() {
    sendExtFrame(CrsfProto::TYPE_DEVICE_PING, CrsfProto::SYNC_MODULE,
                 CrsfProto::SYNC_HANDSET, nullptr, 0);
}

void CrsfTx::sendParamRead(uint8_t param_idx, uint8_t chunk) {
    const uint8_t p[2] = { param_idx, chunk };
    sendExtFrame(CrsfProto::TYPE_PARAM_READ, CrsfProto::SYNC_MODULE,
                 CrsfProto::SYNC_HANDSET, p, 2);
}

void CrsfTx::sendParamWriteU8(uint8_t param_idx, uint8_t val) {
    const uint8_t p[2] = { param_idx, val };
    sendExtFrame(CrsfProto::TYPE_PARAM_WRITE, CrsfProto::SYNC_MODULE,
                 CrsfProto::SYNC_HANDSET, p, 2);
}

CrsfTx::ElrsWifiState CrsfTx::requestElrsWifi() {
    if (!_stats.active) {
        _wifi_state = ELRS_WIFI_INACTIVE;
        return _wifi_state;
    }
    _wifi_state     = ELRS_WIFI_PINGING;
    _wifi_param_cnt = 0;
    _wifi_scan_idx  = 1;
    _wifi_param_idx = 0;
    _wifi_step_ms   = millis();
    _wifi_tx_ms     = _wifi_step_ms;
    sendDevicePing();
    return _wifi_state;
}

const char *CrsfTx::elrsWifiStatusText() const {
    switch (_wifi_state) {
        case ELRS_WIFI_PINGING:    return "Pinging ELRS module (0x28)...";
        case ELRS_WIFI_SCANNING:   return "Scanning params for WiFi (0x2C)...";
        case ELRS_WIFI_TRIGGERING: return "Sending Enable WiFi command (0x2D)...";
        case ELRS_WIFI_SENT:       return "Enable WiFi sent (look for ExpressLRS TX AP)";
        case ELRS_WIFI_NOT_FOUND:  return "WiFi command param not found in ELRS menu";
        case ELRS_WIFI_TIMEOUT:    return (_stats.rx_frames == 0)
                                          ? "No reply (ELRS module disconnected?)"
                                          : "Timed out waiting for ELRS param reply";
        case ELRS_WIFI_INACTIVE:   return "CRSF inactive (select an ELRS model first)";
        default:                   return "Idle";
    }
}

void CrsfTx::tickElrsWifi(uint32_t now_ms) {
    if (_wifi_state == ELRS_WIFI_PINGING) {
        if (now_ms - _wifi_step_ms > 4000) {
            _wifi_state = ELRS_WIFI_TIMEOUT;
        } else if (now_ms - _wifi_tx_ms >= 500) {
            _wifi_tx_ms = now_ms;
            sendDevicePing();
        }
    } else if (_wifi_state == ELRS_WIFI_SCANNING) {
        if (now_ms - _wifi_step_ms > 8000) {
            _wifi_state = ELRS_WIFI_TIMEOUT;
        } else if (now_ms - _wifi_tx_ms >= 250) {
            _wifi_tx_ms = now_ms;
            sendParamRead(_wifi_scan_idx, 0);
        }
    } else if (_wifi_state == ELRS_WIFI_TRIGGERING) {
        if (now_ms - _wifi_step_ms > 3000) {
            _wifi_state = ELRS_WIFI_SENT; // many ELRS builds jump straight to AP without final status
        }
    }
}

void CrsfTx::sendRcFrame(const MixerOutputs &out) {
    uint16_t ch[16];
    for (uint8_t i = 0; i < 16; ++i) {
        ch[i] = (i < NUM_OUTPUT_CH) ? normToCrsf(out.ch_norm[i]) : CrsfProto::CH_MID;
    }

    uint8_t frame[CrsfProto::RC_FRAME_LEN];
    frame[0] = CrsfProto::SYNC_MODULE;
    frame[1] = 24; // type (1) + payload (22) + crc (1)
    frame[2] = CrsfProto::TYPE_RC_CHANNELS;
    packChannels(ch, frame + 3);
    frame[25] = crc8DvbS2(frame + 2, 23); // type + 22-byte payload

    _serial.write(frame, sizeof(frame));
    _stats.tx_frames++;
}

void CrsfTx::pollRx() {
    while (_serial.available() > 0) {
        uint8_t b = static_cast<uint8_t>(_serial.read());

        if (_rx_pos == 0) {
            if (b == CrsfProto::SYNC_HANDSET || b == CrsfProto::SYNC_FC || b == CrsfProto::SYNC_MODULE) {
                _rx_buf[_rx_pos++] = b;
            }
            continue;
        }

        if (_rx_pos == 1) {
            // Length byte covers type + payload + crc (valid: 2..62)
            if (b < 2 || b > (CrsfProto::MAX_FRAME_LEN - 2)) {
                _rx_pos = 0;
                continue;
            }
            _rx_buf[_rx_pos++] = b;
            _rx_exp = static_cast<uint8_t>(b + 2);
            continue;
        }

        _rx_buf[_rx_pos++] = b;
        if (_rx_pos >= _rx_exp) {
            const uint8_t crc_calc = crc8DvbS2(_rx_buf + 2, _rx_exp - 3);
            const uint8_t crc_rx   = _rx_buf[_rx_exp - 1];
            if (crc_calc == crc_rx) {
                handleRxFrame(_rx_buf, _rx_exp);
            } else {
                _stats.rx_crc_errors++;
            }
            _rx_pos = 0;
            _rx_exp = 0;
        }
    }
}

void CrsfTx::handleRxFrame(const uint8_t *frame, uint8_t len) {
    _stats.rx_frames++;
    const uint8_t type = frame[2];

    const uint32_t now_ms = millis();
    if (type == CrsfProto::TYPE_LINK_STATS && len >= 14) {
        const uint8_t *p = frame + 3;
        _stats.link.valid          = true;
        _stats.link.uplink_rssi_1  = p[0];
        _stats.link.uplink_rssi_2  = p[1];
        _stats.link.uplink_lq      = p[2];
        _stats.link.uplink_snr     = static_cast<int8_t>(p[3]);
        _stats.link.active_antenna = p[4];
        _stats.link.rf_mode        = p[5];
        _stats.link.tx_power       = p[6];
        _stats.link.downlink_rssi  = p[7];
        _stats.link.downlink_lq    = p[8];
        _stats.link.downlink_snr   = static_cast<int8_t>(p[9]);
        _stats.link.last_rx_ms     = now_ms;
    } else if (type == CrsfProto::TYPE_BATTERY && len >= 12) {
        const uint8_t *p = frame + 3;
        _stats.batt.valid         = true;
        _stats.batt.voltage_dv    = static_cast<uint16_t>((uint16_t(p[0]) << 8) | p[1]);
        _stats.batt.current_da    = static_cast<uint16_t>((uint16_t(p[2]) << 8) | p[3]);
        _stats.batt.capacity_mah  = (uint32_t(p[4]) << 16) | (uint32_t(p[5]) << 8) | p[6];
        _stats.batt.remaining_pct = p[7];
        _stats.batt.last_rx_ms    = now_ms;
    } else if (type == CrsfProto::TYPE_GPS && len >= 19) {
        const uint8_t *p = frame + 3;
        _stats.gps.valid        = true;
        _stats.gps.lat_e7       = static_cast<int32_t>((uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]);
        _stats.gps.lon_e7       = static_cast<int32_t>((uint32_t(p[4]) << 24) | (uint32_t(p[5]) << 16) | (uint32_t(p[6]) << 8) | p[7]);
        _stats.gps.speed_dkmh   = static_cast<uint16_t>((uint16_t(p[8]) << 8) | p[9]);
        _stats.gps.heading_cdeg = static_cast<uint16_t>((uint16_t(p[10]) << 8) | p[11]);
        const uint16_t alt_raw  = static_cast<uint16_t>((uint16_t(p[12]) << 8) | p[13]);
        _stats.gps.alt_m        = static_cast<int16_t>(int32_t(alt_raw) - 1000);
        _stats.gps.sats         = p[14];
        _stats.gps.last_rx_ms   = now_ms;
    } else if (type == CrsfProto::TYPE_ATTITUDE && len >= 10) {
        const uint8_t *p = frame + 3;
        const int16_t pitch_r = static_cast<int16_t>((uint16_t(p[0]) << 8) | p[1]);
        const int16_t roll_r  = static_cast<int16_t>((uint16_t(p[2]) << 8) | p[3]);
        const int16_t yaw_r   = static_cast<int16_t>((uint16_t(p[4]) << 8) | p[5]);
        // CRSF sends radians * 10000; convert to tenths of a degree (0.1 deg)
        constexpr float RAD10K_TO_DDEG = 57.2957795f / 1000.0f;
        _stats.att.valid      = true;
        _stats.att.pitch_ddeg = static_cast<int16_t>(pitch_r * RAD10K_TO_DDEG);
        _stats.att.roll_ddeg  = static_cast<int16_t>(roll_r  * RAD10K_TO_DDEG);
        _stats.att.yaw_ddeg   = static_cast<int16_t>(yaw_r   * RAD10K_TO_DDEG);
        _stats.att.last_rx_ms = now_ms;
    } else if (type == CrsfProto::TYPE_FLIGHT_MODE && len >= 5) {
        const uint8_t pay_len = static_cast<uint8_t>(len - 4);
        size_t n = 0;
        for (uint8_t i = 0; i < pay_len && n < sizeof(_stats.fmode.mode) - 1; ++i) {
            char c = static_cast<char>(frame[3 + i]);
            if (c == '\0') break;
            if (c >= 0x20 && c <= 0x7E) _stats.fmode.mode[n++] = c;
        }
        _stats.fmode.mode[n]    = '\0';
        _stats.fmode.valid      = (n > 0);
        _stats.fmode.last_rx_ms = now_ms;
    } else if (type == CrsfProto::TYPE_VARIO && len >= 6) {
        const uint8_t *p = frame + 3;
        _stats.vario.valid      = true;
        _stats.vario.vspeed_cms = static_cast<int16_t>((uint16_t(p[0]) << 8) | p[1]);
        _stats.vario.last_rx_ms = now_ms;
    } else if (type == CrsfProto::TYPE_BARO_ALT && len >= 6) {
        const uint8_t *p = frame + 3;
        const uint16_t raw = static_cast<uint16_t>((uint16_t(p[0]) << 8) | p[1]);
        // CRSF 0x09: MSB=0 -> (raw - 10000) decimeters; MSB=1 -> (raw & 0x7FFF) meters
        if (raw & 0x8000u) {
            _stats.vario.baro_alt_dm = static_cast<int16_t>(int32_t(raw & 0x7FFFu) * 10);
        } else {
            _stats.vario.baro_alt_dm = static_cast<int16_t>(int32_t(raw) - 10000);
        }
        _stats.vario.alt_valid   = true;
        _stats.vario.last_alt_ms = now_ms;
    } else if (type == CrsfProto::TYPE_DEVICE_INFO && len >= 20 &&
               frame[4] == CrsfProto::SYNC_MODULE && _wifi_state == ELRS_WIFI_PINGING) {
        // Tail bytes: [..., serial(4), hw(4), fw(4), field_count(1), param_ver(1), CRC(1)]
        const uint8_t field_cnt = frame[len - 3];
        if (field_cnt == 0) {
            _wifi_state = ELRS_WIFI_NOT_FOUND;
        } else {
            _wifi_param_cnt = field_cnt;
            _wifi_scan_idx  = 1;
            _wifi_state     = ELRS_WIFI_SCANNING;
            _wifi_step_ms   = now_ms;
            _wifi_tx_ms     = now_ms;
            sendParamRead(_wifi_scan_idx, 0);
        }
    } else if (type == CrsfProto::TYPE_PARAM_ENTRY && len >= 11 &&
               frame[4] == CrsfProto::SYNC_MODULE) {
        // [sync, len, 0x2B, dst, orig, param_idx, chunks_left, parent, type, name\0, ..., CRC]
        const uint8_t pidx = frame[5];
        const uint8_t ptype = frame[8] & 0x7Fu;
        char pname[28];
        size_t n = 0;
        uint8_t pos = 9;
        while (pos < len - 1 && frame[pos] != '\0' && n < sizeof(pname) - 1) {
            pname[n++] = static_cast<char>(frame[pos++]);
        }
        pname[n] = '\0';
        const uint8_t after_nul = (pos < len - 1) ? static_cast<uint8_t>(pos + 1) : 0;

        if (_wifi_state == ELRS_WIFI_SCANNING && pidx == _wifi_scan_idx) {
            if (ptype == CrsfProto::PARAM_TYPE_CMD &&
                strContainsCaseInsensitive(pname, "wifi")) {
                _wifi_param_idx = pidx;
                _wifi_state     = ELRS_WIFI_TRIGGERING;
                _wifi_step_ms   = now_ms;
                _wifi_tx_ms     = now_ms;
                sendParamWriteU8(pidx, CrsfProto::CMD_CLICK);
            } else if (_wifi_scan_idx < _wifi_param_cnt) {
                _wifi_scan_idx++;
                _wifi_tx_ms = now_ms;
                sendParamRead(_wifi_scan_idx, 0);
            } else {
                _wifi_state = ELRS_WIFI_NOT_FOUND;
            }
        } else if (_wifi_state == ELRS_WIFI_TRIGGERING && pidx == _wifi_param_idx &&
                   after_nul > 0 && after_nul < len - 1) {
            const uint8_t status = frame[after_nul];
            if (status == CrsfProto::CMD_STATUS_CFM) {
                sendParamWriteU8(pidx, CrsfProto::CMD_CONFIRM);
                _wifi_state = ELRS_WIFI_SENT;
            } else if (status == 0x01 || status == 0x02 || status == 0x04) {
                _wifi_state = ELRS_WIFI_SENT;
            }
        }
    } else if (type == CrsfProto::TYPE_RADIO_ID && len >= 15 &&
               frame[5] == CrsfProto::SUBCMD_TIMING) {
        // EdgeTX OPENTX_SYNC / CRSFShot: big-endian 100 ns ticks
        const uint32_t int_100ns = (static_cast<uint32_t>(frame[6]) << 24) |
                                   (static_cast<uint32_t>(frame[7]) << 16) |
                                   (static_cast<uint32_t>(frame[8]) << 8)  |
                                   static_cast<uint32_t>(frame[9]);
        const int32_t off_100ns = static_cast<int32_t>(
                                   (static_cast<uint32_t>(frame[10]) << 24) |
                                   (static_cast<uint32_t>(frame[11]) << 16) |
                                   (static_cast<uint32_t>(frame[12]) << 8)  |
                                   static_cast<uint32_t>(frame[13]));
        const uint32_t interval_us = int_100ns / 10U;
        const int32_t  offset_us   = off_100ns / 10;

        // Guard against bogus intervals; keep within baud-safe ceiling
        const uint32_t min_period_us = 1000000UL / maxRateForBaud(_stats.baud);
        if (_stats.phase_lock_en && interval_us >= min_period_us && interval_us <= 25000U) {
            _stats.sync_locked      = true;
            _stats.sync_interval_us = interval_us;
            _stats.sync_offset_us   = offset_us;
            _last_sync_ms           = millis();
            _period_us              = interval_us;
            _stats.eff_rate_hz      = static_cast<uint16_t>(1000000UL / interval_us);

            // +offset = frame arrived too early -> delay next TX slightly
            // -offset = frame arrived too late  -> advance next TX slightly
            const int32_t max_adj = static_cast<int32_t>(interval_us / 2);
            int32_t adj = offset_us;
            if (adj >  max_adj) adj =  max_adj;
            if (adj < -max_adj) adj = -max_adj;
            _pending_adj_us = adj;
        }
    }
}

void CrsfTx::update(const MixerOutputs &out) {
    if (!_stats.active) return;

    pollRx();

    const uint32_t now_ms = millis();
    tickElrsWifi(now_ms);
    if (_stats.sync_locked && (now_ms - _last_sync_ms > 500)) {
        // Module stopped sending OPENTX_SYNC -> fall back to configured rate
        _stats.sync_locked = false;
        const uint16_t max_rate = maxRateForBaud(_stats.baud);
        const uint16_t eff_rate = (_stats.req_rate_hz > max_rate) ? max_rate : _stats.req_rate_hz;
        _stats.eff_rate_hz = eff_rate;
        _period_us         = 1000000UL / eff_rate;
        _pending_adj_us    = 0;
    }

    if (_stats.link.valid && (now_ms - _stats.link.last_rx_ms > 2000)) {
        _stats.link.valid = false;
    }
    if (_stats.batt.valid && (now_ms - _stats.batt.last_rx_ms > 5000)) {
        _stats.batt.valid = false;
    }
    if (_stats.gps.valid && (now_ms - _stats.gps.last_rx_ms > 5000)) {
        _stats.gps.valid = false;
    }
    if (_stats.att.valid && (now_ms - _stats.att.last_rx_ms > 2000)) {
        _stats.att.valid = false;
    }
    if (_stats.fmode.valid && (now_ms - _stats.fmode.last_rx_ms > 5000)) {
        _stats.fmode.valid = false;
    }
    if (_stats.vario.valid && (now_ms - _stats.vario.last_rx_ms > 3000)) {
        _stats.vario.valid = false;
    }
    if (_stats.vario.alt_valid && (now_ms - _stats.vario.last_alt_ms > 5000)) {
        _stats.vario.alt_valid = false;
    }

    _stats.tx_suppressed = out.tx_suppress;

    const uint32_t now_us = micros();
    if (static_cast<int32_t>(now_us - _next_tx_us) >= 0) {
        if (!out.tx_suppress) {
            sendRcFrame(out);
        }
        int32_t step_us = static_cast<int32_t>(_period_us) + _pending_adj_us;
        _pending_adj_us = 0;
        if (step_us < 500) step_us = 500;
        // Re-anchor cleanly if we ever fell behind by >1 period (e.g. heavy HTTP request)
        if (static_cast<int32_t>(now_us - _next_tx_us) > static_cast<int32_t>(_period_us)) {
            _next_tx_us = now_us + static_cast<uint32_t>(step_us);
        } else {
            _next_tx_us += static_cast<uint32_t>(step_us);
        }
    }
}
