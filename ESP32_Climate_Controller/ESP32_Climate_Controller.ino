// ESP32 Environment Monitoring and Fan Control skeleton with reset endpoints
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <WiFiManager.h>
#include <DHT.h>

Preferences prefs;
AsyncWebServer server(80);

/////////////////////////////////////////////////
// DHT CONFIG
/////////////////////////////////////////////////
#define DHTTYPE DHT11
#define DHT_PIN 27

DHT dht(DHT_PIN, DHTTYPE);

/////////////////////////////////////////////////
// RELAY PIN
/////////////////////////////////////////////////
#define RELAY_PIN 33

/////////////////////////////////////////////////
// GLOBAL VARIABLES
/////////////////////////////////////////////////
float temperature = 0;
float humidity = 0;

bool sensorOk = false;

bool fanState = false;
bool previousFanState = false;

enum OperatingMode {
  MODE_MANUAL,
  MODE_AUTO
};

OperatingMode currentMode = MODE_AUTO;

float startTemperature = 30.0;
float stopTemperature = 28.0;

unsigned long previousSensorMillis = 0;

/////////////////////////////////////////////////
// SAVE SETTINGS
/////////////////////////////////////////////////
void saveSettings() {
  prefs.putBool("fan", fanState);
  prefs.putInt("mode", currentMode);
  prefs.putFloat("start", startTemperature);
  prefs.putFloat("stop", stopTemperature);
}

/////////////////////////////////////////////////
// LOAD SETTINGS
/////////////////////////////////////////////////
void loadSettings() {
  fanState = prefs.getBool("fan", false);
  currentMode = (OperatingMode)prefs.getInt("mode", MODE_AUTO);
  startTemperature = prefs.getFloat("start", 30);
  stopTemperature = prefs.getFloat("stop", 28);
}

/////////////////////////////////////////////////
// FAN RELAY
/////////////////////////////////////////////////
void updateRelay() {
  digitalWrite(RELAY_PIN, !fanState);
}

/////////////////////////////////////////////////
// DATA READINGS
/////////////////////////////////////////////////
void readSensor() {

  if (millis() - previousSensorMillis < 5000)
    return;

  previousSensorMillis = millis();

  float t = dht.readTemperature();
  float h = dht.readHumidity();

  if (isnan(t) || isnan(h)) {

    sensorOk = false;
    return;
  }

  temperature = t;
  humidity = h;

  sensorOk = true;
}

void setup() {
  Serial.begin(115200);

  prefs.begin("climatectrl", false);

  loadSettings();
  previousFanState = fanState;

  pinMode(RELAY_PIN, OUTPUT);

  dht.begin();
  delay(1000);

  previousSensorMillis = millis() - 5000;
  readSensor();

  updateRelay();

  WiFiManager wm;

  bool connected = wm.autoConnect("Lorak-TempController");

  if (!connected) {
    Serial.println("Failed to connect");
    ESP.restart();
  }

  if (!LittleFS.begin()) {
    Serial.println("LittleFS mount failed");
  } else {
    Serial.println("LittleFS mounted OK");
    File root = LittleFS.open("/");
    File file = root.openNextFile();

    while (file) {
      Serial.println(file.name());
      file = root.openNextFile();
    }
  }

  server.serveStatic("/", LittleFS, "/")
    .setDefaultFile("index.html");

  server.on("/", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              Serial.println("Root page requested");
              request->send(LittleFS, "/index.html", "text/html");
            });

  server.on("/api/fan", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              if (currentMode == MODE_MANUAL && request->hasParam("on")) {
                previousFanState = fanState;

                fanState =
                  request->getParam("on")->value().toInt();

                if (fanState != previousFanState) {
                  updateRelay();
                  saveSettings();
                }
              }

              request->send(200, "text/plain", "OK");
            });

  server.on("/api/mode", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              if (request->hasParam("value")) {
                String value =
                  request->getParam("value")->value();

                if (value == "manual")
                  currentMode = MODE_MANUAL;
                else
                  currentMode = MODE_AUTO;

                saveSettings();
              }

              request->send(200, "text/plain", "OK");
            });

  server.on("/api/thresholds", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              if (request->hasParam("start"))
                startTemperature =
                  request->getParam("start")->value().toFloat();

              if (request->hasParam("stop"))
                stopTemperature =
                  request->getParam("stop")->value().toFloat();

              saveSettings();

              request->send(200, "text/plain", "OK");
            });

  //////////////////////////////////////////////////////
  // OVERALL STATUS
  //////////////////////////////////////////////////////

  server.on("/api/state", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              String fanMode;

              switch (currentMode) {
                case MODE_MANUAL: fanMode = "manual"; break;
                case MODE_AUTO: fanMode = "auto"; break;
                default: break;
              }

              String json = "{";

              json += "\"temperature\":" + String(temperature);
              json += ",\"humidity\":" + String(humidity);
              json += ",\"sensorOk\":" + String(sensorOk ? "true" : "false");
              json += ",\"fan\":" + String(fanState ? "true" : "false");
              json += ",\"mode\":\"" + fanMode + "\"";
              json += ",\"startTemperature\":" + String(startTemperature);
              json += ",\"stopTemperature\":" + String(stopTemperature);
              json += ",\"uptime\":" + String(millis() / 1000);

              json += "}";

              request->send(200, "application/json", json);
            });

  ////////////////////////////////////////////////////////
  // WI-FI RESET
  ////////////////////////////////////////////////////////
  server.on("/api/resetwifi", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              WiFiManager wm;
              wm.resetSettings();

              request->send(200, "text/plain", "WiFi erased");

              delay(1000);
              ESP.restart();
            });

  ////////////////////////////////////////////////////////
  // FACTORY RESET
  ////////////////////////////////////////////////////////

  server.on("/api/factoryreset", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              prefs.clear();

              WiFiManager wm;
              wm.resetSettings();

              request->send(200, "text/plain", "Factory reset");

              delay(1000);
              ESP.restart();
            });

  ////////////////////////////////////////////////////////
  // ERROR HANDLING
  ////////////////////////////////////////////////////////

  server.onNotFound([](AsyncWebServerRequest *request) {
    Serial.print("404: ");
    Serial.println(request->url());

    request->send(404, "text/plain", "404: " + request->url());
  });

  server.begin();
  Serial.println("Web server started");

  Serial.println();
  Serial.println("================================");
  Serial.println("ESP32 Room Controller Ready");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());
  Serial.println("================================");
}

void loop() {
  readSensor();

  if (currentMode == MODE_AUTO && sensorOk) {
    previousFanState = fanState;

    if (temperature >= startTemperature)
      fanState = true;

    if (temperature <= stopTemperature)
      fanState = false;

    if (fanState != previousFanState) {
      updateRelay();
      saveSettings();
    }
  }
}
