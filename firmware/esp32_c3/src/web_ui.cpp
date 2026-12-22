#include "web_ui.h"
#include "web_ui_html_gz.h"
#include <LittleFS.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <string.h>
#include <stdlib.h>

namespace {
constexpr const char *STM8_FW_TMP          = "/tmp_stm8.fw";
constexpr uint32_t    WIFI_STA_TIMEOUT_MS  = 15000;
constexpr uint32_t    WIFI_LOST_FALLBK_MS  = 20000;
constexpr uint32_t    WIFI_SWITCH_DELAY_MS = 400;
constexpr uint32_t    OTA_REBOOT_DELAY_MS  = 600;
}

TqiWebUi::TqiWebUi(TqiUart &uart, ModelStore &store, CrsfTx &crsf, Stm8Swim &swim)
    : _uart(uart), _store(store), _crsf(crsf), _swim(swim) {}

void TqiWebUi::sanitizeHost(const char *in, char *out, size_t max_len) {
    size_t n = 0;
    if (in) {
        for (const char *p = in; *p && n < max_len - 1; ++p) {
            char c = *p;
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c == '-' && n > 0)) {
                out[n++] = c;
            }
        }
    }
    while (n > 0 && out[n - 1] == '-') n--;
    if (n == 0) {
        strncpy(out, "tqi", max_len - 1);
        out[max_len - 1] = '\0';
    } else {
        out[n] = '\0';
    }
}

void TqiWebUi::stopMdns() {
    if (_mdns_ok) {
        MDNS.end();
        _mdns_ok = false;
    }
}

void TqiWebUi::startAp(bool is_fallback) {
    stopMdns();
    WiFi.disconnect(false, false);
    WiFi.mode(WIFI_AP);
    const IPAddress ap_ip(10, 0, 0, 1);
    const IPAddress ap_gw(10, 0, 0, 1);
    const IPAddress ap_mask(255, 255, 255, 0);
    WiFi.softAPConfig(ap_ip, ap_gw, ap_mask);
    WiFi.softAP(_ap_ssid, _ap_pass);
    WiFi.setSleep(false);
    esp_wifi_set_ps(WIFI_PS_NONE);
    setWifiPower(_store.cfg().wifi_tx_power_quarter_dbm);
    _wifi_state = is_fallback ? WIFI_STATE_AP_FALLBACK : WIFI_STATE_AP;
    _wifi_t0_ms = millis();
    Serial.printf("Wi-Fi %s: SSID=%s  http://%s/\n",
                  is_fallback ? "AP fallback" : "AP",
                  _ap_ssid, WiFi.softAPIP().toString().c_str());
}

void TqiWebUi::startSta() {
    const auto &c = _store.cfg();
    if (c.wifi_ssid[0] == '\0') {
        startAp(false);
        return;
    }
    stopMdns();
    const char *host = c.wifi_host[0] ? c.wifi_host : "tqi";
    WiFi.softAPdisconnect(true);
    // Call setHostname BEFORE WiFi.mode(WIFI_STA) + explicitly on esp_netif so DHCP
    // Option 12 sends "tqi" on the very first Discover/Request on every boot.
    WiFi.config(INADDR_NONE, INADDR_NONE, INADDR_NONE, INADDR_NONE);
    WiFi.setHostname(host);
    WiFi.mode(WIFI_STA);
    if (esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF")) {
        esp_netif_set_hostname(sta, host);
    }
    WiFi.setAutoReconnect(true);
    WiFi.setSleep(false);
    esp_wifi_set_ps(WIFI_PS_NONE);
    setWifiPower(c.wifi_tx_power_quarter_dbm);
    WiFi.begin(c.wifi_ssid, c.wifi_pass);
    _wifi_state = WIFI_STATE_CONNECTING;
    _wifi_t0_ms = millis();
    Serial.printf("Wi-Fi STA: connecting to '%s' (timeout %lu s -> AP fallback)…\n",
                  c.wifi_ssid, static_cast<unsigned long>(WIFI_STA_TIMEOUT_MS / 1000));
}

void TqiWebUi::applyWifiConfig() {
    _wifi_switch = true;
    _wifi_switch_ms = millis() + WIFI_SWITCH_DELAY_MS;
}

void TqiWebUi::setBatteryTelemetry(uint16_t mv, uint8_t pct, bool usb_only, bool low_warn, bool crit,
                                   bool oled_ok, uint8_t oled_addr) {
    _bat_mv    = mv;
    _bat_pct   = pct;
    _bat_usb   = usb_only;
    _bat_warn  = low_warn;
    _bat_crit  = crit;
    _oled_ok   = oled_ok;
    _oled_addr = oled_addr;
}

void TqiWebUi::begin(const char *ap_ssid, const char *ap_pass) {
    _ap_ssid = ap_ssid;
    _ap_pass = ap_pass;
    if (_store.cfg().wifi_host[0] == '\0') {
        strncpy(_store.cfg().wifi_host, "tqi", WIFI_HOST_LEN - 1);
    }

    // Initialize Wi-Fi/lwIP BEFORE _server.begin() (otherwise lwIP asserts Invalid mbox)
    if (_store.cfg().wifi_ssid[0] != '\0') {
        startSta();
    } else {
        startAp(false);
    }

    registerRoutes();
    _server.begin();
    _running = true;
}

void TqiWebUi::setWifiPower(uint8_t quarter_dbm) {
    if (quarter_dbm < 8)  quarter_dbm = 8;
    if (quarter_dbm > 78) quarter_dbm = 78;
    _store.cfg().wifi_tx_power_quarter_dbm = quarter_dbm;
    esp_wifi_set_max_tx_power(static_cast<int8_t>(quarter_dbm));
}

const char *TqiWebUi::wifiStateName() const {
    switch (_wifi_state) {
        case WIFI_STATE_CONNECTING:  return "connecting";
        case WIFI_STATE_STA_OK:      return "sta";
        case WIFI_STATE_AP_FALLBACK: return "ap_fallback";
        default:                     return "ap";
    }
}

IPAddress TqiWebUi::ip() const {
    return (_wifi_state == WIFI_STATE_STA_OK) ? WiFi.localIP() : WiFi.softAPIP();
}

void TqiWebUi::update(const MixerOutputs &last_out) {
    _out = last_out;
    if (_running) {
        _server.handleClient();
    }

    const uint32_t now = millis();
    if (_reboot_pending && static_cast<int32_t>(now - _reboot_at_ms) >= 0) {
        _reboot_pending = false;
        ESP.restart();
    }
    if (_wifi_switch && static_cast<int32_t>(now - _wifi_switch_ms) >= 0) {
        _wifi_switch = false;
        if (_store.cfg().wifi_ssid[0] != '\0') {
            startSta();
        } else {
            startAp(false);
        }
        return; // don't compare stale `now` against fresh `_wifi_t0_ms`
    }

    if (_wifi_state == WIFI_STATE_CONNECTING) {
        if (WiFi.status() == WL_CONNECTED) {
            _wifi_state = WIFI_STATE_STA_OK;
            _wifi_t0_ms = now;
            const char *host = _store.cfg().wifi_host[0] ? _store.cfg().wifi_host : "tqi";
            _mdns_ok = MDNS.begin(host);
            if (_mdns_ok) {
                MDNS.addService("http", "tcp", 80);
            }
            Serial.printf("Wi-Fi STA OK: http://%s/  (http://%s.local/  RSSI %d dBm)\n",
                          WiFi.localIP().toString().c_str(), host, WiFi.RSSI());
        } else if (now - _wifi_t0_ms >= WIFI_STA_TIMEOUT_MS) {
            startAp(true);
        }
    } else if (_wifi_state == WIFI_STATE_STA_OK) {
        if (WiFi.status() != WL_CONNECTED) {
            if (_wifi_t0_ms == 0) _wifi_t0_ms = now;
            if (now - _wifi_t0_ms >= WIFI_LOST_FALLBK_MS) {
                startAp(true);
            }
        } else {
            _wifi_t0_ms = 0;
        }
    }
}

void TqiWebUi::sendJsonOk() {
    _server.send(200, "application/json", "{\"ok\":true}");
}

void TqiWebUi::sendJsonErr(int code, const char *msg) {
    char buf[96];
    snprintf(buf, sizeof(buf), "{\"ok\":false,\"err\":\"%s\"}", msg);
    _server.send(code, "application/json", buf);
}

// Minimal dependency-free flat JSON field extractors
static int findKey(const String &body, const char *key) {
    char pat[36];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    int idx = body.indexOf(pat);
    if (idx < 0) return -1;
    int colon = body.indexOf(':', idx + strlen(pat));
    if (colon < 0) return -1;
    int p = colon + 1;
    while (p < static_cast<int>(body.length()) &&
           (body[p] == ' ' || body[p] == '\t' || body[p] == '\n' || body[p] == '\r')) {
        p++;
    }
    return p;
}

bool TqiWebUi::jsonGetInt(const String &body, const char *key, int32_t &out) {
    int p = findKey(body, key);
    if (p < 0) return false;
    char *endp = nullptr;
    long v = strtol(body.c_str() + p, &endp, 10);
    if (endp == body.c_str() + p) return false;
    out = static_cast<int32_t>(v);
    return true;
}

bool TqiWebUi::jsonGetBool(const String &body, const char *key, bool &out) {
    int p = findKey(body, key);
    if (p < 0) return false;
    if (strncmp(body.c_str() + p, "true", 4) == 0 || body[p] == '1') { out = true;  return true; }
    if (strncmp(body.c_str() + p, "false", 5) == 0 || body[p] == '0') { out = false; return true; }
    return false;
}

bool TqiWebUi::jsonGetStr(const String &body, const char *key, char *out, size_t max_len) {
    int p = findKey(body, key);
    if (p < 0 || body[p] != '"') return false;
    p++;
    size_t n = 0;
    while (p < static_cast<int>(body.length()) && body[p] != '"' && n < max_len - 1) {
        char c = body[p++];
        if (c == '\\' && p < static_cast<int>(body.length())) {
            c = body[p++];
        }
        // Keep printable ASCII only (clean names, zero control-char injection)
        if (c >= 0x20 && c <= 0x7E) {
            out[n++] = c;
        }
    }
    out[n] = '\0';
    return true;
}

static void appendJsonEscaped(String &s, const char *src) {
    s += '"';
    for (const char *p = src; *p; ++p) {
        if (*p == '"' || *p == '\\') { s += '\\'; s += *p; }
        else if (*p >= 0x20 && *p <= 0x7E) s += *p;
    }
    s += '"';
}

void TqiWebUi::registerRoutes() {
    _server.on("/", HTTP_GET, [this]() { handleRoot(); });
    _server.on("/api/state", HTTP_GET, [this]() { handleGetState(); });
    _server.on("/api/config", HTTP_GET, [this]() { handleGetConfig(); });
    _server.on("/api/model/select", HTTP_POST, [this]() { handleModelSelect(); });
    _server.on("/api/model/create", HTTP_POST, [this]() { handleModelCreate(); });
    _server.on("/api/model/rename", HTTP_POST, [this]() { handleModelRename(); });
    _server.on("/api/model/dup", HTTP_POST, [this]() { handleModelDup(); });
    _server.on("/api/model/reset", HTTP_POST, [this]() { handleModelReset(); });
    _server.on("/api/model/module", HTTP_POST, [this]() { handleModelModule(); });
    _server.on("/api/mix/save", HTTP_POST, [this]() { handleMixSave(); });
    _server.on("/api/mix/del", HTTP_POST, [this]() { handleMixDel(); });
    _server.on("/api/model/mc3", HTTP_POST, [this]() { handleModelMc3(); });
    _server.on("/api/chlim", HTTP_POST, [this]() { handleChLim(); });
    _server.on("/api/cal/in", HTTP_POST, [this]() { handleCalIn(); });
    _server.on("/api/cal/thr", HTTP_POST, [this]() { handleCalThr(); });
    _server.on("/api/rearm", HTTP_POST, [this]() { handleRearm(); });
    _server.on("/api/cyrf", HTTP_POST, [this]() { handleCyrf(); });
    _server.on("/api/bind", HTTP_POST, [this]() { handleBind(); });
    _server.on("/api/info", HTTP_POST, [this]() { handleInfo(); });
    _server.on("/api/wifi/power", HTTP_POST, [this]() { handleWifiPower(); });
    _server.on("/api/wifi/sta", HTTP_POST, [this]() { handleWifiSta(); });
    _server.on("/api/wifi/scan", HTTP_POST, [this]() { handleWifiScan(); });
    _server.on("/api/hw/cfg", HTTP_POST, [this]() { handleHwCfg(); });
    _server.on("/api/imu/cal", HTTP_POST, [this]() { handleImuCal(); });
    _server.on("/api/imu/neutral", HTTP_POST, [this]() { handleImuNeutral(); });
    _server.on("/api/imu/cfg", HTTP_POST, [this]() { handleImuCfg(); });
    _server.on("/api/elrs/wifi", HTTP_POST, [this]() { handleElrsWifi(); });
    _server.on("/api/cli", HTTP_POST, [this]() { handleCli(); });
    _server.on("/api/boot", HTTP_POST, [this]() { handleBoot(); });
    _server.on("/api/swim/probe", HTTP_POST, [this]() { handleSwimProbe(); });
    _server.on("/api/fw/stm8", HTTP_POST,
               [this]() { handleFwStm8Done(); },
               [this]() { handleFwStm8Upload(); });
    _server.on("/api/fw/esp", HTTP_POST,
               [this]() { handleFwEspDone(); },
               [this]() { handleFwEspUpload(); });
}

void TqiWebUi::handleRoot() {
    _server.sendHeader("Content-Encoding", "gzip");
    _server.sendHeader("Cache-Control", "no-cache");
    _server.send_P(200, "text/html; charset=utf-8",
                   reinterpret_cast<const char *>(TQI_WEB_HTML_GZ),
                   TQI_WEB_HTML_GZ_LEN);
}

void TqiWebUi::handleGetState() {
    const auto &in  = _uart.input();
    const auto &st  = _uart.stats();
    const auto &s   = _uart.status();
    const auto &inf = _uart.info();

    char uid[40] = "";
    if (inf.valid) {
        char *q = uid;
        for (int i = 0; i < 12; ++i) {
            q += snprintf(q, sizeof(uid) - (q - uid), "%02X%s", inf.uid[i], (i == 11) ? "" : " ");
        }
    }

    const auto &cs  = _crsf.stats();
    const char *wip_s = "";
    char wip_buf[20];
    snprintf(wip_buf, sizeof(wip_buf), "%s", ip().toString().c_str());
    wip_s = wip_buf;
    const int32_t wrssi = (_wifi_state == WIFI_STATE_STA_OK) ? WiFi.RSSI() : 0;

    char buf[1850];
    int n = snprintf(buf, sizeof(buf),
        "{\"fresh\":%s,\"hb\":%s,\"hz\":%.1f,\"ok\":%lu,\"drops\":%lu,\"crc\":%lu,"
        "\"raw\":[%u,%u,%u,%u],\"btns\":[%d,%d,%d],\"max_ch\":%u,\"th_norm\":%d,\"arm_blk\":%s,"
        "\"ch_norm\":[",
        _uart.isFresh() ? "true" : "false",
        in.stm_link_ok ? "true" : "false",
        st.telem_hz, st.frames_ok, st.seq_drops, st.crc_errors,
        in.steering, in.throttle, in.steering_trim, in.function_knob,
        in.rocker ? 1 : 0, in.menu ? 1 : 0, in.set ? 1 : 0,
        _out.max_ch, _out.src_norm[SRC_TH], _out.arm_blocked ? "true" : "false");
    for (uint8_t c = 0; c < NUM_OUTPUT_CH; ++c) {
        n += snprintf(buf + n, sizeof(buf) - n, "%s%d", c ? "," : "", _out.ch_norm[c]);
    }
    n += snprintf(buf + n, sizeof(buf) - n, "],\"ch_us\":[");
    for (uint8_t c = 0; c < NUM_OUTPUT_CH; ++c) {
        n += snprintf(buf + n, sizeof(buf) - n, "%s%d", c ? "," : "", _out.ch_us[c]);
    }
    snprintf(buf + n, sizeof(buf) - n,
        "],\"thr_mode\":%u,\"thr_safe\":%s,"
        "\"fw\":\"%u.%u\",\"esp_fw\":\"%s\",\"optbl\":%s,\"cyrf\":%s,\"cyrf_ok\":%s,\"binding\":%s,"
        "\"gd\":%u,\"gon\":%u,\"goff\":%u,\"rd\":%u,\"ron\":%u,\"roff\":%u,"
        "\"uid\":\"%s\",\"wifi_pwr\":%u,\"wifi_mode\":\"%s\",\"wifi_ip\":\"%s\",\"wifi_rssi\":%ld,"
        "\"wifi_host\":\"%s\",\"ota_busy\":%s,"
        "\"bat_mv\":%u,\"bat_pct\":%u,\"bat_usb\":%s,\"bat_warn\":%s,\"bat_crit\":%s,"
        "\"oled_ok\":%s,\"oled_addr\":\"0x%02X\",\"oled_h\":%u,\"oled_flip\":%u,"
        "\"imu_ok\":%s,\"imu_int\":%s,\"imu_r\":%.1f,\"imu_p\":%.1f,\"imu_yr\":%.1f,"
        "\"imu_n\":[%d,%d,%d],"
        "\"heap\":%lu,\"fs_ok\":%s,\"fs_used\":%lu,\"fs_total\":%lu,"
        "\"sync_q\":%u,\"sync_ok\":%lu,\"sync_err\":%lu,"
        "\"crsf\":%s,\"crsf_baud\":%lu,\"crsf_rate\":%u,\"crsf_sync\":%s,"
        "\"crsf_int\":%lu,\"crsf_off\":%ld,\"crsf_sup\":%s,\"crsf_tx\":%lu,"
        "\"crsf_rx\":%lu,\"crsf_link\":%s,\"crsf_lq\":%u,\"crsf_rssi\":%u,\"crsf_snr\":%d,\"crsf_dl_lq\":%u,\"crsf_pwr\":%u,\"elrs_wifi\":\"%s\","
        "\"vb_ok\":%s,\"vb_dv\":%u,\"vb_da\":%u,\"vb_mah\":%lu,\"vb_pct\":%u,"
        "\"gps_ok\":%s,\"gps_lat\":%ld,\"gps_lon\":%ld,\"gps_spd\":%u,\"gps_hdg\":%u,\"gps_alt\":%d,\"gps_sat\":%u,"
        "\"att_ok\":%s,\"att_r\":%d,\"att_p\":%d,\"att_y\":%d,\"fm\":\"%s\",\"vario\":%d}",
        _out.thr_mode, _out.thr_safe ? "true" : "false",
        s.fw_major, s.fw_minor, TQI_ESP_FW_VERSION,
        s.optbl_en() ? "true" : "false",
        s.cyrf_enabled() ? "true" : "false",
        s.cyrf_ok() ? "true" : "false",
        s.binding() ? "true" : "false",
        s.green_duty, s.green_on_ms, s.green_off_ms,
        s.red_duty, s.red_on_ms, s.red_off_ms,
        uid, _store.cfg().wifi_tx_power_quarter_dbm,
        wifiStateName(), wip_s, static_cast<long>(wrssi),
        _store.cfg().wifi_host[0] ? _store.cfg().wifi_host : "tqi",
        _ota_busy ? "true" : "false",
        _bat_mv, _bat_pct, _bat_usb ? "true" : "false",
        _bat_warn ? "true" : "false", _bat_crit ? "true" : "false",
        _oled_ok ? "true" : "false", _oled_addr,
        _store.cfg().oled_height, _store.cfg().oled_flip,
        (_mpu && _mpu->isPresent()) ? "true" : "false",
        (_mpu && _mpu->reading().int_seen) ? "true" : "false",
        _mpu ? _mpu->reading().rel_roll_deg : 0.0f,
        _mpu ? _mpu->reading().rel_pitch_deg : 0.0f,
        _mpu ? _mpu->reading().world_yaw_dps : 0.0f,
        _mpu ? _mpu->reading().norm_roll : 0,
        _mpu ? _mpu->reading().norm_pitch : 0,
        _mpu ? _mpu->reading().norm_yaw_rate : 0,
        static_cast<unsigned long>(ESP.getFreeHeap()),
        _store.fsReady() ? "true" : "false",
        static_cast<unsigned long>(_store.fsUsedBytes()),
        static_cast<unsigned long>(_store.fsTotalBytes()),
        _uart.syncPending(), _uart.syncOkCount(), _uart.syncErrCount(),
        cs.active ? "true" : "false", cs.baud, cs.eff_rate_hz,
        cs.sync_locked ? "true" : "false",
        cs.sync_interval_us, static_cast<long>(cs.sync_offset_us),
        cs.tx_suppressed ? "true" : "false", cs.tx_frames,
        cs.rx_frames, cs.link.valid ? "true" : "false",
        cs.link.valid ? cs.link.uplink_lq : 0,
        cs.link.valid ? cs.link.uplink_rssi_1 : 0,
        cs.link.valid ? cs.link.uplink_snr : 0,
        cs.link.valid ? cs.link.downlink_lq : 0,
        cs.link.valid ? CrsfTx::txPowerMw(cs.link.tx_power) : 0,
        _crsf.elrsWifiStatusText(),
        cs.batt.valid ? "true" : "false", cs.batt.voltage_dv, cs.batt.current_da,
        static_cast<unsigned long>(cs.batt.capacity_mah), cs.batt.remaining_pct,
        cs.gps.valid ? "true" : "false", static_cast<long>(cs.gps.lat_e7), static_cast<long>(cs.gps.lon_e7),
        cs.gps.speed_dkmh, cs.gps.heading_cdeg, cs.gps.alt_m, cs.gps.sats,
        cs.att.valid ? "true" : "false", cs.att.roll_ddeg, cs.att.pitch_ddeg, cs.att.yaw_ddeg,
        cs.fmode.valid ? cs.fmode.mode : "", cs.vario.valid ? cs.vario.vspeed_cms : 0);

    _server.send(200, "application/json", buf);
}

void TqiWebUi::handleGetConfig() {
    const auto &c = _store.cfg();
    String s;
    s.reserve(8192);
    s += "{\"active\":"; s += c.active_model;
    s += ",\"wifi_pwr\":"; s += c.wifi_tx_power_quarter_dbm;
    s += ",\"wifi_ssid\":"; appendJsonEscaped(s, c.wifi_ssid);
    s += ",\"wifi_pass_set\":"; s += (c.wifi_pass[0] != '\0') ? "true" : "false";
    s += ",\"wifi_host\":"; appendJsonEscaped(s, c.wifi_host[0] ? c.wifi_host : "tqi");
    s += ",\"vbat_warn\":"; s += c.vbat_warn_mv;
    s += ",\"vbat_crit\":"; s += c.vbat_crit_mv;
    s += ",\"vbat_scale\":"; s += c.vbat_scale_pm;
    s += ",\"oled_h\":"; s += c.oled_height;
    s += ",\"oled_flip\":"; s += c.oled_flip;
    s += ",\"imu_axes\":["; s += c.mpu.axis_fwd; s += ','; s += c.mpu.axis_right; s += ','; s += c.mpu.axis_up; s += ']';
    s += ",\"imu_nroll\":"; s += String(c.mpu.neutral_roll_deg, 1);
    s += ",\"imu_npitch\":"; s += String(c.mpu.neutral_pitch_deg, 1);
    s += ",\"imu_tilt_full\":"; s += static_cast<int32_t>(c.mpu.tilt_full_deg + 0.5f);
    s += ",\"imu_tilt_db\":"; s += String(c.mpu.tilt_deadband_deg, 1);
    s += ",\"imu_yaw_full\":"; s += static_cast<int32_t>(c.mpu.yaw_full_dps + 0.5f);
    s += ",\"imu_yaw_db\":"; s += static_cast<int32_t>(c.mpu.yaw_deadband_dps + 0.5f);
    s += ",\"thr_cal\":{\"fwd\":"; s += c.thr_cal.full_fwd;
    s += ",\"rev\":"; s += c.thr_cal.full_rev;
    s += ",\"m50\":"; s += c.thr_cal.mid_50_50;
    s += ",\"m70\":"; s += c.thr_cal.mid_70_30;
    s += "},\"models\":[";
    for (uint8_t i = 0; i < MAX_MODELS; ++i) {
        if (i) s += ',';
        const auto &m = c.models[i];
        s += "{\"used\":"; s += m.used;
        s += ",\"name\":"; appendJsonEscaped(s, m.name);
        s += ",\"mod\":"; s += m.module_type;
        s += ",\"subproto\":"; s += m.rf_subproto;
        s += ",\"rxnum\":"; s += m.rf_rx_num;
        s += ",\"tdiv\":"; s += m.stm_telem_div;
        s += ",\"crsf_baud\":"; s += m.crsf_baud_idx;
        s += ",\"crsf_rate\":"; s += m.crsf_rate_hz;
        s += ",\"crsf_lock\":"; s += m.crsf_phase_lock;
        s += ",\"mc3_rev\":"; s += m.mc3_rev_db;
        s += ",\"mc3_turn\":"; s += m.mc3_turn_db;
        s += ",\"mc3_fwd\":"; s += m.mc3_fwd_db;
        s += ",\"arm_guard\":"; s += m.arm_guard;
        s += ",\"sub\":[";
        for (uint8_t k = 0; k < NUM_OUTPUT_CH; ++k) { if (k) s += ','; s += m.subtrim[k]; }
        s += "],\"min\":[";
        for (uint8_t k = 0; k < NUM_OUTPUT_CH; ++k) { if (k) s += ','; s += m.ch_min[k]; }
        s += "],\"max\":[";
        for (uint8_t k = 0; k < NUM_OUTPUT_CH; ++k) { if (k) s += ','; s += m.ch_max[k]; }
        s += "],\"rev\":[";
        for (uint8_t k = 0; k < NUM_OUTPUT_CH; ++k) { if (k) s += ','; s += m.ch_rev[k]; }
        s += "],\"mixes\":[";
        uint8_t cnt = (m.mix_count <= MAX_MIXES) ? m.mix_count : MAX_MIXES;
        for (uint8_t k = 0; k < cnt; ++k) {
            if (k) s += ',';
            const auto &ml = m.mixes[k];
            s += "{\"ch\":"; s += ml.ch;
            s += ",\"src\":"; s += ml.src;
            s += ",\"weight\":"; s += ml.weight;
            s += ",\"offset\":"; s += ml.offset;
            s += ",\"expo\":"; s += ml.expo;
            s += ",\"op\":"; s += ml.op;
            s += ",\"gate\":"; s += ml.gate;
            s += ",\"name\":"; appendJsonEscaped(s, ml.name);
            s += '}';
        }
        s += "]}";
    }
    s += "]}";
    _server.send(200, "application/json", s);
}

void TqiWebUi::handleModelSelect() {
    int32_t idx;
    if (!jsonGetInt(_server.arg("plain"), "idx", idx) || idx < 0 || idx >= MAX_MODELS) {
        return sendJsonErr(400, "Bad model index");
    }
    _store.setActiveModel(static_cast<uint8_t>(idx));
    _store.saveRadio();
    _store.syncToStm8(_uart);
    sendJsonOk();
}

void TqiWebUi::handleModelCreate() {
    String body = _server.arg("plain");
    int32_t idx;
    char name[MODEL_NAME_LEN] = "";
    if (!jsonGetInt(body, "idx", idx) || idx < 0 || idx >= MAX_MODELS) {
        return sendJsonErr(400, "Bad model index");
    }
    jsonGetStr(body, "name", name, sizeof(name));
    _store.createModel(static_cast<uint8_t>(idx), name);
    _store.setActiveModel(static_cast<uint8_t>(idx));
    _store.saveModel(static_cast<uint8_t>(idx));
    _store.saveRadio();
    _store.syncToStm8(_uart);
    sendJsonOk();
}

void TqiWebUi::handleModelRename() {
    String body = _server.arg("plain");
    int32_t idx;
    char name[MODEL_NAME_LEN];
    if (!jsonGetInt(body, "idx", idx) || idx < 0 || idx >= MAX_MODELS ||
        !jsonGetStr(body, "name", name, sizeof(name)) || name[0] == '\0') {
        return sendJsonErr(400, "Bad rename args");
    }
    _store.cfg().models[idx].used = 1;
    strncpy(_store.cfg().models[idx].name, name, MODEL_NAME_LEN - 1);
    _store.cfg().models[idx].name[MODEL_NAME_LEN - 1] = '\0';
    _store.saveModel(static_cast<uint8_t>(idx));
    sendJsonOk();
}

void TqiWebUi::handleModelDup() {
    String body = _server.arg("plain");
    int32_t src, dst;
    if (!jsonGetInt(body, "src", src) || !jsonGetInt(body, "dst", dst) ||
        !_store.duplicateModel(static_cast<uint8_t>(src), static_cast<uint8_t>(dst))) {
        return sendJsonErr(400, "Bad duplicate args");
    }
    _store.saveModel(static_cast<uint8_t>(dst));
    sendJsonOk();
}

void TqiWebUi::handleModelReset() {
    int32_t idx;
    if (!jsonGetInt(_server.arg("plain"), "idx", idx) || idx < 0 || idx >= MAX_MODELS) {
        return sendJsonErr(400, "Bad index");
    }
    _store.clearModel(static_cast<uint8_t>(idx));
    _store.saveModel(static_cast<uint8_t>(idx));
    if (idx == _store.activeIndex()) _store.syncToStm8(_uart);
    sendJsonOk();
}

void TqiWebUi::handleModelModule() {
    String body = _server.arg("plain");
    int32_t mod = 0, subproto = 0, rxnum = 0, tdiv = 80, crsf_baud = 1, crsf_rate = 250, crsf_lock = 1;
    int32_t arm_guard = _store.activeModel().arm_guard;
    if (!jsonGetInt(body, "mod", mod) || mod < 0 || mod > MOD_ELRS_MLRS) {
        return sendJsonErr(400, "Bad module");
    }
    jsonGetInt(body, "subproto", subproto);
    jsonGetInt(body, "rxnum", rxnum);
    jsonGetInt(body, "tdiv", tdiv);
    jsonGetInt(body, "crsf_baud", crsf_baud);
    jsonGetInt(body, "crsf_rate", crsf_rate);
    jsonGetInt(body, "crsf_lock", crsf_lock);
    jsonGetInt(body, "arm_guard", arm_guard);
    if (subproto < 0 || subproto > 2) subproto = 0;
    if (rxnum < 0 || rxnum > 15) rxnum = 0;
    if (tdiv < 1) tdiv = 1;
    if (tdiv > 250) tdiv = 250;
    if (crsf_baud < 0 || crsf_baud > 2) crsf_baud = 1;
    if (crsf_rate < 50) crsf_rate = 50;
    if (crsf_rate > 1000) crsf_rate = 1000;

    auto &m = _store.activeModel();
    const uint8_t prev_guard = m.arm_guard;
    m.used            = 1;
    if (m.name[0] == '\0') snprintf(m.name, MODEL_NAME_LEN, "Model %u", _store.activeIndex() + 1);
    m.module_type     = static_cast<uint8_t>(mod);
    m.rf_subproto     = static_cast<uint8_t>(subproto);
    m.rf_rx_num       = static_cast<uint8_t>(rxnum);
    m.stm_telem_div   = static_cast<uint8_t>(tdiv);
    m.crsf_baud_idx   = static_cast<uint8_t>(crsf_baud);
    m.crsf_rate_hz    = static_cast<uint16_t>(crsf_rate);
    m.crsf_phase_lock = crsf_lock ? 1 : 0;
    m.arm_guard       = arm_guard ? 1 : 0;
    if (!prev_guard && m.arm_guard) _store.rearmArmGuard();
    _store.saveModel(_store.activeIndex());
    _store.syncToStm8(_uart);
    if (m.module_type == MOD_ELRS_MLRS) {
        _crsf.begin(m.crsf_baud_idx, m.crsf_rate_hz, m.crsf_phase_lock != 0);
    } else {
        _crsf.end();
    }
    sendJsonOk();
}

void TqiWebUi::handleMixSave() {
    String body = _server.arg("plain");
    int32_t idx = -1, ch = 0, src = 0, op = 0, gate = 0, wt = 100, off = 0, expo = 0;
    char name[MIX_NAME_LEN] = "";
    if (!jsonGetInt(body, "idx", idx) || !jsonGetInt(body, "ch", ch) ||
        !jsonGetInt(body, "src", src) || !jsonGetInt(body, "weight", wt)) {
        return sendJsonErr(400, "Missing mix fields");
    }
    jsonGetInt(body, "op", op);
    jsonGetInt(body, "gate", gate);
    jsonGetInt(body, "offset", off);
    jsonGetInt(body, "expo", expo);
    jsonGetStr(body, "name", name, sizeof(name));

    if (ch < 0 || ch >= NUM_OUTPUT_CH || src < 0 || src >= SRC_COUNT ||
        op < 0 || op > OP_REPLACE || gate < 0 || gate > GATE_TRG_ENG ||
        wt < -100 || wt > 100 || off < -100 || off > 100 || expo < -100 || expo > 100) {
        return sendJsonErr(400, "Mix value out of range");
    }

    auto &m = _store.activeModel();
    if (!m.used) {
        m.used = 1;
        if (m.name[0] == '\0') snprintf(m.name, MODEL_NAME_LEN, "Model %u", _store.activeIndex() + 1);
    }
    if (idx < 0) {
        if (m.mix_count >= MAX_MIXES) return sendJsonErr(400, "Max 24 mixes reached");
        idx = m.mix_count++;
    } else if (idx >= m.mix_count) {
        return sendJsonErr(400, "Bad mix index");
    }
    MixLine &ml = m.mixes[idx];
    ml.ch     = static_cast<uint8_t>(ch);
    ml.src    = static_cast<uint8_t>(src);
    ml.op     = static_cast<uint8_t>(op);
    ml.gate   = static_cast<uint8_t>(gate);
    ml.weight = static_cast<int8_t>(wt);
    ml.offset = static_cast<int8_t>(off);
    ml.expo   = static_cast<int8_t>(expo);
    strncpy(ml.name, name, MIX_NAME_LEN - 1);
    ml.name[MIX_NAME_LEN - 1] = '\0';
    _store.saveModel(_store.activeIndex());
    _store.syncToStm8(_uart);
    sendJsonOk();
}

void TqiWebUi::handleMixDel() {
    int32_t idx;
    auto &m = _store.activeModel();
    if (!jsonGetInt(_server.arg("plain"), "idx", idx) || idx < 0 || idx >= m.mix_count) {
        return sendJsonErr(400, "Bad mix index");
    }
    for (int i = idx; i < m.mix_count - 1; ++i) {
        m.mixes[i] = m.mixes[i + 1];
    }
    m.mix_count--;
    _store.saveModel(_store.activeIndex());
    _store.syncToStm8(_uart);
    sendJsonOk();
}

void TqiWebUi::handleModelMc3() {
    String body = _server.arg("plain");
    int32_t rev = 8, turn = 5, fwd = 25;
    auto &m = _store.activeModel();
    rev  = m.mc3_rev_db;
    turn = m.mc3_turn_db;
    fwd  = m.mc3_fwd_db;
    jsonGetInt(body, "rev", rev);
    jsonGetInt(body, "turn", turn);
    jsonGetInt(body, "fwd", fwd);
    if (rev < 0) rev = 0;     if (rev > 40) rev = 40;
    if (turn < 0) turn = 0;   if (turn > 40) turn = 40;
    if (fwd < 5) fwd = 5;     if (fwd > 70) fwd = 70;
    if (fwd < turn) fwd = turn;
    m.mc3_rev_db  = static_cast<uint8_t>(rev);
    m.mc3_turn_db = static_cast<uint8_t>(turn);
    m.mc3_fwd_db  = static_cast<uint8_t>(fwd);
    _store.saveModel(_store.activeIndex());
    sendJsonOk();
}

void TqiWebUi::handleChLim() {
    String body = _server.arg("plain");
    int32_t ch = 0, sub = 0, mn = 1000, mx = 2000, rev = 0;
    if (!jsonGetInt(body, "ch", ch) || ch < 0 || ch >= NUM_OUTPUT_CH) {
        return sendJsonErr(400, "Bad channel");
    }
    jsonGetInt(body, "sub", sub);
    jsonGetInt(body, "min", mn);
    jsonGetInt(body, "max", mx);
    jsonGetInt(body, "rev", rev);
    if (sub < -250) sub = -250; if (sub > 250) sub = 250;
    if (mn < 800) mn = 800;     if (mn > 1500) mn = 1500;
    if (mx < 1500) mx = 1500;   if (mx > 2200) mx = 2200;

    auto &m = _store.activeModel();
    m.subtrim[ch] = static_cast<int16_t>(sub);
    m.ch_min[ch]  = static_cast<uint16_t>(mn);
    m.ch_max[ch]  = static_cast<uint16_t>(mx);
    m.ch_rev[ch]  = rev ? 1 : 0;
    _store.saveModel(_store.activeIndex());
    sendJsonOk();
}

void TqiWebUi::handleCalIn() {
    if (!_uart.isFresh()) return sendJsonErr(409, "No live STM8 telemetry");
    String body = _server.arg("plain");
    int32_t idx;
    char which[8];
    if (!jsonGetInt(body, "idx", idx) || (idx != 0 && idx != 2 && idx != 3) ||
        !jsonGetStr(body, "which", which, sizeof(which))) {
        return sendJsonErr(400, "Bad cal args");
    }
    const auto &in = _uart.input();
    uint16_t raw = (idx == 0) ? in.steering : (idx == 2 ? in.steering_trim : in.function_knob);
    auto &c = _store.cfg().cal[idx];
    if (strcmp(which, "min") == 0) c.min_raw = raw;
    else if (strcmp(which, "mid") == 0) c.mid_raw = raw;
    else if (strcmp(which, "max") == 0) c.max_raw = raw;
    else return sendJsonErr(400, "Bad which");
    _store.saveRadio();
    _store.syncCalToStm8(_uart);
    sendJsonOk();
}

void TqiWebUi::handleCalThr() {
    if (!_uart.isFresh()) return sendJsonErr(409, "No live STM8 telemetry");
    char which[8];
    if (!jsonGetStr(_server.arg("plain"), "which", which, sizeof(which))) {
        return sendJsonErr(400, "Missing which");
    }
    uint16_t raw = _uart.input().throttle;
    auto &t = _store.cfg().thr_cal;
    if (strcmp(which, "fwd") == 0) t.full_fwd = raw;
    else if (strcmp(which, "rev") == 0) t.full_rev = raw;
    else if (strcmp(which, "m50") == 0) { t.mid_50_50 = raw; _store.rearmThrottleDetect(); }
    else if (strcmp(which, "m70") == 0) { t.mid_70_30 = raw; _store.rearmThrottleDetect(); }
    else return sendJsonErr(400, "Bad which");
    _store.saveRadio();
    _store.syncCalToStm8(_uart);
    sendJsonOk();
}

void TqiWebUi::handleRearm() {
    _store.rearmThrottleDetect();
    _store.syncCalToStm8(_uart);
    sendJsonOk();
}

void TqiWebUi::handleCyrf() {
    int32_t en = 0;
    if (!jsonGetInt(_server.arg("plain"), "enable", en)) return sendJsonErr(400, "Missing enable");
    _uart.setCyrf(en != 0);
    sendJsonOk();
}

void TqiWebUi::handleBind() {
    int32_t en = 0;
    if (!jsonGetInt(_server.arg("plain"), "enable", en)) return sendJsonErr(400, "Missing enable");
    _uart.setBind(en != 0);
    sendJsonOk();
}

void TqiWebUi::handleInfo() {
    _uart.requestInfo();
    sendJsonOk();
}

void TqiWebUi::handleWifiPower() {
    int32_t qdbm = 60;
    if (!jsonGetInt(_server.arg("plain"), "qdbm", qdbm) || qdbm < 8 || qdbm > 78) {
        return sendJsonErr(400, "Bad qdbm (8..78)");
    }
    setWifiPower(static_cast<uint8_t>(qdbm));
    _store.saveRadio();
    sendJsonOk();
}

void TqiWebUi::handleImuCal() {
    if (!_mpu || !_mpu->isPresent()) return sendJsonErr(404, "MPU-6050 not detected");
    if (!_mpu->calibrateGyro(_store.cfg().mpu)) return sendJsonErr(500, "Gyro calibration failed");
    _store.saveRadio();
    sendJsonOk();
}

void TqiWebUi::handleImuNeutral() {
    if (!_mpu || !_mpu->isPresent()) return sendJsonErr(404, "MPU-6050 not detected");
    _store.cfg().mpu.neutral_roll_deg  = _mpu->reading().roll_deg;
    _store.cfg().mpu.neutral_pitch_deg = _mpu->reading().pitch_deg;
    _store.saveRadio();
    sendJsonOk();
}

void TqiWebUi::handleImuCfg() {
    String body = _server.arg("plain");
    auto &mp = _store.cfg().mpu;
    int32_t v = 0;
    if (jsonGetInt(body, "tilt_full", v) && v >= 10 && v <= 90)  mp.tilt_full_deg = static_cast<float>(v);
    if (jsonGetInt(body, "yaw_full", v) && v >= 20 && v <= 400)  mp.yaw_full_dps  = static_cast<float>(v);
    if (jsonGetInt(body, "yaw_db", v) && v >= 0 && v <= 50)      mp.yaw_deadband_dps = static_cast<float>(v);
    int p_tdb = findKey(body, "tilt_db");
    if (p_tdb >= 0) {
        double fv = strtod(body.c_str() + p_tdb, nullptr);
        if (fv >= 0.0 && fv <= 15.0) mp.tilt_deadband_deg = static_cast<float>(fv);
    }
    if (jsonGetInt(body, "ax_f", v) && v >= -3 && v <= 3 && v != 0) mp.axis_fwd   = static_cast<int8_t>(v);
    if (jsonGetInt(body, "ax_r", v) && v >= -3 && v <= 3 && v != 0) mp.axis_right = static_cast<int8_t>(v);
    if (jsonGetInt(body, "ax_u", v) && v >= -3 && v <= 3 && v != 0) mp.axis_up    = static_cast<int8_t>(v);
    _store.saveRadio();
    sendJsonOk();
}

void TqiWebUi::handleElrsWifi() {
    const auto st = _crsf.requestElrsWifi();
    char buf[160];
    snprintf(buf, sizeof(buf), "{\"ok\":%s,\"state\":%u,\"msg\":\"%s\"}",
             (st == CrsfTx::ELRS_WIFI_INACTIVE) ? "false" : "true",
             static_cast<unsigned>(st),
             _crsf.elrsWifiStatusText());
    _server.send((st == CrsfTx::ELRS_WIFI_INACTIVE) ? 409 : 200, "application/json", buf);
}

void TqiWebUi::handleWifiSta() {
    String body = _server.arg("plain");
    auto &c = _store.cfg();
    bool clear_all = false;
    bool clear_pass = false;
    jsonGetBool(body, "clear", clear_all);
    jsonGetBool(body, "clear_pass", clear_pass);

    if (clear_all) {
        c.wifi_ssid[0] = '\0';
        c.wifi_pass[0] = '\0';
        _store.saveRadio();
        applyWifiConfig();
        _server.send(200, "application/json", "{\"ok\":true,\"mode\":\"ap\"}");
        return;
    }

    char ssid[WIFI_SSID_LEN] = "";
    char pass[WIFI_PASS_LEN] = "";
    char host_raw[WIFI_HOST_LEN] = "";
    char host_clean[WIFI_HOST_LEN] = "";

    if (!jsonGetStr(body, "ssid", ssid, sizeof(ssid)) || ssid[0] == '\0') {
        return sendJsonErr(400, "SSID required");
    }
    const bool same_ssid = (strcmp(ssid, c.wifi_ssid) == 0);
    const bool has_pass_key = jsonGetStr(body, "pass", pass, sizeof(pass));

    strncpy(c.wifi_ssid, ssid, WIFI_SSID_LEN - 1);
    c.wifi_ssid[WIFI_SSID_LEN - 1] = '\0';

    if (clear_pass) {
        c.wifi_pass[0] = '\0';
    } else if (has_pass_key && pass[0] != '\0') {
        strncpy(c.wifi_pass, pass, WIFI_PASS_LEN - 1);
        c.wifi_pass[WIFI_PASS_LEN - 1] = '\0';
    } else if (!same_ssid) {
        // Switching to a new SSID with blank password means open network
        c.wifi_pass[0] = '\0';
    }

    if (jsonGetStr(body, "host", host_raw, sizeof(host_raw)) && host_raw[0] != '\0') {
        sanitizeHost(host_raw, host_clean, sizeof(host_clean));
        strncpy(c.wifi_host, host_clean, WIFI_HOST_LEN - 1);
        c.wifi_host[WIFI_HOST_LEN - 1] = '\0';
    }

    _store.saveRadio();
    applyWifiConfig();
    char buf[128];
    snprintf(buf, sizeof(buf), "{\"ok\":true,\"mode\":\"connecting\",\"host\":\"%s\"}", c.wifi_host);
    _server.send(200, "application/json", buf);
}

void TqiWebUi::handleWifiScan() {
    int n = WiFi.scanComplete();
    if (!_scan_active && n == WIFI_SCAN_FAILED) {
        if (WiFi.getMode() == WIFI_AP) {
            WiFi.mode(WIFI_AP_STA); // allow background scan without dropping AP clients
        }
        WiFi.scanNetworks(true, false);
        _scan_active = true;
        _server.send(202, "application/json", "{\"ok\":true,\"scanning\":true}");
        return;
    }
    if (n == WIFI_SCAN_RUNNING) {
        _scan_active = true;
        _server.send(202, "application/json", "{\"ok\":true,\"scanning\":true}");
        return;
    }
    _scan_active = false;
    String s;
    s.reserve(512);
    s += "{\"ok\":true,\"scanning\":false,\"nets\":[";
    bool first = true;
    for (int i = 0; i < n && i < 16; ++i) {
        String ssid = WiFi.SSID(i);
        if (ssid.length() == 0) continue;
        // Deduplicate strongest entry for same SSID
        bool dup = false;
        for (int j = 0; j < i; ++j) {
            if (WiFi.SSID(j) == ssid && WiFi.RSSI(j) >= WiFi.RSSI(i)) { dup = true; break; }
        }
        if (dup) continue;
        if (!first) s += ',';
        first = false;
        s += "{\"ssid\":"; appendJsonEscaped(s, ssid.c_str());
        s += ",\"rssi\":"; s += WiFi.RSSI(i);
        s += ",\"enc\":"; s += (WiFi.encryptionType(i) != WIFI_AUTH_OPEN) ? "true" : "false";
        s += '}';
    }
    s += "]}";
    WiFi.scanDelete();
    if (_wifi_state == WIFI_STATE_AP || _wifi_state == WIFI_STATE_AP_FALLBACK) {
        WiFi.mode(WIFI_AP);
    }
    _server.send(200, "application/json", s);
}

void TqiWebUi::handleHwCfg() {
    String body = _server.arg("plain");
    auto &c = _store.cfg();
    int32_t v = 0;
    if (jsonGetInt(body, "vbat_warn", v) && v >= 5600 && v <= 8200) c.vbat_warn_mv = static_cast<uint16_t>(v);
    if (jsonGetInt(body, "vbat_crit", v) && v >= 5200 && v <= 7800) c.vbat_crit_mv = static_cast<uint16_t>(v);
    if (jsonGetInt(body, "vbat_scale", v) && v >= 850 && v <= 1150) c.vbat_scale_pm = static_cast<uint16_t>(v);
    if (jsonGetInt(body, "oled_h", v) && (v == 32 || v == 64)) c.oled_height = static_cast<uint8_t>(v);
    if (jsonGetInt(body, "oled_flip", v)) c.oled_flip = v ? 1 : 0;
    _store.saveRadio();
    sendJsonOk();
}

namespace {
class CliCapture : public Print {
public:
    explicit CliCapture(char *buf, size_t cap) : _buf(buf), _cap(cap) { _buf[0] = '\0'; }
    size_t write(uint8_t c) override {
        if (_len + 1 < _cap) {
            _buf[_len++] = static_cast<char>(c);
            _buf[_len] = '\0';
        }
        return 1;
    }
    size_t length() const { return _len; }
private:
    char  *_buf;
    size_t _cap;
    size_t _len = 0;
};
} // namespace

void TqiWebUi::handleCli() {
    if (!_cli_fn) return sendJsonErr(501, "CLI handler not set");
    String cmd = _server.arg("plain");
    cmd.trim();
    if (cmd.startsWith("{")) {
        char extracted[96] = "";
        if (jsonGetStr(cmd, "cmd", extracted, sizeof(extracted))) cmd = extracted;
    }
    if (cmd.length() == 0 || cmd.length() > 95) {
        return sendJsonErr(400, "Empty or too-long cmd");
    }
    if (cmd.startsWith("swim flash")) {
        return sendJsonErr(400, "Use FW tab for STM8 flashing");
    }
    char out_buf[1400];
    CliCapture cap(out_buf, sizeof(out_buf));
    _cli_fn(cmd.c_str(), cap);
    _server.send(200, "text/plain; charset=utf-8", out_buf);
}

void TqiWebUi::handleBoot() {
    bool confirm = false;
    if (!jsonGetBool(_server.arg("plain"), "confirm", confirm) || !confirm) {
        return sendJsonErr(400, "Confirmation required");
    }
    _uart.enterBootloader();
    sendJsonOk();
}

void TqiWebUi::handleSwimProbe() {
    const bool prev_hb = _uart.heartbeatEnabled();
    _uart.setHeartbeatEnabled(false);
    SwimProbeInfo p = _swim.probe();
    _uart.setHeartbeatEnabled(prev_hb);
    _store.syncToStm8(_uart);

    if (!p.ok) {
        return sendJsonErr(500, p.err);
    }
    char uid[40];
    char *q = uid;
    for (int i = 0; i < 12; ++i) {
        q += snprintf(q, sizeof(uid) - (q - uid), "%02X%s", p.uid[i], (i == 11) ? "" : " ");
    }
    char buf[224];
    snprintf(buf, sizeof(buf),
             "{\"ok\":true,\"sync_ns\":%lu,\"csr\":\"0x%02X\",\"dm\":\"0x%02X\","
             "\"rop\":\"0x%02X\",\"optbl\":%s,\"uid\":\"%s\"}",
             static_cast<unsigned long>(p.sync_ns), p.swim_csr, p.dm_csr2,
             p.rop, (p.optbl == 0x55 && p.noptbl == 0xAA) ? "true" : "false", uid);
    _server.send(200, "application/json", buf);
}

void TqiWebUi::handleFwStm8Upload() {
    HTTPUpload &up = _server.upload();
    if (up.status == UPLOAD_FILE_START) {
        _upload_ok = false;
        _upload_sz = 0;
        String fn = up.filename;
        fn.toLowerCase();
        _upload_hex = fn.endsWith(".ihx") || fn.endsWith(".hex");
        if (LittleFS.exists(STM8_FW_TMP)) LittleFS.remove(STM8_FW_TMP);
        _upload_f = LittleFS.open(STM8_FW_TMP, "w");
        _upload_ok = static_cast<bool>(_upload_f);
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (_upload_ok && _upload_f) {
            if (_upload_sz + up.currentSize > 220000U) {
                _upload_ok = false;
            } else {
                size_t w = _upload_f.write(up.buf, up.currentSize);
                _upload_sz += w;
                if (w != up.currentSize) _upload_ok = false;
            }
        }
    } else if (up.status == UPLOAD_FILE_END) {
        if (_upload_f) {
            _upload_f.flush();
            _upload_f.close();
        }
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        if (_upload_f) _upload_f.close();
        LittleFS.remove(STM8_FW_TMP);
        _upload_ok = false;
    }
}

void TqiWebUi::handleFwStm8Done() {
    if (!_upload_ok || _upload_sz == 0) {
        LittleFS.remove(STM8_FW_TMP);
        return sendJsonErr(400, "Upload failed or too large");
    }
    const bool prev_hb = _uart.heartbeatEnabled();
    _uart.setHeartbeatEnabled(false);
    SwimFlashResult r = _swim.flashFile(STM8_FW_TMP, _upload_hex);
    LittleFS.remove(STM8_FW_TMP);
    _uart.setHeartbeatEnabled(prev_hb);
    if (r.ok) {
        _store.syncToStm8(_uart);
    }

    if (!r.ok) {
        return sendJsonErr(500, r.err);
    }
    char buf[160];
    snprintf(buf, sizeof(buf),
             "{\"ok\":true,\"bytes\":%lu,\"blocks\":%lu,\"verified\":%s,\"ms\":%lu}",
             static_cast<unsigned long>(r.bytes),
             static_cast<unsigned long>(r.blocks),
             r.verified ? "true" : "false",
             static_cast<unsigned long>(r.elapsed_ms));
    _server.send(200, "application/json", buf);
}

void TqiWebUi::handleFwEspUpload() {
    HTTPUpload &up = _server.upload();
    if (up.status == UPLOAD_FILE_START) {
        _ota_busy     = true;
        _ota_ok       = false;
        _ota_magic_ok = false;
        _ota_bytes    = 0;
        _ota_err      = "";
        // Enforce No Pulses failsafe while writing OTA flash partition
        _crsf.end();

        String fn = up.filename;
        fn.toLowerCase();
        if (!fn.endsWith(".bin")) {
            _ota_err = "Expected ESP32-C3 .bin image";
            return;
        }
        if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
            _ota_err = "Update.begin failed (not enough OTA space)";
            return;
        }
        _ota_ok = true;
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (!_ota_ok) return;
        if (!_ota_magic_ok && up.currentSize > 0) {
            // Sanity check ESP32-C3 app image header byte (0xE9)
            if (up.buf[0] != 0xE9) {
                Update.abort();
                _ota_ok = false;
                _ota_err = "Invalid ESP32 image (missing 0xE9 magic)";
                return;
            }
            _ota_magic_ok = true;
        }
        size_t w = Update.write(up.buf, up.currentSize);
        if (w != up.currentSize) {
            Update.abort();
            _ota_ok = false;
            _ota_err = "Flash write failed";
            return;
        }
        _ota_bytes += w;
    } else if (up.status == UPLOAD_FILE_END) {
        if (!_ota_ok) return;
        if (_ota_bytes < 4096 || !Update.end(true)) {
            Update.abort();
            _ota_ok = false;
            _ota_err = "Update verify/finalize failed";
        }
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        if (Update.isRunning()) Update.abort();
        _ota_ok   = false;
        _ota_busy = false;
        _ota_err  = "Upload aborted";
    }
}

void TqiWebUi::handleFwEspDone() {
    _ota_busy = false;
    if (!_ota_ok || _ota_bytes == 0) {
        if (Update.isRunning()) Update.abort();
        return sendJsonErr(400, (_ota_err && _ota_err[0]) ? _ota_err : "OTA update failed");
    }
    _reboot_pending = true;
    _reboot_at_ms   = millis() + OTA_REBOOT_DELAY_MS;
    char buf[128];
    snprintf(buf, sizeof(buf),
             "{\"ok\":true,\"bytes\":%lu,\"reboot\":true}",
             static_cast<unsigned long>(_ota_bytes));
    _server.send(200, "application/json", buf);
}
