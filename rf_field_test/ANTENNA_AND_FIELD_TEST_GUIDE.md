# LifeLine 433 MHz Custom Antenna & Kathmandu Valley Field-Test Guide

Complete shopping list, antenna build steps, Google Earth line-of-sight setup, and RF field-test procedure (aligned with [Pokharel et al., 2023](file:///d:/lifeline_hardware/lifline_resrch.pdf)) for your **11th YSS-2026** revised abstract submission (**due Dec 20, 2026**).

---

## 1. Parts & Tools Shopping List ("What to Buy")

You are building **2 identical antennas** (1 for `TX Pro`, 1 for `RX Pro`). Since your `Ra-02` enclosures already have an **SMA Female** bulkhead jack, buy **SMA Male** connectors/pigtails to plug directly into your units.

### A. RF & Antenna Parts
| Qty | Item | Exact Spec / Why |
| :---: | :--- | :--- |
| **2** | **SMA Male Plug** (solder-type, **PTFE/Teflon insulator**) | Screws directly onto your `TX Pro` / `RX Pro` SMA Female port. *Avoid cheap white plastic insulators that melt while soldering.* |
| **2** *(optional, recommended)* | **Short RG316 SMA Male-to-SMA Female extension cable** (`30–50 cm`) | Lets you mount the antenna high on a `1 m` pole while holding `TX Pro` or keeping `RX Pro` on a table/laptop. *(Keep under 50 cm to avoid cable loss.)* |
| **~2 meters** | **Stiff Solid Copper Wire** (`14–16 AWG`, `~1.3–1.6 mm` thick) | Rigid single-core copper wire (e.g., stripped house-wiring cable) so elements stay straight in wind. Needed: `2 × 16.5 cm` verticals + `8 × 18.4 cm` radials (`~1.8 m` total). |
| **2** | **1 m Non-Metallic Mounting Pole** (PVC pipe or dry wooden stick) | Elevates each antenna `1 m` above ground/roof (matches `lifline_resrch.pdf` setup). **Never use metal rods.** |

### B. Assembly, Tools & Field Gear
| Qty | Item | Purpose |
| :---: | :--- | :--- |
| **1** | **Soldering Iron + Rosin-Core Solder + Flux** | Soldering copper elements cleanly to SMA center pin & ground body |
| **1** | **Digital Multimeter** (with continuity beep mode) | Mandatory check for `0 Ω` continuity and **no short circuit** between center pin and ground |
| **1** | **Steel Ruler / Measuring Tape** (mm scale) | Cut elements accurately to `16.5 cm` and `18.4 cm` |
| **1** | **Wire Cutter & Pliers** | Cutting stiff copper wire and bending radials to `45°` |
| **1 pack** | **Heat-Shrink Tubing / Electrical Tape + Hot Glue** | Insulates center-pin solder joint and secures wires on the pole |
| **1 pack** | **Plastic Zip-Ties** | Clamping antenna/pigtail vertically onto the `1 m` PVC/wood pole |
| **1** | **Laptop + USB Data Cable** (for `RX Pro`) | Runs `log_serial.py` to save live CSV data |
| **1** | **Power Bank / Charged 18650 Pack** (for `TX Pro`) | Field power for `TX Pro` (check battery is 100% charged before heading out) |
| **1** *(optional)* | **NanoVNA** (if available at school/lab) | Optional SWR check at `433 MHz` (target SWR `< 1.5`) |

---

## 2. Step-by-Step Antenna Build

### Option A: 4-Radial Quarter-Wave ($\lambda/4$) Ground-Plane Monopole *(Recommended — matches `lifline_resrch.pdf`)*
- **Theoretical Gain:** `~5.15 dBi` | **Impedance:** `~50 Ω` when radials are angled at `45°`.

```text
             ^
             |  16.5 cm straight copper wire (vertical)
             |
            [o] <--- Soldered ONLY to SMA CENTER PIN
         +-------+
         |  SMA  | <--- Outer metal body (GND)
         +-------+
        /  |   |  \
       /   |   |   \   <--- 4 copper wires, 18.4 cm EACH,
      /    |   |    \       soldered 90° apart around outer collar,
     /     v   v     \      bent DOWNWARD at 45°
```

1. **Cut & Straighten Wires (per antenna):**
   - Cut **1 piece** at **`16.5 cm`** (+ ~3 mm extra if inserting inside the SMA center pin cup, so **exposed length above connector = `16.5 cm`**).
   - Cut **4 pieces** at **`18.4 cm`** each.
   - Pull/roll wires flat so they are dead straight.
2. **Solder the Vertical Element (`16.5 cm`):**
   - Pre-tin the **SMA Male center pin** and one end of the `16.5 cm` wire.
   - Solder the wire straight vertically into the center pin.
   - Slide a small piece of **heat-shrink tubing** (or wrap electrical tape) right around the base of the center wire so it can never touch the outer SMA shell.
3. **Solder the 4 Ground Radials (`4 × 18.4 cm`):**
   - Roughen/sand four spots **90° apart** around the outer brass/metal ground collar of the SMA connector (or use the 4 corner holes if using a panel-mount SMA).
   - Apply a tiny dot of flux and solder one `18.4 cm` wire at each of the 4 points (`0°`, `90°`, `180°`, `270°`).
4. **Bend Radials to `45°`:**
   - Using pliers (hold the solder joint gently so you don't snap it), bend all 4 radials **downward at 45°** from horizontal (forming an umbrella/cone).
   - Reinforce the base with a dab of **hot glue** after testing.
5. **Mandatory Multimeter Safety Check:**
   - Center pin $\leftrightarrow$ `16.5 cm` vertical wire: **Beep (`< 1 Ω`)**.
   - Outer SMA threads $\leftrightarrow$ all four `18.4 cm` radials: **Beep (`< 1 Ω`)**.
   - Center pin $\leftrightarrow$ outer SMA threads/radials: **NO beep (`∞ Ω` open circuit)**. *(If it beeps, DO NOT attach to your LoRa module—fix the solder bridge first.)*
6. **Mount on `1 m` Pole:**
   - Zip-tie the antenna (or RG316 extension end) vertically at the top of the `1 m` PVC/wooden rod so the `16.5 cm` radiator points straight up to the sky and all 4 radials clear the pole.

---

### Option B: Simple Half-Wave Dipole *(5-Minute Backup)*
- **Theoretical Gain:** `~2.15 dBi` | **No radials needed.**

1. Strip `~2 cm` of outer jacket from the end of a coax pigtail without nicking the inner wire.
2. Twist the outer braided shield off to one side.
3. Solder one **`16.5 cm`** stiff copper wire pointing **straight UP** to the inner center conductor.
4. Solder one **`16.5 cm`** stiff copper wire pointing **straight DOWN** to the outer shield braid.
5. Insulate both solder joints separately with tape/hot glue, check with a multimeter that there is **NO short** between UP and DOWN elements, and tape both vertically (`180°` apart) onto your `1 m` non-metallic rod with the coax cable exiting horizontally at `90°` for `~15 cm` before dropping down.

---

## 3. Google Earth Line-of-Sight Verification (Kathmandu Valley)

Before driving out, verify your two endpoints in **Google Earth Pro** (exact method from Figure 3 of `lifline_resrch.pdf`):

1. Open **Google Earth Pro** (Desktop) and drop two pins: **`RX Node`** and **`TX Node`**.
   - **Recommended Starter Pair (`~2.0–2.5 km`):** **Kirtipur Ridge (Uma Maheshwor, `~1,410 m`) $\leftrightarrow$ Chobhar Hilltop (Adinath Temple ridge, `~1,415 m`)**.
   - **Recommended Full ~5 km Pair (matches `lifline_resrch.pdf`):** **Kirtipur Ridge (`~1,410 m`)** or **Chobhar Hilltop (`~1,415 m`) $\leftrightarrow$ Swayambhunath Hilltop (`~1,400–1,425 m`)** (`~5.0–5.5 km`), **OR** **Kirtipur $\leftrightarrow$ Bungamati Ridge** (`~5.5–6 km`), **OR** **Changunarayan Ridge (`~1,540 m`) $\leftrightarrow$ Suryabinayak/Gundu Ridge** (`~7.5–8 km`, lower urban noise).
2. Click **Add Path** (`Ctrl + Shift + T`), click `RX Node` then `TX Node`, note the **Length (`km`)** in the **Measurements** tab, and click **OK**.
3. Right-click the saved Path $\rightarrow$ **Show Elevation Profile**.
4. Confirm:
   - Both endpoints are at **similar elevation** (`±20–50 m`).
   - The terrain profile dips in the middle (valley floor) and **no hill peak crosses the straight line** between TX and RX.
5. Take a screenshot of the **3D Terrain View + Elevation Profile** (you will use this directly as a figure in your YSS abstract and poster).

---

## 4. Field Test Execution Procedure

> **CRITICAL RULE:** **Never power on `TX Pro` or `RX Pro` without an antenna screwed onto the SMA port.** Transmitting with an open RF port can damage the SX1278 amplifier.

### Step 1: Flash the Standalone RF Test Firmware
This uses [rf_field_test](file:///d:/lifeline_hardware/rf_field_test/) and leaves your production firmware untouched:
```powershell
# Upload RX Logger to RX Pro
& "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe" run -d d:\lifeline_hardware\rf_field_test\rx_logger -t upload

# Upload TX Sweep to TX Pro
& "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe" run -d d:\lifeline_hardware\rf_field_test\tx_sweep -t upload
```
*(If both ESP32 boards are plugged in at the same time, add `--upload-port COMx` to each command.)*

### Step 2: Bench Sanity Check (Before Leaving Home)
1. Screw antennas onto both `TX Pro` and `RX Pro`.
2. Connect `RX Pro` to your laptop via USB and start the CSV logger (replace `COM5` with `RX Pro`'s port):
   ```powershell
   python d:\lifeline_hardware\rf_field_test\log_serial.py COM5 d:\lifeline_hardware\rf_field_test\dipole_field_log.csv
   ```
3. On `TX Pro`, press **`2`** (`SF7 / BW125`). Confirm `RX Pro` logs `50/50` packets (`0.00%` loss) and prints a `SUMMARY` row.

### Step 3: Outdoor Line-of-Sight Field Run
1. **Station A (`RX Pro` + Laptop):** Place `RX Pro` at Ridge 1 on its `1 m` pole (vertical antenna, clear of walls/metal railings). Keep `log_serial.py` running on your laptop.
2. **Station B (`TX Pro` on Battery):** Travel to your chosen checkpoints (e.g., `500m`, `1000m`, `2000m`, `5000m`, plus an obstructed `NLOS` spot if desired). Record:
   - Exact **GPS coordinates** (from phone Google Maps)
   - **Ambient temperature & weather** (note in your abstract like `lifline_resrch.pdf` p. 10)
   - **Antenna height** (`1 m` above ground)
3. **At each checkpoint on `TX Pro`:**
   - Hold `TX Pro`'s `1 m` pole **upright** and stand back from the antenna elements.
   - Press **`0`** on the keypad to cycle the **Distance Tag** (`100m`, `250m`, `500m`, `1000m`, `1500m`, `2000m`, `3000m`, `NLOS`).
   - Press **`*`** to run the **Full 6-Config Sweep** (`50` packets per config, `~4–5 min` total):
     1. `SF7 / BW 10.4 kHz / CR 4/8` *(tests narrowband crystal frequency drift)*
     2. `SF7 / BW 125 kHz / CR 4/5` *(fast baseline)*
     3. `SF8 / BW 250 kHz / CR 4/8` *(fast + drift-tolerant)*
     4. `SF9 / BW 125 kHz / CR 4/8` *(medium range)*
     5. `SF10 / BW 125 kHz / CR 4/8` *(long range)*
     6. `SF12 / BW 125 kHz / CR 4/8` *(LifeLine max-range config)*
   - Wait until `TX Pro` beeps and displays `ALL 6 CFGS DONE!`.
   - Press **`#`** to run the **Closed-Loop ACK Latency Test** (`10` pings at `SF12 / BW125`, recording ACK success rate and round-trip time in ms).
   - *(Tip: If at a very far distance a narrow config fails handshake, press `6` directly to test `SF12 / BW125`.)*

### Step 4: Save Logs & Restore Production Firmware
1. Press `Ctrl + C` in the `log_serial.py` terminal—your complete log is saved in `d:\lifeline_hardware\rf_field_test\dipole_field_log.csv`.
2. Re-flash your normal LifeLine operational firmware:
   ```powershell
   .\build.ps1 rx -Upload
   .\build.ps1 tx -Upload
   ```

---

## 5. Computing Your Paper Metrics from the CSV (`lifline_resrch.pdf` Equations)

From each `SUMMARY` row in `dipole_field_log.csv`, you directly get:
- **Packet Loss (%)** $= \frac{\text{Sent} - \text{Received}}{\text{Sent}} \times 100$
- **Mean RSSI (dBm)**, **Mean SNR (dB)**, and **Measured Crystal Frequency Error (`mean_abs_fei_hz`)** from SX1278 `RegFei`

And using Equations (5)–(7) from [lifline_resrch.pdf](file:///d:/lifeline_hardware/lifline_resrch.pdf) (pp. 7–8) with $P_t = +17\text{ dBm}$, $G_t = G_r = 5.15\text{ dBi}$ (for Option A) or $2.15\text{ dBi}$ (for Option B), $f = 433\times 10^6\text{ Hz}$, $c = 3\times 10^8\text{ m/s}$, and distance $d$ in meters:
- **Effective Signal Power (ESP):**
  $$\text{ESP} = \text{RSSI} + \text{SNR} - 10\log_{10}\!\left(1 + 10^{0.1 \cdot \text{SNR}}\right)$$
- **Measured Path Loss ($PL$):**
  $$PL = P_t + G_t + G_r - \text{ESP}$$
- **Free Space Loss ($FSL$):**
  $$FSL = 20\log_{10}(d) + 20\log_{10}(f) - 20\log_{10}(c) + 20\log_{10}(4\pi)$$
- **Excess Terrain/Environmental Loss:** $PL - FSL$
