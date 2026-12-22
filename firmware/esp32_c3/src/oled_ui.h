#pragma once

#include <stdint.h>
#include <stddef.h>

/* ── Shared EdgeTX-inspired monochrome OLED UI engine (zero Arduino deps) ── */
// Compiles identically for ESP32-C3 SSD1306 and native host PC simulator (liboled_ui.so).

struct OledModelSummary {
    uint8_t used;        // 0 = empty, 1 = configured
    uint8_t module_type; // 0 = NONE, 1 = TRAXXAS_CYRF, 2 = ELRS_MLRS
    uint8_t rf_subproto; // 0 = TQ2, 1 = TQ1, 2 = TQi
    char    name[20];
};

struct OledState {
    uint32_t now_ms;
    uint8_t  height;        // 32 (half-height) or 64
    uint8_t  active_model;  // 0..7
    OledModelSummary models[8];

    // Normalized inputs (-1000..+1000) & raw buttons
    int16_t  src_st;
    int16_t  src_th;
    int16_t  src_tr;
    int16_t  src_fn;
    uint8_t  btn_rocker;
    uint8_t  btn_menu;
    uint8_t  btn_set;

    // Channel outputs (us, 1000..2000)
    int16_t  ch_us[8];
    uint8_t  max_ch;

    // Throttle safety & link
    uint8_t  thr_mode;      // 0=UNK, 1=50/50, 2=70/30
    uint8_t  thr_safe;      // 0=LOCK, 1=OK
    uint8_t  fresh;         // STM8 telemetry fresh
    uint8_t  stm_hb;        // STM8 sees ESP32 HB
    uint16_t telem_hz;

    // Battery (2S divider on GPIO0)
    uint16_t bat_mv;
    uint8_t  bat_pct;
    uint8_t  bat_usb;       // 1 = USB only (<1 V)
    uint8_t  bat_warn;      // 1 = <= warn threshold
    uint8_t  bat_crit;      // 1 = <= crit threshold

    // Traxxas CYRF6936 status
    uint8_t  cyrf_ok;
    uint8_t  cyrf_binding;

    // ELRS / CRSF telemetry
    uint8_t  crsf_active;
    uint8_t  crsf_link;
    uint8_t  crsf_lq;       // 0..100 %
    uint8_t  crsf_rssi;     // positive dBm magnitude (e.g. 48 -> -48 dBm)
    int8_t   crsf_snr;      // dB
    uint8_t  crsf_dl_lq;    // downlink LQ %
    uint16_t crsf_pwr_mw;   // TX power in mW
    uint32_t crsf_baud;
    uint16_t crsf_rate_hz;
    uint8_t  crsf_locked;
    uint8_t  crsf_sup;      // failsafe suppressed (No Pulses)
    uint32_t crsf_tx;

    // Vehicle CRSF telemetry (0x08 / 0x02 / 0x1E / 0x21 / 0x07 / 0x09)
    uint8_t  vbatt_valid;
    uint16_t vbatt_dv;      // 0.1 V (e.g. 164 -> 16.4 V)
    uint16_t vbatt_da;      // 0.1 A (e.g. 142 -> 14.2 A)
    uint32_t vbatt_mah;     // consumed mAh
    uint8_t  vbatt_pct;     // 0..100 %

    uint8_t  gps_valid;
    int32_t  gps_lat_e7;    // degrees * 1e7
    int32_t  gps_lon_e7;    // degrees * 1e7
    uint16_t gps_spd_dkmh;  // 0.1 km/h
    uint16_t gps_hdg_cdeg;  // 0.01 deg
    int16_t  gps_alt_m;     // meters
    uint8_t  gps_sats;

    uint8_t  att_valid;
    int16_t  att_pitch_ddeg; // 0.1 deg
    int16_t  att_roll_ddeg;  // 0.1 deg
    int16_t  att_yaw_ddeg;   // 0.1 deg

    uint8_t  fm_valid;
    char     flight_mode[16];

    uint8_t  vario_valid;
    int16_t  vario_cms;      // cm/s
    uint8_t  baro_alt_valid;
    int16_t  baro_alt_dm;    // 0.1 m

    // Wi-Fi status
    uint8_t  wifi_sta;      // 0=AP, 1=STA connected, 2=connecting, 3=AP fallback
    int8_t   wifi_rssi;     // dBm when STA connected
    char     wifi_ip[16];   // e.g. "10.1.0.106" or "10.0.0.1"

    // Safety guard
    uint8_t  arm_blocked;   // 1 = ROCKER was ON at boot / model switch
};

enum OledScreen : uint8_t {
    OLED_SCR_HOME = 0,
    OLED_SCR_STICKS,
    OLED_SCR_TELEM,
    OLED_SCR_MODELS,
    OLED_SCR_SYS,
    OLED_SCR_COUNT
};

enum OledTelemPage : uint8_t {
    OLED_TP_LINK = 0,
    OLED_TP_HUD,
    OLED_TP_BATT,
    OLED_TP_GPS,
    OLED_TP_FLIGHT,
    OLED_TP_COUNT
};

class OledUi {
public:
    static constexpr uint8_t  WIDTH      = 128;
    static constexpr uint8_t  MAX_HEIGHT = 64;
    static constexpr size_t   FB_SIZE    = WIDTH * (MAX_HEIGHT / 8); // 1024 B page-major
    static constexpr uint32_t LONG_MS    = 600;
    static constexpr uint32_t SNOOZE_WARN_MS = 30000;
    static constexpr uint32_t SNOOZE_CRIT_MS = 5000;

    void reset();
    // Process button edges (MENU/SET short & long) and render framebuffer.
    // Returns model index (0..7) in *selected_model if user loaded a model, else -1.
    // Sets *bind_toggle=true if user long-pressed SET on the Traxxas RF telemetry screen.
    // Sets *imu_neutral_req=true if user long-pressed SET on the SYS screen.
    void update(const OledState &st, int8_t *selected_model = nullptr,
                bool *bind_toggle = nullptr, bool *imu_neutral_req = nullptr);

    void setScreen(uint8_t scr);
    void setTelemPage(uint8_t tp);
    uint8_t screen() const { return _screen; }
    uint8_t telemPage() const { return _telem_page; }
    uint8_t cursor() const { return _cursor; }
    bool    alertShowing() const { return _alert_showing; }
    const uint8_t *framebuffer() const { return _fb; }

private:
    struct BtnTracker {
        uint8_t  down      = 0;
        uint8_t  long_sent = 0;
        uint32_t down_ms   = 0;
    };

    void handleButtons(const OledState &st, int8_t *selected_model, bool *bind_toggle, bool *imu_neutral_req);
    void pollBtn(BtnTracker &b, uint8_t raw, uint32_t now, bool &short_ev, bool &long_ev);

    // Primitives (page-major SSD1306 format)
    void clear();
    void setPixel(int x, int y, bool on = true);
    void hline(int x, int y, int w, bool on = true);
    void vline(int x, int y, int h, bool on = true);
    void rect(int x, int y, int w, int h, bool on = true);
    void fillRect(int x, int y, int w, int h, bool on = true);
    void invertRect(int x, int y, int w, int h);
    int  drawChar5x7(int x, int y, char c, bool on = true);
    int  drawText(int x, int y, const char *s, bool on = true, int max_chars = 32);
    int  drawTextRight(int right_x, int y, const char *s, bool on = true);
    int  drawBigText(int x, int y, const char *s, bool on = true); // 2x scale 5x7
    int  drawMiniText(int x, int y, const char *s, bool on = true); // 3x5 compact
    void line(int x0, int y0, int x1, int y1, bool on = true);
    void drawBarCenter(int x, int y, int w, int h, int16_t norm);
    void drawBarLeft(int x, int y, int w, int h, int pct);
    void drawBattery(int x, int y, uint8_t pct, bool usb, bool warn);

    // Screens
    void renderHeader(const OledState &st, const char *right_override = nullptr);
    void renderHome(const OledState &st);
    void renderSticks(const OledState &st);
    void renderTelem(const OledState &st);
    void renderModels(const OledState &st);
    void renderSys(const OledState &st);
    void renderLowBat(const OledState &st);

    uint8_t    _fb[FB_SIZE]{};
    uint8_t    _h            = 32;
    uint8_t    _screen       = OLED_SCR_HOME;
    uint8_t    _telem_page   = OLED_TP_LINK;
    uint8_t    _cursor       = 0;
    uint8_t    _scroll       = 0;
    bool       _alert_showing = false;
    uint32_t   _snooze_until_ms = 0;
    uint32_t   _imu_zero_until_ms = 0;
    BtnTracker _menu_btn{};
    BtnTracker _set_btn{};
};
