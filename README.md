# ESP-MSO

ESP32-S3 host for the Link Instruments MSO-19.2. Two firmware targets share the USB driver, acquisition settings and web viewer. The **Waveshare ESP32-S3-Touch-LCD-7** runs the scope directly on its touchscreen. The original dual-USB board uses an optional SSD1306 and a browser. Both start capturing automatically.

In access point mode, connect to **ESP-MSO** with the Wi-Fi key shown on the device and open [192.168.4.1](http://192.168.4.1). The touchscreen works offline. This independent project currently controls the MSO-19.2 directly. Desktop PulseView connectivity is a proposed feature. The desktop compatibility header in `main/stream.hpp` and the `tests/live.cpp` fixture are for legacy client builds only. The firmware does not expose a TCP stream on port 19192.

### Getting started

```sh
git clone https://github.com/orrious/esp-mso.git
cd esp-mso
```

Choose the [Waveshare touchscreen](#waveshare-7-inch-standalone-scope) or the dual-USB OLED target. Use only the [firmware](firmware/) for your board.

**Upgrading an existing device** — An app-only update on the same partition layout keeps the Wi-Fi key and imported profiles. Reconnect to the new SSID **ESP-MSO**. Saved client Wi-Fi settings survive an app-only update. The viewer reads both v1 capture formats.

## Pattern Generator and Library

Open **http://192.168.4.1** and choose **Pattern Generator**. Only Start followed by confirmation requests playback. Loading, editing, saving or replaying files never starts the generator. The Oscilloscope D0–D7 checkbox controls trace visibility. The checkboxes in the timing editor control the generator's output mask.

![Pattern editor in a simulated browser session](docs/pattern-generator.png)

### Editing and playback

1. Select a word clock of 100 kHz, 1 MHz or 10 MHz. Each tick emits one byte, with D0 in bit 0. The buffer holds 2–1000 words. The preview reports the rounded frequency and duty cycle. A two-word square at 10 MHz gives 5 MHz.
2. **Generate** replaces the pattern. **Set lane** applies a square wave to one channel, repeating the previous data and new wave to a common period when it fits. Counter wraps at 255. For hex or binary, use space-separated bytes such as `00 FF 55 AA` or `00000000 11111111`, then **Apply words**.
3. Click a bit or drag horizontally to paint. Choose a smaller view and pan for precise edits. Resize truncates or pads with zeros. Unchecked lanes remain editable and are preserved in files. Only enabled bits are included in the USB upload.
4. For SPI use D0 active-low chip select, D1 clock and D2 MOSI. Modes 0–3 are MSB first, 12 ticks per bit. Synthetic I²C uses D4 SCL and D5 SDA, 13 ticks per bit. Enter complete hex bytes including any address byte. The preset drives both levels and synthesizes low ACKs. **Use isolated decoder inputs only. Never connect these signals to a live I²C bus.**
5. Choose **Burst** for 1–127 passes or **Continuous** for a hardware loop. Verify the selected pins before Start. The generator replaces the previous buffer and selects the 3.3 V logic family. Disconnect other sources and loads. Masked pins can still load a circuit.
6. **Stop** ends playback and acquisition. Starting a new acquisition also replaces the current generator request. Editing a running pattern changes only the preview. Stop and start again to apply changes. Switching tabs or closing the browser does not stop the generator. The ESP requests shutdown after 180 seconds. That cutoff requires working firmware and USB communication. Disconnect instrument USB power if communication fails before rewiring.

The preview shows the requested sequence. A manual burst may finish before acquisition is armed, so a captured trace may not show the entire burst. Continuous playback uses one hardware GO command across repeated captures.

### Moving patterns and corrections between Phosphor and ESP-MSO

Use **Open pattern** and **Save pattern** for the native Phosphor v1 format. A minimal file named `test.mso-pattern.json` contains

```json
{"format":"mso19-pattern","version":1,"clock_hz":100000,"mask":1,"words":[0,1],"mode":"burst","loops":1}
```

All seven fields are required. Continuous playback saves loops as 1. The sibling `mso-19/patterns` directory contains matching examples.

Use **Library → Import profiles.json** to merge Phosphor correction entries by the exact instrument serial number. The device stores up to 3072 bytes of compact JSON in NVS. Import replaces matching serial entries, preserves metadata and resets temporary viewer trims. Export returns the same JSON structure. Reload other tabs after importing. Matching is by MSO serial, independent of the ESP board or USB port.

Published images contain no instrument-specific corrections. Import your own profile through the Library. For a distributable build pass `-D ESP_MSO_PUBLIC_BUILD=ON` to idf.py. By default a build from adjacent checkouts embeds `../mso-19/profiles.json` as its default. Standalone copies use `main/profiles.json`. A stored import takes precedence across reboots and app-only updates. Reimport after changing the native file. There is no background synchronization.

Select **User** under **Calibration and references** to apply the 1× or 10× fit. Enable the clock correction separately. On the Waveshare, tap **Settings** and use the two calibration buttons. Each display starts with factory voltage (instrument calibration) and nominal timing (rated sample clock). “Only” means no matching user correction is available for that control. Measured times include the selected clock correction. The touchscreen timebase grid stays nominal. Manual zero is local to the viewer and is never exported. The conversion is `(factory_volts - offset) * gain`, and sample time divides the nominal interval by `1 + clock_ppm / 1000000`.

### SD card and capture replay

The web **Library** supports browser downloads and local replay on both targets. On the Waveshare, insert a FAT32 microSD and choose **Mount**. The card uses SPI2 on GPIO11/12/13 for MOSI/SCK/MISO and active-low CH422G EXIO4. The firmware never formats a card. It uses `/ESP-MSO` by default. If only the older `/SIGROK` directory exists, it keeps using that directory. When both exist, `/ESP-MSO` takes precedence. No files are moved.

- Use **Freeze latest** for a fixed record, enter a name of 1–8 letters, digits, hyphens or underscores, and choose **Save capture**. Files are never silently overwritten. Save a pattern or profiles under the same base name with a different extension.
- **Refresh** shows remaining space and the file list. Replay, edit a pattern, import corrections, download, or confirm deletion. **Eject** unmounts the card before removal. Downloaded patterns regain the native `.mso-pattern.json` suffix.
- **.MSO** is versioned capture JSON with 3072 base64-encoded raw USB bytes, settings, scale, shift, serial and frame number. **.PAT** and **.CAL** are plain pattern and correction JSON. Each card file is limited to 32 KiB.
- **Replay** opens a single record in the oscilloscope for cursors, zoom, measurements, correction selection and CSV export. It leaves the instrument and other clients running. The active display profile is applied to the original samples. **Return to live** resumes polling the instrument for display. **Stop** remains available during replay.

## Waveshare 7-inch standalone scope

Use the original [ESP32-S3-Touch-LCD-7](https://docs.waveshare.com/ESP32-S3-Touch-LCD-7) with the 800 × 480 RGB panel, GT911, 16 MB flash and 8 MB octal PSRAM. Other revisions such as the 7B have not been tested. No phone, PC or network connection is required to operate the panel.

![Panel rendering with a simulated 300 Hz signal](docs/waveshare.png)

### Connections

```text
Power / programming cable ──► USB TO UART on Waveshare
MSO-19 USB cable ── USB host adapter ──► native USB-C on Waveshare
                                        GPIO19 D−, GPIO20 D+
Built-in CH422G ── EXIO5 low selects USB, EXIO4 high deselects SD
                ├─ EXIO2 controls backlight
                └─ EXIO1 resets GT911
Built-in touch ── SDA GPIO8, SCL GPIO9, INT GPIO4
Built-in RGB ──── HSYNC 46, VSYNC 3, DE 5, PCLK 7
                  D0…D15 = 14 38 18 17 10 39 0 45 48 47 21 1 2 42 41 40
```

Use the board's native USB connector for the instrument. Leave the old OTG jumper instructions, OLED and GPIO4 RC fixture with the original board. The Waveshare firmware excludes the GPIO4 driver and rejects web requests to drive it. The onboard expander responds at **0x36**, so polling a MAX17048 there interferes with touch. MAX17048 polling is disabled for this target. Leave the gauge disconnected from this bus.

### Battery gauge on V1.2

![V1.2 battery sense wiring](docs/battery-v12.svg)

The [Waveshare schematic, pages 1 and 2](https://files.waveshare.com/wiki/ESP32-S3-Touch-LCD-7/ESP32-S3-Touch-LCD-7-Sch.pdf) shows the J3 battery input, charger LEDs and a 200 kΩ / 100 kΩ divider ending at TP1. The battery connector alone supplies no telemetry to the ESP32. Use a standard single 3.7 V Li-ion/LiPo cell with 4.2 V full voltage.

Disconnect the battery and all USB power first. Connect TP1 to J8 **AD** (GPIO6). At J8 connect a **1 MΩ 1% resistor** and **100 nF ceramic capacitor** in parallel from AD to GND. Leave 3V3 open. Follow the pin labels. Never connect raw cell voltage to AD. The resistor increases the divider ratio to 3.2, giving about 1.31 V at full charge, with margin for the [ESP32-S3 ADC startup limit](https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32s3/schematic-checklist.html). The firmware uses this ratio by default. Reserve J8 for this circuit.

**Settings → Battery installed** is checked by default. Clear it on a USB-only unit to stop voltage sampling and hide the gauge on the panel and in the browser. The checkbox persists across restarts and has no effect on the charger or power supply.

Allow three valid one-second samples after startup or re-enabling the gauge. Tap **Settings** for voltage. The header shows an approximate percentage, amber at 30% and red at 15%. An invalid reading displays **--%**. Charging can make the estimate high and heavy loads can make it low. The gauge estimates voltage and provides no charging control or low-voltage protection. DONE and CHARGE are independent hardware indicators.

### Using the panel

- **Run** acquires continuously. **Single** arms one record. **Stop** holds the last completed capture. Continuous BNC OUT stays on until **Stop OUT** or the three-minute cutoff. Stop still ends D0 and pattern playback. An acquisition change while stopped requests a fresh single capture. Display changes leave acquisition alone.
- Set the probe switch with **10x / DC**. This menu also selects coupling, digital logic family and hardware offset. Tap the left or right half of a row to decrease or increase. **Back to scope** closes the menu.
- **OUT 1 kHz** starts an independent square wave after confirmation. With other loads and logic leads disconnected, connect the analog input’s 10× probe to OUT center and its ground to the shell. Starting OUT preserves the selected trigger, timebase, probe, voltage scale, 0 V position, digital lanes, cursors and run state. For a loopback test, select **10× / DC**, **500 µs/div**, **Edge**, **Rising**, **1.5 V**, **Normal**, then **Run**. Expect about five cycles. **Stop** freezes acquisition while OUT continues. **Stop OUT** ends generation without stopping capture.
- Adjust **Time / div** until several cycles fit. Tap **50% level**, **Rising** or **Falling**, then switch **Auto trigger** to **Normal** for true triggered records. Tap the grid to set threshold or use the threshold minus and plus keys. Auto can force a record when no edge matches.
- Tap **Edge** to choose edge, pulse width, logic, I²C or SPI triggering and move the trigger position. Pulse width steps by one sample near the center and ten at the ends. For digital matches tap the low eight bits to cycle X, 0 and 1. Set longer serial matches in the browser. T marks the requested sample.
- Yellow labels give probe voltage at each major horizontal line. Mixed mode labels every second line. Blue labels show elapsed time from sample zero, with the unit at the lower left. T marks the requested trigger position. The final 23 sample intervals extend beyond the tenth division.
- Drag the blue **0 V** marker on the left up or down to move the trace in whole divisions. The reference stays on that row between captures. Dragging locks the current volts/div. **Fit volts** returns 0 V to the middle and restores automatic scaling. The voltage buttons change display scale. **D0 - D7** adds synchronized digital lanes. **Cursors** switches grid touches to dragging the nearest sample marker. Read A, B, ΔV and absolute ΔT below the trace. Stop first to measure a fixed record.
- The panel starts with factory calibration and nominal timing. Tap Settings to select imported corrections. RMS includes DC. Period, frequency and duty require at least two sufficiently consistent, unclipped cycles. Browser-specific calibration trims, zoom, exports, D0 generation and advanced pattern editing remain in the web viewer.
- Tap the **Settings** gear in the upper left to change Wi-Fi mode, view battery voltage and instrument serial, select calibration or open input settings.

### Wi-Fi modes on the Waveshare

The radio runs in one mode at a time. The board remembers your choice after restart. The first upgrade from dual mode starts in **Access point** mode and retains the saved network.

| Access point | Client |
| --- | --- |
| ![AP settings example](docs/wifi-settings.png) | ![Client settings example](docs/wifi-client.png) |

- **Access point** starts the ESP-MSO network at [192.168.4.1](http://192.168.4.1). Switching back keeps your saved client credentials.
- **Client** reconnects to the saved network, or opens the scanner if none is saved. The ESP-MSO hotspot turns off. If joining fails, the scope keeps retrying. Tap **Access point** to restore direct access at any time.
- **Scan networks** finds another network. Scanning pauses the access point briefly, then restores it until you save a selection. Clients connected to the hotspot may need to reconnect.

**On the touchscreen**

1. Tap **Settings → Scan networks**.
2. Tap your network. The list shows up to 20 distinct 2.4 GHz WPA2/WPA3 Personal names, strongest first. Use **Previous**, **Next**, **Rescan**, or **Other...** to enter a hidden name. The panel displays printable ASCII and substitutes question marks for unsupported characters. Selecting a scanned name retains the original bytes.
3. Enter the password. **Shift** toggles uppercase, **#+=** opens symbols and **Show** reveals the masked password. **Back** discards the entry. Two minutes of inactivity clears it automatically.
4. Tap **Save & join**. This replaces the saved network immediately. Check Settings for the assigned address and tap LAN login for the browser password. If the password was wrong, enter it again. To remove the saved network, choose **Scan networks → Forget → Forget network**.

| Scan results (simulated) | On-screen keyboard |
| --- | --- |
| ![Wi-Fi network list](docs/wifi-networks.png) | ![Masked password entry](docs/wifi-keyboard.png) |

**From the web portal**

1. Tap **Settings → Access point** on the Waveshare to see the password. Connect to **ESP-MSO** and open [192.168.4.1](http://192.168.4.1).
2. Open **Wi-Fi**, enter the exact network name and password, then choose **Save and join**. Use a trusted 2.4 GHz WPA2/WPA3 Personal network with DHCP. The SSID can occupy up to 32 UTF-8 bytes and the password must be 8–63 printable ASCII characters.
3. Tap **Settings** again to see connection status and the assigned LAN address. From a device on that network, open the displayed URL. Sign in as **scope** with the LAN password.

**LAN login**

Tap **Settings → LAN login → Show** to read the current password. Typing replaces the entire password. Enter 8–32 printable ASCII characters and tap **Save**. **Back** discards edits. The change applies immediately, so a browser using the old password may prompt again. The first password is generated once. The password is stored in unencrypted NVS and survives reboots, application-only updates and forgetting a network. Use a unique password. This setting leaves the hotspot and router passwords unchanged.

![LAN password editor with masked example](docs/wifi-login.png)

Saving from the web portal disconnects the access point. Rejoin the same LAN as the scope and use the address shown on the touchscreen. The scope stores one network in unencrypted NVS. To change Wi-Fi settings from a browser, first select **Access point** on the touchscreen.

The portal uses HTTP Basic authentication on the LAN without TLS. Use a trusted private network only. Anyone who can observe the HTTP traffic could recover the LAN login, and authenticated users can control outputs and delete card files. Do not expose the portal to the internet. The OLED target remains access-point only.

### Building the Waveshare firmware

Use ESP-IDF 5.3 from the project root. Keep this build directory and configuration separate from the original board.

```sh
idf.py -B build-waveshare -D SDKCONFIG="$PWD/build-waveshare/sdkconfig" \
  -D SDKCONFIG_DEFAULTS=sdkconfig.waveshare build
idf.py -B build-waveshare -D SDKCONFIG="$PWD/build-waveshare/sdkconfig" \
  -D SDKCONFIG_DEFAULTS=sdkconfig.waveshare -p /dev/ttyACM3 flash monitor
```

Replace the example UART path with your programming port. For an existing installation with this partition layout use **app-flash** to retain the key. Prebuilt images are `firmware/esp-mso-waveshare-app.bin` at 0x10000 and `firmware/esp-mso-waveshare.bin` at 0x0. The merged image overwrites NVS. A serial monitor may reset this board when opening its port.

To test the panel on a PC, run the following commands. The optional PPM file shows the simulated waveform. The font is included, and only regenerating it with `tools/panel_font.py` requires Pillow and DejaVu Sans Bold. See [font license](main/FONT-LICENSE.txt).

```sh
g++ -std=c++20 -Imain main/scope.cpp main/panel.cpp tests/panel.cpp -o /tmp/esp-panel
/tmp/esp-panel /tmp/panel.ppm
```

## Original dual-USB board wiring

This diagram uses the dual-USB-C ESP32-S3 board, a protected 3.7 V 6600 mAh **1S** pack, a PowerBoost 1000C, the Adafruit MAX17048 breakout and a 3.3 V SSD1306. With the component side up and antenna at the top, **USB** is on the left and **COM** is on the right. The project board has the rear USB-OTG jumper bridged and IN-OUT open. COM supplies power during the current USB bench setup. The separate battery diagram below isolates downstream VBUS. Do not combine independent 5 V sources.

### Power and charging

```text
5 V / 2 A wall adapter ── micro-USB ──► PowerBoost 1000C charge input

Protected pack + ────────┬───────────► PowerBoost BAT (JST +)
                         └───────────► MAX17048 BAT (cell sense)
Protected pack − ────────┬───────────► PowerBoost GND (JST −)
                         └───────────► Common GND

PowerBoost EN ─────────── SPST switch ── GND    closed = off, open = on

PowerBoost 5V OUT ── removable link ──┬──► ESP32-S3 5VIN
             (~5.2 V)                └──► current-limited USB power switch IN
                                          USB power switch OUT ──► MSO VBUS
                                          USB power switch GND ──► GND

Common GND ── PowerBoost GND, ESP32 GND, MAX17048 GND, OLED GND,
              USB power switch GND and MSO USB GND
```

Plug the pack directly into the charger with matching JST polarity. Run a short sense lead from the charger's **BAT** pad to the gauge's **BAT** pad. The main load current stays in the charger wiring. Keep the boosted 5 V away from BAT and the 3V3 pins. The EN switch disables the boost output while allowing charging. The gauge remains battery-powered.

Use a USB power switch module rated for the boost output with current limiting and reverse-current blocking, enabled by default. No GPIO controls its enable pin. The PowerBoost's approximately 1 A output budget covers **both** the board and scope. Combined peak demand and this board revision's 5VIN rating remain unverified. Use a supply compatible with the board's input rating and the full load. [PowerBoost pinout](https://learn.adafruit.com/adafruit-powerboost-1000c-load-share-usb-charge-boost/pinouts) · [Pack specifications](https://www.adafruit.com/product/353)

### Shared I²C and USB data

```text
ESP32-S3                  SSD1306 128×64       MAX17048 breakout
                          address 0x3C         address 0x36
3V3 ──────────────────┬── VCC
                      └──────────────────────── VIN (logic)
GND ──────────────────┬── GND
                      └──────────────────────── GND
GPIO 9 ───────────────┬── SDA
                      └──────────────────────── SDA / SDI
GPIO 10 ──────────────┬── SCL
                      └──────────────────────── SCL
PowerBoost BAT ──────────────────────────────── BAT
                                                ALRT, QST ── unused

Native USB-C (USB)      OTG adapter + split VBUS cable       MSO-19.2
GPIO 19 / D− ─────────────────────────────────────────────── D−
GPIO 20 / D+ ─────────────────────────────────────────────── D+
GND ──────────────────────────────────────────────────────── GND
Board VBUS ────────── open       USB power switch OUT ────── VBUS
```

Use a USB data adapter with a separate downstream power input and **no VBUS connection back to the host**. Keep D−, D+ and ground continuous. The GPIO numbers identify the existing native USB signals. No extra data wires are needed when using the socket. A conventional Y cable can join both supplies and bypass the current limiter.

**Programming and backfeed:** Treat both USB-C VBUS pins and 5VIN as connected, based on the low resistance measured on this board. For battery operation leave COM unplugged. Before connecting a computer to COM for flashing, disconnect the MSO and remove the power link shown above. Switching EN off alone leaves the boost output wired to the board. Disconnect the PC before reinstalling the link. The charger and scope share ground. Battery operation provides no safety isolation for hazardous measurements.

Use pull-ups to **3.3 V** on SDA and SCL. Account for pull-ups already fitted to both breakouts. The bus runs at 400 kHz. Both devices use **GPIO 9 for SDA** and **GPIO 10 for SCL**. If an existing sdkconfig retains the previous pins, select these values under **MSO-19** in `idf.py menuconfig` before rebuilding. [Gauge pinout](https://learn.adafruit.com/adafruit-max17048-lipoly-liion-fuel-gauge-and-battery-monitor/pinouts)

## Battery display (original board only)

The OLED and web header show pack voltage and estimated charge, for example **3.950 V  82%**. The MAX17048 is polled about once per second even during trigger waits, without a scope connected, and in demo mode. Freeze holds the browser trace while battery readings continue. The OLED and gauge can operate independently.

A missing or unpowered gauge shows **--.--- V  --%**. Firmware retries automatically. An offline browser clears its last reading. The percentage comes from the gauge's SOC register. It does not indicate charging status or control shutdown. The firmware reads VCELL (0x02) and SOC (0x04) using the [MAX17048 register map](https://www.analog.com/media/en/technical-documentation/data-sheets/MAX17048-MAX17049.pdf). The web client gets the formatted reading in the X-Battery header of /frame. The binary capture format is unchanged.

## Original board build and run

In an activated ESP-IDF 5.3 shell, from this directory:

```sh
idf.py menuconfig  # optional, see MSO-19
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

Replace the example port with the board's UART device. Under **MSO-19**, change SDA, SCL or address, or enable the synthetic demo for a 300 Hz, approximately 2 Vpp test waveform at the default timebase. Demo bypasses USB and ignores triggering. Rebuild and flash after changing settings. The application-only firmware/esp-mso-app.bin goes at 0x10000 on this installed layout and preserves NVS. The included merged firmware/esp-mso.bin is the default hardware build for flash offset 0x0. It includes the bootloader and partition table.

1. Connect to **ESP-MSO** using the 12-character WPA2 key shown on the OLED or UART. The board generates its key once and stores it in NVS. Reboots and normal application updates retain it. Erasing NVS or flashing the merged image at offset 0x0 resets the key. Use `idf.py -p /dev/ttyUSB0 app-flash` for application-only updates on an existing installation with the same partition layout. Stay connected if the phone warns about no internet. Open **http://192.168.4.1**.
2. Expect WAIT USB, then SETTLING, then TRIGGERED or FORCED. If the OLED is missing at boot, use UART for the key. A missing scope never switches to simulated data.
3. Match the probe to its physical switch (10× default). Choose time/div, level, edge and Auto or Normal, then Apply. Normal reports NO TRIGGER on timeout. LEVEL RANGE means the selected voltage exceeds the calibrated ADC range. All connected viewers share acquisition settings.
4. The OLED auto-fits the analog trace and shows full-record Vpp. The browser plots all 1,024 samples and optional D0–D7. Freeze holds that browser's view while acquisition continues. Save CSV exports all 1,024 samples from sample zero, with logic bits packed into one byte. RMS includes DC. The HTTP viewer polls the latest binary frame, so slow clients can skip records.
5. Verify with an independent known signal before relying on readings. At 1 ms/div, a 1 kHz signal should show 10 periods across the grid. Check ground, amplitude, edge behavior and reconnect after unplugging. External switching thresholds depend on loading. Test generators start disabled.

## See a full cycle on OUT

Ordinary acquisition uses the external BNC as trigger out. Seeing one step there is expected. To see a square wave, turn off any active outputs, isolate the instrument from other circuits, and use a 10× probe from the analog input to OUT (tip at center, ground on shell). Disconnect the digital leads. On the touchscreen tap **OUT 1 kHz → Start 1 kHz OUT**. In the browser open **Test outputs → Live OUT · 1 kHz** and confirm. Select 10× DC, 500 µs/div, a 1.5 V rising edge and Normal, then Run. Expect about five periods. In the browser select **Mark period**, then **Zoom A–B**. **Full record** restores all 1,024 samples. Tap **Stop OUT** or **Stop all** before rewiring.

The firmware uses the same manual continuous start as Phosphor. Ten 100-word periods repeat at a 100 kHz word clock. Bit 7 routes to the OUT BNC with D0–D7 masked. Capture Stop, Single, Run, timeouts and trigger edits leave the generator running. Settings changes never extend the three-minute cutoff. OUT and digital playback share generator memory, so stop OUT first. In the browser **Stop all** ends generation and acquisition. Closing the page leaves the timer running. After OUT stops the connector resumes its normal trigger-output function. If communications fail, disconnect the MSO USB supply before rewiring. Masking a digital pin alone does not guarantee high impedance.

## Controls and measurements

[Web viewer screenshot](docs/viewer.png) with a simulated sine wave and digital channels.


- **Run / Single / Stop** control the instrument globally. Single holds one record. Auto can force a record. Normal waits for the condition with a bounded timeout. A forced record cannot establish a match. Settings changes apply on Run, Single or Apply.
- Drag the **0 V** marker in the left margin to reposition the trace independently of the trigger, cursors and voltage calibration. **Center 0 V** restores the middle row. Select **Fit** under Volts / div to center and resume automatic scaling.
- Use **Midpoint**, select Rising or Falling, then Apply. Drag the dashed threshold or select Trigger under Drag. Ctrl-click sets both level and requested T. Negative sample positions delay acquisition. T marks the request, not the exact crossing. Time labels on forced captures start at sample zero.
- Select DC or AC and a hardware offset. The DAC uses the serial-specific step. Raw ADC clipping is checked before subtracting the quantized shift. **Fit** changes the view only. A/B cursor times use the selected sample clock. Shift-drag sets independent voltage. Drag again to snap to the trace. Use the sample number boxes for precise placement. Reciprocal cursor spacing represents frequency only when the cursors span one cycle.
- Frequency, period, high/low times and duty use the selected analog or digital channel. Measurements use the full record, even when zoomed. Frequency needs three rising crossings, at least eight samples per cycle and consistent periods. Analog rise and fall estimates need resolved 10–90% transitions. A dash means insufficient evidence. Check for aliasing. RMS includes DC. Reference differences and CSV use the displayed calibration.
- **Pulse ≥ / Pulse <** use 4–255 samples and Rising for positive or Falling for negative pulses. **Logic** matches D7 through D0 with enter/leave. **I²C** uses D4 clock and D5 data. **SPI** uses D0 select, D1 clock, D2 SI and modes 0–3. Enter 1–4 bytes of 0, 1 or X, MSB first. These are hardware trigger conditions. Logic family selects one of six shared DAC codes. A family label is neither a measured switching threshold nor an input rating.
- **Calibration and references** starts with Factory and Nominal. User voltage and clock corrections apply only to an exact serial match. The viewer recomputes measurements on stopped records. Use Zero trace only with a grounded, quiet tip. Trim is session-only per serial, probe and profile. All six slow dividers use the corrected full microsecond count. Setup JSON recall only fills controls. It excludes outputs, trims and calibration selection.
- **Live D0 / D0 single** require the isolated 10× probe and ground on D0/GND instead of OUT. Disconnect OUT, GPIO4 and all other leads from the harness. The test checks digital spacing, analog agreement, trigger, levels and frequency. All MSO generator tests replace the generator buffer and select the 3.3 V family.

## GPIO4 fixture (original board only)

With power removed, connect the existing fixture as follows. Use the isolated RC node for the analog probe and keep the generator off.

```text
ESP GPIO4 ── 1 kΩ ──┬── analog probe tip
                    ├── DVM + (optional)
                    ├── D0 (only for the input threshold sweep)
                  + │
                  10 µF
                  − │
ESP GND ────────────┴── probe GND, DVM COM and logic GND if used
```

**10 Hz RC trace** selects 50 ms/div and 10×. A 50% square wave drives the resistor. Expect about five cycles and a nominal 10 ms time constant. Rise and fall times should be about 22 ms between 10% and 90% for a fully settled unloaded step. The displayed τ estimate is approximate. **Set GPIO4 PWM** accepts 0–3072 of 4096 counts at about 19.53 kHz for filtered voltage tests. Code 0 drives low. **Release GPIO4** returns the pin to high impedance. PWM expires after three minutes without a new setting. The previous D0 bench measurements showed significant load-dependent voltage shifts. Use an independent meter. Never connect GPIO4 to a driven logic output.

## Wi-Fi bench tools

The browser works without a PC. For automated tests, keep the sibling Linux mso-19 project and its Python dependencies available. The runner uses its original case definitions and scoring against ESP-MSO at 192.168.4.1. Set MSO_SERIAL to the instrument serial shown on the panel. Connect to the AP, press Stop, and use a new output directory for each run. Each run changes hardware settings and writes raw records and a summary. Do not use the viewer controls concurrently.

```sh
# Isolated 10× probe on D0 only. Remove the GPIO4 connection and all other loads.
# The trigger suite drives ALL eight pins including synthetic SPI and I²C patterns.
python3 tools/bench.py trigger bench/trigger-run --serial "$MSO_SERIAL" --wiring isolated-d0-10x
python3 tools/bench.py sweep bench/frequency-run --serial "$MSO_SERIAL" --wiring isolated-d0-10x

# Different wiring. D0 input + 1× probe on the RC node. MSO generator disabled.
python3 tools/bench.py thresholds bench/threshold-run --serial "$MSO_SERIAL" --wiring rc-d0-1x
```

The trigger suite covers 55 cases including impossible matches. The frequency sweep covers 100 Hz through 5 MHz. The threshold sweep brackets D0 in both directions for six families and records switching samples. These tests characterize the connected system. The fixture's PWM rate is not a GNSS reference. This firmware keeps the ESP-MSO access point, USB host and existing flash layout. The standalone fixture's LAN credentials, Telnet and separate OTA partition scheme are not used.

## Development

The acquisition protocol follows the sibling mso-19/mso19.py prototype and its legacy CP210x baud divider. See that project's README for Phosphor provenance and licensing caveats before redistribution. USB requires VID:PID 3195:f190, interface 0 and a 19-digit calibration serial starting with 4. A failed transfer triggers reconnection. If the USB controller fails to return an outstanding transfer for three seconds the board restarts.

Run the hardware-independent checks from the project root with C++20 and Node 20+:

```sh
g++ -std=c++20 -Wall -Werror -Imain main/scope.cpp tests/scope.cpp -o /tmp/test-esp-mso
/tmp/test-esp-mso
g++ -std=c++20 -Wall -Werror -Imain tests/battery.cpp -o /tmp/test-mso-battery
/tmp/test-mso-battery
g++ -std=c++20 -Wall -Werror -Imain main/scope.cpp main/panel.cpp tests/touch_wifi.cpp -o /tmp/test-touch-wifi && /tmp/test-touch-wifi
g++ -std=c++20 -Wall -Werror -Imain tests/wifi.cpp -o /tmp/test-esp-wifi && /tmp/test-esp-wifi
g++ -std=c++20 -Wall -Werror -Imain tests/live.cpp -o /tmp/esp-mso-live && /tmp/esp-mso-live > /tmp/esp-mso-test.bin
node tests/browser.cjs
node tests/patterns.cjs ../mso-19
python3 tests/playback.py ../mso-19
node tests/portal.cjs /tmp/esp-mso-test.html
# Open the local test HTML in Chromium. Its title changes to PASSED on success.
python3 tests/parity.py ../mso-19
python3 tests/replay.py ../mso-19
```

These exercise battery conversion and formatting, the protocol against a fake transport and the embedded viewer with mock HTTP and canvas objects. The parity test compares firmware register packets to the Linux implementation. Replay checks saved records from the Linux bench. Neither replaces live verification with the intended wiring.
