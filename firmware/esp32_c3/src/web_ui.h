#pragma once

#include <WebServer.h>
#include "tqi_uart.h"
#include "model_store.h"
#include "crsf_tx.h"

class TqiWebUi {
public:
    TqiWebUi(TqiUart &uart, ModelStore &store, CrsfTx &crsf);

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

    void sendJsonOk();
    void sendJsonErr(int code, const char *msg);
    static bool jsonGetInt(const String &body, const char *key, int32_t &out);
    static bool jsonGetBool(const String &body, const char *key, bool &out);
    static bool jsonGetStr(const String &body, const char *key, char *out, size_t max_len);

    TqiUart      &_uart;
    ModelStore   &_store;
    CrsfTx       &_crsf;
    WebServer     _server{80};
    MixerOutputs  _out{};
    bool          _running = false;
};
