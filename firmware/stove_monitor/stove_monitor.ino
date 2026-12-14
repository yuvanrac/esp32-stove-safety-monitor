// ─────────────────────────────────────────────────────────────
//  Thermal Vision Stove Safety Monitor — Blynk Edition v2
//  Hardware: ESP32 + MLX90640 + AM312 + Active Buzzer + LED
//  App:      Blynk IoT (Wi-Fi cloud)
//  Author:   Yuvan Rachakonda (two-person team project)
// ─────────────────────────────────────────────────────────────

// Wi-Fi and Blynk credentials live in secrets.h, which is not
// uploaded to GitHub. Copy secrets.example.h to secrets.h and
// fill in your own values. Must come before the Blynk include.
#include "secrets.h"
#define BLYNK_PRINT Serial

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>
#include <Wire.h>
#include <Adafruit_MLX90640.h>

// ─── Wi-Fi Credentials ───────────────────────────────────────
const char* ssid     = WIFI_SSID;
const char* password = WIFI_PASSWORD;

// ─── Pin Definitions ─────────────────────────────────────────
#define SDA_PIN      21
#define SCL_PIN      22
#define PIR_PIN      27
#define BUZZER_PIN   25
#define LED_PIN      26

// ─── Blynk Virtual Pin Map ───────────────────────────────────
// V0  — Stove Status label        (ESP32 → App)
// V1  — Max Temperature gauge     (ESP32 → App)
// V2  — Motion state label        (ESP32 → App)
// V3  — Time since motion         (ESP32 → App)
// V4  — Zone TL avg               (ESP32 → App)  heat map
// V5  — Zone TR avg               (ESP32 → App)  heat map
// V6  — Zone BL avg               (ESP32 → App)  heat map
// V7  — Zone BR avg               (ESP32 → App)  heat map
// V8  — Dismiss Alert button      (App → ESP32)
// V9  — Cooking Override toggle   (App → ESP32)
// V10 — Alert Timeout slider      (App → ESP32)  1–15 minutes
// V11 — Error / System Log label  (ESP32 → App)

// ─── Detection Thresholds ────────────────────────────────────
#define BURNER_TEMP_THRESHOLD   60.0f   // minimum baseline °C
#define VARIANCE_ACTIVE_MIN      3.0f   // variance = active burner
#define VARIANCE_STABLE_MAX      1.0f   // variance = stabilized/dangerous

// ─── Timing Constants ────────────────────────────────────────
#define ALERT_CONFIRM_DELAY_MS    2000UL
#define MLX_FRAME_INTERVAL_MS      500UL
#define PIR_POLL_INTERVAL_MS       100UL
#define BLYNK_UPDATE_INTERVAL_MS  1000UL
#define SERIAL_PRINT_INTERVAL_MS  1000UL

// ─── Zone / Buffer Config ────────────────────────────────────
#define NUM_ZONES    4
#define BUFFER_SIZE  10   // ~5s history at 2Hz

// ─── Zone Structure ──────────────────────────────────────────
struct Zone {
  float  buffer[BUFFER_SIZE];
  int    bufIdx;
  int    bufCount;
  float  currentAvg;
  float  variance;
  bool   isHot;
  bool   isActive;
  bool   isStabilized;
};

// ─── System State Machine ────────────────────────────────────
enum SystemState {
  STATE_MONITORING,
  STATE_UNATTENDED_PENDING,
  STATE_ALERT
};

// ─── Globals ─────────────────────────────────────────────────
Adafruit_MLX90640 mlx;
float frame[32 * 24];
Zone  zones[NUM_ZONES];

SystemState sysState        = STATE_MONITORING;
bool        mlxReady        = false;
bool        stoveHot        = false;
bool        motionRecent    = true;
bool        cookingOverride = false;

// User-adjustable timeout (default 1 minute, set via V10 slider)
int unattendedTimeoutMinutes = 1;

unsigned long lastMotionTime     = 0;
unsigned long unsafeStartTime    = 0;
unsigned long alertConfirmStart  = 0;
unsigned long lastFrameTime      = 0;
unsigned long lastPIRTime        = 0;
unsigned long lastSerialTime     = 0;

BlynkTimer blynkTimer;

// ─── Error Logging ───────────────────────────────────────────
// Sends a message to Serial Monitor, Blynk V11 log label,
// and optionally fires a Blynk push notification for
// critical hardware faults.
void logError(const char* msg, bool critical = false) {
  // Serial
  Serial.print("[ERROR] ");
  Serial.println(msg);

  // Blynk V11 label
  String logMsg = String("⚠️ ") + String(msg);
  Blynk.virtualWrite(V11, logMsg);

  // Push notification for critical hardware faults
  if (critical) {
    Blynk.logEvent("stove_alert", String("🔧 System Error: ") + String(msg));
  }
}

// Info-level system log (non-error status messages)
void logInfo(const char* msg) {
  Serial.print("[INFO] ");
  Serial.println(msg);
  Blynk.virtualWrite(V11, String("ℹ️ ") + String(msg));
}

// ─── Helpers ─────────────────────────────────────────────────
void beep(int msOn, int msOff, int reps) {
  for (int i = 0; i < reps; i++) {
    digitalWrite(BUZZER_PIN, HIGH);
    delay(msOn);
    digitalWrite(BUZZER_PIN, LOW);
    if (i < reps - 1) delay(msOff);
  }
}

float computeZoneAverage(int zoneIndex) {
  int colStart = (zoneIndex % 2 == 0) ? 0  : 16;
  int rowStart = (zoneIndex < 2)      ? 0  : 12;
  float sum = 0.0f;
  for (int row = rowStart; row < rowStart + 12; row++)
    for (int col = colStart; col < colStart + 16; col++)
      sum += frame[row * 32 + col];
  return sum / 192.0f;
}

void updateZoneBuffer(Zone &z, float newAvg) {
  z.buffer[z.bufIdx] = newAvg;
  z.bufIdx = (z.bufIdx + 1) % BUFFER_SIZE;
  if (z.bufCount < BUFFER_SIZE) z.bufCount++;

  float mean = 0.0f;
  for (int i = 0; i < z.bufCount; i++) mean += z.buffer[i];
  mean /= z.bufCount;

  float var = 0.0f;
  for (int i = 0; i < z.bufCount; i++) {
    float d = z.buffer[i] - mean;
    var += d * d;
  }
  z.variance   = var / z.bufCount;
  z.currentAvg = newAvg;
}

void evaluateZone(Zone &z) {
  z.isHot        = (z.currentAvg > BURNER_TEMP_THRESHOLD);
  z.isActive     = z.isHot && (z.variance > VARIANCE_ACTIVE_MIN);
  z.isStabilized = z.isHot && (z.variance <= VARIANCE_STABLE_MAX)
                            && (z.bufCount >= BUFFER_SIZE);
}

bool anyZoneHot() {
  for (int i = 0; i < NUM_ZONES; i++)
    if (zones[i].isHot) return true;
  return false;
}

float maxZoneTemp() {
  float m = zones[0].currentAvg;
  for (int i = 1; i < NUM_ZONES; i++)
    if (zones[i].currentAvg > m) m = zones[i].currentAvg;
  return m;
}

void initZones() {
  for (int i = 0; i < NUM_ZONES; i++) {
    memset(zones[i].buffer, 0, sizeof(zones[i].buffer));
    zones[i].bufIdx       = 0;
    zones[i].bufCount     = 0;
    zones[i].currentAvg   = 0.0f;
    zones[i].variance     = 0.0f;
    zones[i].isHot        = false;
    zones[i].isActive     = false;
    zones[i].isStabilized = false;
  }
}

unsigned long getTimeoutMs() {
  return (unsigned long)unattendedTimeoutMinutes * 60000UL;
}

// ─── Alert Logic ─────────────────────────────────────────────
void enterAlert() {
  sysState = STATE_ALERT;
  Serial.println("\n!!! ALERT: Unattended hot stove detected !!!");
  beep(200, 100, 3);
  digitalWrite(LED_PIN, HIGH);
  digitalWrite(BUZZER_PIN, HIGH);
  Blynk.logEvent("stove_alert", "⚠️ Stove left unattended! Please check your stove.");
  Blynk.virtualWrite(V0, "🔴 ALERT");
  logInfo("Alert triggered — unattended hot stove");
}

void clearAlert() {
  sysState          = STATE_MONITORING;
  unsafeStartTime   = 0;
  alertConfirmStart = 0;
  digitalWrite(BUZZER_PIN, LOW);
  digitalWrite(LED_PIN,    LOW);
  Serial.println(">>> Alert cleared. Returning to monitoring.");
  Blynk.virtualWrite(V0, "🟢 SAFE");
  logInfo("Alert cleared — returning to monitoring");
}

// ─── Blynk Callbacks ─────────────────────────────────────────

// V8 — Dismiss Alert button
BLYNK_WRITE(V8) {
  int val = param.asInt();
  if (val == 1 && sysState == STATE_ALERT) {
    Serial.println(">>> Alert dismissed via app.");
    logInfo("Alert dismissed by user via app");
    clearAlert();
  }
}

// V9 — Cooking Override toggle
BLYNK_WRITE(V9) {
  cookingOverride = param.asInt();
  if (cookingOverride) {
    Serial.println(">>> Cooking override ON — alerts suppressed.");
    if (sysState == STATE_ALERT || sysState == STATE_UNATTENDED_PENDING)
      clearAlert();
    Blynk.virtualWrite(V0, "🟡 OVERRIDE");
    logInfo("Cooking override activated");
  } else {
    Serial.println(">>> Cooking override OFF — resuming monitoring.");
    Blynk.virtualWrite(V0, "🟢 SAFE");
    logInfo("Cooking override deactivated");
  }
}

// V10 — Alert Timeout slider (1–15 minutes)
BLYNK_WRITE(V10) {
  unattendedTimeoutMinutes = param.asInt();
  Serial.print(">>> Timeout updated to: ");
  Serial.print(unattendedTimeoutMinutes);
  Serial.println(" minute(s)");
  String msg = "Alert timeout set to " + String(unattendedTimeoutMinutes) + " min";
  logInfo(msg.c_str());
}

// ─── Blynk App Update (1Hz) ──────────────────────────────────
void updateBlynkApp() {
  // V1 — max temperature
  Blynk.virtualWrite(V1, maxZoneTemp());

  // V2 — motion state
  Blynk.virtualWrite(V2, motionRecent ? "✅ DETECTED" : "❌ CLEAR");

  // V3 — time since last motion
  unsigned long elapsed = (millis() - lastMotionTime) / 1000;
  String timeStr;
  if (elapsed < 60)
    timeStr = String(elapsed) + "s ago";
  else
    timeStr = String(elapsed / 60) + "m " + String(elapsed % 60) + "s ago";
  Blynk.virtualWrite(V3, timeStr);

  // V4–V7 — heat map zone averages
  Blynk.virtualWrite(V4, zones[0].currentAvg);   // TL
  Blynk.virtualWrite(V5, zones[1].currentAvg);   // TR
  Blynk.virtualWrite(V6, zones[2].currentAvg);   // BL
  Blynk.virtualWrite(V7, zones[3].currentAvg);   // BR

  // V0 — status (only update if not in alert or override)
  if (sysState == STATE_MONITORING && !cookingOverride)
    Blynk.virtualWrite(V0, stoveHot ? "🟡 UNATTENDED" : "🟢 SAFE");
  else if (sysState == STATE_UNATTENDED_PENDING)
    Blynk.virtualWrite(V0, "🟡 UNATTENDED");
}

// ─── Setup ───────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  delay(1500);

  pinMode(PIR_PIN,    INPUT_PULLDOWN);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(LED_PIN,    OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
  digitalWrite(LED_PIN,    LOW);

  Serial.println("\n=== Thermal Stove Monitor — Blynk Edition v2 ===");

  beep(100, 80, 2);

  // Connect to Blynk (handles Wi-Fi internally)
  Serial.print("Connecting to Wi-Fi: ");
  Serial.println(ssid);
  Blynk.begin(BLYNK_AUTH_TOKEN, ssid, password);
  Serial.println("Blynk connected!");

  // I2C + MLX init
  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(400000);
  delay(100);

  if (!mlx.begin(MLX90640_I2CADDR_DEFAULT, &Wire)) {
    // Critical hardware fault — report to app and halt
    logError("MLX90640 not found. Check wiring.", true);
    while (true) {
      digitalWrite(LED_PIN, HIGH); delay(100);
      digitalWrite(LED_PIN, LOW);  delay(100);
    }
  }

  mlx.setMode(MLX90640_CHESS);
  mlx.setResolution(MLX90640_ADC_18BIT);
  mlx.setRefreshRate(MLX90640_2_HZ);
  mlxReady = true;
  logInfo("MLX90640 initialized successfully");

  initZones();
  lastMotionTime = millis();
  motionRecent   = true;

  blynkTimer.setInterval(BLYNK_UPDATE_INTERVAL_MS, updateBlynkApp);

  // Initial app state
  Blynk.virtualWrite(V0,  "🟢 SAFE");
  Blynk.virtualWrite(V9,  0);
  Blynk.virtualWrite(V10, 1);
  Blynk.virtualWrite(V11, "ℹ️ System initialized successfully");

  logInfo("System ready — entering monitoring loop");
  Serial.println("──────────────────────────────────────────");
}

// ─── Loop ────────────────────────────────────────────────────
void loop() {
  Blynk.run();
  blynkTimer.run();

  unsigned long now = millis();

  // ── 1. PIR Polling (10Hz) ────────────────────────────────
  if (now - lastPIRTime >= PIR_POLL_INTERVAL_MS) {
    lastPIRTime = now;
    int motion = digitalRead(PIR_PIN);

    if (motion == HIGH) {
      lastMotionTime = now;
      motionRecent   = true;
      if (sysState == STATE_ALERT || sysState == STATE_UNATTENDED_PENDING)
        clearAlert();
    }

    motionRecent = ((now - lastMotionTime) < getTimeoutMs());
  }

  // ── 2. Thermal Frame Read (2Hz) ──────────────────────────
  if (now - lastFrameTime >= MLX_FRAME_INTERVAL_MS) {
    lastFrameTime = now;

    if (mlxReady) {
      int result = mlx.getFrame(frame);
      if (result != 0) {
        // Non-critical read failure — log it but keep running
        logError("MLX frame read failed. Check I2C connection.");
      } else {
        for (int i = 0; i < NUM_ZONES; i++) {
          float avg = computeZoneAverage(i);
          updateZoneBuffer(zones[i], avg);
          evaluateZone(zones[i]);
        }
        stoveHot = anyZoneHot();
      }
    }
  }

  // ── 3. State Machine ─────────────────────────────────────
  if (!cookingOverride) {
    switch (sysState) {

      case STATE_MONITORING:
        digitalWrite(LED_PIN, LOW);
        if (stoveHot && !motionRecent) {
          if (unsafeStartTime == 0) {
            unsafeStartTime   = now;
            alertConfirmStart = now;
            sysState = STATE_UNATTENDED_PENDING;
            logInfo("Unsafe condition detected — confirming...");
          }
        } else {
          unsafeStartTime = 0;
        }
        break;

      case STATE_UNATTENDED_PENDING:
        digitalWrite(LED_PIN, ((now / 500) % 2 == 0) ? HIGH : LOW);
        if (motionRecent || !stoveHot) {
          sysState          = STATE_MONITORING;
          unsafeStartTime   = 0;
          alertConfirmStart = 0;
          digitalWrite(LED_PIN, LOW);
          logInfo("Unsafe condition cleared before alert");
          break;
        }
        if ((now - alertConfirmStart) >= ALERT_CONFIRM_DELAY_MS)
          enterAlert();
        break;

      case STATE_ALERT:
        if (!stoveHot) {
          logInfo("Stove cooled — auto-clearing alert");
          clearAlert();
        }
        break;
    }
  }

  // ── 4. Serial Debug (1Hz) ────────────────────────────────
  if (now - lastSerialTime >= SERIAL_PRINT_INTERVAL_MS) {
    lastSerialTime = now;
    const char* stateStr[] = {"MONITORING", "PENDING", "ALERT"};
    Serial.print("State=");      Serial.print(stateStr[sysState]);
    Serial.print(" | Hot=");     Serial.print(stoveHot ? "YES" : "NO");
    Serial.print(" | Motion=");  Serial.print(motionRecent ? "YES" : "NO");
    Serial.print(" | Override="); Serial.print(cookingOverride ? "ON" : "OFF");
    Serial.print(" | Timeout="); Serial.print(unattendedTimeoutMinutes); Serial.print("min");
    unsigned long elapsed = (now - lastMotionTime) / 1000;
    Serial.print(" | NoMotion="); Serial.print(elapsed); Serial.println("s");

    const char* zoneNames[] = {"TL", "TR", "BL", "BR"};
    for (int i = 0; i < NUM_ZONES; i++) {
      Serial.print("  Zone["); Serial.print(zoneNames[i]); Serial.print("]");
      Serial.print(" avg="); Serial.print(zones[i].currentAvg, 1); Serial.print("C");
      Serial.print(" var="); Serial.print(zones[i].variance, 2);
      Serial.print(" hot="); Serial.print(zones[i].isHot ? "Y" : "N");
      Serial.print(" active="); Serial.println(zones[i].isActive ? "Y" : "N");
    }
    Serial.println("──────────────────────────────────────────");
  }
}
