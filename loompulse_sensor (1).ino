/*
  LoomPulse loom sensor - ESP32 + SCT-013-030 clip-on current sensor
  ------------------------------------------------------------------
  Records when a loom stops and starts, with no wiring into the loom's controls:
  the sensor clips around ONE wire of the loom motor's power cable.

  What it writes to the same Firebase Realtime Database as the LoomPulse website:
    units/<UNIT>/stops/<id>    {loom, start, src:"sensor"}  when the loom stops
                               {end}                         added when it runs again
    units/<UNIT>/sensors/L<n>  {at, run, amps}               heartbeat every 60 s
  The operator still picks the reason on the phone; the sensor supplies the times.

  Parts (about Rs 500 a loom):
    - ESP32 DevKit board
    - SCT-013-030 current transformer (30 A, 1 V output, burden built in)
    - 2 x 10 kOhm resistors and 1 x 10 uF capacitor (bias the sensor at 1.65 V)
    - 3.5 mm jack socket, 5 V USB phone charger for power

  Wiring:
    3.3V --10k--+--10k-- GND        (+ 10 uF from the middle point to GND)
                |
                +---- one wire of the SCT-013 jack
    other wire of the SCT-013 jack ---- GPIO34 (ADC1)
    Clip the SCT-013 around ONE motor supply wire (not the whole cable).

  Setup:
    1. Arduino IDE > Boards Manager: install "esp32 by Espressif Systems".
    2. Fill in the settings below: WiFi, Firebase databaseURL, unit and loom number.
    3. Board: "ESP32 Dev Module". Upload.
    4. Open Serial Monitor at 115200 to see amps; set RUN_AMPS between the
       running and stopped readings of that loom.

  NOTE: written for the hackathon; it has not been compiled or run on hardware yet.
  It uses the database rules from README.md (no sign-in). For real use, add
  Firebase authentication and check the server's TLS certificate.
*/

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <time.h>
#include <sys/time.h>

// ---------- settings ----------
const char* WIFI_SSID     = "your-wifi";
const char* WIFI_PASSWORD = "your-password";
const char* DB_URL        = "https://loompulse-xxxx-default-rtdb.asia-southeast1.firebasedatabase.app"; // no slash at the end
const char* UNIT          = "mysuru-demo";   // same as ?unit= in the website link
const int   LOOM          = 1;               // loom number printed on its QR sticker

const int   SENSOR_PIN    = 34;
const float AMPS_PER_VOLT = 30.0;   // SCT-013-030: 1 V = 30 A
const float RUN_AMPS      = 0.8;    // above this the loom motor is running
const uint32_t STOP_AFTER_MS = 20000;  // must be below RUN_AMPS this long to count as a stop (shuttle pauses are shorter)
const uint32_t RUN_AFTER_MS  = 10000;  // must be above RUN_AMPS this long to count as running again
const uint32_t HEARTBEAT_MS  = 60000;

// ---------- state ----------
Preferences prefs;
bool running = true;          // debounced state
bool rawRun = true;           // last raw reading
uint32_t rawSince = 0;        // when the raw reading last changed
uint32_t lastBeat = 0;
float lastAmps = 0;
String openId = "";           // id of this loom's open stop, kept across reboots

// events wait here until they reach the database (survives WiFi drops, not power cuts)
struct Event { bool stop; uint64_t ms; String id; };
const int QMAX = 32;
Event queue[QMAX];
int qHead = 0, qLen = 0;

uint64_t nowMs() {
  struct timeval tv; gettimeofday(&tv, nullptr);
  return (uint64_t)tv.tv_sec * 1000ULL + tv.tv_usec / 1000;
}
bool clockOk() { return nowMs() > 1700000000000ULL; }   // NTP has set the clock

// RMS current over ~100 ms (5 cycles of 50 Hz mains)
float readAmps() {
  const int N = 2000;
  static uint16_t buf[N];
  uint32_t sum = 0;
  for (int i = 0; i < N; i++) { buf[i] = analogRead(SENSOR_PIN); sum += buf[i]; delayMicroseconds(40); }
  float mean = (float)sum / N, sq = 0;
  for (int i = 0; i < N; i++) { float d = buf[i] - mean; sq += d * d; }
  float vrms = sqrt(sq / N) * 3.3 / 4095.0;
  return vrms * AMPS_PER_VOLT;
}

int httpSend(const char* method, const String& path, const String& body) {
  if (WiFi.status() != WL_CONNECTED) return -1;
  WiFiClientSecure client; client.setInsecure();   // hackathon: no certificate check
  HTTPClient http;
  String url = String(DB_URL) + "/units/" + UNIT + "/" + path + ".json";
  if (!http.begin(client, url)) return -1;
  http.addHeader("Content-Type", "application/json");
  http.setTimeout(8000);
  int code = http.sendRequest(method, body);
  http.end();
  return code;
}

void push(bool stop, uint64_t ms, const String& id) {
  if (qLen == QMAX) { qHead = (qHead + 1) % QMAX; qLen--; Serial.println("queue full, dropped oldest event"); }
  queue[(qHead + qLen) % QMAX] = {stop, ms, id};
  qLen++;
}

void flush() {
  while (qLen > 0) {
    Event& e = queue[qHead];
    int code;
    if (e.stop) code = httpSend("PUT", "stops/" + e.id, "{\"loom\":" + String(LOOM) + ",\"start\":" + String((unsigned long long)e.ms) + ",\"src\":\"sensor\"}");
    else        code = httpSend("PATCH", "stops/" + e.id, "{\"end\":" + String((unsigned long long)e.ms) + "}");
    if (code != 200) { Serial.printf("send failed (%d), will retry\n", code); return; }
    Serial.printf("sent %s %s\n", e.stop ? "STOP" : "RUN", e.id.c_str());
    qHead = (qHead + 1) % QMAX; qLen--;
  }
}

void heartbeat() {
  String body = "{\"at\":{\".sv\":\"timestamp\"},\"run\":" + String(running ? "true" : "false") + ",\"amps\":" + String(lastAmps, 2) + "}";
  int code = httpSend("PUT", "sensors/L" + String(LOOM), body);
  Serial.printf("heartbeat %.2f A %s (%d)\n", lastAmps, running ? "running" : "stopped", code);
}

void connectWifi() {
  if (WiFi.status() == WL_CONNECTED) return;
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  uint32_t t = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t < 15000) delay(250);
  Serial.println(WiFi.status() == WL_CONNECTED ? "WiFi connected" : "WiFi not available, will retry");
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_BUILTIN, OUTPUT);
  analogReadResolution(12);
  analogSetPinAttenuation(SENSOR_PIN, ADC_11db);
  prefs.begin("loompulse", false);
  openId = prefs.getString("openId", "");
  connectWifi();
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  uint32_t t = millis();
  while (!clockOk() && millis() - t < 20000) delay(200);
  lastAmps = readAmps();
  running = rawRun = lastAmps >= RUN_AMPS;
  rawSince = millis();
  // stop left open before a reboot or power cut: close it now if the loom is running
  if (openId.length() && running && clockOk()) { push(false, nowMs(), openId); openId = ""; prefs.putString("openId", ""); }
  if (!openId.length() && !running && clockOk()) {   // started up with the loom stopped
    openId = "e" + String(LOOM) + "_" + String((unsigned long long)nowMs());
    prefs.putString("openId", openId); push(true, nowMs(), openId);
  }
  flush(); heartbeat(); lastBeat = millis();
}

void loop() {
  lastAmps = readAmps();
  bool r = lastAmps >= RUN_AMPS;
  if (r != rawRun) { rawRun = r; rawSince = millis(); }
  uint32_t held = millis() - rawSince;

  if (clockOk()) {
    if (running && !rawRun && held >= STOP_AFTER_MS) {          // loom stopped
      running = false;
      uint64_t at = nowMs() - held;                                 // time it actually stopped
      openId = "e" + String(LOOM) + "_" + String((unsigned long long)at);
      prefs.putString("openId", openId);
      push(true, at, openId);
      heartbeat(); lastBeat = millis();
    } else if (!running && rawRun && held >= RUN_AFTER_MS) {     // loom running again
      running = true;
      if (openId.length()) { push(false, nowMs() - held, openId); openId = ""; prefs.putString("openId", ""); }
      heartbeat(); lastBeat = millis();
    }
  }
  digitalWrite(LED_BUILTIN, running ? HIGH : LOW);

  connectWifi();
  flush();
  if (millis() - lastBeat >= HEARTBEAT_MS) { heartbeat(); lastBeat = millis(); }
  delay(400);
}
