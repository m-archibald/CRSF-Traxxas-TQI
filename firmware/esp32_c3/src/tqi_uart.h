#pragma once

#include <Arduino.h>
#include <stdint.h>

/* ── Pin assignments (matches images/esp32_c3_wiring_diagram.svg) ───────── */
static constexpr int TQI_PIN_UART_RX = 1;   // GPIO1  <- TQi Pin 2 TX3 (PD5)
static constexpr int TQI_PIN_UART_TX = 10;  // GPIO10 -> TQi Pin 3 RX3 (PD6)
static constexpr int TQI_PIN_SWIM    = 4;   // GPIO4  <-> TQi Pin 5 SWIM (kept Hi-Z)
static constexpr int TQI_PIN_NRST    = 3;   // GPIO3  -> TQi Pin 6 NRST (kept Hi-Z)

/* ── Link config (matches firmware/controller/protocol.md v2.0) ─────────── */
static constexpr uint32_t TQI_UART_BAUD       = 1000000;
static constexpr size_t   TQI_RX_BUFFER_BYTES = 4096;    // ~40 ms buffer @ 1 Mbit/s
static constexpr uint32_t TQI_HB_PERIOD_MS    = 1000;    // 1 Hz heartbeat to STM8
static constexpr uint32_t TQI_STALE_TIMEOUT_MS = 50;     // failsafe if no valid frame

/* ── Protocol IDs ───────────────────────────────────────────────────────── */
namespace TqiProto {
    static constexpr uint8_t SYNC1          = 0xAA;
    static constexpr uint8_t SYNC2          = 0x55;

    static constexpr uint8_t MSG_TELEMETRY  = 0x01;
    static constexpr uint8_t MSG_STATUS     = 0x02;
    static constexpr uint8_t CMD_SET_LED     = 0x10;
    static constexpr uint8_t CMD_SET_CYRF    = 0x11;
    static constexpr uint8_t CMD_GET_INFO    = 0x12;
    static constexpr uint8_t CMD_GET_STATUS  = 0x13;
    static constexpr uint8_t CMD_HEARTBEAT   = 0x14;
    static constexpr uint8_t CMD_SET_MODE    = 0x15; // [rf_mode, rx_num, telem_div]
    static constexpr uint8_t CMD_SET_MIX     = 0x16; // [idx, ch, src, weight, offset, expo, op, gate]
    static constexpr uint8_t CMD_CLEAR_MIXES = 0x17; // []
    static constexpr uint8_t CMD_SET_EXT_IN  = 0x18; // [6 x int16 LE: mpu_x..gz]
    static constexpr uint8_t CMD_BIND         = 0x19; // [enable: 0=cancel, 1=start]
    static constexpr uint8_t CMD_SET_CAL      = 0x1A; // [14 x uint16 LE + 4 x uint8 deadband]
    static constexpr uint8_t CMD_ENTER_BOOT   = 0x1F;
    static constexpr uint8_t MSG_ACK        = 0x80;
    static constexpr uint8_t MSG_INFO       = 0x81;

    static constexpr uint8_t BOOT_MAGIC[4]  = { 0xB0, 0x07, 0x5A, 0xA5 };
}

/* ── Decoded structs ────────────────────────────────────────────────────── */
struct TqiInput {
    uint8_t  seq           = 0;
    uint16_t steering      = 0;     // 0..1023 (PB0/AIN0)
    uint16_t throttle      = 0;     // 0..1023 (PB2/AIN2; 50/50~549, 70/30~751)
    uint16_t steering_trim = 0;     // 0..1023 (PB1/AIN1)
    uint16_t function_knob = 0;     // 0..1023 (PB3/AIN3)
    bool     rocker        = false; // PB6
    bool     menu          = false; // PA6
    bool     set           = false; // PB7
    bool     stm_link_ok   = false; // STM8 heartbeat watchdog status bit
};

struct TqiStatus {
    bool     valid         = false;
    uint8_t  fw_major      = 0;
    uint8_t  fw_minor      = 0;
    uint8_t  flags         = 0;     // bit0=cyrf, bit1=link_ok, bit2=G_on, bit3=R_on, bit4=optbl
    uint8_t  green_duty    = 0;
    uint16_t green_on_ms   = 0;
    uint16_t green_off_ms  = 0;
    uint8_t  red_duty      = 0;
    uint16_t red_on_ms     = 0;
    uint16_t red_off_ms    = 0;
    uint32_t rx_ms         = 0;

    bool cyrf_enabled() const { return (flags & 0x01) != 0; }
    bool link_ok()      const { return (flags & 0x02) != 0; }
    bool green_on_now() const { return (flags & 0x04) != 0; }
    bool red_on_now()   const { return (flags & 0x08) != 0; }
    bool optbl_en()     const { return (flags & 0x10) != 0; }
    bool binding()      const { return (flags & 0x20) != 0; }
    bool cyrf_ok()      const { return (flags & 0x40) != 0; }
};

struct TqiInfo {
    bool     valid    = false;
    uint8_t  fw_major = 0;
    uint8_t  fw_minor = 0;
    uint8_t  optbl    = 0;
    uint8_t  rst_sr   = 0;
    uint8_t  uid[12]  = {0};
};

struct TqiAck {
    uint8_t  cmd_id = 0;
    uint8_t  status = 0;
    uint32_t rx_ms  = 0;
};

struct TqiStats {
    uint32_t frames_ok   = 0;
    uint32_t seq_drops   = 0;
    uint32_t crc_errors  = 0;
    uint32_t status_ok   = 0;
    uint32_t rx_bytes    = 0;
    float    telem_hz    = 0.0f;
};

/* ── Driver class ───────────────────────────────────────────────────────── */
class TqiUart {
public:
    explicit TqiUart(HardwareSerial &serial = Serial1);

    void begin(int rx_pin = TQI_PIN_UART_RX, int tx_pin = TQI_PIN_UART_TX,
               uint32_t baud = TQI_UART_BAUD);

    // Drains all pending RX bytes (keeping only the latest telemetry) and sends 1 Hz HB.
    void update();

    bool isFresh(uint32_t max_age_ms = TQI_STALE_TIMEOUT_MS) const;
    const TqiInput  &input()  const { return _input; }
    const TqiStatus &status() const { return _status; }
    const TqiInfo   &info()   const { return _info; }
    const TqiStats  &stats()  const { return _stats; }

    bool takeAck(TqiAck &out);
    bool takeInfoUpdated();
    bool takeStatusUpdated();

    void setHeartbeatEnabled(bool enabled) { _hb_enabled = enabled; }
    bool heartbeatEnabled() const { return _hb_enabled; }

    void sendHeartbeat();
    void setLed(uint8_t led_id, uint8_t duty_pct, uint16_t on_ms = 0, uint16_t off_ms = 0);
    void setCyrf(bool enable);
    void setMode(uint8_t rf_mode, uint8_t rx_num, uint8_t telem_div);
    void setMix(uint8_t idx, uint8_t ch, uint8_t src, int8_t weight, int8_t offset, int8_t expo, uint8_t op, uint8_t gate);
    void clearMixes();
    void setExtInputs(const int16_t mpu[6]);
    void setBind(bool enable);
    void setCal(uint16_t st_min, uint16_t st_mid, uint16_t st_max,
                uint16_t th_fwd, uint16_t th_mid50, uint16_t th_mid70,
                uint16_t th_rev, uint16_t th_window,
                uint16_t tr_min, uint16_t tr_mid, uint16_t tr_max,
                uint16_t fn_min, uint16_t fn_mid, uint16_t fn_max,
                uint8_t st_db, uint8_t th_db, uint8_t tr_db, uint8_t fn_db);
    void requestInfo();
    void requestStatus();
    void enterBootloader();

    // Non-blocking ACK-paced config queue (prevents STM8 1-deep command drops)
    void clearSyncQueue();
    void queueMode(uint8_t rf_mode, uint8_t rx_num, uint8_t telem_div);
    void queueMix(uint8_t idx, uint8_t ch, uint8_t src, int8_t weight,
                  int8_t offset, int8_t expo, uint8_t op, uint8_t gate);
    void queueClearMixes();
    void queueCal(uint16_t st_min, uint16_t st_mid, uint16_t st_max,
                  uint16_t th_fwd, uint16_t th_mid50, uint16_t th_mid70,
                  uint16_t th_rev, uint16_t th_window,
                  uint16_t tr_min, uint16_t tr_mid, uint16_t tr_max,
                  uint16_t fn_min, uint16_t fn_mid, uint16_t fn_max,
                  uint8_t st_db, uint8_t th_db, uint8_t tr_db, uint8_t fn_db);

    bool     syncBusy() const { return _sync_inflight || _sync_count > 0; }
    uint8_t  syncPending() const { return static_cast<uint8_t>(_sync_count + (_sync_inflight ? 1 : 0)); }
    uint32_t syncOkCount() const { return _sync_ok; }
    uint32_t syncErrCount() const { return _sync_errs; }

    static uint8_t crc8(const uint8_t *data, size_t len);

private:
    enum RxState : uint8_t {
        RX_SYNC1 = 0,
        RX_SYNC2,
        RX_MSG_ID,
        RX_LEN,
        RX_PAYLOAD,
        RX_CRC
    };

    static constexpr uint8_t MAX_PAYLOAD   = 40;
    static constexpr uint8_t SYNC_Q_DEPTH  = 24;
    static constexpr uint32_t SYNC_ACK_MS  = 15;
    static constexpr uint8_t SYNC_RETRIES  = 2;

    struct SyncItem {
        uint8_t id;
        uint8_t len;
        uint8_t payload[MAX_PAYLOAD];
    };

    void parseByte(uint8_t b);
    void handleFrame(uint8_t id, const uint8_t *p, uint8_t len);
    void sendFrame(uint8_t id, const uint8_t *payload, uint8_t len);
    void enqueueSync(uint8_t id, const uint8_t *payload, uint8_t len);
    void pumpSyncQueue(uint32_t now);

    HardwareSerial &_serial;

    RxState  _rx_state = RX_SYNC1;
    uint8_t  _rx_id    = 0;
    uint8_t  _rx_len   = 0;
    uint8_t  _rx_idx   = 0;
    uint8_t  _rx_crc   = 0;
    uint8_t  _rx_buf[MAX_PAYLOAD] = {0};

    TqiInput  _input;
    TqiStatus _status;
    TqiInfo   _info;
    TqiAck    _last_ack;
    TqiStats  _stats;

    bool     _has_seq        = false;
    bool     _ack_pending    = false;
    bool     _info_updated   = false;
    bool     _status_updated = false;
    bool     _hb_enabled     = true;

    uint32_t _last_telem_ms  = 0;
    uint32_t _last_hb_ms     = 0;
    uint32_t _rate_win_ms    = 0;
    uint32_t _rate_count     = 0;

    SyncItem _sync_q[SYNC_Q_DEPTH]{};
    uint8_t  _sync_head      = 0;
    uint8_t  _sync_tail      = 0;
    uint8_t  _sync_count     = 0;
    bool     _sync_inflight  = false;
    SyncItem _sync_cur{};
    uint32_t _sync_sent_ms   = 0;
    uint8_t  _sync_retries   = 0;
    uint32_t _sync_ok        = 0;
    uint32_t _sync_errs      = 0;
};
