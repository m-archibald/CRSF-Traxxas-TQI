#!/usr/bin/env python3
import subprocess, re, json, sys, pathlib

PORTS = [
    ("PA", 0x5000),
    ("PB", 0x5005),
    ("PC", 0x500A),
    ("PD", 0x500F),
    ("PE", 0x5014),
    ("PF", 0x5019),
    ("PG", 0x501E),
]

# STM8S207 ADC2
ADC2_CSR = 0x5400
ADC2_CR1 = 0x5401
ADC2_CR2 = 0x5402
ADC2_DRH = 0x5404
ADC2_DRL = 0x5405
CLK_PCKENR2 = 0x50CA

def run_openocd(tcl_cmds):
    cmd = [
        "openocd",
        "-f", "interface/stlink-dap.cfg",
        "-f", "target/stm8s.cfg",
        "-c", "adapter speed 363; reset_config srst_nogate connect_assert_srst; init; halt; "
              + "; ".join(tcl_cmds) + "; shutdown"
    ]
    res = subprocess.run(cmd, capture_output=True, text=True, timeout=20)
    if res.returncode != 0:
        print("OPENOCD ERR:\n" + res.stdout + "\n" + res.stderr, file=sys.stderr)
        sys.exit(res.returncode)
    return res.stdout + "\n" + res.stderr

def parse_kv(out):
    data = {}
    for line in out.splitlines():
        if line.startswith("KV "):
            _, k, v = line.split(" ", 2)
            data[k] = [int(x, 16) for x in v.strip().split()]
    return data

def snapshot():
    cmds = []
    # Make sure ADC clock enabled (bit 3 in CLK_PCKENR2)
    cmds.append(f"stm8s.cpu write_memory {CLK_PCKENR2} 8 {{0xFF}}")
    # 1. Read floating IDR (CR1=0, DDR=0 except preserve PD1)
    for name, base in PORTS:
        if name == "PD":
            # Read PD CR1 first, keep PD1 bit if needed; actually just leave DDR=0, set CR1=0x02 (PD1 pullup)
            cmds.append(f"stm8s.cpu write_memory {base+2} 8 {{0x00}}")
            cmds.append(f"stm8s.cpu write_memory {base+3} 8 {{0x02}}")
        else:
            cmds.append(f"stm8s.cpu write_memory {base+2} 8 {{0x00}}")
            cmds.append(f"stm8s.cpu write_memory {base+3} 8 {{0x00}}")
    cmds.append("sleep 5")
    for name, base in PORTS:
        cmds.append(f'echo "KV FLOAT_{name} [stm8s.cpu read_memory {base+1} 8 1]"')

    # 2. Read pull-up IDR (CR1=0xFF)
    for name, base in PORTS:
        cmds.append(f"stm8s.cpu write_memory {base+3} 8 {{0xFF}}")
    cmds.append("sleep 5")
    for name, base in PORTS:
        cmds.append(f'echo "KV PU_{name} [stm8s.cpu read_memory {base+1} 8 1]"')

    # 3. Disable pull-ups on PB/PE before sampling ADC2 so pots aren't skewed
    cmds.append("stm8s.cpu write_memory 0x5008 8 {0x00}")  # PB_CR1 = 0
    cmds.append("stm8s.cpu write_memory 0x5017 8 {0x00}")  # PE_CR1 = 0
    # Sample ADC2 channels 0..11
    cmds.append(f"stm8s.cpu write_memory {ADC2_CR2} 8 {{0x08}}")  # right align
    cmds.append(f"stm8s.cpu write_memory {ADC2_CR1} 8 {{0x21}}")  # fMASTER/4, ADON=1 (wake)
    cmds.append("sleep 3")
    for ch in range(12):
        cmds.append(f"stm8s.cpu write_memory {ADC2_CSR} 8 {{{ch}}}")   # clear EOC, select ch
        cmds.append(f"stm8s.cpu write_memory {ADC2_CR1} 8 {{0x21}}")   # start conversion
        cmds.append("sleep 2")
        cmds.append(f'echo "KV ADC_{ch}_L [stm8s.cpu read_memory {ADC2_DRL} 8 1]"')
        cmds.append(f'echo "KV ADC_{ch}_H [stm8s.cpu read_memory {ADC2_DRH} 8 1]"')

    out = run_openocd(cmds)
    kv = parse_kv(out)
    snap = {"float": {}, "pu": {}, "adc": {}}
    for name, _ in PORTS:
        snap["float"][name] = kv[f"FLOAT_{name}"][0]
        snap["pu"][name] = kv[f"PU_{name}"][0]
    for ch in range(12):
        drl = kv[f"ADC_{ch}_L"][0]
        drh = kv[f"ADC_{ch}_H"][0]
        snap["adc"][str(ch)] = ((drh & 0x03) << 8) | drl
    return snap

def show_snap(s, title="SNAPSHOT"):
    print(f"=== {title} ===")
    print("Port  Bits(7..0)  FLOAT      PULL-UP    (F=float, L=ext-low, H=ext-high)")
    for name, _ in PORTS:
        fv = s["float"][name]
        pv = s["pu"][name]
        fb = f"{fv:08b}"
        pb = f"{pv:08b}"
        flags = []
        for b in range(7, -1, -1):
            fbit = (fv >> b) & 1
            pbit = (pv >> b) & 1
            if fbit == 0 and pbit == 0:
                flags.append("L")
            elif fbit == 1 and pbit == 1:
                flags.append("H")
            elif fbit == 0 and pbit == 1:
                flags.append("f")
            else:
                flags.append("?")
        print(f" {name}    76543210   {fb}   {pb}   {''.join(flags)}   (0x{fv:02X} / 0x{pv:02X})")
    print("\nADC2 (10-bit, 0..1023, ~3.3V FS):")
    for ch in range(12):
        val = s["adc"][str(ch)]
        v = val * 3.3 / 1023.0
        print(f"  AIN{ch:2d} (PB{ch if ch<8 else '?'}): {val:4d}  ({v:.2f} V)")

def diff_snaps(a, b):
    print("\n=== DIFF (vs baseline) ===")
    gpio_diffs = []
    for name, _ in PORTS:
        for mode in ("pu", "float"):
            av, bv = a[mode][name], b[mode][name]
            x = av ^ bv
            if x:
                for bit in range(8):
                    if (x >> bit) & 1:
                        gpio_diffs.append(f"  {name}{bit} ({mode}): {(av>>bit)&1} -> {(bv>>bit)&1}")
    if gpio_diffs:
        print("GPIO changes:")
        print("\n".join(gpio_diffs))
    else:
        print("GPIO changes: (none)")
    adc_diffs = []
    for ch in range(12):
        av, bv = a["adc"][str(ch)], b["adc"][str(ch)]
        if abs(bv - av) >= 15:
            adc_diffs.append(f"  AIN{ch:2d}: {av:4d} ({av*3.3/1023:.2f}V) -> {bv:4d} ({bv*3.3/1023:.2f}V)  [Δ={bv-av:+d}]")
    if adc_diffs:
        print("ADC changes (|Δ| >= 15):")
        print("\n".join(adc_diffs))
    else:
        print("ADC changes: (none >= 15)")

if __name__ == "__main__":
    base_file = pathlib.Path(__file__).parent / "baseline.json"
    mode = sys.argv[1] if len(sys.argv) > 1 else "snap"
    if mode == "baseline":
        s = snapshot()
        base_file.write_text(json.dumps(s, indent=2))
        show_snap(s, "BASELINE (saved)")
    elif mode == "diff":
        b = json.loads(base_file.read_text())
        s = snapshot()
        show_snap(s, "CURRENT")
        diff_snaps(b, s)
    elif mode == "snap":
        s = snapshot()
        show_snap(s, "CURRENT")
    elif mode == "setpin":
        # setpin <PORT> <BIT> <0|1|in>
        port, bit, val = sys.argv[2].upper(), int(sys.argv[3]), sys.argv[4]
        base = dict(PORTS)[port]
        if port == "PD" and bit == 1:
            sys.exit("Refusing to touch PD1 (SWIM)")
        mask = 1 << bit
        # read-modify-write via openocd
        cmds = [
            f"set odr [stm8s.cpu read_memory {base} 8 1]",
            f"set ddr [stm8s.cpu read_memory {base+2} 8 1]",
            f"set cr1 [stm8s.cpu read_memory {base+3} 8 1]",
        ]
        if val == "in":
            cmds.append(f"stm8s.cpu write_memory {base+2} 8 [expr {{$ddr & ~{mask}}}]")
        elif val == "0":
            cmds.append(f"stm8s.cpu write_memory {base} 8 [expr {{$odr & ~{mask}}}]")
            cmds.append(f"stm8s.cpu write_memory {base+3} 8 [expr {{$cr1 | {mask}}}]")
            cmds.append(f"stm8s.cpu write_memory {base+2} 8 [expr {{$ddr | {mask}}}]")
        elif val == "1":
            cmds.append(f"stm8s.cpu write_memory {base} 8 [expr {{$odr | {mask}}}]")
            cmds.append(f"stm8s.cpu write_memory {base+3} 8 [expr {{$cr1 | {mask}}}]")
            cmds.append(f"stm8s.cpu write_memory {base+2} 8 [expr {{$ddr | {mask}}}]")
        run_openocd(cmds)
        print(f"Set {port}{bit} -> {val}")
