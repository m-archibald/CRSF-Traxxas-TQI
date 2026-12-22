#include <Arduino.h>
#include <LittleFS.h>
#include "tqi_uart.h"
#include "model_store.h"
#include "crsf_tx.h"
#include "stm8_swim.h"
#include "battery_adc.h"
#include "oled_display.h"
#include "mpu6050.h"
#include "web_ui.h"

static TqiUart      tqi(Serial1);
static ModelStore   store;
static CrsfTx       crsf(Serial0);
static Stm8Swim     swim;
static BatteryAdc   bat;
static OledDisplay  oled;
static Mpu6050      mpu;
static TqiWebUi     web(tqi, store, crsf, swim);
static MixerOutputs mixer_out{};

static void populateOledState(OledState &os) {
    memset(&os, 0, sizeof(os));
    const auto &cfg = store.cfg();
    const auto &in  = tqi.input();
    const auto &st  = tqi.stats();
    const auto &ss  = tqi.status();
    const auto &cs  = crsf.stats();
    const auto &bs  = bat.status();

    os.now_ms       = millis();
    os.height       = cfg.oled_height;
    os.active_model = store.activeIndex();
    for (uint8_t i = 0; i < MAX_MODELS; ++i) {
        os.models[i].used        = cfg.models[i].used;
        os.models[i].module_type = cfg.models[i].module_type;
        os.models[i].rf_subproto = cfg.models[i].rf_subproto;
        strncpy(os.models[i].name, cfg.models[i].name, sizeof(os.models[i].name) - 1);
    }

    os.src_st     = mixer_out.src_norm[SRC_ST];
    os.src_th     = mixer_out.src_norm[SRC_TH];
    os.src_tr     = mixer_out.src_norm[SRC_TR];
    os.src_fn     = mixer_out.src_norm[SRC_FN];
    os.btn_rocker = in.rocker ? 1 : 0;
    os.btn_menu   = in.menu ? 1 : 0;
    os.btn_set    = in.set ? 1 : 0;
    for (int i = 0; i < 8; ++i) os.ch_us[i] = mixer_out.ch_us[i];
    os.max_ch   = mixer_out.max_ch;
    os.thr_mode = mixer_out.thr_mode;
    os.thr_safe = mixer_out.thr_safe ? 1 : 0;
    const bool cyrf_m = (cfg.models[store.activeIndex()].used && cfg.models[store.activeIndex()].module_type == MOD_TRAXXAS_CYRF);
    os.fresh    = tqi.isFresh(cyrf_m ? 350 : TQI_STALE_TIMEOUT_MS) ? 1 : 0;
    os.stm_hb   = in.stm_link_ok ? 1 : 0;
    os.telem_hz = static_cast<uint16_t>(st.telem_hz + 0.5f);

    os.bat_mv   = bs.mv;
    os.bat_pct  = bs.pct;
    os.bat_usb  = bs.usb_only ? 1 : 0;
    os.bat_warn = bs.low_warn ? 1 : 0;
    os.bat_crit = bs.critical ? 1 : 0;

    os.cyrf_ok      = ss.cyrf_ok() ? 1 : 0;
    os.cyrf_binding = ss.binding() ? 1 : 0;

    os.crsf_active  = cs.active ? 1 : 0;
    os.crsf_link    = cs.link.valid ? 1 : 0;
    os.crsf_lq      = cs.link.valid ? cs.link.uplink_lq : 0;
    os.crsf_rssi    = cs.link.valid ? cs.link.uplink_rssi_1 : 0;
    os.crsf_snr     = cs.link.valid ? cs.link.uplink_snr : 0;
    os.crsf_dl_lq   = cs.link.valid ? cs.link.downlink_lq : 0;
    os.crsf_pwr_mw  = cs.link.valid ? CrsfTx::txPowerMw(cs.link.tx_power) : 0;
    os.crsf_baud    = cs.baud;
    os.crsf_rate_hz = cs.eff_rate_hz;
    os.crsf_locked  = cs.sync_locked ? 1 : 0;
    os.crsf_sup     = cs.tx_suppressed ? 1 : 0;
    os.crsf_tx      = cs.tx_frames;

    os.vbatt_valid    = cs.batt.valid ? 1 : 0;
    os.vbatt_dv       = cs.batt.voltage_dv;
    os.vbatt_da       = cs.batt.current_da;
    os.vbatt_mah      = cs.batt.capacity_mah;
    os.vbatt_pct      = cs.batt.remaining_pct;

    os.gps_valid      = cs.gps.valid ? 1 : 0;
    os.gps_lat_e7     = cs.gps.lat_e7;
    os.gps_lon_e7     = cs.gps.lon_e7;
    os.gps_spd_dkmh   = cs.gps.speed_dkmh;
    os.gps_hdg_cdeg   = cs.gps.heading_cdeg;
    os.gps_alt_m      = cs.gps.alt_m;
    os.gps_sats       = cs.gps.sats;

    os.att_valid      = cs.att.valid ? 1 : 0;
    os.att_pitch_ddeg = cs.att.pitch_ddeg;
    os.att_roll_ddeg  = cs.att.roll_ddeg;
    os.att_yaw_ddeg   = cs.att.yaw_ddeg;

    os.fm_valid       = cs.fmode.valid ? 1 : 0;
    strncpy(os.flight_mode, cs.fmode.mode, sizeof(os.flight_mode) - 1);
    os.flight_mode[sizeof(os.flight_mode) - 1] = '\0';

    os.vario_valid    = cs.vario.valid ? 1 : 0;
    os.vario_cms      = cs.vario.vspeed_cms;
    os.baro_alt_valid = cs.vario.alt_valid ? 1 : 0;
    os.baro_alt_dm    = cs.vario.baro_alt_dm;

    const auto ws = web.wifiState();
    os.wifi_sta = (ws == TqiWebUi::WIFI_STATE_STA_OK) ? 1
                : (ws == TqiWebUi::WIFI_STATE_CONNECTING ? 2
                : (ws == TqiWebUi::WIFI_STATE_AP_FALLBACK ? 3 : 0));
    os.wifi_rssi = (ws == TqiWebUi::WIFI_STATE_STA_OK) ? static_cast<int8_t>(WiFi.RSSI()) : 0;
    strncpy(os.wifi_ip, web.ip().toString().c_str(), sizeof(os.wifi_ip) - 1);
    os.wifi_ip[sizeof(os.wifi_ip) - 1] = '\0';
    os.arm_blocked = mixer_out.arm_blocked ? 1 : 0;
}

static void syncCrsfFromActiveModel() {
    if (web.otaBusy()) {
        crsf.end();
        return;
    }
    const auto &m = store.activeModel();
    if (m.used && m.module_type == MOD_ELRS_MLRS) {
        crsf.begin(m.crsf_baud_idx, m.crsf_rate_hz, m.crsf_phase_lock != 0);
    } else {
        crsf.end();
    }
}

static char     cmd_buf[64];
static uint8_t  cmd_len = 0;
static uint32_t last_print_ms = 0;
static bool     print_stream = false; // off by default now that WebUI is live

static void handleConsoleLine(char *line, Print &out);

static void webCliBridge(const char *cmd, Print &out) {
    char buf[96];
    strncpy(buf, cmd, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    handleConsoleLine(buf, out);
}

static void printHelp(Print &out) {
    out.println(F("\nCommands:"));
    out.println(F("  stream on|off                 - toggle 10 Hz USB readout"));
    out.println(F("  ip                            - print WebUI Wi-Fi mode, IP & mDNS"));
    out.println(F("  wifi [set <ssid> [pass]|clear]- show or configure home Wi-Fi STA"));
    out.println(F("  models [seed]                 - list (or re-seed 3 defaults) models"));
    out.println(F("  model <1-8>                   - switch active model"));
    out.println(F("  hb on|off                     - toggle 1 Hz heartbeat to STM8"));
    out.println(F("  led <0|1> <0-100> [on] [off]  - 0=Green, 1=Red, duty%, blink ms"));
    out.println(F("  cyrf <0|1>                    - 0=reset/OFF, 1=enabled"));
    out.println(F("  status                        - request & print MSG_STATUS"));
    out.println(F("  rf off|tq2|tq1|tqi|bind|cancel - test Traxxas CYRF6936"));
    out.println(F("  crsf [wifi]                   - CRSF dump or trigger ELRS Wi-Fi mode"));
    out.println(F("  info                          - request FW/OPTBL/UID"));
    out.println(F("  stats                         - print UART & CRSF counters"));
    out.println(F("  cal                           - push calibrated endpoints to STM8"));
    out.println(F("  bat                           - read 2S battery voltage (GPIO0)"));
    out.println(F("  oled [32|64] [flip 0|1]       - query or configure SSD1306 OLED"));
    out.println(F("  mpu [cal|neutral|axes|scan]   - read/calibrate MPU-6050 & scan I2C"));
    out.println(F("  swim probe|reset|dump|live    - STM8 SWIM diagnostics"));
    out.println(F("  boot                          - kick STM8 to UART3 ROM bootloader"));
    out.println(F("  help                          - show this help"));
}

static void handleConsoleLine(char *line, Print &out) {
    while (*line == ' ' || *line == '\t') line++;
    size_t n = strlen(line);
    while (n > 0 && (line[n - 1] == ' ' || line[n - 1] == '\r' || line[n - 1] == '\n')) {
        line[--n] = '\0';
    }
    if (n == 0) return;

    char *tok = strtok(line, " ");
    if (!tok) return;

    if (strcmp(tok, "help") == 0) {
        printHelp(out);
    } else if (strcmp(tok, "crsf") == 0) {
        char *sub = strtok(nullptr, " ");
        if (sub && strcmp(sub, "wifi") == 0) {
            crsf.requestElrsWifi();
            out.printf("ELRS Wi-Fi: %s\n", crsf.elrsWifiStatusText());
            return;
        }
        const auto &cs = crsf.stats();
        out.printf("CRSF active=%d baud=%lu req=%uHz eff=%uHz lock=%d(int=%luus off=%ldus) sup=%d wifi='%s'\n",
                   cs.active ? 1 : 0, cs.baud, cs.req_rate_hz, cs.eff_rate_hz,
                   cs.sync_locked ? 1 : 0, cs.sync_interval_us, static_cast<long>(cs.sync_offset_us),
                   cs.tx_suppressed ? 1 : 0, crsf.elrsWifiStatusText());
        out.printf("  tx=%lu rx=%lu rx_crc_err=%lu\n", cs.tx_frames, cs.rx_frames, cs.rx_crc_errors);
        if (cs.link.valid) {
            out.printf("  LINK lq=%u%% rssi1=-%u rssi2=-%u snr=%ddB dl_lq=%u%% dl_rssi=-%u pwr=%umW mode=%u\n",
                       cs.link.uplink_lq, cs.link.uplink_rssi_1, cs.link.uplink_rssi_2,
                       cs.link.uplink_snr, cs.link.downlink_lq, cs.link.downlink_rssi,
                       CrsfTx::txPowerMw(cs.link.tx_power), cs.link.rf_mode);
        } else {
            out.println(F("  LINK (none)"));
        }
        if (cs.batt.valid) {
            out.printf("  BATT %.1fV %.1fA %lumAh %u%%\n",
                       cs.batt.voltage_dv / 10.0f, cs.batt.current_da / 10.0f,
                       static_cast<unsigned long>(cs.batt.capacity_mah), cs.batt.remaining_pct);
        }
        if (cs.gps.valid) {
            out.printf("  GPS %.5f,%.5f sats=%u alt=%dm spd=%.1fkm/h hdg=%.1f\n",
                       cs.gps.lat_e7 / 1e7, cs.gps.lon_e7 / 1e7,
                       cs.gps.sats, cs.gps.alt_m, cs.gps.speed_dkmh / 10.0f, cs.gps.heading_cdeg / 100.0f);
        }
        if (cs.att.valid) {
            out.printf("  ATT roll=%.1f pitch=%.1f yaw=%.1f deg\n",
                       cs.att.roll_ddeg / 10.0f, cs.att.pitch_ddeg / 10.0f, cs.att.yaw_ddeg / 10.0f);
        }
        if (cs.fmode.valid) out.printf("  MODE %s\n", cs.fmode.mode);
        if (cs.vario.valid) out.printf("  VARIO %+.2f m/s\n", cs.vario.vspeed_cms / 100.0f);
    } else if (strcmp(tok, "ip") == 0) {
        const char *host = store.cfg().wifi_host[0] ? store.cfg().wifi_host : "tqi";
        out.printf("Wi-Fi=%s  IP=http://%s/  mDNS=http://%s.local/  SSID=%s\n",
                      web.wifiStateName(), web.ip().toString().c_str(), host,
                      store.cfg().wifi_ssid[0] ? store.cfg().wifi_ssid : "TQi-Config");
    } else if (strcmp(tok, "wifi") == 0) {
        char *sub = strtok(nullptr, " ");
        if (!sub) {
            out.printf("mode=%s sta_ssid='%s' pass_set=%d host='%s' ip=%s\n",
                          web.wifiStateName(),
                          store.cfg().wifi_ssid,
                          store.cfg().wifi_pass[0] ? 1 : 0,
                          store.cfg().wifi_host,
                          web.ip().toString().c_str());
        } else if (strcmp(sub, "clear") == 0) {
            store.cfg().wifi_ssid[0] = '\0';
            store.cfg().wifi_pass[0] = '\0';
            store.saveRadio();
            web.applyWifiConfig();
            out.println(F("Home Wi-Fi cleared -> switching to AP (TQi-Config / 10.0.0.1)"));
        } else if (strcmp(sub, "set") == 0) {
            char *ssid = strtok(nullptr, " ");
            char *pass = strtok(nullptr, "");
            if (!ssid || !ssid[0]) {
                out.println(F("Usage: wifi set <ssid> [password]"));
                return;
            }
            strncpy(store.cfg().wifi_ssid, ssid, WIFI_SSID_LEN - 1);
            store.cfg().wifi_ssid[WIFI_SSID_LEN - 1] = '\0';
            if (pass) {
                strncpy(store.cfg().wifi_pass, pass, WIFI_PASS_LEN - 1);
                store.cfg().wifi_pass[WIFI_PASS_LEN - 1] = '\0';
            } else {
                store.cfg().wifi_pass[0] = '\0';
            }
            store.saveRadio();
            web.applyWifiConfig();
            out.printf("Home Wi-Fi saved ('%s') -> connecting (15 s -> AP fallback)\n",
                          store.cfg().wifi_ssid);
        } else {
            out.println(F("Usage: wifi [set <ssid> [pass] | clear]"));
        }
    } else if (strcmp(tok, "models") == 0) {
        char *sub = strtok(nullptr, " ");
        if (sub && strcmp(sub, "seed") == 0) {
            store.seedDefaultModels();
            store.save();
            store.syncToStm8(tqi);
            out.println(F("Seeded default models: 1=Traxxas TQ2, 2=ELRS RC Car, 3=ELRS Quad"));
        }
        for (uint8_t i = 0; i < MAX_MODELS; ++i) {
            const auto &m = store.cfg().models[i];
            const char *mod = !m.used ? "EMPTY" : (m.module_type == 1 ? "CYRF" : (m.module_type == 2 ? "ELRS" : "OFF"));
            out.printf("  %s%u: %-14s [%s] (%u mixes)\n",
                          i == store.activeIndex() ? "* " : "  ",
                          i + 1, m.used ? m.name : "(Empty)", mod, m.mix_count);
        }
    } else if (strcmp(tok, "model") == 0) {
        char *arg = strtok(nullptr, " ");
        int idx = arg ? atoi(arg) - 1 : -1;
        if (store.setActiveModel(static_cast<uint8_t>(idx))) {
            store.saveRadio();
            store.syncToStm8(tqi);
            out.printf("Active model -> %d: %s\n", idx + 1, store.activeModel().name);
        } else {
            out.println(F("Usage: model <1-8>"));
        }
    } else if (strcmp(tok, "stream") == 0) {
        char *arg = strtok(nullptr, " ");
        if (arg) print_stream = (strcmp(arg, "on") == 0 || strcmp(arg, "1") == 0);
        out.printf("stream=%s\n", print_stream ? "on" : "off");
    } else if (strcmp(tok, "hb") == 0) {
        char *arg = strtok(nullptr, " ");
        if (arg) tqi.setHeartbeatEnabled(strcmp(arg, "on") == 0 || strcmp(arg, "1") == 0);
        out.printf("hb=%s\n", tqi.heartbeatEnabled() ? "on" : "off");
    } else if (strcmp(tok, "led") == 0) {
        char *a0 = strtok(nullptr, " ");
        char *a1 = strtok(nullptr, " ");
        char *a2 = strtok(nullptr, " ");
        char *a3 = strtok(nullptr, " ");
        if (!a0 || !a1) {
            out.println(F("Usage: led <0|1> <duty 0-100> [on_ms] [off_ms]"));
            return;
        }
        tqi.setLed(atoi(a0), atoi(a1), a2 ? atoi(a2) : 0, a3 ? atoi(a3) : 0);
    } else if (strcmp(tok, "cyrf") == 0) {
        char *arg = strtok(nullptr, " ");
        if (!arg) { out.println(F("Usage: cyrf <0|1>")); return; }
        tqi.setCyrf(atoi(arg) != 0);
    } else if (strcmp(tok, "status") == 0) {
        tqi.requestStatus();
        const auto &st = tqi.status();
        if (st.valid) {
            out.printf("STATUS fw=%u.%u link=%d cyrf_en=%d cyrf_ok=%d bind=%d optbl=%d G=%u%%(%u/%u) R=%u%%(%u/%u)\n",
                          st.fw_major, st.fw_minor,
                          st.link_ok() ? 1 : 0,
                          st.cyrf_enabled() ? 1 : 0,
                          st.cyrf_ok() ? 1 : 0,
                          st.binding() ? 1 : 0,
                          st.optbl_en() ? 1 : 0,
                          st.green_duty, st.green_on_ms, st.green_off_ms,
                          st.red_duty, st.red_on_ms, st.red_off_ms);
        } else {
            out.println(F("STATUS requested (waiting for reply)"));
        }
    } else if (strcmp(tok, "rf") == 0) {
        char *sub = strtok(nullptr, " ");
        if (!sub) {
            out.println(F("Usage: rf off|tq2|tq1|tqi|bind|cancel [rx_num] [telem_div]"));
        } else if (strcmp(sub, "off") == 0) {
            tqi.setMode(0, 0, 1);
            out.println(F("TX CMD_SET_MODE -> SCAN_ONLY (CYRF OFF, full ~7 kHz telem)"));
        } else if (strcmp(sub, "tq2") == 0 || strcmp(sub, "tq1") == 0 || strcmp(sub, "tqi") == 0) {
            char *rxa = strtok(nullptr, " ");
            char *tda = strtok(nullptr, " ");
            uint8_t mode = (strcmp(sub, "tq2") == 0) ? 1 : (strcmp(sub, "tq1") == 0 ? 2 : 3);
            uint8_t rx_num = rxa ? static_cast<uint8_t>(atoi(rxa) & 0x0F) : 0;
            uint8_t tdiv = tda ? static_cast<uint8_t>(atoi(tda)) : 80;
            if (tdiv == 0) tdiv = 80;
            store.syncCalToStm8(tqi);
            tqi.setMode(mode, rx_num, tdiv);
            out.printf("TX CMD_SET_MODE -> %s (mode=%u rx_num=%u tdiv=%u)\n",
                          sub, mode, rx_num, tdiv);
        } else if (strcmp(sub, "bind") == 0) {
            tqi.setBind(true);
            out.println(F("TX CMD_BIND -> START"));
        } else if (strcmp(sub, "cancel") == 0) {
            tqi.setBind(false);
            out.println(F("TX CMD_BIND -> CANCEL"));
        } else {
            out.println(F("Usage: rf off|tq2|tq1|tqi|bind|cancel [rx_num] [telem_div]"));
        }
    } else if (strcmp(tok, "info") == 0) {
        tqi.requestInfo();
    } else if (strcmp(tok, "stats") == 0) {
        const auto &st = tqi.stats();
        const auto &cs = crsf.stats();
        out.printf("hz=%.1f ok=%lu drops=%lu crc=%lu fresh=%d model=%u(%s)\n",
                      st.telem_hz, st.frames_ok, st.seq_drops, st.crc_errors,
                      tqi.isFresh() ? 1 : 0,
                      store.activeIndex() + 1, store.activeModel().name);
        out.printf("crsf active=%d baud=%lu rate=%uHz lock=%d(off=%ldus) tx=%lu rx=%lu lq=%u rssi=-%u\n",
                      cs.active ? 1 : 0, cs.baud, cs.eff_rate_hz,
                      cs.sync_locked ? 1 : 0, static_cast<long>(cs.sync_offset_us),
                      cs.tx_frames, cs.rx_frames,
                      cs.link.valid ? cs.link.uplink_lq : 0,
                      cs.link.valid ? cs.link.uplink_rssi_1 : 0);
        out.printf("sync q=%u ok=%lu err=%lu\n",
                      tqi.syncPending(), tqi.syncOkCount(), tqi.syncErrCount());
    } else if (strcmp(tok, "cal") == 0) {
        store.syncCalToStm8(tqi);
        out.println(F("TX CMD_SET_CAL -> STM8 endpoints synced & throttle neutral re-armed"));
    } else if (strcmp(tok, "bat") == 0) {
        const auto &b = bat.status();
        out.printf("BAT %u mV (%.2f V, %u%%) adc=%u mV usb=%d warn=%d crit=%d [warn=%u crit=%u scale=%u‰]\n",
                      b.mv, b.mv / 1000.0f, b.pct, b.adc_mv,
                      b.usb_only ? 1 : 0, b.low_warn ? 1 : 0, b.critical ? 1 : 0,
                      store.cfg().vbat_warn_mv, store.cfg().vbat_crit_mv, store.cfg().vbat_scale_pm);
    } else if (strcmp(tok, "oled") == 0) {
        char *harg = strtok(nullptr, " ");
        char *farg = strtok(nullptr, " ");
        if (harg) {
            int h = atoi(harg);
            if (h == 32 || h == 64) store.cfg().oled_height = static_cast<uint8_t>(h);
            if (farg) store.cfg().oled_flip = (atoi(farg) != 0) ? 1 : 0;
            store.saveRadio();
            oled.configure(store.cfg().oled_height, store.cfg().oled_flip != 0);
        }
        out.printf("OLED present=%d addr=0x%02X %ux%u flip=%u\n",
                      oled.isPresent() ? 1 : 0, oled.address(), 128,
                      store.cfg().oled_height, store.cfg().oled_flip);
    } else if (strcmp(tok, "mpu") == 0) {
        char *sub = strtok(nullptr, " ");
        if (sub && strcmp(sub, "scan") == 0) {
            Mpu6050::scanI2c(out);
        } else if (sub && strcmp(sub, "cal") == 0) {
            bool ok = mpu.calibrateGyro(store.cfg().mpu);
            if (ok) store.saveRadio();
            out.printf("MPU gyro cal=%s bias=[%.2f, %.2f, %.2f] dps (saved)\n",
                          ok ? "OK" : "FAIL",
                          store.cfg().mpu.gyro_bias[0], store.cfg().mpu.gyro_bias[1], store.cfg().mpu.gyro_bias[2]);
        } else if (sub && strcmp(sub, "neutral") == 0) {
            store.cfg().mpu.neutral_roll_deg  = mpu.reading().roll_deg;
            store.cfg().mpu.neutral_pitch_deg = mpu.reading().pitch_deg;
            store.saveRadio();
            out.printf("MPU neutral saved: roll=%.1f deg pitch=%.1f deg\n",
                          store.cfg().mpu.neutral_roll_deg, store.cfg().mpu.neutral_pitch_deg);
        } else if (sub && strcmp(sub, "axes") == 0) {
            char *a0 = strtok(nullptr, " ");
            char *a1 = strtok(nullptr, " ");
            char *a2 = strtok(nullptr, " ");
            if (a0 && a1 && a2) {
                store.cfg().mpu.axis_fwd   = static_cast<int8_t>(atoi(a0));
                store.cfg().mpu.axis_right = static_cast<int8_t>(atoi(a1));
                store.cfg().mpu.axis_up    = static_cast<int8_t>(atoi(a2));
                store.saveRadio();
            }
            out.printf("MPU axes fwd=%d right=%d up=%d\n",
                          store.cfg().mpu.axis_fwd, store.cfg().mpu.axis_right, store.cfg().mpu.axis_up);
        } else {
            const auto &r = mpu.reading();
            if (!r.present) {
                out.println(F("MPU-6050 not detected (try 'mpu scan')"));
            } else {
                out.printf("MPU 0x%02X WHO=0x%02X INT=%d T=%.1fC | CHIP a=[%+.3f %+.3f %+.3f]g g=[%+.1f %+.1f %+.1f]dps\n",
                              r.addr, r.who_am_i, r.int_seen ? 1 : 0, r.temp_c,
                              r.ax_g, r.ay_g, r.az_g, r.gx_dps, r.gy_dps, r.gz_dps);
                out.printf("  RADIO roll=%+.1f(rel %+.1f) pitch=%+.1f(rel %+.1f) yaw_rate=%+.1fdps | norm=[%d %d %d]\n",
                              r.roll_deg, r.rel_roll_deg, r.pitch_deg, r.rel_pitch_deg,
                              r.world_yaw_dps, r.norm_roll, r.norm_pitch, r.norm_yaw_rate);
            }
        }
    } else if (strcmp(tok, "swim") == 0) {
        char *sub = strtok(nullptr, " ");
        if (sub && strcmp(sub, "reset") == 0) {
            swim.hardwareReset(10);
            out.println(F("SWIM: NRST pulsed (GPIO3), pins back to Hi-Z"));
        } else if (sub && strcmp(sub, "live") == 0) {
            char *a_arg = strtok(nullptr, " ");
            char *l_arg = strtok(nullptr, " ");
            uint32_t addr = a_arg ? strtoul(a_arg, nullptr, 16) : 0x500F;
            size_t len = l_arg ? static_cast<size_t>(atoi(l_arg)) : 20;
            if (len > 32) len = 32;
            uint8_t dm[10];
            uint8_t blk[32];
            const bool prev_hb = tqi.heartbeatEnabled();
            tqi.setHeartbeatEnabled(false);
            bool ok = swim.dumpLive(addr, blk, len, dm);
            tqi.setHeartbeatEnabled(prev_hb);
            if (!ok) {
                out.println(F("SWIM live FAIL"));
            } else {
                out.print(F("DM 7F90:"));
                for (int i = 0; i < 10; ++i) out.printf(" %02X", dm[i]);
                out.printf(" | 0x%04lX:", static_cast<unsigned long>(addr));
                for (size_t i = 0; i < len; ++i) out.printf(" %02X", blk[i]);
                out.println();
            }
        } else if (sub && strcmp(sub, "dump") == 0) {
            char *a_arg = strtok(nullptr, " ");
            char *l_arg = strtok(nullptr, " ");
            uint32_t addr = a_arg ? strtoul(a_arg, nullptr, 16) : 0x8000;
            size_t len = l_arg ? static_cast<size_t>(atoi(l_arg)) : 16;
            if (len > 64) len = 64;
            uint8_t buf[64];
            const bool prev_hb = tqi.heartbeatEnabled();
            tqi.setHeartbeatEnabled(false);
            bool ok = swim.dumpAddr(addr, buf, len);
            tqi.setHeartbeatEnabled(prev_hb);
            if (!ok) {
                out.println(F("SWIM dump FAIL"));
            } else {
                out.printf("MEM 0x%04lX:", static_cast<unsigned long>(addr));
                for (size_t i = 0; i < len; ++i) out.printf(" %02X", buf[i]);
                out.println();
            }
        } else if (sub && strcmp(sub, "flash") == 0) {
            char *sz_arg = strtok(nullptr, " ");
            long expected = sz_arg ? atol(sz_arg) : 0;
            if (expected <= 0 || expected > 220000L) {
                out.println(F("Usage: swim flash <hex_byte_len>"));
                return;
            }
            const char *tmp = "/tmp_stm8.fw";
            if (LittleFS.exists(tmp)) LittleFS.remove(tmp);
            File f = LittleFS.open(tmp, "w");
            if (!f) {
                out.println(F("SWIM flash ERR: cannot open LittleFS tmp"));
                return;
            }
            Serial.printf("READY %ld\n", expected);
            long got = 0;
            uint32_t last_rx = millis();
            uint8_t buf[256];
            while (got < expected && (millis() - last_rx < 5000)) {
                int avail = Serial.available();
                if (avail > 0) {
                    int want = avail > static_cast<int>(sizeof(buf)) ? static_cast<int>(sizeof(buf)) : avail;
                    if (got + want > expected) want = static_cast<int>(expected - got);
                    int n = Serial.readBytes(buf, want);
                    f.write(buf, n);
                    got += n;
                    last_rx = millis();
                } else {
                    delay(1);
                }
            }
            f.flush();
            f.close();
            if (got != expected) {
                LittleFS.remove(tmp);
                out.printf("SWIM flash ERR: got %ld/%ld bytes\n", got, expected);
                return;
            }
            const bool prev_hb = tqi.heartbeatEnabled();
            tqi.setHeartbeatEnabled(false);
            SwimFlashResult r = swim.flashFile(tmp, true);
            LittleFS.remove(tmp);
            tqi.setHeartbeatEnabled(prev_hb);
            if (!r.ok) {
                out.printf("SWIM flash FAIL: %s (bytes=%lu blocks=%lu)\n",
                              r.err, static_cast<unsigned long>(r.bytes),
                              static_cast<unsigned long>(r.blocks));
            } else {
                out.printf("SWIM FLASH OK: %lu B (%lu blocks) verify=%s in %lu ms\n",
                              static_cast<unsigned long>(r.bytes),
                              static_cast<unsigned long>(r.blocks),
                              r.verified ? "PASS" : "FAIL",
                              static_cast<unsigned long>(r.elapsed_ms));
                store.syncToStm8(tqi);
            }
        } else {
            const bool prev_hb = tqi.heartbeatEnabled();
            tqi.setHeartbeatEnabled(false);
            SwimProbeInfo p = swim.probe();
            tqi.setHeartbeatEnabled(prev_hb);
            if (!p.ok) {
                out.printf("SWIM probe failed: %s\n", p.err);
            } else {
                out.printf("SWIM OK sync=%luns CSR=0x%02X DM=0x%02X ROP=0x%02X OPTBL=%s UID=",
                              static_cast<unsigned long>(p.sync_ns), p.swim_csr, p.dm_csr2,
                              p.rop, (p.optbl == 0x55 && p.noptbl == 0xAA) ? "ON" : "OFF");
                for (int i = 0; i < 12; ++i) {
                    out.printf("%02X%s", p.uid[i], (i == 11) ? "\n" : " ");
                }
            }
            store.syncToStm8(tqi);
        }
    } else if (strcmp(tok, "boot") == 0) {
        out.println(F("TX CMD_ENTER_BOOT -> STM8 resets to UART3 ROM bootloader (8E1, 0x7F, 1s window)"));
        tqi.enterBootloader();
    } else {
        out.printf("Unknown cmd: %s (type 'help')\n", tok);
    }
}

void setup() {
    Serial.begin(115200);
    delay(250);

    Serial.println(F("\nTraxxas TQi ESP32-C3 (UART1 + Models + EdgeTX Mixer + WebUI)"));
    store.begin();
    bat.begin();
    oled.begin(store.cfg().oled_height, store.cfg().oled_flip != 0);
    Serial.printf("OLED: %s (0x%02X, 128x%u, flip=%u)\n",
                  oled.isPresent() ? "OK" : "not detected",
                  oled.address(), store.cfg().oled_height, store.cfg().oled_flip);
    mpu.begin();
    web.setImuDriver(&mpu);
    web.setCliHandler(webCliBridge);
    Serial.printf("MPU-6050: %s (0x%02X, WHO=0x%02X, axes=[%d,%d,%d])\n",
                  mpu.isPresent() ? "OK" : "not detected",
                  mpu.reading().addr, mpu.reading().who_am_i,
                  store.cfg().mpu.axis_fwd, store.cfg().mpu.axis_right, store.cfg().mpu.axis_up);
    tqi.begin();
    store.syncToStm8(tqi);
    syncCrsfFromActiveModel();
    web.begin("TQi-Config", "traxxastqi");

    Serial.printf("ESP32-C3 FW v%s  |  Wi-Fi: %s  URL: http://%s/  (TX=%.1f dBm)\n",
                  TQI_ESP_FW_VERSION,
                  web.wifiStateName(),
                  web.ip().toString().c_str(),
                  store.cfg().wifi_tx_power_quarter_dbm / 4.0f);
    Serial.printf("Active slot: %u (%s, %u mixes)\n",
                  store.activeIndex() + 1,
                  store.activeModel().used ? store.activeModel().name : "Empty",
                  store.activeModel().mix_count);
    printHelp(Serial);
}

void loop() {
    tqi.update();
    mpu.update(store.cfg().mpu);
    bat.update(store.cfg().vbat_warn_mv, store.cfg().vbat_crit_mv, store.cfg().vbat_scale_pm);
    web.setBatteryTelemetry(bat.status().mv, bat.status().pct, bat.status().usb_only,
                            bat.status().low_warn, bat.status().critical,
                            oled.isPresent(), oled.address());
    const auto &mr = mpu.reading();
    const int16_t mpu_in[6] = {
        mr.norm_roll, mr.norm_pitch, mr.norm_yaw_rate,
        mr.norm_gx, mr.norm_gy, mr.norm_gz
    };
    const bool cyrf_mode = (store.activeModel().used && store.activeModel().module_type == MOD_TRAXXAS_CYRF);
    const bool tqi_fresh = tqi.isFresh(cyrf_mode ? 350 : TQI_STALE_TIMEOUT_MS);
    store.evaluate(tqi.input(), tqi_fresh, mixer_out, mr.present ? mpu_in : nullptr);
    syncCrsfFromActiveModel();
    crsf.update(mixer_out);
    oled.configure(store.cfg().oled_height, store.cfg().oled_flip != 0);
    OledState os;
    populateOledState(os);
    bool oled_bind_toggle = false;
    bool oled_imu_zero = false;
    int8_t oled_sel = oled.update(os, &oled_bind_toggle, &oled_imu_zero);
    if (oled_sel >= 0 && oled_sel < MAX_MODELS && store.setActiveModel(static_cast<uint8_t>(oled_sel))) {
        store.saveRadio();
        store.syncToStm8(tqi);
    }
    if (oled_bind_toggle) {
        tqi.setBind(!tqi.status().binding());
    }
    if (oled_imu_zero && mpu.isPresent()) {
        store.cfg().mpu.neutral_roll_deg  = mpu.reading().roll_deg;
        store.cfg().mpu.neutral_pitch_deg = mpu.reading().pitch_deg;
        store.saveRadio();
        Serial.printf("OLED SYS -> IMU neutral saved: roll=%.1f pitch=%.1f\n",
                      store.cfg().mpu.neutral_roll_deg, store.cfg().mpu.neutral_pitch_deg);
    }
    web.update(mixer_out);

    while (Serial.available() > 0) {
        char c = static_cast<char>(Serial.read());
        if (c == '\n' || c == '\r') {
            cmd_buf[cmd_len] = '\0';
            handleConsoleLine(cmd_buf, Serial);
            cmd_len = 0;
        } else if (cmd_len < sizeof(cmd_buf) - 1) {
            cmd_buf[cmd_len++] = c;
        }
    }

    TqiAck ack;
    if (tqi.takeAck(ack)) {
        Serial.printf("ACK cmd=0x%02X status=0x%02X\n", ack.cmd_id, ack.status);
    }
    if (tqi.takeInfoUpdated()) {
        const auto &inf = tqi.info();
        Serial.printf("INFO fw=%u.%u optbl=%u rst_sr=0x%02X uid=",
                      inf.fw_major, inf.fw_minor, inf.optbl, inf.rst_sr);
        for (int i = 0; i < 12; ++i) {
            Serial.printf("%02X%s", inf.uid[i], (i == 11) ? "\n" : " ");
        }
    }

    uint32_t now = millis();
    if (print_stream && (now - last_print_ms >= 100)) {
        last_print_ms = now;
        const auto &in = tqi.input();
        const auto &st = tqi.stats();
        Serial.printf("%6.1f Hz d=%lu c=%lu | ST=%4u TH=%4u | CH1=%4d CH2=%4d CH3=%4d CH4=%4d | %s\n",
                      st.telem_hz, st.seq_drops, st.crc_errors,
                      in.steering, in.throttle,
                      mixer_out.ch_us[0], mixer_out.ch_us[1], mixer_out.ch_us[2], mixer_out.ch_us[3],
                      mixer_out.failsafe ? "FAILSAFE" : (mixer_out.thr_safe ? "OK" : "THR_LOCK"));
    }
}
