/*  STEP 1: Switches + LED PWM + Fades + OLED
    Goal: replicate your LED/SW behavior and add the OLED early as a learning tool.
    Notes:
      - Switch inputs are the same (to GND, internal pullups -> released=HIGH, pressed=LOW).
      - LED PWM + fade helpers match your original approach.
      - OLED wiring/pins and font usage match your working code style.
      - OLED wakes for 10 minutes when SW1 changes state (press OR release), then sleeps.
      - No DHT / ADS / FAN / TACH here (kept minimal to learn OLED + UI flow).
*/

#include <Arduino.h>
#include <SPI.h>
#include <U8g2lib.h>

// -------------------- USER-FACING KNOBS (safe to tweak) --------------------

// LED levels (0..255). 0=off, 255=full. (% ≈ value/2.55 → 25%≈64, 50%≈128, 75%≈191)
const int SW1_LED1_LEVEL = 50;
const int SW1_LED2_LEVEL = 100;
const int SW2_LEVEL = 10;
const int SW3_LEVEL = 90;
const int SW4_LEVEL = 150;
const int SW5_LEVEL = 255;

// Fade + PWM tuning (mirrors your tested setup)
const unsigned long FADE_TIME_MS_LED1 = 2000;
const unsigned long FADE_TIME_MS_LED2 = 2000;
const unsigned long FADE_TICK_MS      = 5;
const int PWM_FREQ_HZ                 = 200;   // you can try 500–1000 later
const uint8_t PWM_DEADBAND            = 2;     // treat tiny values as 0 to avoid shimmer

// OLED behavior
const uint16_t OLED_REFRESH_MS = 500;         // ~2 Hz screen refresh
const unsigned long OLED_WAKE_MS = 10UL * 60UL * 1000UL;  // wake window after SW1 edge (10 min)

// -------------------- Pins (same map as your project) --------------------
const int LED1_PIN = 25;           // LED output 1 (to MOSFET/driver IN)
const int LED2_PIN = 26;           // LED output 2
const bool INVERT  = false;        // true if your MOSFET board is LOW=ON

// Switches (to GND) — Released = HIGH (“ON” in your UI)  [SW1=4, SW2=19, SW3=13, SW4=14, SW5=27]
const int SW1_PIN = 4;
const int SW2_PIN = 19;
const int SW3_PIN = 13;
const int SW4_PIN = 14;
const int SW5_PIN = 27;

// -------------------- OLED (SSD1306 SPI 128x64) --------------------
// Wiring matches your original: SCLK=18, MOSI=23, CS=5, DC=15, RST=17
U8G2_SSD1306_128X64_NONAME_F_4W_HW_SPI u8g2(
  U8G2_R0,
  /* cs=*/ 5,
  /* dc=*/ 15,
  /* reset=*/ 17
);

// -------------------- LED fade state --------------------
float current1 = 0.0f, current2 = 0.0f;  // current applied (0..255 as float for smooth steps)
int   target1  = 0,    target2  = 0;     // desired targets (0..255)
unsigned long lastTick1Ms = 0, lastTick2Ms = 0;

// -------------------- OLED state --------------------
unsigned long lastOledMs = 0;
bool oledOn = false;
unsigned long oledWakeUntilMs = 0;

// -------------------- Helpers --------------------
// Same writePWM logic you’ve been using (deadband + invert option)
inline void writePWM(int pin, float lin) {
  int v = (int)(lin + 0.5f);
  if (v <= PWM_DEADBAND) v = 0;
  if (v > 255) v = 255;
  int out = INVERT ? (255 - v) : v;
  analogWrite(pin, out);
}

// Set PWM resolution/frequency exactly like your working code
inline void pwmInitPin(int pin, int freqHz) {
  analogWriteResolution(pin, 8);      // 8-bit (0..255)
  analogWriteFrequency(pin, freqHz);  // channel auto-assigned per pin by core
}

// Smooth, time-based fade toward target (identical feel to your main sketch)
void fadeTickSmooth(float &current, int target, unsigned long &lastTickMs,
                    unsigned long fadeTimeMs, unsigned long now, int outPin) {
  if (now - lastTickMs < FADE_TICK_MS) return;
  lastTickMs = now;
  if ((int)current == target) return;

  float diff  = (float)target - current;
  float adiff = fabsf(diff);
  if (adiff < 0.25f) { current = (float)target; writePWM(outPin, current); return; }

  unsigned long totalTicks = fadeTimeMs / FADE_TICK_MS;
  if (totalTicks == 0) totalTicks = 1;
  float step = adiff / (float)totalTicks;
  if (step < 0.25f) step = 0.25f;

  current += (diff > 0 ? +step : -step);
  if ((diff > 0 && current > target) || (diff < 0 && current < target))
    current = (float)target;

  writePWM(outPin, current);
}

// Tiny helper for UI text
inline const char* onOff(bool b) { return b ? "ON " : "OFF"; }

// OLED draw for STEP 1 (LEDs + switches only; mirrors your style)
void drawOLED_UI_Step1(
  bool s1, bool s2, bool s3, bool s4, bool s5,
  int current1, int current2
) {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_5x8_tf);

  u8g2.drawStr(0, 8, "STONE CABINET — STEP 1");

  // LED % line
  char ledLine[40];
  snprintf(ledLine, sizeof(ledLine), "LED1 %3d%%  | LED2 %3d%%",
           (current1 <= 0 ? 0 : (current1 * 100 + 127) / 255),
           (current2 <= 0 ? 0 : (current2 * 100 + 127) / 255));
  u8g2.drawStr(0, 16, ledLine);

  // Switch statuses (SW1 shows OFF when released=HIGH, matching your UI convention)
  char swLine1[32], swLine2[32];
  const char* sw1Text = s1 ? "OFF" : "ON";
  snprintf(swLine1, sizeof(swLine1), "SW1:%s SW2:%s SW3:%s",
           sw1Text, onOff(s2), onOff(s3));
  snprintf(swLine2, sizeof(swLine2), "SW4:%s SW5:%s",
           onOff(s4), onOff(s5));
  u8g2.drawStr(0, 24, swLine1);
  u8g2.drawStr(0, 32, swLine2);

  // Little hint row to remind learning goals
  u8g2.drawStr(0, 48, "Hold SW1 edges wake OLED 10m");
  u8g2.drawStr(0, 56, "SW2..SW5 choose LED1 (lowest)");

  u8g2.sendBuffer();
}

void setup() {
  // Serial is always handy for debugging
  Serial.begin(115200);
  Serial.println("STEP 1: Switches + LED PWM + OLED");

  // Switches (internal pull-ups; released=HIGH, pressed=LOW)
  pinMode(SW1_PIN, INPUT_PULLUP);
  pinMode(SW2_PIN, INPUT_PULLUP);
  pinMode(SW3_PIN, INPUT_PULLUP);
  pinMode(SW4_PIN, INPUT_PULLUP);
  pinMode(SW5_PIN, INPUT_PULLUP);

  // Free VSPI MISO so GPIO19 can be plain input (matches your original init)
  SPI.begin(/*SCLK=*/18, /*MISO=*/-1, /*MOSI=*/23, /*SS=*/-1);

  // LED PWM init (exact style used in your working code)
  pwmInitPin(LED1_PIN, PWM_FREQ_HZ);
  pwmInitPin(LED2_PIN, PWM_FREQ_HZ);
  writePWM(LED1_PIN, 0.0f);
  writePWM(LED2_PIN, 0.0f);
  lastTick1Ms = lastTick2Ms = millis();

  // OLED init + a quick splash
  u8g2.begin();
  u8g2.setContrast(255);
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_ncenB08_tr);
  u8g2.drawStr(0, 24, "OLED OK (STEP 1)!");
  u8g2.sendBuffer();
  delay(700);
  u8g2.clearBuffer(); u8g2.sendBuffer();

  // Sleep the OLED by default; wake on SW1 edge
  u8g2.setPowerSave(1);
  oledOn = false;
  oledWakeUntilMs = 0;
}

void loop() {
  const unsigned long now = millis();

  // Read switches (released=HIGH)
  bool s1 = (digitalRead(SW1_PIN) == HIGH);
  bool s2 = (digitalRead(SW2_PIN) == HIGH);
  bool s3 = (digitalRead(SW3_PIN) == HIGH);
  bool s4 = (digitalRead(SW4_PIN) == HIGH);
  bool s5 = (digitalRead(SW5_PIN) == HIGH);

  // Edge detect SW1 for OLED wake (press or release)
  static bool edgeInit = false;
  static bool prevS1 = true;
  if (!edgeInit) { prevS1 = s1; edgeInit = true; }
  const bool s1Changed = (s1 != prevS1);
  prevS1 = s1;

  if (s1Changed) {
    oledOn = true;
    oledWakeUntilMs = now + OLED_WAKE_MS;
    u8g2.setPowerSave(0);     // OLED on
    lastOledMs = 0;           // force immediate refresh
  }

  // LED2 follows SW1 (matches your behavior):
  target2 = s1 ? SW1_LED2_LEVEL : 0;

  // LED1: SW2..SW5 trump SW1 (lowest released wins); else SW1 level
  int lowest = 0;
  if (s2) lowest = (lowest==0) ? SW2_LEVEL : min(lowest, SW2_LEVEL);
  if (s3) lowest = (lowest==0) ? SW3_LEVEL : min(lowest, SW3_LEVEL);
  if (s4) lowest = (lowest==0) ? SW4_LEVEL : min(lowest, SW4_LEVEL);
  if (s5) lowest = (lowest==0) ? SW5_LEVEL : min(lowest, SW5_LEVEL);
  target1 = (lowest > 0) ? lowest : (s1 ? SW1_LED1_LEVEL : 0);

  // Non-blocking LED fades (identical feel to your main sketch)
  fadeTickSmooth(current1, target1, lastTick1Ms, FADE_TIME_MS_LED1, now, LED1_PIN);
  fadeTickSmooth(current2, target2, lastTick2Ms, FADE_TIME_MS_LED2, now, LED2_PIN);

  // OLED refresh (only while awake)
  if (oledOn) {
    if (now - lastOledMs >= OLED_REFRESH_MS) {
      lastOledMs = now;
      drawOLED_UI_Step1(
        s1, s2, s3, s4, s5,
        (int)current1, (int)current2
      );
    }
    // Auto-sleep after wake window
    if ((long)(oledWakeUntilMs - now) <= 0) {
      oledOn = false;
      u8g2.clearBuffer(); u8g2.sendBuffer();  // optional blank
      u8g2.setPowerSave(1);                   // OLED off
    }
  }

  // Small cooperative pause
  delay(1);
}
