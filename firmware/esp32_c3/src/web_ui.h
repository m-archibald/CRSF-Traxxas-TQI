#pragma once

#include <WebServer.h>
#include <FS.h>
#include "tqi_uart.h"
#include "model_store.h"
#include "crsf_tx.h"
#include "stm8_swim.h"
#include "mpu6050.h"

class TqiWebUi {
public:
    enum WifiState : uint8_t {
        WIFI_STATE_AP = 0,
        WIFI_STATE_CONNECTING,
        WIFI_STATE_STA_OK,
        WIFI_STATE_AP_FALLBACK,
    };

    TqiWebUi(TqiUart &uart, ModelStore &store, CrsfTx &crsf, Stm8Swim &swim);

    void begin(const char *ap_ssid = "TQi-Config", const char *ap_pass = "traxxastqi");
    void update(const MixerOutputs &last_out);
    void setWifiPower(uint8_t quarter_dbm);
    void applyWifiConfig();
    void setBatteryTelemetry(uint16_t mv, uint8_t pct, bool usb_only, bool low_warn, bool crit,
                             bool oled_ok, uint8_t oled_addr);
    void setImuDriver(Mpu6050 *mpu) { _mpu = mpu; }
    using CliHandler = void (*)(const char *cmd, Print &out);
    void setCliHandler(CliHandler fn) { _cli_fn = fn; }
    bool isRunning() const { return _running; }
    bool otaBusy() const { return _ota_busy; }
    WifiState wifiState() const { return _wifi_state; }
    const char *wifiStateName() const;
    IPAddress ip() const;

private:
    void startAp(bool is_fallback);
    void startSta();
    void stopMdns();
    static void sanitizeHost(const char *in, char *out, size_t max_len);

    void registerRoutes();
    void handleRoot();
    void handleGetState();
    void handleGetConfig();
    void handleModelSelect();
    void handleModelCreate();
    void handleModelRename();
    void handleModelDup();
    void handleModelReset();
    void handleModelModule();
    void handleMixSave();
    void handleMixDel();
    void handleModelMc3();
    void handleChLim();
    void handleCalIn();
    void handleCalThr();
    void handleRearm();
    void handleCyrf();
    void handleBind();
    void handleInfo();
    void handleWifiPower();
    void handleWifiSta();
    void handleWifiScan();
    void handleHwCfg();
    void handleImuCal();
    void handleImuNeutral();
    void handleImuCfg();
    void handleElrsWifi();
    void handleCli();
    void handleBoot();
    void handleSwimProbe();
    void handleFwStm8Upload();
    void handleFwStm8Done();
    void handleFwEspUpload();
    void handleFwEspDone();

    void sendJsonOk();
    void sendJsonErr(int code, const char *msg);
    static bool jsonGetInt(const String &body, const char *key, int32_t &out);
    static bool jsonGetBool(const String &body, const char *key, bool &out);
    static bool jsonGetStr(const String &body, const char *key, char *out, size_t max_len);

    TqiUart      &_uart;
    ModelStore   &_store;
    CrsfTx       &_crsf;
    Stm8Swim     &_swim;
    WebServer     _server{80};
    MixerOutputs  _out{};
    bool          _running        = false;
    const char   *_ap_ssid        = "TQi-Config";
    const char   *_ap_pass        = "traxxastqi";
    WifiState     _wifi_state     = WIFI_STATE_AP;
    uint32_t      _wifi_t0_ms     = 0;
    uint32_t      _wifi_switch_ms = 0;
    bool          _wifi_switch    = false;
    bool          _mdns_ok        = false;
    bool          _scan_active    = false;

    File          _upload_f{};
    bool          _upload_ok      = false;
    bool          _upload_hex     = true;
    size_t        _upload_sz      = 0;

    bool          _ota_busy       = false;
    bool          _ota_ok         = false;
    bool          _ota_magic_ok   = false;
    size_t        _ota_bytes      = 0;
    const char   *_ota_err        = "";
    bool          _reboot_pending = false;
    uint32_t      _reboot_at_ms   = 0;

    uint16_t      _bat_mv         = 0;
    uint8_t       _bat_pct        = 0;
    bool          _bat_usb        = true;
    bool          _bat_warn       = false;
    bool          _bat_crit       = false;
    bool          _oled_ok        = false;
    uint8_t       _oled_addr      = 0x3C;
    Mpu6050      *_mpu            = nullptr;
    CliHandler    _cli_fn         = nullptr;
};
