# Thermal Vision Stove Safety Monitor

An ESP32 and a thermal sensor that warn you when a stove is left hot and unattended.

> [!WARNING]
> This is a student prototype and not a certified safety device. No testing lab (UL or otherwise) has evaluated it.
> Do not use it in place of smoke or CO alarms or attended cooking. See [Limitations](#limitations-and-what-id-improve).

**Status:** Completed prototype · **Built:** Aug 2025 to May 2026 · **Uploaded:** Dec 2026

Two-person team project for Engineering Design & Development (Project Lead The Way), Middleton High School.

<img src="docs/images/prototype-exterior.jpg" alt="Finished prototype wrapped in Kapton tape" width="360"> <img src="docs/images/prototype-interior.jpg" alt="Inside the enclosure" width="360">

## What it does

Unattended cooking is the leading cause of home cooking fires in the US (NFPA). The products that address it either cost a lot, need an electrician to install, or, like smoke alarms, react only after there is already smoke.

This device sticks on about 20 inches above the stove and needs no wiring into the stove. A thermal sensor watches all four burners, and a motion sensor checks whether anyone is nearby. If a burner is hot and nobody has moved near the stove for the set time, it sounds a buzzer and sends a push notification to your phone through the Blynk app.

From the Blynk app you can:
- see the stove status, the hottest temperature, and a reading for each burner zone
- see how long it has been since motion was last detected
- dismiss an alert
- turn on a "cooking override" that pauses alerts while you're deliberately cooking slowly
- set the alert timeout anywhere from 1 to 15 minutes

<img src="docs/images/blynk-dashboard.jpg" alt="Blynk mobile dashboard" width="260">

*The Blynk dashboard during testing. The current firmware adds the override, dismiss and timeout controls.*

## How it works

```mermaid
graph LR
    A[MLX90640<br/>32x24 thermal sensor] -- I2C --> C[ESP32]
    B[AM312<br/>PIR motion sensor] -- GPIO 27 --> C
    C -- GPIO 25 via 2N2222 --> D[Buzzer]
    C -- GPIO 26 --> E[Status LED]
    C -- Wi-Fi --> F[Blynk app<br/>push notification]
    G[18650 battery] --> H[TP4056 charger<br/>+ protection] --> I[Power switch] --> C
```

The thermal sensor produces a 32x24 grid of temperatures twice a second. The firmware splits that grid into four quadrants, one per burner, and averages each one. A zone counts as hot when its average is above 60 °C.

Each zone also keeps its last 10 averages (about 5 seconds) and computes how much they vary. The firmware labels a zone as actively heating or as stable. These labels currently appear only in the serial debug output; the alert decision uses the 60 °C threshold alone.

The motion sensor is checked every 100 ms, and every detection resets a "last motion" timer. The decision logic is a three-state machine:

```
MONITORING --(stove hot and no motion for the timeout)--> UNATTENDED_PENDING
UNATTENDED_PENDING --(still true after 2 s)--> ALERT
UNATTENDED_PENDING or ALERT --(motion, stove cools, app dismiss, or override)--> MONITORING
```

The LED is off while monitoring, blinks while pending, and stays solid during an alert. The alert plays three short beeps and then a steady tone.

Each task runs on its own `millis()` timer instead of using `delay()`. Motion is checked every 100 ms, the thermal sensor is read every 500 ms, and the app and serial output update every second. A slow thermal read (200 to 500 ms) therefore can't hold up the motion check.

If the thermal sensor isn't found at startup, the device sends an error push notification and blinks the LED rapidly. A failed frame read later is logged to the app, and the device keeps running.

## Hardware

| Part | Model | Qty | Purpose | Approx. cost |
|---|---|---|---|---|
| Microcontroller | ESP32-WROOM-32 dev board | 1 | Main controller, Wi-Fi, I2C | $12.00 |
| Thermal sensor | MLX90640-D55 (Adafruit #4469) | 1 | 32x24 thermal image, 55° view | $60.00 |
| Motion sensor | AM312 PIR | 1 | Detects a person nearby | $3.00 |
| Battery | INR18650-20R, 2000 mAh | 1 | Power | $9.00 |
| Battery holder | Single 18650 | 1 | | $2.00 |
| Charger | TP4056 with DW01A protection | 1 | USB charging, overcharge and short-circuit protection | $3.00 |
| Power switch | SS-12D00 SPDT | 1 | Master on/off | $1.50 |
| Buzzer | 5 V active buzzer | 1 | Local alarm, about 85 dB at 1 m | $1.50 |
| Transistor | 2N2222A with 1 kΩ base resistor | 1 | Drives the buzzer (25 to 30 mA, over the 12 mA a GPIO pin can supply) | $0.25 |
| LED | 5 mm red with 220 Ω resistor | 1 | Status light | $0.50 |
| Other | Protoboard, wires, Kapton tape, silicone sensor window, 3M VHB mount, passives | | | $27.00 |
| Enclosure | 3D-printed PLA, designed in Autodesk Inventor | 1 | Housing | $8.00 |
| **Total** | | | | **$124.75** |

Full parts list: [`hardware/bom.csv`](hardware/bom.csv)

<img src="docs/images/enclosure-cad.jpg" alt="Enclosure CAD renders" width="600">

## Wiring

![Wiring diagram](hardware/wiring-diagram.jpg)

| ESP32 pin | Connects to | Notes |
|---|---|---|
| GPIO 21 (SDA) | MLX90640 SDA | I2C at 400 kHz, address 0x33 |
| GPIO 22 (SCL) | MLX90640 SCL | |
| GPIO 27 | AM312 output | Set to `INPUT_PULLDOWN` so the pin can't float high and fake a motion reading |
| GPIO 25 | 2N2222 base through 1 kΩ | Low-side switch for the buzzer |
| GPIO 26 | LED through 220 Ω | |
| VIN | Battery → TP4056 → switch | The ESP32's onboard regulator takes the battery's 3.2 to 4.2 V directly |
| 3V3 | MLX90640 and AM312 power | |

Labeled photo of the real build: [`hardware/physical-layout.jpg`](hardware/physical-layout.jpg)

## Build and flash

1. Install the [Arduino IDE](https://www.arduino.cc/en/software) and the ESP32 board package (in Boards Manager, search "esp32" by Espressif).
2. Install the **Adafruit MLX90640** and **Blynk** libraries from Library Manager.
3. In `firmware/stove_monitor/`, copy `secrets.example.h` to `secrets.h` and fill in your Wi-Fi name, Wi-Fi password and Blynk credentials. Git ignores `secrets.h`, so it never gets uploaded.
4. In Blynk, create a template with virtual pins V0 to V11 (the list is at the top of the sketch) and an event named `stove_alert` for push notifications.
5. Open `firmware/stove_monitor/stove_monitor.ino`, pick your ESP32 board and port, and click Upload. Serial output runs at 115200 baud.

## Testing and results

We tested the fully enclosed prototype in a home kitchen at 22 to 24 °C. It was mounted about 20 inches above a single electric glass-top stove, with the alert timeout set to 7.5 minutes. Full data is in [`docs/testing.md`](docs/testing.md).

| Test | Target | Result | Status |
|---|---|---|---|
| Thermal accuracy vs. a thermocouple (9 trials, 47 to 218 °C) | ±10 °C | 6.9 °C mean error, one reading 11 °C off | Met |
| Time to alert after leaving (5 trials) | 7.5 min ±30 s | 7:30.4 average, worst trial 14 s off | Met |
| Motion detection at 0 to 3 m, straight on (10 trials each) | ≥90% | 90 to 100% | Met |
| Buzzer response (10 trials) | Under 2 s | 0.91 s average | Met |
| Blynk phone alert (5 trials) | Works | 3.1 s average on good Wi-Fi | Partially met |
| Battery life, estimated from measured current | ≥8 h | 8.3 h | Met |
| 45 min above the stove at medium heat | No damage | Enclosure reached 38 °C, no sensor errors | Met |

## Design decisions

We scored three concepts in a weighted decision matrix: an overhead thermal sensor (4.30), point temperature sensors at each burner (3.00), and wiring into the stove's controls (2.65). One point sensor can't tell an active burner from a hot pan sitting on a burner that's cooling down. The $60 thermal sensor took about half the budget, and we decided the accuracy was worth it.

A 32x24 heat map can't capture an identifiable picture of anyone, so the device avoids the privacy problem a kitchen camera would have.

We dropped the planned 3.3 V voltage regulator after confirming the ESP32's onboard regulator handles the battery's full voltage range. That removed one part and one possible failure point.

The AM312 replaced the larger HC-SR501 motion sensor because it fits in the enclosure and runs directly on 3.3 V. Its output floated high when no one was there, and switching the pin to `INPUT_PULLDOWN` fixed that.

Alerts moved from Bluetooth Low Energy to Blynk over Wi-Fi, which added phone push notifications and a live dashboard.

## Limitations and what I'd improve

- Phone alerts need Wi-Fi and haven't been tested on a weak or unreliable connection. The buzzer works without Wi-Fi. A Bluetooth backup channel would fix this.
- At startup the device waits for Wi-Fi before it begins monitoring, so without a network it never starts.
- It has only been tested on one electric stove at one height. Gas burners give off heat differently and haven't been tried.
- The sensor reads low, and the gap grows with temperature (−11 °C at 207 °C). Per-zone calibration offsets would correct this.
- Motion detection drops to 80% at 3 m and 30° off-axis, and to 60% at 4 m.
- Battery life is an estimate from measured current, not a full 8-hour run. In a nonstop alarm it would last about 6.8 hours.
- The 60 °C hot threshold and the timeout came from our own testing, not from any safety standard.
- PLA softens around 60 °C. A next version would use PETG or ASA and an adjustable bracket instead of adhesive.

## Repo layout

```
firmware/stove_monitor/   Arduino sketch + secrets template
hardware/                 wiring diagram, labeled build photo, parts list
docs/                     photos, app screenshot, full test data
```

## Credits

This was a two-person team project. I worked on the enclosure CAD, selecting and wiring the circuit, soldering, the power system and the validation testing. I developed the firmware with help from an AI coding assistant (Claude). The project uses the [Adafruit MLX90640 library](https://github.com/adafruit/Adafruit_MLX90640) and [Blynk](https://blynk.io).

## License

[MIT](LICENSE)

## Author

Yuvan Rachakonda, Electrical Engineering, University of Florida
[LinkedIn](https://www.linkedin.com/in/yuvan-rachakonda/) · yuvan.rachakonda@gmail.com
