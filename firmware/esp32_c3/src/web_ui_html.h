#pragma once
#include <pgmspace.h>

// Self-contained offline Web UI inspired by EdgeTX (Models + Mixer) & WLED/ELRS (dark mobile-first UI).
// Zero external CDN fetches, zero innerHTML with untrusted data.
static const char TQI_WEB_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<title>Traxxas TQi</title>
<style>
:root{
  --bg:#0b1120;--panel:#111827;--card:#172033;--line:#26344a;
  --tx:#f1f5f9;--sub:#94a3b8;--mut:#64748b;
  --acc:#38bdf8;--ok:#10b981;--warn:#f59e0b;--bad:#ef4444;--purp:#a855f7;
}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
body{margin:0;background:var(--bg);color:var(--tx);font:14px/1.4 system-ui,-apple-system,Segoe UI,Roboto,sans-serif;padding-bottom:78px}
header{position:sticky;top:0;z-index:20;background:rgba(11,17,32,.94);backdrop-filter:blur(8px);border-bottom:1px solid var(--line);padding:10px 14px;display:flex;align-items:center;gap:8px;flex-wrap:wrap}
.brand{font-weight:800;font-size:15px;letter-spacing:.2px;display:flex;align-items:center;gap:7px}
.dot{width:9px;height:9px;border-radius:50%;background:var(--bad);display:inline-block;box-shadow:0 0 8px currentColor}
.dot.ok{background:var(--ok);color:var(--ok)}
.dot.warn{background:var(--warn);color:var(--warn)}
.pill{font:600 11px/1 ui-monospace,monospace;padding:5px 8px;border-radius:99px;background:var(--card);border:1px solid var(--line);color:var(--sub);white-space:nowrap}
.pill.acc{color:#bae6fd;border-color:#0369a1;background:#0c2235}
.pill.ok{color:#a7f3d0;border-color:#047857;background:#0b261e}
.pill.warn{color:#fde68a;border-color:#b45309;background:#291d0b}
.pill.bad{color:#fecaca;border-color:#b91c1c;background:#351216}
.spacer{flex:1}
main{max-width:960px;margin:0 auto;padding:14px}
section{display:none}
section.active{display:block}
h2{margin:4px 0 10px;font-size:13px;text-transform:uppercase;letter-spacing:.8px;color:var(--sub);display:flex;align-items:center;justify-content:space-between}
.card{background:var(--panel);border:1px solid var(--line);border-radius:12px;padding:12px;margin-bottom:12px}
.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(200px,1fr));gap:10px}
.mcard{background:var(--card);border:1.5px solid var(--line);border-radius:12px;padding:12px;cursor:pointer;transition:.12s}
.mcard:hover{border-color:#475569}
.mcard.active{border-color:var(--acc);background:#0f2338;box-shadow:0 0 0 1px rgba(56,189,248,.25)}
.mcard.empty{border-style:dashed;opacity:.78}
.mnum{font:700 11px ui-monospace,monospace;color:var(--mut);display:flex;justify-content:space-between;align-items:center;gap:6px}
.mname{font-weight:700;font-size:16px;margin:6px 0 8px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.row{display:flex;gap:8px;align-items:center;flex-wrap:wrap}
button,.btn{background:var(--card);color:var(--tx);border:1px solid var(--line);border-radius:8px;padding:7px 11px;font:600 12px inherit;cursor:pointer;transition:.12s}
button:hover{border-color:#64748b;background:#1f2b42}
button.pri{background:#0284c7;border-color:#38bdf8;color:#fff}
button.pri:hover{background:#0369a1}
button.ok{background:#059669;border-color:#34d399;color:#fff}
button.bad{background:#b91c1c;border-color:#f87171;color:#fff}
button.sm{padding:4px 8px;font-size:11px;border-radius:6px}
button:disabled{opacity:.45;cursor:not-allowed}
input,select{background:#0b1120;color:var(--tx);border:1px solid var(--line);border-radius:7px;padding:6px 8px;font:13px inherit}
input[type=range]{padding:0;accent-color:var(--acc);background:transparent;border:none;width:100%}
input[type=file]{width:100%;font-size:12px}
label{font-size:11px;color:var(--sub);display:block;margin-bottom:3px;text-transform:uppercase;letter-spacing:.4px}
.barwrap{position:relative;height:18px;background:#0b1120;border:1px solid var(--line);border-radius:6px;overflow:hidden;flex:1}
.barwrap .mid{position:absolute;left:50%;top:0;bottom:0;width:1px;background:#475569;z-index:2}
.barwrap .fill{position:absolute;top:0;bottom:0;background:var(--acc);transition:width .05s linear,left .05s linear}
.barwrap .fill.neg{background:var(--warn)}
.barwrap .fill.raw{background:var(--ok);left:0}
.chrow{display:grid;grid-template-columns:46px 1fr 64px;gap:8px;align-items:center;margin:5px 0;font:600 12px ui-monospace,monospace}
.mixgrp{border-top:1px solid var(--line);padding-top:8px;margin-top:8px}
.mixgrp:first-child{border-top:none;padding-top:0;margin-top:0}
.mixhdr{display:flex;align-items:center;justify-content:space-between;margin-bottom:5px}
.mixline{display:flex;align-items:center;gap:8px;background:var(--card);border:1px solid var(--line);border-radius:8px;padding:7px 9px;margin:4px 0;cursor:pointer;font:12px ui-monospace,monospace}
.mixline:hover{border-color:#475569}
.mixline.on{border-left:3px solid var(--ok)}
.mixline.off{opacity:.5;border-left:3px solid var(--mut)}
.opb{display:inline-flex;width:18px;height:18px;align-items:center;justify-content:center;border-radius:4px;font-weight:800;background:#0b1120;color:var(--acc);border:1px solid var(--line)}
.srcb{color:#fde68a;font-weight:700;min-width:44px}
.wtb{color:#a7f3d0;font-weight:700;min-width:44px;text-align:right}
.mform{display:grid;grid-template-columns:repeat(auto-fit,minmax(130px,1fr));gap:10px;align-items:end}
.kv{display:grid;grid-template-columns:130px 1fr;gap:6px 10px;font-size:12px;margin:4px 0}
.kv b{color:var(--sub);font-weight:600}
.kv span{font-family:ui-monospace,monospace}
.modopt{background:var(--card);border:1.5px solid var(--line);border-radius:12px;padding:12px;cursor:pointer;margin-bottom:10px;transition:.12s}
.modopt:hover{border-color:#475569}
.modopt.active{border-color:var(--acc);background:#0f2338}
.modtitle{font-weight:700;font-size:15px;display:flex;align-items:center;justify-content:space-between;gap:8px}
.moddesc{font-size:12px;color:var(--sub);margin-top:4px}
nav{position:fixed;bottom:0;left:0;right:0;z-index:20;background:rgba(17,24,39,.96);backdrop-filter:blur(8px);border-top:1px solid var(--line);display:flex;justify-content:center;gap:3px;padding:8px 6px calc(8px + env(safe-area-inset-bottom))}
nav button{flex:1;max-width:130px;background:transparent;border:1px solid transparent;color:var(--sub);padding:8px 4px;border-radius:9px;font:700 11px inherit;white-space:nowrap}
nav button.active{background:#0f2338;border-color:#0369a1;color:#bae6fd}
.modalbg{position:fixed;inset:0;background:rgba(0,0,0,.68);z-index:40;display:none;align-items:center;justify-content:center;padding:14px}
.modalbg.open{display:flex}
.modal{background:var(--panel);border:1px solid var(--line);border-radius:14px;padding:16px;width:100%;max-width:460px;max-height:92vh;overflow:auto}
.toast{position:fixed;top:64px;right:14px;background:#0b261e;border:1px solid var(--ok);color:#a7f3d0;padding:8px 12px;border-radius:8px;font:600 12px inherit;z-index:50;display:none}
.expobox{display:flex;justify-content:center;margin-top:8px}
.chlim{display:grid;grid-template-columns:46px 1fr 1fr 1fr 56px;gap:6px;align-items:center;margin:5px 0;font-size:12px}
.notice{font-size:12px;color:#fde68a;background:#291d0b;border:1px solid #b45309;border-radius:8px;padding:8px 10px;margin-top:8px}
.progwrap{height:10px;background:#0b1120;border:1px solid var(--line);border-radius:99px;overflow:hidden;margin-top:8px;display:none}
.progbar{height:100%;width:0;background:linear-gradient(90deg,#0284c7,#10b981);transition:width .1s linear}
</style>
</head>
<body>
<header>
  <div class="brand"><span id="linkDot" class="dot"></span>Traxxas TQi</div>
  <span id="hdrModel" class="pill acc">Slot 1 (Empty)</span>
  <span id="hdrThr" class="pill">THR --</span>
  <span id="hdrArm" class="pill bad" style="display:none">ARM BLK!</span>
  <div class="spacer"></div>
  <span id="hdrHz" class="pill">0 Hz</span>
</header>

<div id="toast" class="toast">Saved</div>

<main>
  <!-- MODELS TAB -->
  <section id="tab-models" class="active">
    <h2>Model Select <button class="sm pri" onclick="newOrRenameActive()">+ New / Rename</button></h2>
    <div id="modelGrid" class="grid"></div>
    <div class="card">
      <div class="row" style="justify-content:space-between">
        <div>
          <div style="font-weight:700">Active Slot Actions</div>
          <div style="font-size:12px;color:var(--sub)">8 empty NVS slots — tap any empty slot to create a model, or configure its Module &amp; Mixer.</div>
        </div>
        <div class="row">
          <button onclick="dupActive()">Duplicate →</button>
          <button class="bad" onclick="clearActive()">Clear Slot</button>
          <button onclick="exportJson()">Export JSON</button>
        </div>
      </div>
    </div>
  </section>

  <!-- MIXER TAB (EdgeTX-inspired) -->
  <section id="tab-mixer">
    <h2>Outputs <span id="outMode" class="pill">CH1–CH8</span></h2>
    <div class="card" id="outBars"></div>

    <h2>Mixer Lines <button class="sm pri" onclick="openMixModal(-1)">+ Add Mix</button></h2>
    <div class="card" id="mixList"></div>
    <div id="overChNotice" class="notice" style="display:none"></div>
    <div id="mpuNotice" class="notice" style="display:none">
      Active model uses fused <b>MPU-6050</b> motion-controller inputs (<code>IMU_ROLL</code>, <code>IMU_PITCH</code>, gravity-aligned <code>IMU_YAW_R</code>). Calibrate gyro zero &amp; neutral grip pose on the <b>Inputs</b> tab!
    </div>

    <h2>Channel Limits & Reverse</h2>
    <div class="card" id="chLimits"></div>

    <h2>MC3 Trigger Zones (Per-Model) <span id="mc3ZoneLbl" class="pill">REV/TURN/FWD</span></h2>
    <div class="card">
      <div style="font-size:12px;color:var(--sub);margin-bottom:8px">
        Tunes the <code>MC3_FWD</code> virtual source &amp; <code>TRG ENGAGED</code> switch gate (used by any mix line gated on <code>TRG</code>). Releasing the trigger locks turning; light pull opens turning while hovering; pulling further ramps speed smoothly.
      </div>
      <div id="mc3Bar" style="position:relative;height:22px;background:#0b1120;border:1px solid var(--line);border-radius:6px;overflow:hidden;margin-bottom:10px;display:flex">
        <div id="zRev" style="background:rgba(245,158,11,.45);height:100%" title="Reverse / Brake"></div>
        <div id="zLock" style="background:#0f172a;height:100%" title="Hover / Locked"></div>
        <div id="zTurn" style="background:rgba(56,189,248,.45);height:100%" title="Turn / Look-Around Only"></div>
        <div id="zFwd" style="background:rgba(16,185,129,.45);height:100%" title="Forward Flight"></div>
        <div id="zNeedle" style="position:absolute;top:0;bottom:0;width:3px;background:#fff;left:50%;box-shadow:0 0 6px #fff"></div>
      </div>
      <div class="mform">
        <div>
          <label>Reverse Deadband: <b id="mc3RevV">8%</b></label>
          <input id="mc3Rev" type="range" min="0" max="40" value="8" oninput="previewMc3()">
        </div>
        <div>
          <label>Turn Gate Start: <b id="mc3TurnV">5%</b></label>
          <input id="mc3Turn" type="range" min="0" max="40" value="5" oninput="previewMc3()">
        </div>
        <div>
          <label>Forward Ramp Start: <b id="mc3FwdV">25%</b></label>
          <input id="mc3Fwd" type="range" min="5" max="70" value="25" oninput="previewMc3()">
        </div>
        <div><button class="pri" onclick="saveMc3()">Save Trigger Zones</button></div>
      </div>
    </div>
  </section>

  <!-- INPUTS & CALIBRATION TAB -->
  <section id="tab-inputs">
    <h2>Live Inputs & Calibration</h2>
    <div class="card" id="inBars"></div>
    <div class="card">
      <div class="row" style="justify-content:space-between;margin-bottom:8px">
        <b>Throttle 50/50 ↔ 70/30 Safety Windows</b>
        <button class="sm" onclick="post('/api/rearm',{})">Re-Arm Detect</button>
      </div>
      <div style="font-size:12px;color:var(--sub);margin-bottom:10px">
        The 50/50↔70/30 switch is mechanical only. Capture both neutrals so the radio never runs away if switched before power-on.
      </div>
      <div class="row" id="thrCalBtns"></div>
    </div>
    <div class="card">
      <b>Buttons & Switches</b>
      <div class="row" style="margin-top:8px" id="btnPills"></div>
    </div>
    <div class="card">
      <div class="row" style="justify-content:space-between;margin-bottom:8px">
        <b>Motion Controller (MPU-6050 Fused)</b>
        <span id="imuBadge" class="pill">--</span>
      </div>
      <div id="imuBars"></div>
      <div class="row" style="margin-top:8px">
        <button class="sm" onclick="post('/api/imu/cal',{})">Calibrate Gyro Zero (Hold Still)</button>
        <button class="sm ok" onclick="post('/api/imu/neutral',{})">Set Neutral Grip Pose</button>
      </div>
      <div style="margin-top:12px;border-top:1px solid var(--line);padding-top:10px">
        <div class="mform">
          <div>
            <label>Tilt Full Scale: <b id="imuTiltFullV">40°</b></label>
            <input id="imuTiltFull" type="range" min="10" max="90" value="40" oninput="previewImu()">
          </div>
          <div>
            <label>Tilt Deadband: <b id="imuTiltDbV">2.5°</b></label>
            <input id="imuTiltDb" type="range" min="0" max="15" step="0.5" value="2.5" oninput="previewImu()">
          </div>
          <div>
            <label>Yaw Rate Full: <b id="imuYawFullV">120°/s</b></label>
            <input id="imuYawFull" type="range" min="20" max="400" step="5" value="120" oninput="previewImu()">
          </div>
          <div>
            <label>Yaw Deadband: <b id="imuYawDbV">6°/s</b></label>
            <input id="imuYawDb" type="range" min="0" max="50" value="6" oninput="previewImu()">
          </div>
        </div>
        <div class="mform" style="margin-top:8px">
          <div><label>Axis Forward (+X)</label><select id="imuAxF"></select></div>
          <div><label>Axis Right (+Y)</label><select id="imuAxR"></select></div>
          <div><label>Axis Up (+Z)</label><select id="imuAxU"></select></div>
          <div><button class="pri sm" onclick="saveImuCfg()">Save IMU Settings</button></div>
        </div>
      </div>
    </div>
  </section>

  <!-- MODEL SETUP TAB (EdgeTX-inspired: RF Module + Failsafe policy) -->
  <section id="tab-module">
    <h2>Model Setup &amp; RF Module <span class="row" style="gap:6px"><span id="modChPill" class="pill acc">8 CH</span><span id="syncBadge" class="pill">SYNCED</span></span></h2>
    <div class="card">
      <div id="modCards"></div>
      <div id="cyrfSettings" style="display:none;margin-top:10px;border-top:1px solid var(--line);padding-top:12px">
        <div class="mform">
          <div>
            <label>Sub-protocol</label>
            <select id="modSubproto">
              <option value="0">TQ2 — 6 ch (6519 / 2218X / ECM-2.5)</option>
              <option value="1">TQ1 — 4 ch (Legacy TQ)</option>
              <option value="2">TQi — 6 ch (Experimental #6518/#6533)</option>
            </select>
          </div>
          <div>
            <label>RX_Num (Model Match 0–15)</label>
            <input id="modRxNum" type="number" min="0" max="15" value="0">
          </div>
          <div>
            <label>STM8→ESP32 Telem Divider</label>
            <select id="modTdiv">
              <option value="80">÷80 (~100 Hz — RF priority)</option>
              <option value="160">÷160 (~50 Hz — max RF headroom)</option>
              <option value="40">÷40 (~200 Hz)</option>
              <option value="1">÷1 (~8.3 kHz — no throttle)</option>
            </select>
          </div>
          <div><button class="pri" onclick="saveModule()">Save &amp; Sync STM8</button></div>
        </div>
        <div class="row" style="margin-top:10px">
          <button class="ok" onclick="post('/api/bind',{enable:1})">Bind RX</button>
          <button onclick="post('/api/bind',{enable:0})">Cancel Bind</button>
          <span id="bindBadge" class="pill">IDLE</span>
        </div>
        <div class="notice">
          ACK-paced sync sends <b>Calibration → Clear Mixes → Mixes → Mode</b> strictly in order before enabling RF. Tap <b>Bind RX</b> below (or hold <b>SET</b> on the OLED's <b>TRAXXAS RF</b> screen) to bind; <b>MENU</b> and <b>SET</b> are reserved for OLED navigation. <b>TQi mode</b> is experimental (needs bench verification on a real #6518/#6533).
        </div>
      </div>
      <div id="elrsSettings" style="display:none;margin-top:10px;border-top:1px solid var(--line);padding-top:12px">
        <div class="mform">
          <div>
            <label>CRSF Baud Rate (EdgeTX spec)</label>
            <select id="crsfBaud">
              <option value="0">115200 baud (legacy / recovery)</option>
              <option value="1">400000 baud (EdgeTX default)</option>
              <option value="2">921600 baud (high-speed)</option>
            </select>
          </div>
          <div>
            <label>Packet Rate (when unlocked)</label>
            <select id="crsfRate">
              <option value="50">50 Hz</option>
              <option value="100">100 Hz</option>
              <option value="150">150 Hz</option>
              <option value="200">200 Hz</option>
              <option value="250">250 Hz (default)</option>
              <option value="333">333 Hz</option>
              <option value="500">500 Hz</option>
              <option value="1000">1000 Hz (400k/921.6k)</option>
            </select>
          </div>
          <div>
            <label style="display:flex;align-items:center;gap:6px;text-transform:none;font-size:12px;color:var(--tx);cursor:pointer;margin-bottom:7px">
              <input id="crsfLock" type="checkbox" checked> Phase Lock (<code>0x3A/0x10</code>)
            </label>
          </div>
          <div><button class="pri" onclick="saveModule()">Save &amp; Apply CRSF</button></div>
        </div>
        <div class="row" style="margin-top:10px">
          <span id="crsfBadge" class="pill">CRSF IDLE</span>
          <span id="crsfSyncBadge" class="pill">FREE-RUN</span>
          <span id="crsfLinkBadge" class="pill">LQ --</span>
        </div>
        <div class="notice">
          <b>UART0</b> (full duplex): <code>TX=GPIO21</code>, <code>RX=GPIO20</code> · <code>0xEE</code> sync · <code>16×11-bit</code> (<code>172–992–1811</code>) · <code>CRC-8/DVB-S2</code> (<code>0xD5</code>). At <code>115200</code> baud, rate caps at <b>250 Hz</b>. On <code>400k</code>/<code>921.6k</code>, up to <b>1000 Hz</b> is supported (<code>921.6k</code> recommended: 282 µs/frame). With <b>Phase Lock</b> on, timing tracks ELRS <code>OPENTX_SYNC</code> (<code>0x3A/0x10</code>) frames automatically.
        </div>
      </div>
    </div>

    <h2>Safety &amp; Failsafe Policy</h2>
    <div class="card">
      <div class="row" style="justify-content:space-between;align-items:center;margin-bottom:10px;padding-bottom:10px;border-bottom:1px solid var(--line)">
        <div>
          <div style="font-weight:700">Arm-Switch Safety Guard (<code>ROCKER</code>)</div>
          <div style="font-size:12px;color:var(--sub);margin-top:3px">
            If enabled, forces <code>SW</code> LOW (<code>-100%</code>) and flashes <b>ARM BLK!</b> on boot or model switch until the rocker switch is cycled OFF once.
          </div>
        </div>
        <label style="display:flex;align-items:center;gap:6px;text-transform:none;font-size:12px;color:var(--tx);cursor:pointer;margin:0;white-space:nowrap">
          <input id="modArmGuard" type="checkbox" onchange="saveModule()"> Guard ON
        </label>
      </div>
      <div class="row" style="justify-content:space-between;align-items:center">
        <div>
          <div style="font-weight:700">No Pulses (Always Enforced)</div>
          <div style="font-size:12px;color:var(--sub);margin-top:3px">
            On internal link loss, RF TX stops immediately so the receiver executes its own built-in failsafe (zero stale or bogus packets sent).
            <b>Traxxas:</b> STM8 disables <code>CYRF6936</code> on <code>2.5 s</code> ESP32 HB timeout.
            <b>ELRS/mLRS:</b> ESP32 stops CRSF <code>0x16</code> frames after <code>50 ms</code> stale STM8 telemetry.
          </div>
        </div>
        <span class="pill ok">NO PULSES</span>
      </div>
    </div>
  </section>

  <!-- FIRMWARE TAB -->
  <section id="tab-fw">
    <h2>Firmware Updates <span id="fwEspPill" class="pill acc">ESP v1.1.0</span></h2>
    <div class="card">
      <div class="row" style="justify-content:space-between;align-items:center">
        <div style="font-weight:700">ESP32-C3 SuperMini (Wi-Fi OTA)</div>
        <span id="fwWifiPill" class="pill">AP</span>
      </div>
      <div style="font-size:12px;color:var(--sub);margin:4px 0 10px">Upload compiled <code>firmware.bin</code> over Wi-Fi to update the WebUI, Mixer, and companion MCU. LittleFS config (models, cal, Home Wi-Fi) is preserved; RF is suppressed while flashing.</div>
      <div class="row">
        <input id="espFile" type="file" accept=".bin" style="max-width:280px">
        <button id="espFlashBtn" class="pri" onclick="flashEsp()">Upload &amp; Update OTA</button>
      </div>
      <div id="espProgWrap" class="progwrap"><div id="espProgBar" class="progbar"></div></div>
      <div id="espOut" class="notice" style="display:none"></div>
    </div>
    <div class="card">
      <div style="font-weight:700">STM8S207 Controller (SWIM)</div>
      <div style="font-size:12px;color:var(--sub);margin:4px 0 10px">Flash <code>tqi_controller.ihx</code> / <code>.hex</code> / <code>.bin</code> straight over <code>SWIM</code> (<code>GPIO4</code>) + <code>NRST</code> (<code>GPIO3</code>) with full readback verify. Pins stay Hi-Z when idle.</div>
      <div class="row">
        <input id="stm8File" type="file" accept=".ihx,.hex,.bin" style="max-width:280px">
        <button id="stm8FlashBtn" class="pri" onclick="flashStm8()">Flash STM8 (SWIM)</button>
        <button onclick="probeSwim()">SWIM Probe</button>
      </div>
      <div id="swimOut" class="notice" style="display:none"></div>
    </div>
    <div class="card">
      <div class="row" style="justify-content:space-between;align-items:center">
        <div style="font-weight:700">ExpressLRS / mLRS RF Module</div>
        <span id="elrsWifiPill" class="pill">IDLE</span>
      </div>
      <div style="font-size:12px;color:var(--sub);margin:4px 0 10px">Triggers the module's <b>Enable WiFi</b> command over CRSF (<code>0x28</code> ping → <code>0x2C/0x2B</code> scan → <code>0x2D</code> write) so you can flash it via its own Web UI.</div>
      <div class="row">
        <button id="elrsWifiBtn" class="pri" onclick="triggerElrsWifi()">Enable ELRS Wi-Fi Mode</button>
        <input type="file" accept=".bin,.gz" disabled style="max-width:240px">
        <button disabled>Direct Passthrough (Planned)</button>
      </div>
      <div id="elrsWifiOut" class="notice" style="display:none"></div>
    </div>
  </section>

  <!-- SYSTEM TAB -->
  <section id="tab-sys">
    <h2>STM8 Controller & LEDs</h2>
    <div class="card">
      <div class="kv" id="sysStats"></div>
      <div class="row" style="margin-top:10px">
        <button onclick="post('/api/info',{})">Query Info</button>
        <button onclick="post('/api/cyrf',{enable:1})">CYRF ON</button>
        <button onclick="post('/api/cyrf',{enable:0})">CYRF OFF (Quiet)</button>
      </div>
    </div>

    <div class="card">
      <div class="row" style="justify-content:space-between;margin-bottom:8px">
        <b>Home Wi-Fi (STA with AP Fallback)</b>
        <span id="wifiStatePill" class="pill">AP</span>
      </div>
      <div style="font-size:12px;color:var(--sub);margin-bottom:10px">
        Just like ExpressLRS: if a Home Wi-Fi network is set, the radio joins it as a client (<code>http://tqi.local/</code>). If unreachable after 15 s, it automatically falls back to AP <code>TQi-Config</code> (<code>10.0.0.1</code>).
      </div>
      <div class="mform">
        <div>
          <label>Home Wi-Fi SSID</label>
          <input id="wifiSsid" maxlength="32" placeholder="Leave blank for AP only" style="width:100%">
        </div>
        <div>
          <label>Password</label>
          <input id="wifiPass" type="password" maxlength="64" placeholder="Wi-Fi password" style="width:100%">
        </div>
        <div>
          <label>mDNS Hostname</label>
          <input id="wifiHost" maxlength="23" value="tqi" placeholder="tqi" style="width:100%">
        </div>
      </div>
      <div class="row" style="margin-top:10px">
        <button class="pri" onclick="saveWifiSta()">Save &amp; Connect</button>
        <button onclick="scanWifi()">Scan Networks</button>
        <button class="bad" onclick="forgetWifi()">Forget (AP Only)</button>
        <select id="wifiScanSel" style="display:none;max-width:240px" onchange="pickScannedWifi()"></select>
      </div>
    </div>

    <div class="card">
      <div class="row" style="justify-content:space-between;margin-bottom:8px">
        <b>2S Battery (GPIO0) &amp; OLED Display (I²C)</b>
        <span id="batHdrPill" class="pill">USB</span>
      </div>
      <div class="mform">
        <div>
          <label>Low Warn (mV)</label>
          <input id="batWarn" type="number" min="5600" max="8200" step="50" value="6800">
        </div>
        <div>
          <label>Critical (mV)</label>
          <input id="batCrit" type="number" min="5200" max="7800" step="50" value="6400">
        </div>
        <div>
          <label>Divider Trim (‰)</label>
          <input id="batScale" type="number" min="850" max="1150" step="1" value="1000">
        </div>
        <div>
          <label>OLED Panel</label>
          <select id="oledH">
            <option value="32">128×32 (half-height)</option>
            <option value="64">128×64 (full)</option>
          </select>
        </div>
        <div>
          <label style="display:flex;align-items:center;gap:6px;text-transform:none;font-size:12px;color:var(--tx);cursor:pointer;margin-bottom:7px">
            <input id="oledFlip" type="checkbox" checked> Flip 180° (upside-down)
          </label>
        </div>
        <div><button class="pri" onclick="saveHwCfg()">Save HW Settings</button></div>
      </div>
    </div>

    <div class="card">
      <b>Wi-Fi Radio &amp; Firmware Maintenance</b>
      <div class="mform" style="margin-top:10px">
        <div>
          <label>TX Power</label>
          <select id="wifiPwr">
            <option value="34">8.5 dBm (lowest)</option>
            <option value="44">11.0 dBm</option>
            <option value="52">13.0 dBm</option>
            <option value="60">15.0 dBm (default)</option>
            <option value="68">17.0 dBm</option>
            <option value="78">19.5 dBm (max)</option>
          </select>
        </div>
        <div><button class="pri" onclick="setWifiPwr()">Apply TX Power</button></div>
        <div><button class="bad" onclick="kickBoot()">STM8 Bootloader…</button></div>
      </div>
    </div>

    <div class="card">
      <b>Wi-Fi Debug Console (<code>POST /api/cli</code>)</b>
      <div class="row" style="margin-top:8px">
        <button class="sm" onclick="runCli('stats')">stats</button>
        <button class="sm" onclick="runCli('crsf')">crsf</button>
        <button class="sm" onclick="runCli('mpu')">mpu</button>
        <button class="sm" onclick="runCli('bat')">bat</button>
        <button class="sm" onclick="runCli('status')">status</button>
        <button class="sm" onclick="runCli('info')">info</button>
        <button class="sm" onclick="runCli('models')">models</button>
      </div>
      <div class="row" style="margin-top:8px">
        <input id="cliIn" placeholder="e.g. model 2, crsf, mpu neutral, help" style="flex:1;min-width:180px" onkeydown="if(event.key==='Enter')runCli()">
        <button class="pri sm" onclick="runCli()">Run</button>
      </div>
      <pre id="cliOut" style="margin:8px 0 0;padding:8px;background:#0b1120;border:1px solid var(--line);border-radius:7px;font:11px/1.35 ui-monospace,monospace;white-space:pre-wrap;max-height:220px;overflow:auto">(ready)</pre>
    </div>
  </section>
</main>

<!-- MIX EDITOR MODAL -->
<div id="mixModal" class="modalbg">
  <div class="modal">
    <h2 id="mixModalTitle" style="margin-top:0">Edit Mix</h2>
    <div class="mform">
      <div><label>Name</label><input id="mxName" maxlength="11"></div>
      <div><label>Channel</label><select id="mxCh"></select></div>
      <div><label>Source</label><select id="mxSrc"></select></div>
      <div><label>Mode</label><select id="mxOp"><option value="0">+ ADD</option><option value="1">× MULT</option><option value="2">= REPL</option></select></div>
      <div><label>Switch Gate</label><select id="mxGate"><option value="0">ALWAYS</option><option value="1">SW ON</option><option value="2">SW OFF</option><option value="3">TRG ENGAGED</option></select></div>
    </div>
    <div style="margin-top:12px">
      <label>Weight: <b id="mxWtLbl">100%</b> (negative = reverse)</label>
      <input id="mxWt" type="range" min="-100" max="100" value="100" oninput="updMxLabels()">
      <label style="margin-top:8px">Offset (sub-trim): <b id="mxOffLbl">0%</b></label>
      <input id="mxOff" type="range" min="-100" max="100" value="0" oninput="updMxLabels()">
      <label style="margin-top:8px">Expo: <b id="mxExpoLbl">0%</b></label>
      <input id="mxExpo" type="range" min="-100" max="100" value="0" oninput="updMxLabels()">
    </div>
    <div class="expobox"><svg id="expoSvg" width="160" height="100" viewBox="-100 -100 200 200" style="background:#0b1120;border:1px solid var(--line);border-radius:8px"></svg></div>
    <div class="row" style="margin-top:14px;justify-content:space-between">
      <button id="mxDelBtn" class="bad" onclick="delMix()">Delete</button>
      <div class="row">
        <button onclick="closeMixModal()">Cancel</button>
        <button class="pri" onclick="saveMix()">Save Mix</button>
      </div>
    </div>
  </div>
</div>

<nav>
  <button class="active" data-tab="models" onclick="showTab('models')">Models</button>
  <button data-tab="mixer" onclick="showTab('mixer')">Mixer</button>
  <button data-tab="inputs" onclick="showTab('inputs')">Inputs</button>
  <button data-tab="module" onclick="showTab('module')">Setup</button>
  <button data-tab="fw" onclick="showTab('fw')">FW</button>
  <button data-tab="sys" onclick="showTab('sys')">System</button>
</nav>

<script>
const SRCS = [
  'NONE','ST','TH','TR','FN','SW','MAX',
  'IMU_ROLL (tilt)','IMU_PITCH (tilt)','IMU_YAW_R (turn)','IMU_GX','IMU_GY','IMU_GZ',
  'MC3_FWD (70/30)'
];
const SRC_SHORT = ['NONE','ST','TH','TR','FN','SW','MAX','ROLL','PTCH','YAWR','GYRX','GYRY','GYRZ','MC3F'];
const OPS   = ['+','×','='];
const GATES = ['ALWAYS','SW=ON','SW=OFF','TRG'];
const MODS  = [
  { id:0, title:'None (Disabled / Scanner Only)', desc:'CYRF6936 held in reset. 8 ch bench preview, full ~8.3 kHz telemetry.' },
  { id:1, title:'Traxxas CYRF6936 (Internal)',    desc:'TQ1 = 4 ch, TQ2/TQi = 6 ch. ACK-paced sync of Cal + Mixes. Bind via WebUI or OLED.' },
  { id:2, title:'ExpressLRS / mLRS (External CRSF)', desc:'16 ch @ 115200 / 400k / 921.6k baud, up to 1000 Hz + EdgeTX phase lock (0x3A/0x10).' }
];
function maxChFor(m){
  if(!m || !m.used) return 8;
  if(m.mod===1) return m.subproto===1 ? 4 : 6;
  if(m.mod===2) return 16;
  return 8;
}
let CFG = null, STATE = null, editIdx = -1;

function el(tag, attrs, ...kids){
  const n = document.createElement(tag);
  if(attrs) for(const [k,v] of Object.entries(attrs)){
    if(k==='class') n.className=v;
    else if(k==='style') n.style.cssText=v;
    else if(k.startsWith('on')) n.addEventListener(k.slice(2), v);
    else n.setAttribute(k, v);
  }
  for(const k of kids) n.append(k && k.nodeType ? k : document.createTextNode(k??''));
  return n;
}
function toast(msg, bad=false){
  const t = document.getElementById('toast');
  t.textContent = msg;
  t.style.borderColor = bad ? 'var(--bad)' : 'var(--ok)';
  t.style.background = bad ? '#351216' : '#0b261e';
  t.style.color = bad ? '#fecaca' : '#a7f3d0';
  t.style.display = 'block';
  clearTimeout(window._tt);
  window._tt = setTimeout(()=>t.style.display='none', 1800);
}
async function post(url, body){
  const r = await fetch(url,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});
  const d = await r.json().catch(()=>({ok:false}));
  if(!r.ok || d.ok===false) toast(d.err||'Error', true);
  else toast('Applied');
  await loadConfig();
  return d;
}
function showTab(id){
  document.querySelectorAll('section').forEach(s=>s.classList.toggle('active', s.id==='tab-'+id));
  document.querySelectorAll('nav button').forEach(b=>b.classList.toggle('active', b.dataset.tab===id));
}
async function loadConfig(){
  const r = await fetch('/api/config');
  CFG = await r.json();
  document.getElementById('wifiPwr').value = String(CFG.wifi_pwr);
  document.getElementById('wifiSsid').value = CFG.wifi_ssid || '';
  document.getElementById('wifiHost').value = CFG.wifi_host || 'tqi';
  document.getElementById('wifiPass').value = '';
  document.getElementById('wifiPass').placeholder = CFG.wifi_pass_set ? '(saved — leave blank to keep)' : 'Wi-Fi password';
  if(CFG.vbat_warn) document.getElementById('batWarn').value = CFG.vbat_warn;
  if(CFG.vbat_crit) document.getElementById('batCrit').value = CFG.vbat_crit;
  if(CFG.vbat_scale) document.getElementById('batScale').value = CFG.vbat_scale;
  if(CFG.oled_h) document.getElementById('oledH').value = String(CFG.oled_h);
  if(CFG.oled_flip!==undefined) document.getElementById('oledFlip').checked = (CFG.oled_flip!==0);
  if(CFG.imu_tilt_full!==undefined) document.getElementById('imuTiltFull').value = CFG.imu_tilt_full;
  if(CFG.imu_tilt_db!==undefined) document.getElementById('imuTiltDb').value = CFG.imu_tilt_db;
  if(CFG.imu_yaw_full!==undefined) document.getElementById('imuYawFull').value = CFG.imu_yaw_full;
  if(CFG.imu_yaw_db!==undefined) document.getElementById('imuYawDb').value = CFG.imu_yaw_db;
  if(CFG.imu_axes && CFG.imu_axes.length===3){
    document.getElementById('imuAxF').value = String(CFG.imu_axes[0]);
    document.getElementById('imuAxR').value = String(CFG.imu_axes[1]);
    document.getElementById('imuAxU').value = String(CFG.imu_axes[2]);
  }
  previewImu();
  renderModels();
  renderMixList();
  renderChLimits();
  renderMc3();
  renderThrBtns();
  renderModuleTab();
  const m = CFG.models[CFG.active];
  document.getElementById('hdrModel').textContent = m.used ? `M${CFG.active+1}: ${m.name}` : `Slot ${CFG.active+1} (Empty)`;
}
function renderModels(){
  const g = document.getElementById('modelGrid');
  g.replaceChildren();
  CFG.models.forEach((m,i)=>{
    const cls = 'mcard' + (i===CFG.active?' active':'') + (!m.used?' empty':'');
    const modTag = !m.used ? 'EMPTY' : (m.mod===1 ? 'CYRF' : (m.mod===2 ? 'ELRS' : 'NO RF'));
    const c = el('div',{class:cls, onclick:()=>{
        if(!m.used){
          const nm = prompt(`Create Model in Slot ${i+1}:`, `Model ${i+1}`);
          if(nm!==null) post('/api/model/create',{idx:i,name:nm.trim().slice(0,19)});
        } else {
          post('/api/model/select',{idx:i});
        }
      }},
      el('div',{class:'mnum'}, `SLOT ${i+1}`, el('span',{class:'pill'+(m.used&&i===CFG.active?' acc':'')}, modTag)),
      el('div',{class:'mname'}, m.used ? m.name : '(Empty — tap to create)'),
      el('div',{style:'font-size:11px;color:var(--sub)'}, m.used ? `${m.mixes.length} mixes • ${i===CFG.active?'Active':'Tap to load'}` : 'No mixes configured')
    );
    g.append(c);
  });
}
function newOrRenameActive(){
  const m = CFG.models[CFG.active];
  if(!m.used){
    const nm = prompt(`Create Model in Slot ${CFG.active+1}:`, `Model ${CFG.active+1}`);
    if(nm!==null) post('/api/model/create',{idx:CFG.active,name:nm.trim().slice(0,19)});
  } else {
    const nm = prompt('Rename active model (max 19 chars):', m.name);
    if(nm!==null) post('/api/model/rename',{idx:CFG.active,name:nm.trim().slice(0,19)});
  }
}
function dupActive(){
  const m = CFG.models[CFG.active];
  if(!m.used){ toast('Slot is empty', true); return; }
  const dst = prompt(`Copy Slot ${CFG.active+1} to slot (1-8):`, String(((CFG.active+1)%8)+1));
  if(!dst) return;
  const idx = parseInt(dst,10)-1;
  if(idx>=0 && idx<8) post('/api/model/dup',{src:CFG.active,dst:idx});
}
function clearActive(){
  if(confirm(`Clear Slot ${CFG.active+1} back to Empty?`)) post('/api/model/reset',{idx:CFG.active});
}
function exportJson(){
  const blob = new Blob([JSON.stringify(CFG,null,2)],{type:'application/json'});
  const a = el('a',{href:URL.createObjectURL(blob),download:'tqi_config.json'});
  a.click();
}
function renderModuleTab(){
  const m = CFG.models[CFG.active];
  const maxCh = maxChFor(m);
  document.getElementById('modChPill').textContent = `${maxCh} CH`;
  document.getElementById('outMode').textContent = `CH1–CH${maxCh}`;
  const box = document.getElementById('modCards');
  box.replaceChildren();
  MODS.forEach(opt=>{
    const card = el('div',{class:'modopt'+(m.mod===opt.id?' active':''), onclick:()=>{
      post('/api/model/module',{
        mod: opt.id,
        subproto: +document.getElementById('modSubproto').value,
        rxnum: +document.getElementById('modRxNum').value,
        tdiv: opt.id===1 ? (+document.getElementById('modTdiv').value || 80) : 1,
        crsf_baud: +document.getElementById('crsfBaud').value,
        crsf_rate: +document.getElementById('crsfRate').value,
        crsf_lock: document.getElementById('crsfLock').checked ? 1 : 0,
        arm_guard: document.getElementById('modArmGuard').checked ? 1 : 0
      });
    }},
      el('div',{class:'modtitle'}, opt.title, el('span',{class:'pill'+(m.mod===opt.id?' ok':'')}, m.mod===opt.id?'SELECTED':'SELECT')),
      el('div',{class:'moddesc'}, opt.desc)
    );
    box.append(card);
  });
  document.getElementById('modSubproto').value = String(m.subproto||0);
  document.getElementById('modRxNum').value = String(m.rxnum||0);
  document.getElementById('modTdiv').value = String(m.tdiv>=40 ? m.tdiv : 80);
  document.getElementById('crsfBaud').value = String(m.crsf_baud!==undefined ? m.crsf_baud : 1);
  document.getElementById('crsfRate').value = String(m.crsf_rate||250);
  document.getElementById('crsfLock').checked = (m.crsf_lock!==0);
  document.getElementById('modArmGuard').checked = (m.arm_guard===1);
  document.getElementById('cyrfSettings').style.display = (m.mod===1) ? 'block' : 'none';
  document.getElementById('elrsSettings').style.display = (m.mod===2) ? 'block' : 'none';
}
function saveModule(){
  const m = CFG.models[CFG.active];
  post('/api/model/module',{
    mod: m.mod,
    subproto: +document.getElementById('modSubproto').value,
    rxnum: +document.getElementById('modRxNum').value,
    tdiv: +document.getElementById('modTdiv').value,
    crsf_baud: +document.getElementById('crsfBaud').value,
    crsf_rate: +document.getElementById('crsfRate').value,
    crsf_lock: document.getElementById('crsfLock').checked ? 1 : 0,
    arm_guard: document.getElementById('modArmGuard').checked ? 1 : 0
  });
}
function gateActive(gate){
  if(!STATE) return true;
  if(gate===1) return STATE.btns[0]===1;
  if(gate===2) return STATE.btns[0]===0;
  if(gate===3){
    const m = CFG && CFG.models[CFG.active];
    const t = m ? (m.mc3_turn||5)*10 : 50;
    const r = m ? (m.mc3_rev||8)*10 : 80;
    const th = STATE.th_norm || 0;
    return th > t || th < -r;
  }
  return true;
}
function renderMc3(){
  const m = CFG.models[CFG.active];
  document.getElementById('mc3Rev').value  = m.mc3_rev!==undefined  ? m.mc3_rev  : 8;
  document.getElementById('mc3Turn').value = m.mc3_turn!==undefined ? m.mc3_turn : 5;
  document.getElementById('mc3Fwd').value  = m.mc3_fwd!==undefined  ? m.mc3_fwd  : 25;
  previewMc3();
}
function previewMc3(){
  const r = +document.getElementById('mc3Rev').value;
  const t = +document.getElementById('mc3Turn').value;
  let f = +document.getElementById('mc3Fwd').value;
  if(f < t){ f = t; document.getElementById('mc3Fwd').value = f; }
  document.getElementById('mc3RevV').textContent  = `-${r}%`;
  document.getElementById('mc3TurnV').textContent = `+${t}%`;
  document.getElementById('mc3FwdV').textContent  = `+${f}%`;
  document.getElementById('mc3ZoneLbl').textContent = `REV<-${r}% • TRG>+${t}% • FWD>+${f}%`;
  // Map [-100..+100] -> [0..100%] bar width
  document.getElementById('zRev').style.width  = ((100 - r) / 2) + '%';
  document.getElementById('zLock').style.width = ((r + t) / 2) + '%';
  document.getElementById('zTurn').style.width = ((f - t) / 2) + '%';
  document.getElementById('zFwd').style.width  = ((100 - f) / 2) + '%';
}
function saveMc3(){
  post('/api/model/mc3',{
    rev:  +document.getElementById('mc3Rev').value,
    turn: +document.getElementById('mc3Turn').value,
    fwd:  +document.getElementById('mc3Fwd').value
  });
}
function renderMixList(){
  const box = document.getElementById('mixList');
  box.replaceChildren();
  const mdl = CFG.models[CFG.active];
  const maxCh = maxChFor(mdl);
  const mixes = mdl.mixes;
  let usesMpu = false, overCh = 0;
  for(let ch=0; ch<16; ch++){
    const lines = mixes.map((m,i)=>({m,i})).filter(x=>x.m.ch===ch);
    if(ch>=maxCh){
      if(lines.length) overCh += lines.length;
      continue;
    }
    if(!lines.length && ch>=4) continue;
    const grp = el('div',{class:'mixgrp'},
      el('div',{class:'mixhdr'},
        el('b',{style:'font:700 12px ui-monospace,monospace;color:var(--acc)'}, `CH${ch+1}`),
        el('button',{class:'sm',onclick:()=>openMixModal(-1,ch)}, '+')
      )
    );
    if(!lines.length){
      grp.append(el('div',{style:'font-size:11px;color:var(--mut);padding:2px 4px'}, '(no mix — neutral 1500 µs)'));
    }
    lines.forEach(({m,i})=>{
      if(m.src>=7) usesMpu = true;
      const on = gateActive(m.gate);
      const ln = el('div',{class:'mixline '+(on?'on':'off'), onclick:()=>openMixModal(i)},
        el('span',{class:'opb'}, OPS[m.op]||'+'),
        el('span',{class:'wtb'}, `${m.weight>0?'+':''}${m.weight}%`),
        el('span',{class:'srcb'}, SRC_SHORT[m.src]||'?'),
        el('span',{style:'color:var(--tx);flex:1;overflow:hidden;text-overflow:ellipsis;white-space:nowrap'}, m.name||''),
        m.expo ? el('span',{class:'pill'}, `E${m.expo}`) : '',
        m.offset ? el('span',{class:'pill'}, `O${m.offset}`) : '',
        m.gate ? el('span',{class:'pill warn'}, GATES[m.gate]) : ''
      );
      grp.append(ln);
    });
    box.append(grp);
  }
  const oc = document.getElementById('overChNotice');
  if(overCh>0){
    oc.style.display = 'block';
    oc.textContent = `${overCh} mix(es) target channels above CH${maxCh} (saved in NVS, ignored while this module is active).`;
  } else {
    oc.style.display = 'none';
  }
  document.getElementById('mpuNotice').style.display = usesMpu ? 'block' : 'none';
}
function renderChLimits(){
  const box = document.getElementById('chLimits');
  box.replaceChildren();
  const m = CFG.models[CFG.active];
  const maxCh = maxChFor(m);
  for(let c=0;c<maxCh;c++){
    const sub = el('input',{type:'number',min:-250,max:250,value:m.sub[c],title:'Subtrim us'});
    const mn  = el('input',{type:'number',min:800,max:1500,value:m.min[c],title:'Min us'});
    const mx  = el('input',{type:'number',min:1500,max:2200,value:m.max[c],title:'Max us'});
    const rev = el('button',{class:'sm'+(m.rev[c]?' warn':''),onclick:()=>post('/api/chlim',{ch:c,sub:+sub.value,min:+mn.value,max:+mx.value,rev:m.rev[c]?0:1})}, m.rev[c]?'REV':'NORM');
    [sub,mn,mx].forEach(inp=>inp.addEventListener('change',()=>post('/api/chlim',{ch:c,sub:+sub.value,min:+mn.value,max:+mx.value,rev:m.rev[c]})));
    box.append(el('div',{class:'chlim'}, el('b',{style:'font:700 12px ui-monospace,monospace'},`CH${c+1}`), sub, mn, mx, rev));
  }
}
function renderThrBtns(){
  const t = CFG.thr_cal;
  const b = document.getElementById('thrCalBtns');
  b.replaceChildren(
    el('button',{class:'sm',onclick:()=>capThr('fwd')}, `Full FWD (${t.fwd})`),
    el('button',{class:'sm',onclick:()=>capThr('rev')}, `Full REV (${t.rev})`),
    el('button',{class:'sm ok',onclick:()=>capThr('m50')}, `50/50 Mid (${t.m50})`),
    el('button',{class:'sm ok',onclick:()=>capThr('m70')}, `70/30 Mid (${t.m70})`)
  );
}
function capThr(which){ post('/api/cal/thr',{which}); }
function capIn(idx,which){ post('/api/cal/in',{idx,which}); }

function initModalSelects(){
  const mc = document.getElementById('mxCh');
  const ms = document.getElementById('mxSrc');
  for(let i=0;i<16;i++) mc.append(el('option',{value:i},`CH${i+1}`));
  SRCS.forEach((s,i)=>ms.append(el('option',{value:i},s)));
  const axOpts = [[1,'+X'],[-1,'-X'],[2,'+Y'],[-2,'-Y'],[3,'+Z'],[-3,'-Z']];
  ['imuAxF','imuAxR','imuAxU'].forEach(id=>{
    const sel = document.getElementById(id);
    axOpts.forEach(([v,lbl])=>sel.append(el('option',{value:v},lbl)));
  });
}
function previewImu(){
  document.getElementById('imuTiltFullV').textContent = document.getElementById('imuTiltFull').value + '°';
  document.getElementById('imuTiltDbV').textContent   = (+document.getElementById('imuTiltDb').value).toFixed(1) + '°';
  document.getElementById('imuYawFullV').textContent  = document.getElementById('imuYawFull').value + '°/s';
  document.getElementById('imuYawDbV').textContent    = document.getElementById('imuYawDb').value + '°/s';
}
function saveImuCfg(){
  post('/api/imu/cfg',{
    tilt_full: +document.getElementById('imuTiltFull').value,
    tilt_db:   +document.getElementById('imuTiltDb').value,
    yaw_full:  +document.getElementById('imuYawFull').value,
    yaw_db:    +document.getElementById('imuYawDb').value,
    ax_f:      +document.getElementById('imuAxF').value,
    ax_r:      +document.getElementById('imuAxR').value,
    ax_u:      +document.getElementById('imuAxU').value
  });
}
async function triggerElrsWifi(){
  const box = document.getElementById('elrsWifiOut');
  box.style.display = 'block';
  box.textContent = 'Requesting ELRS Wi-Fi mode via CRSF…';
  const r = await fetch('/api/elrs/wifi',{method:'POST'});
  const d = await r.json().catch(()=>({ok:false,msg:'Error'}));
  box.textContent = d.msg || (d.ok ? 'Sent' : 'Failed');
  toast(d.ok ? 'CRSF Wi-Fi scan started' : (d.msg||'Failed'), !d.ok);
}
function openMixModal(idx, defCh=0){
  editIdx = idx;
  const mdl = CFG.models[CFG.active];
  const maxCh = maxChFor(mdl);
  const mc = document.getElementById('mxCh');
  Array.from(mc.options).forEach((opt,i)=>{ opt.disabled = (i>=maxCh); });
  const mixes = mdl.mixes;
  const m = idx>=0 ? mixes[idx] : {ch:Math.min(defCh,maxCh-1),src:1,weight:100,offset:0,expo:0,op:0,gate:0,name:''};
  document.getElementById('mixModalTitle').textContent = idx>=0 ? `Edit Mix #${idx+1}` : 'New Mix';
  document.getElementById('mxName').value = m.name||'';
  document.getElementById('mxCh').value = m.ch;
  document.getElementById('mxSrc').value = m.src;
  document.getElementById('mxOp').value = m.op;
  document.getElementById('mxGate').value = m.gate;
  document.getElementById('mxWt').value = m.weight;
  document.getElementById('mxOff').value = m.offset;
  document.getElementById('mxExpo').value = m.expo;
  document.getElementById('mxDelBtn').style.display = idx>=0 ? 'inline-block' : 'none';
  updMxLabels();
  document.getElementById('mixModal').classList.add('open');
}
function closeMixModal(){ document.getElementById('mixModal').classList.remove('open'); }
function updMxLabels(){
  const w = +document.getElementById('mxWt').value;
  const o = +document.getElementById('mxOff').value;
  const e = +document.getElementById('mxExpo').value;
  document.getElementById('mxWtLbl').textContent = `${w>0?'+':''}${w}%`;
  document.getElementById('mxOffLbl').textContent = `${o>0?'+':''}${o}%`;
  document.getElementById('mxExpoLbl').textContent = `${e}%`;
  drawExpo(e, w, o);
}
function drawExpo(expo, wt, off){
  const svg = document.getElementById('expoSvg');
  svg.replaceChildren();
  const mk=(t,a)=>{const n=document.createElementNS('http://www.w3.org/2000/svg',t);for(const[k,v]of Object.entries(a))n.setAttribute(k,v);return n;};
  svg.append(mk('line',{x1:-100,y1:0,x2:100,y2:0,stroke:'#334155','stroke-width':1}));
  svg.append(mk('line',{x1:0,y1:-100,x2:0,y2:100,stroke:'#334155','stroke-width':1}));
  svg.append(mk('line',{x1:-100,y1:100,x2:100,y2:-100,stroke:'#1e293b','stroke-width':1,'stroke-dasharray':'3,3'}));
  let d='';
  for(let i=-40;i<=40;i++){
    const x=i/40;
    let y=((100-expo)/100)*x + (expo/100)*x*x*x;
    y=(y*wt/100)+(off/100);
    y=Math.max(-1,Math.min(1,y));
    d+=(i===-40?'M':'L')+(x*95).toFixed(1)+','+(-y*90).toFixed(1);
  }
  svg.append(mk('path',{d,fill:'none',stroke:'#38bdf8','stroke-width':2.5}));
}
function saveMix(){
  const body = {
    idx: editIdx,
    ch: +document.getElementById('mxCh').value,
    src: +document.getElementById('mxSrc').value,
    op: +document.getElementById('mxOp').value,
    gate: +document.getElementById('mxGate').value,
    weight: +document.getElementById('mxWt').value,
    offset: +document.getElementById('mxOff').value,
    expo: +document.getElementById('mxExpo').value,
    name: document.getElementById('mxName').value.trim().slice(0,11)
  };
  closeMixModal();
  post('/api/mix/save', body);
}
function delMix(){
  if(editIdx<0) return;
  closeMixModal();
  post('/api/mix/del',{idx:editIdx});
}
function setWifiPwr(){ post('/api/wifi/power',{qdbm:+document.getElementById('wifiPwr').value}); }
async function runCli(preset){
  const inp = document.getElementById('cliIn');
  const out = document.getElementById('cliOut');
  const cmd = (preset !== undefined ? preset : inp.value).trim();
  if(!cmd) return;
  inp.value = cmd;
  try{
    const r = await fetch('/api/cli',{method:'POST',headers:{'Content-Type':'text/plain'},body:cmd});
    out.textContent = await r.text();
  }catch(e){
    out.textContent = 'CLI error: ' + e.message;
  }
}
function saveHwCfg(){
  post('/api/hw/cfg',{
    vbat_warn:+document.getElementById('batWarn').value,
    vbat_crit:+document.getElementById('batCrit').value,
    vbat_scale:+document.getElementById('batScale').value,
    oled_h:+document.getElementById('oledH').value,
    oled_flip:document.getElementById('oledFlip').checked ? 1 : 0
  });
}
async function saveWifiSta(){
  const ssid = document.getElementById('wifiSsid').value.trim();
  const pass = document.getElementById('wifiPass').value;
  const host = document.getElementById('wifiHost').value.trim() || 'tqi';
  if(!ssid){ toast('Enter an SSID (or click Forget)', true); return; }
  const d = await post('/api/wifi/sta',{ssid, pass, host});
  if(d && d.ok) toast(`Connecting to ${ssid}… (15 s -> AP fallback)`);
}
async function forgetWifi(){
  if(!confirm('Forget Home Wi-Fi and switch back to AP (TQi-Config / 10.0.0.1)?')) return;
  await post('/api/wifi/sta',{clear:true});
}
async function scanWifi(){
  const sel = document.getElementById('wifiScanSel');
  sel.style.display = 'none';
  toast('Scanning Wi-Fi…');
  for(let i=0;i<15;i++){
    const r = await fetch('/api/wifi/scan',{method:'POST'});
    const d = await r.json().catch(()=>({ok:false}));
    if(r.status===202 || d.scanning){
      await new Promise(res=>setTimeout(res, 500));
      continue;
    }
    if(d.ok && d.nets && d.nets.length){
      sel.replaceChildren(el('option',{value:''},`Select network (${d.nets.length})…`));
      d.nets.forEach(n=>{
        sel.append(el('option',{value:n.ssid},`${n.ssid} (${n.rssi} dBm${n.enc?' 🔒':''})`));
      });
      sel.style.display = 'inline-block';
      toast(`Found ${d.nets.length} network(s)`);
    } else {
      toast('No networks found', true);
    }
    return;
  }
  toast('Scan timed out', true);
}
function pickScannedWifi(){
  const sel = document.getElementById('wifiScanSel');
  if(sel.value) document.getElementById('wifiSsid').value = sel.value;
}
function flashEsp(){
  const inp = document.getElementById('espFile');
  const btn = document.getElementById('espFlashBtn');
  const wrap = document.getElementById('espProgWrap');
  const bar = document.getElementById('espProgBar');
  const box = document.getElementById('espOut');
  if(!inp.files || !inp.files.length){ toast('Pick an ESP32-C3 firmware.bin first', true); return; }
  const f = inp.files[0];
  if(!f.name.toLowerCase().endsWith('.bin')){ toast('File must end with .bin', true); return; }
  if(!confirm(`Update ESP32-C3 OTA with ${f.name} (${Math.round(f.size/1024)} KB)? Device will reboot.`)) return;

  btn.disabled = true;
  wrap.style.display = 'block';
  bar.style.width = '0%';
  box.style.display = 'block';
  box.textContent = `Uploading ${f.name} (${Math.round(f.size/1024)} KB)…`;

  const fd = new FormData();
  fd.append('file', f, f.name);
  const xhr = new XMLHttpRequest();
  xhr.open('POST', '/api/fw/esp', true);
  xhr.upload.onprogress = (ev)=>{
    if(ev.lengthComputable){
      const pct = Math.round((ev.loaded * 100) / ev.total);
      bar.style.width = pct + '%';
      box.textContent = `Uploading ${f.name}… ${pct}%`;
    }
  };
  xhr.onload = ()=>{
    let d = {};
    try{ d = JSON.parse(xhr.responseText); }catch(e){}
    if(xhr.status===200 && d.ok){
      bar.style.width = '100%';
      box.textContent = `OTA OK (${Math.round((d.bytes||0)/1024)} KB) — rebooting, waiting to reconnect…`;
      toast('OTA OK — rebooting…');
      setTimeout(()=>waitForReboot(box, btn), 2000);
    } else {
      box.textContent = 'OTA failed: ' + (d.err || ('HTTP '+xhr.status));
      toast('OTA failed', true);
      btn.disabled = false;
    }
  };
  xhr.onerror = ()=>{
    box.textContent = 'OTA upload error (connection lost)';
    toast('OTA error', true);
    btn.disabled = false;
  };
  xhr.send(fd);
}
async function waitForReboot(box, btn){
  for(let i=0;i<25;i++){
    try{
      const r = await fetch('/api/state',{cache:'no-store'});
      if(r.ok){
        const st = await r.json();
        box.textContent = `Back online! ESP32-C3 FW v${st.esp_fw||'?'} (${st.wifi_ip||''})`;
        toast('Updated & reconnected');
        btn.disabled = false;
        await loadConfig();
        return;
      }
    }catch(e){}
    await new Promise(res=>setTimeout(res, 1000));
  }
  box.textContent = 'Reboot sent — reconnect Wi-Fi and reload this page.';
  btn.disabled = false;
}
function kickBoot(){
  if(confirm('Kick STM8 into UART3 ROM bootloader (stops telemetry)?') &&
     confirm('Confirm: send magic boot command now?')) post('/api/boot',{confirm:true});
}
async function probeSwim(){
  const box = document.getElementById('swimOut');
  box.style.display = 'block';
  box.textContent = 'Probing STM8 over SWIM (GPIO4/GPIO3)…';
  try{
    const r = await fetch('/api/swim/probe',{method:'POST'});
    const d = await r.json();
    if(!r.ok || !d.ok){
      box.textContent = 'SWIM probe failed: ' + (d.err||'unknown error');
      toast('SWIM failed', true);
    } else {
      box.textContent = `SWIM OK • sync=${d.sync_ns} ns • CSR=${d.csr} DM=${d.dm} ROP=${d.rop} • OPTBL=${d.optbl?'ON':'OFF'} • UID=${d.uid}`;
      toast('SWIM OK');
    }
  }catch(e){
    box.textContent = 'SWIM probe error: ' + e.message;
  }
}
async function flashStm8(){
  const inp = document.getElementById('stm8File');
  const btn = document.getElementById('stm8FlashBtn');
  const box = document.getElementById('swimOut');
  if(!inp.files || !inp.files.length){ toast('Pick a .ihx/.hex/.bin file first', true); return; }
  const f = inp.files[0];
  if(!confirm(`Flash ${f.name} (${f.size} B) to STM8S207 over SWIM?`)) return;
  const fd = new FormData();
  fd.append('file', f, f.name);
  btn.disabled = true;
  box.style.display = 'block';
  box.textContent = `Uploading & flashing ${f.name} over SWIM…`;
  try{
    const r = await fetch('/api/fw/stm8',{method:'POST',body:fd});
    const d = await r.json();
    if(!r.ok || !d.ok){
      box.textContent = 'Flash failed: ' + (d.err||'unknown error');
      toast('Flash failed', true);
    } else {
      box.textContent = `Flashed OK • ${d.bytes} B (${d.blocks} blocks) • verify=${d.verified?'PASS':'FAIL'} • ${d.ms} ms`;
      toast('STM8 flashed!');
    }
  }catch(e){
    box.textContent = 'Upload error: ' + e.message;
  }finally{
    btn.disabled = false;
  }
}

function renderLive(){
  if(!STATE) return;
  const dot = document.getElementById('linkDot');
  dot.className = 'dot ' + (STATE.fresh ? (STATE.hb ? 'ok' : 'warn') : '');
  document.getElementById('hdrHz').textContent = `${STATE.hz.toFixed(0)} Hz`;
  const zn = document.getElementById('zNeedle');
  if(zn && STATE.th_norm!==undefined){
    const pct = Math.max(0, Math.min(100, (STATE.th_norm + 1000) / 20));
    zn.style.left = pct + '%';
  }
  const ht = document.getElementById('hdrThr');
  const modes = ['THR UNK','50/50','70/30'];
  ht.textContent = STATE.thr_safe ? modes[STATE.thr_mode] : 'THR LOCK';
  ht.className = 'pill ' + (STATE.thr_safe ? 'ok' : 'bad');
  const ha = document.getElementById('hdrArm');
  if(ha) ha.style.display = STATE.arm_blk ? 'inline-block' : 'none';
  const ewp = document.getElementById('elrsWifiPill');
  const ewo = document.getElementById('elrsWifiOut');
  if(ewp && STATE.elrs_wifi){
    ewp.textContent = STATE.elrs_wifi==='Idle' ? 'IDLE' : STATE.elrs_wifi.slice(0,22);
    ewp.className = 'pill ' + (STATE.elrs_wifi.includes('sent')?'ok':(STATE.elrs_wifi.includes('No reply')||STATE.elrs_wifi.includes('not found')||STATE.elrs_wifi.includes('Timed out')?'warn':'acc'));
    if(ewo && ewo.style.display==='block' && STATE.elrs_wifi!=='Idle') ewo.textContent = STATE.elrs_wifi;
  }

  const ob = document.getElementById('outBars');
  ob.replaceChildren();
  const maxCh = STATE.max_ch || 8;
  for(let c=0;c<maxCh;c++){
    const norm = STATE.ch_norm[c] || 0;
    const pct = Math.abs(norm)/20;
    const left = norm>=0 ? 50 : 50-pct;
    const f = el('div',{class:'fill'+(norm<0?' neg':''), style:`left:${left}%;width:${pct}%`});
    ob.append(el('div',{class:'chrow'}, `CH${c+1}`, el('div',{class:'barwrap'}, el('div',{class:'mid'}), f), `${STATE.ch_us[c]||1500}µs`));
  }

  const ib = document.getElementById('inBars');
  ib.replaceChildren();
  const names = ['ST (PB0)','TH (PB2)','TR (PB1)','FN (PB3)'];
  for(let i=0;i<4;i++){
    const raw = STATE.raw[i];
    const pct = Math.max(0,Math.min(100, raw*100/1023));
    const btnRow = i===1 ? el('span',{class:'pill'}, STATE.thr_safe ? modes[STATE.thr_mode] : 'LOCK')
      : el('span',{class:'row',style:'gap:4px'},
          el('button',{class:'sm',onclick:()=>capIn(i,'min')},'Min'),
          el('button',{class:'sm',onclick:()=>capIn(i,'mid')},'Mid'),
          el('button',{class:'sm',onclick:()=>capIn(i,'max')},'Max')
        );
    ib.append(el('div',{style:'display:grid;grid-template-columns:66px 1fr 44px auto;gap:8px;align-items:center;margin:7px 0;font:600 12px ui-monospace,monospace'},
      names[i], el('div',{class:'barwrap'}, el('div',{class:'fill raw',style:`width:${pct}%`})), String(raw), btnRow));
  }

  const bp = document.getElementById('btnPills');
  bp.replaceChildren(
    el('span',{class:'pill'+(STATE.btns[0]?' ok':'')}, `ROCKER: ${STATE.btns[0]?'ON':'OFF'}`),
    el('span',{class:'pill'+(STATE.btns[1]?' acc':'')}, `MENU (UI): ${STATE.btns[1]?'DOWN':'UP'}`),
    el('span',{class:'pill'+(STATE.btns[2]?' acc':'')}, `SET (UI): ${STATE.btns[2]?'DOWN':'UP'}`),
    el('span',{class:'pill'+(STATE.hb?' ok':' bad')}, `STM8 HB: ${STATE.hb?'OK':'WAIT'}`)
  );

  const ibg = document.getElementById('imuBadge');
  const imb = document.getElementById('imuBars');
  if(ibg && imb){
    ibg.textContent = STATE.imu_ok ? (STATE.imu_int ? 'MPU OK (INT)' : 'MPU OK (POLL)') : 'NOT FOUND';
    ibg.className = 'pill ' + (STATE.imu_ok ? 'ok' : '');
    imb.replaceChildren();
    if(STATE.imu_ok){
      const rows = [
        ['ROLL',  `${(STATE.imu_r||0).toFixed(1)}°`,  (STATE.imu_n&&STATE.imu_n[0])||0],
        ['PITCH', `${(STATE.imu_p||0).toFixed(1)}°`,  (STATE.imu_n&&STATE.imu_n[1])||0],
        ['YAWR',  `${(STATE.imu_yr||0).toFixed(0)}°/s`, (STATE.imu_n&&STATE.imu_n[2])||0],
      ];
      rows.forEach(([nm, txt, val])=>{
        const pct = Math.abs(val)/20;
        const left = val>=0 ? 50 : 50-pct;
        imb.append(el('div',{class:'chrow'}, nm, el('div',{class:'barwrap'}, el('div',{class:'mid'}), el('div',{class:'fill'+(val<0?' neg':''),style:`left:${left}%;width:${pct}%`})), txt));
      });
    }
  }

  const bb = document.getElementById('bindBadge');
  if(bb){
    bb.textContent = STATE.binding ? 'BINDING…' : (STATE.cyrf_ok ? 'CYRF READY' : 'CYRF IDLE');
    bb.className = 'pill ' + (STATE.binding ? 'warn' : (STATE.cyrf_ok ? 'ok' : ''));
  }
  const sb = document.getElementById('syncBadge');
  if(sb){
    const sq = STATE.sync_q || 0, se = STATE.sync_err || 0;
    sb.textContent = sq>0 ? `SYNCING (${sq})` : (se>0 ? `SYNC ERR (${se})` : `SYNCED (${STATE.sync_ok||0})`);
    sb.className = 'pill ' + (sq>0 ? 'warn' : (se>0 ? 'bad' : 'ok'));
  }
  const cb = document.getElementById('crsfBadge');
  if(cb){
    cb.textContent = STATE.crsf ? `CRSF ${STATE.crsf_baud} • ${STATE.crsf_rate}Hz${STATE.crsf_sup?' (FS SUPPRESSED)':''} • TX ${STATE.crsf_tx}` : 'CRSF IDLE';
    cb.className = 'pill ' + (STATE.crsf ? (STATE.crsf_sup ? 'warn' : 'ok') : '');
  }
  const csb = document.getElementById('crsfSyncBadge');
  if(csb){
    csb.textContent = STATE.crsf_sync ? `LOCKED ${STATE.crsf_int}µs (Δ${STATE.crsf_off}µs)` : 'FREE-RUN';
    csb.className = 'pill ' + (STATE.crsf_sync ? 'ok' : '');
  }
  const clb = document.getElementById('crsfLinkBadge');
  if(clb){
    const extra = STATE.vb_ok ? ` • ${(STATE.vb_dv/10).toFixed(1)}V` : '';
    const fm = STATE.fm ? ` • ${STATE.fm}` : '';
    clb.textContent = STATE.crsf_link ? `LQ ${STATE.crsf_lq}% • -${STATE.crsf_rssi}dBm${extra}${fm}` : 'LQ --';
    clb.className = 'pill ' + (STATE.crsf_link ? 'acc' : '');
  }
  const wMode = STATE.wifi_mode || 'ap';
  const wLabel = wMode==='sta' ? `STA • ${STATE.wifi_ip} (${STATE.wifi_rssi} dBm)`
               : wMode==='connecting' ? 'CONNECTING…'
               : wMode==='ap_fallback' ? `AP FALLBACK • ${STATE.wifi_ip}`
               : `AP • ${STATE.wifi_ip}`;
  const wCls = 'pill ' + (wMode==='sta' ? 'ok' : (wMode==='ap_fallback' ? 'warn' : 'acc'));
  const wp1 = document.getElementById('wifiStatePill');
  const wp2 = document.getElementById('fwWifiPill');
  const fep = document.getElementById('fwEspPill');
  if(wp1){ wp1.textContent = wLabel; wp1.className = wCls; }
  if(wp2){ wp2.textContent = wLabel; wp2.className = wCls; }
  if(fep && STATE.esp_fw){ fep.textContent = `ESP v${STATE.esp_fw}`; }

  const bp2 = document.getElementById('batHdrPill');
  if(bp2){
    bp2.textContent = STATE.bat_usb ? 'USB ONLY' : `${((STATE.bat_mv||0)/1000).toFixed(2)}V (${STATE.bat_pct||0}%)`;
    bp2.className = 'pill ' + (STATE.bat_usb ? '' : (STATE.bat_crit ? 'bad' : (STATE.bat_warn ? 'warn' : 'ok')));
  }
  const ss = document.getElementById('sysStats');
  ss.replaceChildren(
    el('b',null,'Telemetry'), el('span',null,`${STATE.hz.toFixed(1)} Hz  (ok=${STATE.ok} drops=${STATE.drops} crc=${STATE.crc})`),
    el('b',null,'Battery (2S)'), el('span',null, STATE.bat_usb ? 'USB only (<1.0 V on GPIO0)' : `${((STATE.bat_mv||0)/1000).toFixed(2)} V (${STATE.bat_pct||0}%)${STATE.bat_crit?' CRITICAL':(STATE.bat_warn?' LOW':'')}`),
    el('b',null,'OLED (I²C)'), el('span',null, STATE.oled_ok ? `SSD1306 ${STATE.oled_addr} • 128×${STATE.oled_h||32} ${STATE.oled_flip?'(flip 180°)':''}` : 'Not detected on GPIO6/GPIO5'),
    el('b',null,'ESP32-C3 FW'), el('span',null,`v${STATE.esp_fw||'?'}  •  http://${STATE.wifi_host||'tqi'}.local/`),
    el('b',null,'STM8 FW'), el('span',null,`v${STATE.fw}  OPTBL=${STATE.optbl?'ON':'OFF'}  CYRF=${STATE.cyrf?'ON':'OFF'} (SPI ${STATE.cyrf_ok?'OK':'--'})`),
    el('b',null,'LEDs'), el('span',null,`Green ${STATE.gd}% (${STATE.gon}/${STATE.goff}ms) • Red ${STATE.rd}% (${STATE.ron}/${STATE.roff}ms)`),
    el('b',null,'MCU UID'), el('span',null, STATE.uid || '(click Query Info)'),
    el('b',null,'Storage'), el('span',null, STATE.fs_ok ? `LittleFS ${Math.round((STATE.fs_used||0)/1024)} / ${Math.round((STATE.fs_total||0)/1024)} KB (survives OTA)` : 'LittleFS ERR'),
    el('b',null,'Wi-Fi'), el('span',null, `${wLabel}  •  ${(STATE.wifi_pwr/4).toFixed(1)} dBm  •  heap ${STATE.heap} B`)
  );
}

async function poll(){
  try{
    const r = await fetch('/api/state');
    if(r.ok){ STATE = await r.json(); renderLive(); }
  }catch(e){}
  setTimeout(poll, 120);
}

initModalSelects();
loadConfig().then(poll);
</script>
</body>
</html>
)rawliteral";
