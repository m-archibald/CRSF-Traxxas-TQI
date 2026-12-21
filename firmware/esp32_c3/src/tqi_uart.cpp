#include "tqi_uart.h"

namespace {
// CRC-8/SMBUS (poly 0x07, init 0x00) — matches STM8 firmware byte-for-byte
const uint8_t CRC8_LUT[256] = {
    0x00,0x07,0x0E,0x09,0x1C,0x1B,0x12,0x15,0x38,0x3F,0x36,0x31,0x24,0x23,0x2A,0x2D,
    0x70,0x77,0x7E,0x79,0x6C,0x6B,0x62,0x65,0x48,0x4F,0x46,0x41,0x54,0x53,0x5A,0x5D,
    0xE0,0xE7,0xEE,0xE9,0xFC,0xFB,0xF2,0xF5,0xD8,0xDF,0xD6,0xD1,0xC4,0xC3,0xCA,0xCD,
    0x90,0x97,0x9E,0x99,0x8C,0x8B,0x82,0x85,0xA8,0xAF,0xA6,0xA1,0xB4,0xB3,0xBA,0xBD,
    0xC7,0xC0,0xC9,0xCE,0xDB,0xDC,0xD5,0xD2,0xFF,0xF8,0xF1,0xF6,0xE3,0xE4,0xED,0xEA,
    0xB7,0xB0,0xB9,0xBE,0xAB,0xAC,0xA5,0xA2,0x8F,0x88,0x81,0x86,0x93,0x94,0x9D,0x9A,
    0x27,0x20,0x29,0x2E,0x3B,0x3C,0x35,0x32,0x1F,0x18,0x11,0x16,0x03,0x04,0x0D,0x0A,
    0x57,0x50,0x59,0x5E,0x4B,0x4C,0x45,0x42,0x6F,0x68,0x61,0x66,0x73,0x74,0x7D,0x7A,
    0x89,0x8E,0x87,0x80,0x95,0x92,0x9B,0x9C,0xB1,0xB6,0xBF,0xB8,0xAD,0xAA,0xA3,0xA4,
    0xF9,0xFE,0xF7,0xF0,0xE5,0xE2,0xEB,0xEC,0xC1,0xC6,0xCF,0xC8,0xDD,0xDA,0xD3,0xD4,
    0x69,0x6E,0x67,0x60,0x75,0x72,0x7B,0x7C,0x51,0x56,0x5F,0x58,0x4D,0x4A,0x43,0x44,
    0x19,0x1E,0x17,0x10,0x05,0x02,0x0B,0x0C,0x21,0x26,0x2F,0x28,0x3D,0x3A,0x33,0x34,
    0x4E,0x49,0x40,0x47,0x52,0x55,0x5C,0x5B,0x76,0x71,0x78,0x7F,0x6A,0x6D,0x64,0x63,
    0x3E,0x39,0x30,0x37,0x22,0x25,0x2C,0x2B,0x06,0x01,0x08,0x0F,0x1A,0x1D,0x14,0x13,
    0xAE,0xA9,0xA0,0xA7,0xB2,0xB5,0xBC,0xBB,0x96,0x91,0x98,0x9F,0x8A,0x8D,0x84,0x83,
    0xDE,0xD9,0xD0,0xD7,0xC2,0xC5,0xCC,0xCB,0xE6,0xE1,0xE8,0xEF,0xFA,0xFD,0xF4,0xF3
};

inline uint8_t crc8_step(uint8_t crc, uint8_t b) {
    return CRC8_LUT[static_cast<uint8_t>(crc ^ b)];
}
} // namespace

uint8_t TqiUart::crc8(const uint8_t *data, size_t len) {
    uint8_t c = 0;
    for (size_t i = 0; i < len; ++i) {
        c = crc8_step(c, data[i]);
    }
    return c;
}

TqiUart::TqiUart(HardwareSerial &serial) : _serial(serial) {}

void TqiUart::begin(int rx_pin, int tx_pin, uint32_t baud) {
    // Keep SWIM & NRST strictly Hi-Z until a SWIM flasher is implemented
    pinMode(TQI_PIN_SWIM, INPUT);
    pinMode(TQI_PIN_NRST, INPUT);

    _serial.setRxBufferSize(TQI_RX_BUFFER_BYTES);
    _serial.begin(baud, SERIAL_8N1, rx_pin, tx_pin);

    uint32_t now = millis();
    _rate_win_ms = now;
    _last_hb_ms  = now - TQI_HB_PERIOD_MS; // send first HB immediately in update()
}

bool TqiUart::isFresh(uint32_t max_age_ms) const {
    return (_stats.frames_ok > 0) && ((millis() - _last_telem_ms) <= max_age_ms);
}

bool TqiUart::takeAck(TqiAck &out) {
    if (!_ack_pending) return false;
    _ack_pending = false;
    out = _last_ack;
    return true;
}

bool TqiUart::takeInfoUpdated() {
    if (!_info_updated) return false;
    _info_updated = false;
    return true;
}

bool TqiUart::takeStatusUpdated() {
    if (!_status_updated) return false;
    _status_updated = false;
    return true;
}

void TqiUart::update() {
    // Drain the entire hardware/software RX buffer in one pass so we always hold the freshest sample
    uint8_t chunk[128];
    int avail = _serial.available();
    while (avail > 0) {
        int to_read = (avail > static_cast<int>(sizeof(chunk))) ? static_cast<int>(sizeof(chunk)) : avail;
        int n = _serial.readBytes(chunk, to_read);
        if (n <= 0) break;
        _stats.rx_bytes += static_cast<uint32_t>(n);
        for (int i = 0; i < n; ++i) {
            parseByte(chunk[i]);
        }
        avail = _serial.available();
    }

    uint32_t now = millis();

    // Update measured frame rate every 500 ms
    uint32_t dt = now - _rate_win_ms;
    if (dt >= 500) {
        _stats.telem_hz = (_rate_count * 1000.0f) / static_cast<float>(dt);
        _rate_count = 0;
        _rate_win_ms = now;
    }

    // 1 Hz heartbeat keepalive to STM8
    if (_hb_enabled && (now - _last_hb_ms >= TQI_HB_PERIOD_MS)) {
        sendHeartbeat();
        _last_hb_ms = now;
    }

    pumpSyncQueue(now);
}

void TqiUart::parseByte(uint8_t b) {
    switch (_rx_state) {
        case RX_SYNC1:
            if (b == TqiProto::SYNC1) _rx_state = RX_SYNC2;
            break;

        case RX_SYNC2:
            if (b == TqiProto::SYNC2) {
                _rx_state = RX_MSG_ID;
            } else if (b != TqiProto::SYNC1) {
                _rx_state = RX_SYNC1;
            }
            break;

        case RX_MSG_ID:
            _rx_id = b;
            _rx_crc = crc8_step(0, b);
            _rx_state = RX_LEN;
            break;

        case RX_LEN:
            _rx_len = b;
            _rx_crc = crc8_step(_rx_crc, b);
            _rx_idx = 0;
            if (_rx_len > MAX_PAYLOAD) {
                _rx_state = RX_SYNC1;
            } else if (_rx_len == 0) {
                _rx_state = RX_CRC;
            } else {
                _rx_state = RX_PAYLOAD;
            }
            break;

        case RX_PAYLOAD:
            _rx_buf[_rx_idx++] = b;
            _rx_crc = crc8_step(_rx_crc, b);
            if (_rx_idx >= _rx_len) {
                _rx_state = RX_CRC;
            }
            break;

        case RX_CRC:
            _rx_state = RX_SYNC1;
            if (b == _rx_crc) {
                handleFrame(_rx_id, _rx_buf, _rx_len);
            } else {
                _stats.crc_errors++;
            }
            break;
    }
}

void TqiUart::handleFrame(uint8_t id, const uint8_t *p, uint8_t len) {
    const uint32_t now = millis();

    switch (id) {
        case TqiProto::MSG_TELEMETRY: {
            if (len != 7) return;
            const uint8_t seq  = p[0];
            const uint8_t msbs = p[5];
            const uint8_t btns = p[6];

            if (_has_seq) {
                const uint8_t expected = static_cast<uint8_t>(_input.seq + 1);
                if (seq != expected) {
                    _stats.seq_drops += static_cast<uint8_t>(seq - expected);
                }
            } else {
                _has_seq = true;
            }

            _input.seq           = seq;
            _input.steering      = static_cast<uint16_t>(p[1] | ((msbs & 0x03) << 8));
            _input.throttle      = static_cast<uint16_t>(p[2] | (((msbs >> 2) & 0x03) << 8));
            _input.steering_trim = static_cast<uint16_t>(p[3] | (((msbs >> 4) & 0x03) << 8));
            _input.function_knob = static_cast<uint16_t>(p[4] | (((msbs >> 6) & 0x03) << 8));
            _input.rocker        = (btns & 0x01) != 0;
            _input.menu          = (btns & 0x02) != 0;
            _input.set           = (btns & 0x04) != 0;
            _input.stm_link_ok   = (btns & 0x08) != 0;

            _last_telem_ms = now;
            _stats.frames_ok++;
            _rate_count++;
            break;
        }

        case TqiProto::MSG_STATUS: {
            if (len != 13) return;
            _status.valid        = true;
            _status.fw_major     = p[0];
            _status.fw_minor     = p[1];
            _status.flags        = p[2];
            _status.green_duty   = p[3];
            _status.green_on_ms  = static_cast<uint16_t>(p[4] | (p[5] << 8));
            _status.green_off_ms = static_cast<uint16_t>(p[6] | (p[7] << 8));
            _status.red_duty     = p[8];
            _status.red_on_ms    = static_cast<uint16_t>(p[9] | (p[10] << 8));
            _status.red_off_ms   = static_cast<uint16_t>(p[11] | (p[12] << 8));
            _status.rx_ms        = now;
            _stats.status_ok++;
            _status_updated = true;
            break;
        }

        case TqiProto::MSG_ACK: {
            if (len != 2) return;
            _last_ack.cmd_id = p[0];
            _last_ack.status = p[1];
            _last_ack.rx_ms  = now;
            if (_sync_inflight && p[0] == _sync_cur.id) {
                _sync_inflight = false;
                if (p[1] == 0x00) {
                    _sync_ok++;
                } else {
                    _sync_errs++;
                }
            } else {
                _ack_pending = true;
            }
            break;
        }

        case TqiProto::MSG_INFO: {
            if (len != 16) return;
            _info.valid    = true;
            _info.fw_major = p[0];
            _info.fw_minor = p[1];
            _info.optbl    = p[2];
            _info.rst_sr   = p[3];
            memcpy(_info.uid, p + 4, 12);
            _info_updated = true;
            break;
        }

        default:
            break;
    }
}

void TqiUart::sendFrame(uint8_t id, const uint8_t *payload, uint8_t len) {
    uint8_t frame[5 + MAX_PAYLOAD];
    if (len > MAX_PAYLOAD) return;

    frame[0] = TqiProto::SYNC1;
    frame[1] = TqiProto::SYNC2;
    frame[2] = id;
    frame[3] = len;
    if (len > 0 && payload != nullptr) {
        memcpy(frame + 4, payload, len);
    }
    frame[4 + len] = crc8(frame + 2, 2 + len);
    _serial.write(frame, 5 + len);
}

void TqiUart::sendHeartbeat() {
    sendFrame(TqiProto::CMD_HEARTBEAT, nullptr, 0);
}

void TqiUart::setLed(uint8_t led_id, uint8_t duty_pct, uint16_t on_ms, uint16_t off_ms) {
    if (led_id > 1) return;
    if (duty_pct > 100) duty_pct = 100;
    const uint8_t p[6] = {
        led_id,
        duty_pct,
        static_cast<uint8_t>(on_ms & 0xFF),
        static_cast<uint8_t>(on_ms >> 8),
        static_cast<uint8_t>(off_ms & 0xFF),
        static_cast<uint8_t>(off_ms >> 8)
    };
    sendFrame(TqiProto::CMD_SET_LED, p, sizeof(p));
}

void TqiUart::setCyrf(bool enable) {
    const uint8_t p[1] = { static_cast<uint8_t>(enable ? 1 : 0) };
    sendFrame(TqiProto::CMD_SET_CYRF, p, 1);
}

void TqiUart::setMode(uint8_t rf_mode, uint8_t rx_num, uint8_t telem_div) {
    const uint8_t p[3] = { rf_mode, rx_num, telem_div ? telem_div : uint8_t(1) };
    sendFrame(TqiProto::CMD_SET_MODE, p, 3);
}

void TqiUart::setMix(uint8_t idx, uint8_t ch, uint8_t src, int8_t weight,
                     int8_t offset, int8_t expo, uint8_t op, uint8_t gate) {
    const uint8_t p[8] = {
        idx, ch, src,
        static_cast<uint8_t>(weight),
        static_cast<uint8_t>(offset),
        static_cast<uint8_t>(expo),
        op, gate
    };
    sendFrame(TqiProto::CMD_SET_MIX, p, sizeof(p));
}

void TqiUart::clearMixes() {
    sendFrame(TqiProto::CMD_CLEAR_MIXES, nullptr, 0);
}

void TqiUart::setExtInputs(const int16_t mpu[6]) {
    uint8_t p[12];
    for (int i = 0; i < 6; ++i) {
        p[i * 2]     = static_cast<uint8_t>(mpu[i] & 0xFF);
        p[i * 2 + 1] = static_cast<uint8_t>((static_cast<uint16_t>(mpu[i]) >> 8) & 0xFF);
    }
    sendFrame(TqiProto::CMD_SET_EXT_IN, p, sizeof(p));
}

void TqiUart::setBind(bool enable) {
    const uint8_t p[1] = { static_cast<uint8_t>(enable ? 1 : 0) };
    sendFrame(TqiProto::CMD_BIND, p, 1);
}

void TqiUart::setCal(uint16_t st_min, uint16_t st_mid, uint16_t st_max,
                     uint16_t th_fwd, uint16_t th_mid50, uint16_t th_mid70,
                     uint16_t th_rev, uint16_t th_window,
                     uint16_t tr_min, uint16_t tr_mid, uint16_t tr_max,
                     uint16_t fn_min, uint16_t fn_mid, uint16_t fn_max,
                     uint8_t st_db, uint8_t th_db, uint8_t tr_db, uint8_t fn_db) {
    const uint16_t vals[14] = {
        st_min, st_mid, st_max,
        th_fwd, th_mid50, th_mid70, th_rev, th_window,
        tr_min, tr_mid, tr_max,
        fn_min, fn_mid, fn_max
    };
    uint8_t p[32];
    for (int i = 0; i < 14; ++i) {
        p[i * 2]     = static_cast<uint8_t>(vals[i] & 0xFF);
        p[i * 2 + 1] = static_cast<uint8_t>((vals[i] >> 8) & 0xFF);
    }
    p[28] = st_db;
    p[29] = th_db;
    p[30] = tr_db;
    p[31] = fn_db;
    sendFrame(TqiProto::CMD_SET_CAL, p, sizeof(p));
}

void TqiUart::clearSyncQueue() {
    _sync_head     = 0;
    _sync_tail     = 0;
    _sync_count    = 0;
    _sync_inflight = false;
    _sync_retries  = 0;
}

void TqiUart::enqueueSync(uint8_t id, const uint8_t *payload, uint8_t len) {
    if (len > MAX_PAYLOAD) return;
    if (_sync_count >= SYNC_Q_DEPTH) {
        _sync_errs++;
        return;
    }
    SyncItem &it = _sync_q[_sync_tail];
    it.id = id;
    it.len = len;
    if (len > 0 && payload != nullptr) {
        memcpy(it.payload, payload, len);
    }
    _sync_tail = static_cast<uint8_t>((_sync_tail + 1) % SYNC_Q_DEPTH);
    _sync_count++;
}

void TqiUart::pumpSyncQueue(uint32_t now) {
    if (_sync_inflight) {
        if (now - _sync_sent_ms >= SYNC_ACK_MS) {
            if (_sync_retries < SYNC_RETRIES) {
                _sync_retries++;
                _sync_sent_ms = now;
                sendFrame(_sync_cur.id, _sync_cur.payload, _sync_cur.len);
            } else {
                _sync_errs++;
                _sync_inflight = false;
            }
        }
        return;
    }
    if (_sync_count == 0) return;

    _sync_cur = _sync_q[_sync_head];
    _sync_head = static_cast<uint8_t>((_sync_head + 1) % SYNC_Q_DEPTH);
    _sync_count--;
    _sync_inflight = true;
    _sync_retries  = 0;
    _sync_sent_ms  = now;
    sendFrame(_sync_cur.id, _sync_cur.payload, _sync_cur.len);
}

void TqiUart::queueMode(uint8_t rf_mode, uint8_t rx_num, uint8_t telem_div) {
    const uint8_t p[3] = { rf_mode, rx_num, telem_div ? telem_div : uint8_t(1) };
    enqueueSync(TqiProto::CMD_SET_MODE, p, 3);
}

void TqiUart::queueMix(uint8_t idx, uint8_t ch, uint8_t src, int8_t weight,
                       int8_t offset, int8_t expo, uint8_t op, uint8_t gate) {
    const uint8_t p[8] = {
        idx, ch, src,
        static_cast<uint8_t>(weight),
        static_cast<uint8_t>(offset),
        static_cast<uint8_t>(expo),
        op, gate
    };
    enqueueSync(TqiProto::CMD_SET_MIX, p, sizeof(p));
}

void TqiUart::queueClearMixes() {
    enqueueSync(TqiProto::CMD_CLEAR_MIXES, nullptr, 0);
}

void TqiUart::queueCal(uint16_t st_min, uint16_t st_mid, uint16_t st_max,
                       uint16_t th_fwd, uint16_t th_mid50, uint16_t th_mid70,
                       uint16_t th_rev, uint16_t th_window,
                       uint16_t tr_min, uint16_t tr_mid, uint16_t tr_max,
                       uint16_t fn_min, uint16_t fn_mid, uint16_t fn_max,
                       uint8_t st_db, uint8_t th_db, uint8_t tr_db, uint8_t fn_db) {
    const uint16_t vals[14] = {
        st_min, st_mid, st_max,
        th_fwd, th_mid50, th_mid70, th_rev, th_window,
        tr_min, tr_mid, tr_max,
        fn_min, fn_mid, fn_max
    };
    uint8_t p[32];
    for (int i = 0; i < 14; ++i) {
        p[i * 2]     = static_cast<uint8_t>(vals[i] & 0xFF);
        p[i * 2 + 1] = static_cast<uint8_t>((vals[i] >> 8) & 0xFF);
    }
    p[28] = st_db;
    p[29] = th_db;
    p[30] = tr_db;
    p[31] = fn_db;
    enqueueSync(TqiProto::CMD_SET_CAL, p, sizeof(p));
}

void TqiUart::requestInfo() {
    sendFrame(TqiProto::CMD_GET_INFO, nullptr, 0);
}

void TqiUart::requestStatus() {
    sendFrame(TqiProto::CMD_GET_STATUS, nullptr, 0);
}

void TqiUart::enterBootloader() {
    sendFrame(TqiProto::CMD_ENTER_BOOT, TqiProto::BOOT_MAGIC, sizeof(TqiProto::BOOT_MAGIC));
}
