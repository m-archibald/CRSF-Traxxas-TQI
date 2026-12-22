#pragma once

#include <Arduino.h>
#include <stdint.h>
#include "model_store.h"

/* ── EdgeTX Internal Module CRSF Pinout (ESP32-C3 SuperMini) ────────────── */
// Native USB-C CDC uses `Serial` (HWCDC), leaving `Serial0` (UART0) free.
static constexpr int CRSF_PIN_TX = 21;  // GPIO21 (U0TXD) -> RF module RX
static constexpr int CRSF_PIN_RX = 20;  // GPIO20 (U0RXD) <- RF module TX (telemetry)

/* ── CRSF Protocol Constants (EdgeTX Handset -> Module) ─────────────────── */
namespace CrsfProto {
    static constexpr uint8_t SYNC_MODULE      = 0xEE; // EdgeTX handset-to-module address
    static constexpr uint8_t SYNC_FC          = 0xC8; // Standard FC / telemetry sync
    static constexpr uint8_t SYNC_HANDSET     = 0xEA; // Telemetry addressed to handset

    static constexpr uint8_t TYPE_GPS         = 0x02;
    static constexpr uint8_t TYPE_VARIO       = 0x07;
    static constexpr uint8_t TYPE_BATTERY     = 0x08;
    static constexpr uint8_t TYPE_BARO_ALT    = 0x09;
    static constexpr uint8_t TYPE_LINK_STATS  = 0x14;
    static constexpr uint8_t TYPE_RC_CHANNELS = 0x16;
    static constexpr uint8_t TYPE_ATTITUDE    = 0x1E;
    static constexpr uint8_t TYPE_FLIGHT_MODE = 0x21;
    static constexpr uint8_t TYPE_DEVICE_PING = 0x28;
    static constexpr uint8_t TYPE_DEVICE_INFO = 0x29;
    static constexpr uint8_t TYPE_PARAM_ENTRY = 0x2B;
    static constexpr uint8_t TYPE_PARAM_READ  = 0x2C;
    static constexpr uint8_t TYPE_PARAM_WRITE = 0x2D;
    static constexpr uint8_t TYPE_RADIO_ID    = 0x3A;
    static constexpr uint8_t SUBCMD_TIMING    = 0x10; // OPENTX_SYNC / CRSFShot
    static constexpr uint8_t PARAM_TYPE_CMD   = 0x0D; // CRSF command field
    static constexpr uint8_t CMD_CLICK        = 0x01; // ELRS command start
    static constexpr uint8_t CMD_STATUS_CFM   = 0x03; // Confirmation needed
    static constexpr uint8_t CMD_CONFIRM      = 0x04; // Confirm execution

    static constexpr uint8_t RC_FRAME_LEN     = 26;   // [0xEE, 24, 0x16, 22B payload, CRC8]
    static constexpr uint8_t RC_PAYLOAD_LEN   = 22;   // 16 x 11-bit channels LSB-first
    static constexpr uint8_t MAX_FRAME_LEN    = 64;

    static constexpr uint16_t CH_MIN          = 172;  // -100% (988 us equivalent)
    static constexpr uint16_t CH_MID          = 992;  //    0% (1500 us equivalent)
    static constexpr uint16_t CH_MAX          = 1811; // +100% (2012 us equivalent)
}

/* ── Configurable baud rate presets (EdgeTX spec) ───────────────────────── */
enum CrsfBaudIdx : uint8_t {
    CRSF_BAUD_115200 = 0,
    CRSF_BAUD_400000 = 1,
    CRSF_BAUD_921600 = 2,
};

struct CrsfLinkStats {
    bool     valid          = false;
    uint8_t  uplink_rssi_1  = 0;  // -dBm (e.g. 60 -> -60 dBm)
    uint8_t  uplink_rssi_2  = 0;
    uint8_t  uplink_lq      = 0;  // 0..100 %
    int8_t   uplink_snr     = 0;  // dB
    uint8_t  active_antenna = 0;
    uint8_t  rf_mode        = 0;
    uint8_t  tx_power       = 0;
    uint8_t  downlink_rssi  = 0;
    uint8_t  downlink_lq    = 0;
    int8_t   downlink_snr   = 0;
    uint32_t last_rx_ms     = 0;
};

struct CrsfBatt {
    bool     valid         = false;
    uint16_t voltage_dv    = 0;   // 0.1 V (e.g. 164 -> 16.4 V)
    uint16_t current_da    = 0;   // 0.1 A (e.g. 142 -> 14.2 A)
    uint32_t capacity_mah  = 0;   // 24-bit mAh consumed
    uint8_t  remaining_pct = 0;   // 0..100 %
    uint32_t last_rx_ms    = 0;
};

struct CrsfGps {
    bool     valid         = false;
    int32_t  lat_e7        = 0;   // degrees * 1e7
    int32_t  lon_e7        = 0;   // degrees * 1e7
    uint16_t speed_dkmh    = 0;   // 0.1 km/h
    uint16_t heading_cdeg  = 0;   // 0.01 deg (0..35999)
    int16_t  alt_m         = 0;   // meters (offset -1000 applied)
    uint8_t  sats          = 0;
    uint32_t last_rx_ms    = 0;
};

struct CrsfAttitude {
    bool     valid         = false;
    int16_t  pitch_ddeg    = 0;   // 0.1 deg (-1800..+1800)
    int16_t  roll_ddeg     = 0;   // 0.1 deg (-1800..+1800)
    int16_t  yaw_ddeg      = 0;   // 0.1 deg (-1800..+1800)
    uint32_t last_rx_ms    = 0;
};

struct CrsfFlightMode {
    bool     valid         = false;
    char     mode[16]      = {0};
    uint32_t last_rx_ms    = 0;
};

struct CrsfVario {
    bool     valid         = false;
    int16_t  vspeed_cms    = 0;   // cm/s
    int16_t  baro_alt_dm   = 0;   // 0.1 m (from 0x09 when present)
    bool     alt_valid     = false;
    uint32_t last_rx_ms    = 0;
    uint32_t last_alt_ms   = 0;
};

struct CrsfStats {
    bool           active           = false;
    bool           phase_lock_en    = true;
    bool           sync_locked      = false;
    bool           tx_suppressed    = false;
    uint32_t       baud             = 400000;
    uint16_t       req_rate_hz      = 250;
    uint16_t       eff_rate_hz      = 250;
    uint32_t       sync_interval_us = 0;
    int32_t        sync_offset_us   = 0;
    uint32_t       tx_frames        = 0;
    uint32_t       rx_frames        = 0;
    uint32_t       rx_crc_errors    = 0;
    CrsfLinkStats  link;
    CrsfBatt       batt;
    CrsfGps        gps;
    CrsfAttitude   att;
    CrsfFlightMode fmode;
    CrsfVario      vario;
};

class CrsfTx {
public:
    explicit CrsfTx(HardwareSerial &serial = Serial0);

    static uint32_t baudFromIndex(uint8_t idx);
    static uint16_t maxRateForBaud(uint32_t baud);
    static uint8_t  crc8DvbS2(const uint8_t *data, size_t len);
    static uint16_t txPowerMw(uint8_t idx);
    static uint16_t normToCrsf(int16_t norm);
    static void     packChannels(const uint16_t ch[16], uint8_t out22[22]);

    void begin(uint8_t baud_idx, uint16_t rate_hz, bool phase_lock = true,
               int rx_pin = CRSF_PIN_RX, int tx_pin = CRSF_PIN_TX);
    void end();

    void update(const MixerOutputs &out);

    // Non-blocking CRSF extended-frame discovery to trigger ELRS "Enable WiFi"
    // via 0x28 (DEVICE_PING) -> 0x29 (field_count) -> 0x2C/0x2B scan -> 0x2D (WRITE).
    enum ElrsWifiState : uint8_t {
        ELRS_WIFI_IDLE = 0,
        ELRS_WIFI_PINGING,
        ELRS_WIFI_SCANNING,
        ELRS_WIFI_TRIGGERING,
        ELRS_WIFI_SENT,
        ELRS_WIFI_NOT_FOUND,
        ELRS_WIFI_TIMEOUT,
        ELRS_WIFI_INACTIVE,
    };
    ElrsWifiState requestElrsWifi();
    ElrsWifiState elrsWifiState() const { return _wifi_state; }
    const char   *elrsWifiStatusText() const;

    bool isActive() const { return _stats.active; }
    const CrsfStats &stats() const { return _stats; }

private:
    void sendRcFrame(const MixerOutputs &out);
    void sendExtFrame(uint8_t type, uint8_t dest, uint8_t orig, const uint8_t *payload, uint8_t pay_len);
    void sendDevicePing();
    void sendParamRead(uint8_t param_idx, uint8_t chunk = 0);
    void sendParamWriteU8(uint8_t param_idx, uint8_t val);
    void tickElrsWifi(uint32_t now_ms);
    void pollRx();
    void handleRxFrame(const uint8_t *frame, uint8_t len);

    HardwareSerial &_serial;
    CrsfStats       _stats;

    uint32_t _period_us     = 4000;
    uint32_t _next_tx_us    = 0;
    uint32_t _last_sync_ms  = 0;
    int32_t  _pending_adj_us = 0;

    ElrsWifiState _wifi_state      = ELRS_WIFI_IDLE;
    uint8_t       _wifi_param_cnt  = 0;
    uint8_t       _wifi_scan_idx   = 1;
    uint8_t       _wifi_param_idx  = 0;
    uint32_t      _wifi_step_ms    = 0;
    uint32_t      _wifi_tx_ms      = 0;

    uint8_t  _rx_buf[CrsfProto::MAX_FRAME_LEN] = {0};
    uint8_t  _rx_pos = 0;
    uint8_t  _rx_exp = 0;
};
