#include "crsf_tx.h"

namespace {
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
    _rx_pos              = 0;
    _rx_exp              = 0;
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
        _stats.link.last_rx_ms     = millis();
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
