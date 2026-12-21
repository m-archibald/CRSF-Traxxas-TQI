# Traxxas TQi STM8 ↔ ESP32-C3 UART3 Protocol (v2.5)

- **Link:** `UART3` (`PD5` TX3 → ESP32 `GPIO1`, `PD6` RX3 ← ESP32 `GPIO10`)
- **Format:** **`1,000,000`** baud (`1 Mbit/s`), `8N1`, non-inverted `3.3 V` logic, **little-endian**
  - `STM8S207` (`16 MHz` HSI): `DIV = 16` (`BRR2 = 0x00`, `BRR1 = 0x01`) → `0.00%` divider error (`±1.5%` typical / `±3.0%` extreme RC drift).
  - `ESP32-C3` (`40 MHz` XTAL / `80 MHz` APB): **`0.00%` error**.
- **Fast telemetry rate:** **`~8,333 Hz`** (`12` bytes/frame = `120 µs` wire time, pipelined back-to-back).
  - Uses `8` interleaved `ADC2` conversions (`2` per pot @ `2.67 MHz`, `5.25 µs`/sample) inside bytes `0..7` + a `2`-frame rolling boxcar sum → effective **`4×` oversampling** with **zero** wire gap.
- **Status rate (`MSG_STATUS`):** sent **on change** and at **`10 Hz`** (`100 ms`), strictly between fast frames.
- **ESP32 Heartbeat Watchdog:** ESP32 sends `CMD_HEARTBEAT` (`0x14`) at **`1 Hz`** (any valid CRC'd command also resets the timer).
  - Timeout: **`2,500 ms`**.
  - On boot (until first HB) or timeout (`link_ok = 0`): **Red LED blinks `100 ms ON / 400 ms OFF @ 80%`**, Green OFF, and **`CYRF6936` is forced OFF (`PD2 = 1`)**.
  - When HB returns (`link_ok = 1`): saved LED & `CYRF` settings automatically resume.

## Frame Envelope (Both Directions)

```text
Offset  Size  Name     Description
------  ----  -------  -------------------------------------------
0       1     SYNC1    0xAA
1       1     SYNC2    0x55
2       1     MSG_ID   Message identifier
3       1     LEN      Payload length in bytes (0..40)
4..     LEN   PAYLOAD  Little-endian payload
4+LEN   1     CRC8     CRC-8/SMBUS (poly 0x07, init 0x00) over
                       [MSG_ID, LEN, PAYLOAD[0..LEN-1]]
```

## STM8 → ESP32 Fast Telemetry (`MSG_ID = 0x01`, `LEN = 7`, `12` bytes total)

```text
Byte:   0    1     2    3     4     5     6     7     8     9    10    11
Field: AA   55    01   07    seq   st_L  th_L  tr_L  fn_L  msbs  btns  CRC8
```

| Wire Byte | Name | Description |
| --- | --- | --- |
| `0–1` | `SYNC` | `0xAA 0x55` |
| `2` | `MSG_ID` | `0x01` |
| `3` | `LEN` | `0x07` (`7`) |
| `4` | `seq` | Rolling `uint8` (`0..255`) for drop detection |
| `5` | `st_L` | `steering[7:0]` (`PB0` / `AIN0`, 10-bit `0..1023`) |
| `6` | `th_L` | `throttle[7:0]` (`PB2` / `AIN2`, 50/50 ≈ `549`, 70/30 ≈ `751`) |
| `7` | `tr_L` | `steering_trim[7:0]` (`PB1` / `AIN1`) |
| `8` | `fn_L` | `function_knob[7:0]` (`PB3` / `AIN3`) |
| `9` | `msbs` | `[ fn[9:8] (7:6) \| trim[9:8] (5:4) \| thr[9:8] (3:2) \| steer[9:8] (1:0) ]` |
| `10` | `btns` | `bit0`=rocker (`PB6`), `bit1`=menu (`PA6`), `bit2`=set (`PB7`), `bit3`=`link_ok` |
| `11` | `CRC8` | CRC-8/SMBUS over bytes `2..10` |

## STM8 → ESP32 Status (`MSG_ID = 0x02`, `LEN = 13`, on change + `10 Hz`)

| Offset | Field | Type | Notes |
| --- | --- | --- | --- |
| `0` | `fw_major` | `uint8` | `2` |
| `1` | `fw_minor` | `uint8` | `5` |
| `2` | `flags` | `uint8` | `bit0`=cypress_en, `bit1`=link_ok, `bit2`=green_on_now, `bit3`=red_on_now, `bit4`=optbl_en, `bit5`=binding, `bit6`=cyrf_ok |
| `3` | `green_duty` | `uint8` | `0..100`% (commanded) |
| `4–5` | `green_on_ms` | `uint16 LE` | `0` = solid at `green_duty` |
| `6–7` | `green_off_ms` | `uint16 LE` | Blink OFF time (ms) |
| `8` | `red_duty` | `uint8` | `0..100`% (commanded) |
| `9–10` | `red_on_ms` | `uint16 LE` | `0` = solid at `red_duty` |
| `11–12` | `red_off_ms` | `uint16 LE` | Blink OFF time (ms) |

## ESP32 → STM8 Commands

| `MSG_ID` | Name | `LEN` | Payload | Response |
| --- | --- | --- | --- | --- |
| `0x10` | `CMD_SET_LED` | `6` | `[id, duty_pct, on_ms LE16, off_ms LE16]` | `ACK` (`0x80`) + immediate `MSG_STATUS` |
| `0x11` | `CMD_SET_CYRF` | `1` | `[enable]` (`0`/`1`) | `ACK` (`0x80`) + immediate `MSG_STATUS` |
| `0x12` | `CMD_GET_INFO` | `0` | *(none)* | `INFO` (`0x81`: `[maj, min, optbl, rst_sr, uid[12]]`) |
| `0x13` | `CMD_GET_STATUS` | `0` | *(none)* | `MSG_STATUS` (`0x02`) |
| `0x14` | `CMD_HEARTBEAT` | `0` | *(none)* | *(quiet; resets 2.5 s HB watchdog)* |
| `0x15` | `CMD_SET_MODE` | `3` | `[rf_mode, rx_num, telem_div]` | `rf_mode`: `0`=scan only, `1`=Traxxas `TQ2`, `2`=Traxxas `TQ1`, `3`=Traxxas `TQi` (exp.). Sets `CYRF` + UART divider. |
| `0x16` | `CMD_SET_MIX` | `8` | `[idx, ch, src, weight, offset, expo, op, gate]` | Stores mix line `0..15` on STM8 for on-STM8 `CYRF6936` mixing. |
| `0x17` | `CMD_CLEAR_MIXES` | `0` | *(none)* | Clears STM8 mix table (`count = 0`). |
| `0x18` | `CMD_SET_EXT_IN` | `12` | `[6 × int16 LE: mpu_x..gz]` | Quiet high-rate hook for ESP32-C3 IMU inputs (`-1000..+1000`). |
| `0x19` | `CMD_BIND` | `1` | `[enable]` (`0`=cancel, `1`=start) | Starts/cancels native RX bind mode on `CYRF6936` (`TQ2`/`TQ1`/`TQi`). In Traxxas mode, holding physical `SET` (`PB7`) `≥1 s` starts bind; pressing `SET` while binding cancels it (`SET` is disabled as a mix input/gate in Traxxas mode). |
| `0x1A` | `CMD_SET_CAL` | `32` | `[14 × uint16 LE: st_min,st_mid,st_max, th_fwd,th_mid50,th_mid70,th_rev,th_window, tr_min,tr_mid,tr_max, fn_min,fn_mid,fn_max; 4 × uint8: st_db,th_db,tr_db,fn_db]` | Updates STM8 on-chip mixer calibration endpoints & deadbands and re-arms `50/50 ↔ 70/30` throttle neutral window safety lock. |
| `0x1F` | `CMD_ENTER_BOOT` | `4` | `[0xB0, 0x07, 0x5A, 0xA5]` | `ACK` (`0x80`), enables `OPTBL`, `WWDG` reset → ST ROM bootloader |

- `id` for `CMD_SET_LED`: `0` = Green (`PD7`), `1` = Red (`PG1`).
- `duty_pct`: `0..100` (`0` = OFF, `100` = full bright; software PWM @ `~166 Hz` in `2%` steps).
- `on_ms == 0`: solid at `duty_pct`. `on_ms > 0`: blink `on_ms` ON @ `duty_pct`, `off_ms` OFF (continuous).
- ACK status codes (`MSG_ID = 0x80`, `[cmd_id, status]`): `0x00` OK, `0x01` bad arg/magic, `0x02` unknown cmd.
