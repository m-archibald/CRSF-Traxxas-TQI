#include "web_ui.h"
#include "web_ui_html.h"
#include <LittleFS.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <string.h>
#include <stdlib.h>

namespace {
constexpr const char *STM8_FW_TMP = "/tmp_stm8.fw";
}

TqiWebUi::TqiWebUi(TqiUart &uart, ModelStore &store, CrsfTx &crsf, Stm8Swim &swim)
    : _uart(uart), _store(store), _crsf(crsf), _swim(swim) {}

void TqiWebUi::begin(const char *ap_ssid, const char *ap_pass) {
    WiFi.mode(WIFI_AP);
    const IPAddress ap_ip(10, 0, 0, 1);
    const IPAddress ap_gw(10, 0, 0, 1);
    const IPAddress ap_mask(255, 255, 255, 0);
    WiFi.softAPConfig(ap_ip, ap_gw, ap_mask);
    WiFi.softAP(ap_ssid, ap_pass);
    setWifiPower(_store.cfg().wifi_tx_power_quarter_dbm);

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

IPAddress TqiWebUi::ip() const {
    return WiFi.softAPIP();
}

void TqiWebUi::update(const MixerOutputs &last_out) {
    _out = last_out;
    if (_running) {
        _server.handleClient();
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
    _server.on("/api/chlim", HTTP_POST, [this]() { handleChLim(); });
    _server.on("/api/cal/in", HTTP_POST, [this]() { handleCalIn(); });
    _server.on("/api/cal/thr", HTTP_POST, [this]() { handleCalThr(); });
    _server.on("/api/rearm", HTTP_POST, [this]() { handleRearm(); });
    _server.on("/api/cyrf", HTTP_POST, [this]() { handleCyrf(); });
    _server.on("/api/bind", HTTP_POST, [this]() { handleBind(); });
    _server.on("/api/info", HTTP_POST, [this]() { handleInfo(); });
    _server.on("/api/wifi/power", HTTP_POST, [this]() { handleWifiPower(); });
    _server.on("/api/boot", HTTP_POST, [this]() { handleBoot(); });
    _server.on("/api/swim/probe", HTTP_POST, [this]() { handleSwimProbe(); });
    _server.on("/api/fw/stm8", HTTP_POST,
               [this]() { handleFwStm8Done(); },
               [this]() { handleFwStm8Upload(); });
}

void TqiWebUi::handleRoot() {
    _server.send_P(200, "text/html; charset=utf-8", TQI_WEB_HTML);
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
    char buf[1024];
    int n = snprintf(buf, sizeof(buf),
        "{\"fresh\":%s,\"hb\":%s,\"hz\":%.1f,\"ok\":%lu,\"drops\":%lu,\"crc\":%lu,"
        "\"raw\":[%u,%u,%u,%u],\"btns\":[%d,%d,%d],\"max_ch\":%u,"
        "\"ch_norm\":[",
        _uart.isFresh() ? "true" : "false",
        in.stm_link_ok ? "true" : "false",
        st.telem_hz, st.frames_ok, st.seq_drops, st.crc_errors,
        in.steering, in.throttle, in.steering_trim, in.function_knob,
        in.rocker ? 1 : 0, in.menu ? 1 : 0, in.set ? 1 : 0,
        _out.max_ch);
    for (uint8_t c = 0; c < NUM_OUTPUT_CH; ++c) {
        n += snprintf(buf + n, sizeof(buf) - n, "%s%d", c ? "," : "", _out.ch_norm[c]);
    }
    n += snprintf(buf + n, sizeof(buf) - n, "],\"ch_us\":[");
    for (uint8_t c = 0; c < NUM_OUTPUT_CH; ++c) {
        n += snprintf(buf + n, sizeof(buf) - n, "%s%d", c ? "," : "", _out.ch_us[c]);
    }
    snprintf(buf + n, sizeof(buf) - n,
        "],\"thr_mode\":%u,\"thr_safe\":%s,"
        "\"fw\":\"%u.%u\",\"optbl\":%s,\"cyrf\":%s,\"cyrf_ok\":%s,\"binding\":%s,"
        "\"gd\":%u,\"gon\":%u,\"goff\":%u,\"rd\":%u,\"ron\":%u,\"roff\":%u,"
        "\"uid\":\"%s\",\"wifi_pwr\":%u,\"heap\":%lu,\"fs_ok\":%s,\"fs_used\":%lu,\"fs_total\":%lu,"
        "\"sync_q\":%u,\"sync_ok\":%lu,\"sync_err\":%lu,"
        "\"crsf\":%s,\"crsf_baud\":%lu,\"crsf_rate\":%u,\"crsf_sync\":%s,"
        "\"crsf_int\":%lu,\"crsf_off\":%ld,\"crsf_sup\":%s,\"crsf_tx\":%lu,"
        "\"crsf_rx\":%lu,\"crsf_link\":%s,\"crsf_lq\":%u,\"crsf_rssi\":%u}",
        _out.thr_mode, _out.thr_safe ? "true" : "false",
        s.fw_major, s.fw_minor,
        s.optbl_en() ? "true" : "false",
        s.cyrf_enabled() ? "true" : "false",
        s.cyrf_ok() ? "true" : "false",
        s.binding() ? "true" : "false",
        s.green_duty, s.green_on_ms, s.green_off_ms,
        s.red_duty, s.red_on_ms, s.red_off_ms,
        uid, _store.cfg().wifi_tx_power_quarter_dbm,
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
        cs.link.valid ? cs.link.uplink_rssi_1 : 0);

    _server.send(200, "application/json", buf);
}

void TqiWebUi::handleGetConfig() {
    const auto &c = _store.cfg();
    String s;
    s.reserve(8192);
    s += "{\"active\":"; s += c.active_model;
    s += ",\"wifi_pwr\":"; s += c.wifi_tx_power_quarter_dbm;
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
    if (!jsonGetInt(body, "mod", mod) || mod < 0 || mod > MOD_ELRS_MLRS) {
        return sendJsonErr(400, "Bad module");
    }
    jsonGetInt(body, "subproto", subproto);
    jsonGetInt(body, "rxnum", rxnum);
    jsonGetInt(body, "tdiv", tdiv);
    jsonGetInt(body, "crsf_baud", crsf_baud);
    jsonGetInt(body, "crsf_rate", crsf_rate);
    jsonGetInt(body, "crsf_lock", crsf_lock);
    if (subproto < 0 || subproto > 2) subproto = 0;
    if (rxnum < 0 || rxnum > 15) rxnum = 0;
    if (tdiv < 1) tdiv = 1;
    if (tdiv > 250) tdiv = 250;
    if (crsf_baud < 0 || crsf_baud > 2) crsf_baud = 1;
    if (crsf_rate < 50) crsf_rate = 50;
    if (crsf_rate > 1000) crsf_rate = 1000;

    auto &m = _store.activeModel();
    m.used            = 1;
    if (m.name[0] == '\0') snprintf(m.name, MODEL_NAME_LEN, "Model %u", _store.activeIndex() + 1);
    m.module_type     = static_cast<uint8_t>(mod);
    m.rf_subproto     = static_cast<uint8_t>(subproto);
    m.rf_rx_num       = static_cast<uint8_t>(rxnum);
    m.stm_telem_div   = static_cast<uint8_t>(tdiv);
    m.crsf_baud_idx   = static_cast<uint8_t>(crsf_baud);
    m.crsf_rate_hz    = static_cast<uint16_t>(crsf_rate);
    m.crsf_phase_lock = crsf_lock ? 1 : 0;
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
        op < 0 || op > OP_REPLACE || gate < 0 || gate > GATE_SET ||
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
