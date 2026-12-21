# Hardware, Silicon & Register Reference

Detailed measurements, quirks, and verified register dumps captured during bring-up of `TRX_328-XMIT-3_PCB REV 4 (SA13149)`.

## `STM8S207S8T6C` Specs Summary (LQFP-44)
- **Core / speed:** 8-bit STM8 Harvard core, 3-stage pipeline, up to **24 MHz** (~20 MIPS; 0 wait states ≤ 16 MHz)
- **Clocking:** Internal **16 MHz RC (`HSI`)** + **128 kHz RC (`LSI`)**. No external crystal is visible outside the RF shield on `PA1`/`PA2`, so assume `16 MHz HSI` (defaults to `HSI/8 = 2 MHz` at reset until `CLK_CKDIVR` is changed).
- **Memory:** **64 KB Flash**, **6 KB RAM**, **1.5 KB true data EEPROM** (~300k cycles)
- **Operating voltage:** `2.95–5.5 V` (**`3.3 V`** on this board via `VR1` `U1206-33`)
- **GPIO:** **34 GPIOs** total; includes `PG0`/`PG1` (`0x501E`) — both **confirmed bonded** on this chip (`PG1` = Red LED, `PG0` = HIGH/TBD).
- **ADC:** **`ADC2`** (`0x5400`), 10-bit SAR, 9 external channels on LQFP-44.
  - **Gotcha:** In right-aligned mode (`ADC2_CR2 = 0x08`), **read `DRL` (`0x5405`) before `DRH` (`0x5404`)** so the 10-bit sample stays latched/atomic.
  - Disable pull-ups (`CR1 = 0`) on analog pins (`PB0–PB5`).
- **UARTs:** **2 × UART** — `UART1` (`PA5`/`PA4`, full async/sync, Smartcard, IrDA, LIN) and `UART3` (`PD5`/`PD6`, LIN master/slave).
  - Max baud = `f_MASTER / 16` → **1 Mbit/s @ 16 MHz HSI** (**1.5 Mbit/s @ 24 MHz** external clock). Check `HSITRIM` for high-baud accuracy over temperature.
  - No hardware TX/RX inversion.
- **SPI:** **1 × SPI** (`0x5200`), up to **10 Mbit/s** (`PC5` `SCK`, `PC6` `MOSI`, `PC7` `MISO`).
- **I²C:** **1 × I²C**, up to **400 kbit/s** (`PE1` `SCL`, `PE2` `SDA` — true open-drain, need external pull-ups).
- **CAN:** **None** (`STM8S208` is the otherwise-identical CAN sibling).
- **Timers:** `TIM1` (16-bit advanced, 4 CAPCOM, 3 comp PWM + dead-time), `TIM2`/`TIM3` (16-bit GP), `TIM4` (8-bit basic), WWDG, IWDG, AWU.
- **Debug / ID:** `SWIM` (`PD1`), `NRST` (Pin 1), 96-bit Unique ID (`0x48CD`: `00 03 00 45 12 47 35 33 39 37 35 39`).
- **No native USB, no DAC, no hardware FPU.**

### Key STM8S207 Register Addresses Used in Tools
- `GPIOA`: `0x5000` | `GPIOB`: `0x5005` | `GPIOC`: `0x500A` | `GPIOD`: `0x500F` | `GPIOE`: `0x5014` | `GPIOG`: `0x501E`
  - Offsets: `ODR=+0`, `IDR=+1`, `DDR=+2`, `CR1=+3`, `CR2=+4`
- `CLK_PCKENR1`: `0x50C7` | `CLK_PCKENR2`: `0x50CA`
- `SPI_CR1`: `0x5200` | `SPI_CR2`: `0x5201` | `SPI_SR`: `0x5203` | `SPI_DR`: `0x5204`
- `ADC2_CSR`: `0x5400` | `ADC2_CR1`: `0x5401` | `ADC2_CR2`: `0x5402` | `ADC2_DRH`: `0x5404` | `ADC2_DRL`: `0x5405`
- `CFG_GCR`: `0x7F60` (`SWD` bit disables `SWIM` to free `PD1` as GPIO)
- `FLASH_IAPSR`: `0x505F` | `OPT0` (`ROP`): `0x4800` (`0xAA` = locked, `0x00` = unlocked)

### Pin Behavior Notes & Anomalies
- **`PA3` and `PC4`:** Read `0` in float, internal pull-up, **and** push-pull HIGH (`PA=0x36`, `PC=0xEE`). Almost certainly hard-strapped to `GND` (board/model ID straps) or clamped via BJT base. Leave configured as **inputs** so firmware doesn't fight ground.
- **`PC3`:** Reads `1` with internal pull-up and `0` floating (not connected to the 2-pos switch; earlier flip was floating coupling).
- **`PB6` (2-pos switch), `PB7` (`SET`), `PA6` (`MENU`):** All **active-LOW** and float near ~`2.3–2.6 V` (`PB6`/`PB7`) when pull-ups are disabled — **enable internal pull-ups (`CR1 = 1`)** in firmware.
- **`PG0` (pin 32):** Reads `1` (HIGH) in baseline (`PG=0x03`). Not yet identified (possibly unused pull-up or tied high).
- **`PD7` (pin 44, Green LED) & `PG1` (pin 33, Red LED):** Both **active-LOW** common-anode (driving both `0` gives amber/orange).

## `CYRF6936` Verified SPI Dump (Power-On Reset Defaults)
Wired to `PC5` (`SCK`), `PC6` (`MOSI`), `PC7` (`MISO`), `PE5` (`CS`, active-LOW), `PD2` (`RST`, active-HIGH).
Verified SPI R/W: `CHANNEL_ADR` (`0x00`) `0x48` → wrote `0x12` → read `0x12` → pulsed `PD2` HIGH → reset back to `0x48`.

```text
0x00 = 0x48  (CHANNEL_ADR — exact datasheet default)
0x01 = 0x00
0x02 = 0x03
0x05 = 0x07
0x06 = 0x92
0x07 = 0x00
0x08 = 0x0C
0x0B = 0xA0
0x0C = 0x04  (IO_CFG_ADR)
0x0D = 0x00
0x0E = 0x0C
0x0F = 0x80
0x10 = 0xA5  (FRAMING_CFG_ADR — exact datasheet default)
0x11 = 0x04  (DATA32_THOLD_ADR — exact datasheet default)
0x12 = 0x0A  (DATA64_THOLD_ADR — exact datasheet default)
0x13 = 0x20  (RSSI_ADR)
0x14 = 0xA4  (EOP_CTRL_ADR — exact datasheet default)
0x15 = 0x00
0x16 = 0x00
0x17 = 0xFA
0x18 = 0xFD
0x19 = 0xFF
0x1A = 0xFF
0x1B..0x1F = 0x00
0x29 = 0x03
0x2A..0x2D = 0x00
0x2E = 0x49
0x39 = 0x00
```
*(Burst read of `0x65` (`MFG_ID` w/o `MODE_OVERRIDE` `MFR_ID_ENA` set) returned `ff 00 00 00 03 00`.)*

## Traxxas Link Wireless Module (`#6511`, FCC `XVE-TRX1018`)
Plugs into the 6-pin header under `C43` via `UART3` (`TX3`/`RX3`, `3.3 V`, `GND`):
- **SoC:** Texas Instruments **`CC2640`** (verify exact marking on unit — `CC2640` vs `CC2640R2F` vs `CC2642`)
- **CPU:** 32-bit **ARM Cortex-M3 @ 48 MHz** + dedicated **ARM Cortex-M0** BLE 4.2 link core + autonomous 16-bit sensor controller (2 KB SRAM)
- **Memory:** `128 KB` Flash, `20 KB` SRAM (+ `8 KB` cache SRAM)
- **Radio / power:** `2.4 GHz BLE 4.2` (~6 mA TX/RX), `1.8–3.8 V`
- **Peripherals:** flexible pin-muxed UART, SPI, I²C, 4 × GP timers, 12-bit 8-ch ADC (200 ksps)
- **Debug / flash:** 4-pin JTAG or 2-pin **cJTAG** (e.g., TI **XDS110** / LaunchPad + UniFlash / CCS)

## Programming & Power Gotchas
- **STM32CubeProgrammer does NOT support STM8 / SWIM.** Use `tools/stm8flash`, `openocd`, or Windows **STVP** (part of ST Toolset). There is no "STM8CubeProgrammer."
- **Official vs. clone ST-LINK/V2:**
  - **Official ST-LINK/V2:** `TVCC` is a voltage-sense input — board must be powered externally and `TVCC` must connect to `3.3 V` (`VDDIO1`, Pin 1).
  - **Clone USB-stick ST-LINK/V2:** Outputs `3.3 V` directly — remove batteries before attaching `3.3 V`, or leave `3.3 V` disconnected when running off batteries (sharing `GND`, `SWIM`, `RST`). **Never** connect `5 V` to the header.
  - **Never try to power the MCU via `SWIM`/`RST` alone** (ESD diode back-powering).
- **OpenOCD 0.12.0 on WSL:**
  - Must use `interface/stlink-dap.cfg` (`stlink.cfg` and `stlink-v2.cfg` reject `swim` transport in this build).
  - Default `800 kHz` without `connect_assert_srst` failed (`stlink_swim_enter_failed`). **`adapter speed 363; reset_config srst_nogate connect_assert_srst`** works reliably.
  - ST-LINK/V2 observed here: `STLINK V2J46S7 (API v2)`, `VID:PID 0483:3748`, `Target voltage: ~3.25 V`.
- **PCB Reference Designators Confirmed in Photos:**
  - `VR1`: `U1206-33` (`51002M`) SOT-223 3.3 V LDO (abs max `VIN`: 10–12 V depending on vendor die; dropout ~0.5–1.1 V)
  - `C24`: `476J` = 47 µF, 6.3 V tantalum (on `3.3 V` output side of `VR1`)
  - `R2` (right pad): `NRST` (Pin 1)
  - `C30` (right pad): `VCAP` (Pin 6, ~1.8 V core regulator cap — **do not** apply `3.3 V`)
  - `C32` (right pad): `VDD` (Pin 7, `3.3 V`)
  - `E17036 1604`: PCB trace antenna right of RF shield can
  - **Factory flashing/test:** All 4 SWIM lines + `UART3` (`TX3`/`RX3`) are exposed on the **6-pin through-hole header below `C43`**.
- **Related FCC IDs (for reference):**
  - `XVE-SA10044` (IC `8668A-SA10044`): this board — Dec 2011 Spectrum 2.4 GHz TX RF Board
  - `XVE-SA10046`: matching TQi Rx transceiver board (e.g., `#6518` 5-ch receiver)
  - `XVE-TRX1018`: `#6511` Traxxas Link Wireless Module (BLE)
  - `XVE-TRX1023`: newer TQ 2.4 GHz transmitter
  - `XVE-TRX1041` / `XVE-TRX1029`: newer TQi transmitter / `#6533` TSM receiver (community teardowns report `TI CC2640` + `CC2592` on newer revs)
