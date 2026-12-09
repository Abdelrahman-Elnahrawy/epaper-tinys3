/* Electronic Bookmark - Wokwi WEB demo (Arduino)
 * Zero-install logic demo: open wokwi.com, paste this + wokwi/diagram.json.
 * Mirrors the ESP-IDF firmware logic but uses LEDs + Serial instead of e-paper
 * (Wokwi has no UC8151D e-paper part). Interval is a few seconds.
 */

#define PIN_LDR         4     // ADC pin for the photoresistor
#define PIN_LED_HAPPY   2
#define PIN_LED_CRY     15
#define PIN_LED_READING 5

#define WAKE_INTERVAL_MS   5000UL   // 5 s in demo (real firmware: 5 min)
#define CRY_THRESHOLD_WAKES 4       // cry after ~20 s of no reading in demo
#define LIGHT_THRESHOLD    1800

static uint32_t g_wake_count = 0;
static uint32_t g_last_read_wake = 0;

static void draw_shape(uint8_t idx) {
  Serial.print("> drawing shape #");
  Serial.print(idx);
  Serial.println(idx == 1 ? "  <-- CRY FACE" : "  <-- happy");
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("=== Electronic Bookmark (Wokwi web demo) ===");

  pinMode(PIN_LDR, INPUT);
  pinMode(PIN_LED_HAPPY, OUTPUT);
  pinMode(PIN_LED_CRY, OUTPUT);
  pinMode(PIN_LED_READING, OUTPUT);
  digitalWrite(PIN_LED_HAPPY, LOW);
  digitalWrite(PIN_LED_CRY, LOW);
  digitalWrite(PIN_LED_READING, LOW);
}

void loop() {
  static unsigned long last_wake = 0;
  if (millis() - last_wake < WAKE_INTERVAL_MS) return;
  last_wake = millis();

  g_wake_count++;
  int light = analogRead(PIN_LDR);
  Serial.printf("[wake=%u] ldr=%d\n", g_wake_count, light);

  if (light > LIGHT_THRESHOLD) {
    g_last_read_wake = g_wake_count;
    digitalWrite(PIN_LED_READING, HIGH);
    delay(200);
    digitalWrite(PIN_LED_READING, LOW);
    Serial.println("  reading detected -> timestamp updated");
  }

  uint8_t shape = 0;
  if ((g_wake_count - g_last_read_wake) > CRY_THRESHOLD_WAKES) {
    shape = 1;
  }

  draw_shape(shape);
  digitalWrite(PIN_LED_HAPPY, shape == 0);
  digitalWrite(PIN_LED_CRY, shape == 1);
}
