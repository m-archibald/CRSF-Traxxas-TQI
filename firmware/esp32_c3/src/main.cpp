#include <Arduino.h>
#include <LittleFS.h>
#include "tqi_uart.h"
#include "model_store.h"
#include "crsf_tx.h"
#include "stm8_swim.h"
#include "web_ui.h"

static TqiUart      tqi(Serial1);
static ModelStore   store;
static CrsfTx       crsf(Serial0);
static Stm8Swim     swim;
static TqiWebUi     web(tqi, store, crsf, swim);
static MixerOutputs mixer_out{};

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

static void printHelp() {
    Serial.println(F("\nCommands:"));
    Serial.println(F("  stream on|off                 - toggle 10 Hz USB readout"));
    Serial.println(F("  ip                            - print WebUI Wi-Fi mode, IP & mDNS"));
    Serial.println(F("  wifi [set <ssid> [pass]|clear]- show or configure home Wi-Fi STA"));
    Serial.println(F("  models                        - list stored models"));
    Serial.println(F("  model <1-8>                   - switch active model"));
    Serial.println(F("  hb on|off                     - toggle 1 Hz heartbeat to STM8"));
    Serial.println(F("  led <0|1> <0-100> [on] [off]  - 0=Green, 1=Red, duty%, blink ms"));
    Serial.println(F("  cyrf <0|1>                    - 0=reset/OFF, 1=enabled"));
    Serial.println(F("  status                        - request & print MSG_STATUS"));
    Serial.println(F("  rf off|tq2|tq1|tqi|bind|cancel|div <n> - test Traxxas CYRF6936"));
    Serial.println(F("  info                          - request FW/OPTBL/UID"));
    Serial.println(F("  stats                         - print UART & CRSF counters"));
    Serial.println(F("  cal                           - push calibrated endpoints to STM8"));
    Serial.println(F("  swim probe|reset|flash <bytes>- probe/reset/flash STM8 Intel HEX via SWIM"));
    Serial.println(F("  boot                          - kick STM8 to UART3 ROM bootloader"));
    Serial.println(F("  help                          - show this help"));
}

static void handleConsoleLine(char *line) {
    while (*line == ' ' || *line == '\t') line++;
    size_t n = strlen(line);
    while (n > 0 && (line[n - 1] == ' ' || line[n - 1] == '\r' || line[n - 1] == '\n')) {
        line[--n] = '\0';
    }
    if (n == 0) return;

    char *tok = strtok(line, " ");
    if (!tok) return;

    if (strcmp(tok, "help") == 0) {
        printHelp();
    } else if (strcmp(tok, "ip") == 0) {
        const char *host = store.cfg().wifi_host[0] ? store.cfg().wifi_host : "tqi";
        Serial.printf("Wi-Fi=%s  IP=http://%s/  mDNS=http://%s.local/  SSID=%s\n",
                      web.wifiStateName(), web.ip().toString().c_str(), host,
                      store.cfg().wifi_ssid[0] ? store.cfg().wifi_ssid : "TQi-Config");
    } else if (strcmp(tok, "wifi") == 0) {
        char *sub = strtok(nullptr, " ");
        if (!sub) {
            Serial.printf("mode=%s sta_ssid='%s' pass_set=%d host='%s' ip=%s\n",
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
            Serial.println(F("Home Wi-Fi cleared -> switching to AP (TQi-Config / 10.0.0.1)"));
        } else if (strcmp(sub, "set") == 0) {
            char *ssid = strtok(nullptr, " ");
            char *pass = strtok(nullptr, "");
            if (!ssid || !ssid[0]) {
                Serial.println(F("Usage: wifi set <ssid> [password]"));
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
            Serial.printf("Home Wi-Fi saved ('%s') -> connecting (15 s -> AP fallback)\n",
                          store.cfg().wifi_ssid);
        } else {
            Serial.println(F("Usage: wifi [set <ssid> [pass] | clear]"));
        }
    } else if (strcmp(tok, "models") == 0) {
        for (uint8_t i = 0; i < MAX_MODELS; ++i) {
            Serial.printf("  %s%u: %s (%u mixes)\n",
                          i == store.activeIndex() ? "* " : "  ",
                          i + 1, store.cfg().models[i].name, store.cfg().models[i].mix_count);
        }
    } else if (strcmp(tok, "model") == 0) {
        char *arg = strtok(nullptr, " ");
        int idx = arg ? atoi(arg) - 1 : -1;
        if (store.setActiveModel(static_cast<uint8_t>(idx))) {
            store.saveRadio();
            store.syncToStm8(tqi);
            Serial.printf("Active model -> %d: %s\n", idx + 1, store.activeModel().name);
        } else {
            Serial.println(F("Usage: model <1-8>"));
        }
    } else if (strcmp(tok, "stream") == 0) {
        char *arg = strtok(nullptr, " ");
        if (arg) print_stream = (strcmp(arg, "on") == 0 || strcmp(arg, "1") == 0);
        Serial.printf("stream=%s\n", print_stream ? "on" : "off");
    } else if (strcmp(tok, "hb") == 0) {
        char *arg = strtok(nullptr, " ");
        if (arg) tqi.setHeartbeatEnabled(strcmp(arg, "on") == 0 || strcmp(arg, "1") == 0);
        Serial.printf("hb=%s\n", tqi.heartbeatEnabled() ? "on" : "off");
    } else if (strcmp(tok, "led") == 0) {
        char *a0 = strtok(nullptr, " ");
        char *a1 = strtok(nullptr, " ");
        char *a2 = strtok(nullptr, " ");
        char *a3 = strtok(nullptr, " ");
        if (!a0 || !a1) {
            Serial.println(F("Usage: led <0|1> <duty 0-100> [on_ms] [off_ms]"));
            return;
        }
        tqi.setLed(atoi(a0), atoi(a1), a2 ? atoi(a2) : 0, a3 ? atoi(a3) : 0);
    } else if (strcmp(tok, "cyrf") == 0) {
        char *arg = strtok(nullptr, " ");
        if (!arg) { Serial.println(F("Usage: cyrf <0|1>")); return; }
        tqi.setCyrf(atoi(arg) != 0);
    } else if (strcmp(tok, "status") == 0) {
        tqi.requestStatus();
        const auto &st = tqi.status();
        if (st.valid) {
            Serial.printf("STATUS fw=%u.%u link=%d cyrf_en=%d cyrf_ok=%d bind=%d optbl=%d G=%u%%(%u/%u) R=%u%%(%u/%u)\n",
                          st.fw_major, st.fw_minor,
                          st.link_ok() ? 1 : 0,
                          st.cyrf_enabled() ? 1 : 0,
                          st.cyrf_ok() ? 1 : 0,
                          st.binding() ? 1 : 0,
                          st.optbl_en() ? 1 : 0,
                          st.green_duty, st.green_on_ms, st.green_off_ms,
                          st.red_duty, st.red_on_ms, st.red_off_ms);
        } else {
            Serial.println(F("STATUS requested (waiting for reply)"));
        }
    } else if (strcmp(tok, "rf") == 0) {
        char *sub = strtok(nullptr, " ");
        if (!sub) {
            Serial.println(F("Usage: rf off|tq2|tq1|tqi|bind|cancel [rx_num] [telem_div]"));
        } else if (strcmp(sub, "off") == 0) {
            tqi.setMode(0, 0, 1);
            Serial.println(F("TX CMD_SET_MODE -> SCAN_ONLY (CYRF OFF, full ~7 kHz telem)"));
        } else if (strcmp(sub, "tq2") == 0 || strcmp(sub, "tq1") == 0 || strcmp(sub, "tqi") == 0) {
            char *rxa = strtok(nullptr, " ");
            char *tda = strtok(nullptr, " ");
            uint8_t mode = (strcmp(sub, "tq2") == 0) ? 1 : (strcmp(sub, "tq1") == 0 ? 2 : 3);
            uint8_t rx_num = rxa ? static_cast<uint8_t>(atoi(rxa) & 0x0F) : 0;
            uint8_t tdiv = tda ? static_cast<uint8_t>(atoi(tda)) : 80;
            if (tdiv == 0) tdiv = 80;
            store.syncCalToStm8(tqi);
            tqi.setMode(mode, rx_num, tdiv);
            Serial.printf("TX CMD_SET_MODE -> %s (mode=%u rx_num=%u tdiv=%u)\n",
                          sub, mode, rx_num, tdiv);
        } else if (strcmp(sub, "bind") == 0) {
            tqi.setBind(true);
            Serial.println(F("TX CMD_BIND -> START"));
        } else if (strcmp(sub, "cancel") == 0) {
            tqi.setBind(false);
            Serial.println(F("TX CMD_BIND -> CANCEL"));
        } else {
            Serial.println(F("Usage: rf off|tq2|tq1|tqi|bind|cancel [rx_num] [telem_div]"));
        }
    } else if (strcmp(tok, "info") == 0) {
        tqi.requestInfo();
    } else if (strcmp(tok, "stats") == 0) {
        const auto &st = tqi.stats();
        const auto &cs = crsf.stats();
        Serial.printf("hz=%.1f ok=%lu drops=%lu crc=%lu fresh=%d model=%u(%s)\n",
                      st.telem_hz, st.frames_ok, st.seq_drops, st.crc_errors,
                      tqi.isFresh() ? 1 : 0,
                      store.activeIndex() + 1, store.activeModel().name);
        Serial.printf("crsf active=%d baud=%lu rate=%uHz lock=%d(off=%ldus) tx=%lu rx=%lu lq=%u rssi=-%u\n",
                      cs.active ? 1 : 0, cs.baud, cs.eff_rate_hz,
                      cs.sync_locked ? 1 : 0, static_cast<long>(cs.sync_offset_us),
                      cs.tx_frames, cs.rx_frames,
                      cs.link.valid ? cs.link.uplink_lq : 0,
                      cs.link.valid ? cs.link.uplink_rssi_1 : 0);
        Serial.printf("sync q=%u ok=%lu err=%lu\n",
                      tqi.syncPending(), tqi.syncOkCount(), tqi.syncErrCount());
    } else if (strcmp(tok, "cal") == 0) {
        store.syncCalToStm8(tqi);
        Serial.println(F("TX CMD_SET_CAL -> STM8 endpoints synced & throttle neutral re-armed"));
    } else if (strcmp(tok, "swim") == 0) {
        char *sub = strtok(nullptr, " ");
        if (sub && strcmp(sub, "reset") == 0) {
            swim.hardwareReset(10);
            Serial.println(F("SWIM: NRST pulsed (GPIO3), pins back to Hi-Z"));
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
                Serial.println(F("SWIM live FAIL"));
            } else {
                Serial.print(F("DM 7F90:"));
                for (int i = 0; i < 10; ++i) Serial.printf(" %02X", dm[i]);
                Serial.printf(" | 0x%04lX:", static_cast<unsigned long>(addr));
                for (size_t i = 0; i < len; ++i) Serial.printf(" %02X", blk[i]);
                Serial.println();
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
                Serial.println(F("SWIM dump FAIL"));
            } else {
                Serial.printf("MEM 0x%04lX:", static_cast<unsigned long>(addr));
                for (size_t i = 0; i < len; ++i) Serial.printf(" %02X", buf[i]);
                Serial.println();
            }
        } else if (sub && strcmp(sub, "flash") == 0) {
            char *sz_arg = strtok(nullptr, " ");
            long expected = sz_arg ? atol(sz_arg) : 0;
            if (expected <= 0 || expected > 220000L) {
                Serial.println(F("Usage: swim flash <hex_byte_len>"));
                return;
            }
            const char *tmp = "/tmp_stm8.fw";
            if (LittleFS.exists(tmp)) LittleFS.remove(tmp);
            File f = LittleFS.open(tmp, "w");
            if (!f) {
                Serial.println(F("SWIM flash ERR: cannot open LittleFS tmp"));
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
                Serial.printf("SWIM flash ERR: got %ld/%ld bytes\n", got, expected);
                return;
            }
            const bool prev_hb = tqi.heartbeatEnabled();
            tqi.setHeartbeatEnabled(false);
            SwimFlashResult r = swim.flashFile(tmp, true);
            LittleFS.remove(tmp);
            tqi.setHeartbeatEnabled(prev_hb);
            if (!r.ok) {
                Serial.printf("SWIM flash FAIL: %s (bytes=%lu blocks=%lu)\n",
                              r.err, static_cast<unsigned long>(r.bytes),
                              static_cast<unsigned long>(r.blocks));
            } else {
                Serial.printf("SWIM FLASH OK: %lu B (%lu blocks) verify=%s in %lu ms\n",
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
                Serial.printf("SWIM probe failed: %s\n", p.err);
            } else {
                Serial.printf("SWIM OK sync=%luns CSR=0x%02X DM=0x%02X ROP=0x%02X OPTBL=%s UID=",
                              static_cast<unsigned long>(p.sync_ns), p.swim_csr, p.dm_csr2,
                              p.rop, (p.optbl == 0x55 && p.noptbl == 0xAA) ? "ON" : "OFF");
                for (int i = 0; i < 12; ++i) {
                    Serial.printf("%02X%s", p.uid[i], (i == 11) ? "\n" : " ");
                }
            }
            store.syncToStm8(tqi);
        }
    } else if (strcmp(tok, "boot") == 0) {
        Serial.println(F("TX CMD_ENTER_BOOT -> STM8 resets to UART3 ROM bootloader (8E1, 0x7F, 1s window)"));
        tqi.enterBootloader();
    } else {
        Serial.printf("Unknown cmd: %s (type 'help')\n", tok);
    }
}

void setup() {
    Serial.begin(115200);
    delay(250);

    Serial.println(F("\nTraxxas TQi ESP32-C3 (UART1 + Models + EdgeTX Mixer + WebUI)"));
    store.begin();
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
    printHelp();
}

void loop() {
    tqi.update();
    store.evaluate(tqi.input(), tqi.isFresh(), mixer_out);
    syncCrsfFromActiveModel();
    crsf.update(mixer_out);
    web.update(mixer_out);

    while (Serial.available() > 0) {
        char c = static_cast<char>(Serial.read());
        if (c == '\n' || c == '\r') {
            cmd_buf[cmd_len] = '\0';
            handleConsoleLine(cmd_buf);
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
