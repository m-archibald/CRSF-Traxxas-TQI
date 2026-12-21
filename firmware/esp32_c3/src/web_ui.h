#pragma once

#include <WebServer.h>
#include <FS.h>
#include "tqi_uart.h"
#include "model_store.h"
#include "crsf_tx.h"
#include "stm8_swim.h"

class TqiWebUi {
public:
    TqiWebUi(TqiUart &uart, ModelStore &store, CrsfTx &crsf, Stm8Swim &swim);

    void begin(const char *ap_ssid = "TQi-Config", const char *ap_pass = "traxxastqi");
    void update(const MixerOutputs &last_out);
    void setWifiPower(uint8_t quarter_dbm);
    bool isRunning() const { return _running; }
    IPAddress ip() const;

private:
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
    void handleChLim();
    void handleCalIn();
    void handleCalThr();
    void handleRearm();
    void handleCyrf();
    void handleBind();
    void handleInfo();
    void handleWifiPower();
    void handleBoot();
    void handleSwimProbe();
    void handleFwStm8Upload();
    void handleFwStm8Done();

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
    bool          _running    = false;
    File          _upload_f{};
    bool          _upload_ok  = false;
    bool          _upload_hex = true;
    size_t        _upload_sz  = 0;
};
