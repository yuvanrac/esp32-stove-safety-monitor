# Test data

All tests ran on the fully enclosed prototype in a residential kitchen. The room was at 22 to 24 °C, the stove was one electric glass-top, and the device was mounted about 20 in above it. Equipment: a calibrated contact thermocouple, a digital multimeter, the serial monitor log, the Blynk phone app and a stopwatch.

## 1. Thermal accuracy

A metal pan on one burner was heated to nine levels. Each time, the sensor's zone average was compared against a thermocouple clipped to the pan.

| Trial | Setting | Reference (°C) | MLX90640 (°C) | Error (°C) | Result |
|---|---|---|---|---|---|
| 1 | Low | 47 | 44 | −3 | Pass |
| 2 | Low-Med | 68 | 63 | −5 | Pass |
| 3 | Medium | 89 | 83 | −6 | Pass |
| 4 | Medium | 112 | 106 | −6 | Pass |
| 5 | Med-High | 138 | 131 | −7 | Pass |
| 6 | Med-High | 161 | 154 | −7 | Pass |
| 7 | High | 185 | 177 | −8 | Pass |
| 8 | High | 207 | 196 | −11 | Marginal |
| 9 | High | 218 | 209 | −9 | Pass |

Mean absolute error: **6.9 °C** (target ±10 °C). Every reading was low. The most likely cause is the pan's surface emissivity, meaning metal gives off less infrared than the sensor's factory calibration assumes.

## 2. Time to alert after leaving the stove

| Trial | Elapsed | Deviation from 7:30 |
|---|---|---|
| 1 | 7:23 | −7 s |
| 2 | 7:31 | +1 s |
| 3 | 7:44 | +14 s |
| 4 | 7:18 | −12 s |
| 5 | 7:36 | +6 s |
| Mean | 7:30.4 | |

## 3. Motion detection (AM312), 10 walk-in trials per position

| Distance | Angle | Detected | Rate |
|---|---|---|---|
| 0.5 m | 0° | 10/10 | 100% |
| 1.0 m | 0° | 10/10 | 100% |
| 1.0 m | ±30° | 10/10 | 100% |
| 1.0 m | ±45° | 9/10 | 90% |
| 2.0 m | 0° | 10/10 | 100% |
| 3.0 m | 0° | 9/10 | 90% |
| 3.0 m | ±30° | 8/10 | 80% |
| 4.0 m | 0° | 6/10 | 60% |

## 4. Alert response time

| | Min (s) | Max (s) | Mean (s) | Trials |
|---|---|---|---|---|
| Buzzer | 0.62 | 1.38 | 0.91 | 10 |
| Blynk phone notification | 1.8 | 4.7 | 3.1 | 5 |
| Blynk dashboard update | 1.6 | 4.2 | 2.8 | 5 |

Blynk results were measured on a strong home Wi-Fi network only.

## 5. Battery life (estimated)

Current was measured with a multimeter in series, averaged over 30 s. The calculation assumes 80% of the 2000 mAh battery is usable, which is 1600 mAh.

| Mode | Current (mA) | Est. runtime (h) |
|---|---|---|
| Monitoring | 187 | 8.6 |
| Sustained alarm | 234 | 6.8 |
| 90% monitoring / 10% alarm | 192 | 8.3 |

This is an estimate from measured current. No full 8-hour discharge test was run.

## 6. Heat exposure

The device stayed mounted at operating height while the stove ran on medium heat for 45 minutes. Results:
- The outside of the enclosure reached about 38 °C, below PLA's softening point of about 60 °C.
- The Kapton tape showed no peeling, bubbling or discoloration.
- The serial log showed no I2C errors or firmware crashes.
