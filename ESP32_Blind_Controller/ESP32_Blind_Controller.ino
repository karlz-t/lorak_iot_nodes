#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <WiFiManager.h>
#include <Preferences.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <time.h>

/////////////////////////////////////////////////
// GLOBAL VARIABLES
/////////////////////////////////////////////////
Preferences prefs;
AsyncWebServer server(80);

/////////////////////////////////////////////////
// MOTOR PINS
/////////////////////////////////////////////////
#define MOTOR_IN1 27
#define MOTOR_IN2 26

/////////////////////////////////////////////////
// LIMIT SWITCHES PINS
/////////////////////////////////////////////////
#define TOP_LIMIT_PIN 33
#define BOTTOM_LIMIT_PIN 32

enum BlindState {
  STATE_OPEN,
  STATE_CLOSED,
  STATE_OPENING,
  STATE_CLOSING,
  STATE_STOPPED
};

enum OperatingMode {
  MODE_MANUAL,
  MODE_AUTO
};

struct Schedule {
  int hour;
  int minute;
  char action[10];
};

const int MAX_SCHEDULES = 10;
Schedule schedules[MAX_SCHEDULES];
int scheduleCount = 0;

BlindState currentState = STATE_STOPPED;
OperatingMode currentMode = MODE_MANUAL;

bool topLimit = false;
bool bottomLimit = false;

bool sunAutomation = false;

bool clockReady = false;

String sunriseTime = "--:--";
String sunsetTime = "--:--";

float latitude = 0;
float longitude = 0;

unsigned long lastSunFetch = 0;
unsigned long lastScheduleCheck = 0;

unsigned long lastTimeCheck = 0;

int lastScheduleMinute = -1;

String lastSunriseDay = "";
String lastSunsetDay = "";

/////////////////////////////////////////////////
// SAVE SETTINGS
/////////////////////////////////////////////////
void saveSettings() {
  prefs.putInt("mode", currentMode);
  prefs.putBool("sunAuto", sunAutomation);

  prefs.putFloat("lat", latitude);
  prefs.putFloat("lng", longitude);

  prefs.putBytes(
    "sched",
    schedules,
    sizeof(schedules));

  prefs.putInt("schedCnt", scheduleCount);
}

/////////////////////////////////////////////////
// LOAD SETTINGS
/////////////////////////////////////////////////
void loadSettings() {
  currentMode =
    (OperatingMode)prefs.getInt("mode", MODE_MANUAL);

  sunAutomation =
    prefs.getBool("sunAuto", false);

  latitude =
    prefs.getFloat("lat", 0);

  longitude =
    prefs.getFloat("lng", 0);

  scheduleCount = prefs.getInt("schedCnt", 0);

  if (scheduleCount < 0 || scheduleCount > MAX_SCHEDULES)
    scheduleCount = 0;

  if (prefs.isKey("sched")) {
    prefs.getBytes(
      "sched",
      schedules,
      sizeof(schedules));
  }
}

/////////////////////////////////////////////////
// MOTOR FUNCTIONS
/////////////////////////////////////////////////
void stopMotor() {
  digitalWrite(MOTOR_IN1, LOW);
  digitalWrite(MOTOR_IN2, LOW);

  currentState = STATE_STOPPED;
}

void openBlind() {
  stopMotor();
  delay(50);
  if (topLimit) {
    currentState = STATE_OPEN;
    return;
  }

  digitalWrite(MOTOR_IN1, HIGH);
  digitalWrite(MOTOR_IN2, LOW);

  currentState = STATE_OPENING;
}

void closeBlind() {
  stopMotor();
  delay(50);
  if (bottomLimit) {
    currentState = STATE_CLOSED;
    return;
  }

  digitalWrite(MOTOR_IN1, LOW);
  digitalWrite(MOTOR_IN2, HIGH);

  currentState = STATE_CLOSING;
}

/////////////////////////////////////////////////
// LIMIT SWITCHES READINGS
/////////////////////////////////////////////////
void readLimits() {
  topLimit = !digitalRead(TOP_LIMIT_PIN);
  bottomLimit = !digitalRead(BOTTOM_LIMIT_PIN);

  if (currentState == STATE_OPENING && topLimit) {
    stopMotor();
    currentState = STATE_OPEN;
  }

  if (currentState == STATE_CLOSING && bottomLimit) {
    stopMotor();
    currentState = STATE_CLOSED;
  }
}

/////////////////////////////////////////////////
// SUN TIMES
/////////////////////////////////////////////////
String convertTo24Hour(String apiTime) {

  int hour, minute, second;
  char ampm[3];

  sscanf(apiTime.c_str(),
         "%d:%d:%d %2s",
         &hour,
         &minute,
         &second,
         ampm);

  String period = String(ampm);

  if (period == "PM" && hour != 12)
    hour += 12;

  if (period == "AM" && hour == 12)
    hour = 0;

  char buffer[6];
  sprintf(buffer, "%02d:%02d", hour, minute);

  return String(buffer);
}

void fetchSunTimes() {

  if (latitude == 0 && longitude == 0)
    return;

  HTTPClient http;

  String url =
    "https://api.sunrisesunset.io/json?lat=" + String(latitude, 6) + "&lng=" + String(longitude, 6);

  http.begin(url);

  int code = http.GET();

  if (code != 200) {
    http.end();
    return;
  }

  if (code == 200) {

    DynamicJsonDocument doc(2048);

    String payload = http.getString();

    DeserializationError err =
      deserializeJson(doc, payload);

    if (!err) {

      sunriseTime =
        convertTo24Hour(
          doc["results"]["sunrise"].as<String>());

      sunsetTime =
        convertTo24Hour(
          doc["results"]["sunset"].as<String>());
    }
  }
  Serial.println("Sunrise: " + sunriseTime);
  Serial.println("Sunset : " + sunsetTime);

  http.end();
}

void setup() {
  Serial.begin(115200);

  prefs.begin("blindctrl", false);

  loadSettings();

  pinMode(MOTOR_IN1, OUTPUT);
  pinMode(MOTOR_IN2, OUTPUT);

  stopMotor();

  pinMode(TOP_LIMIT_PIN, INPUT_PULLUP);
  pinMode(BOTTOM_LIMIT_PIN, INPUT_PULLUP);

  readLimits();

  if (topLimit)
    currentState = STATE_OPEN;
  else if (bottomLimit)
    currentState = STATE_CLOSED;
  else
    currentState = STATE_STOPPED;

  WiFiManager wm;

  bool connected = wm.autoConnect("Lorak-BlindController");

  if (!connected) {
    Serial.println("Failed to connect");
    ESP.restart();
  }

  configTime(
    3600,  // UTC+1
    0,
    "pool.ntp.org",
    "time.nist.gov");

  struct tm timeinfo;

  if (getLocalTime(&timeinfo, 5000)) {
    clockReady = true;
    fetchSunTimes();
    lastSunFetch = millis();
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
              request->send(
                LittleFS,
                "/index.html",
                "text/html");
            });

  server.on("/api/open", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              openBlind();

              request->send(200, "text/plain", "OK");
            });

  server.on("/api/close", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              closeBlind();

              request->send(200, "text/plain", "OK");
            });

  server.on("/api/stop", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              stopMotor();
              currentState = STATE_STOPPED;

              request->send(200, "text/plain", "OK");
            });

  server.on("/api/mode", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              if (request->hasParam("value")) {
                String value =
                  request->getParam("value")->value();

                if (value == "auto")
                  currentMode = MODE_AUTO;
                else
                  currentMode = MODE_MANUAL;

                saveSettings();
              }

              request->send(200, "text/plain", "OK");
            });

  server.on("/api/sunmode", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              if (request->hasParam("on")) {
                sunAutomation =
                  request->getParam("on")->value().toInt();

                saveSettings();
              }

              request->send(200, "text/plain", "OK");
            });

  server.on("/api/location", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              if (request->hasParam("lat"))
                latitude =
                  request->getParam("lat")->value().toFloat();

              if (request->hasParam("lng"))
                longitude =
                  request->getParam("lng")->value().toFloat();

              saveSettings();

              fetchSunTimes();

              if (sunriseTime != "--:--" && sunsetTime != "--:--") {
                lastSunFetch = millis();
              }

              request->send(200, "text/plain", "OK");
            });



  server.on("/api/state", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              DynamicJsonDocument doc(4096);

              switch (currentState) {

                case STATE_OPEN:
                  doc["state"] = "open";
                  break;

                case STATE_CLOSED:
                  doc["state"] = "closed";
                  break;

                case STATE_OPENING:
                  doc["state"] = "opening";
                  break;

                case STATE_CLOSING:
                  doc["state"] = "closing";
                  break;

                default:
                  doc["state"] = "stopped";
                  break;
              }

              doc["mode"] =
                currentMode == MODE_AUTO ? "auto" : "manual";

              doc["topLimit"] =
                digitalRead(TOP_LIMIT_PIN) == LOW;

              doc["bottomLimit"] =
                digitalRead(BOTTOM_LIMIT_PIN) == LOW;

              doc["sunAutomation"] = sunAutomation;
              doc["sunrise"] = sunriseTime;
              doc["sunset"] = sunsetTime;
              doc["uptime"] = millis() / 1000;
              doc["latitude"] = latitude;
              doc["longitude"] = longitude;

              JsonArray arr = doc.createNestedArray("schedules");

              for (int i = 0; i < scheduleCount; i++) {

                JsonObject item = arr.createNestedObject();

                item["hour"] = schedules[i].hour;
                item["minute"] = schedules[i].minute;
                item["action"] = schedules[i].action;
              }

              String response;
              serializeJson(doc, response);

              request->send(200,
                            "application/json",
                            response);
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

              scheduleCount = 0;

              sunAutomation = false;

              sunriseTime = "--:--";
              sunsetTime = "--:--";

              latitude = 0;
              longitude = 0;

              WiFiManager wm;
              wm.resetSettings();

              request->send(200, "text/plain", "Factory reset");

              delay(1000);
              ESP.restart();
            });

  server.on(
    "/api/schedules",
    AsyncWebRequestMethod::HTTP_POST,

    [](AsyncWebServerRequest *request) {
      // nothing here
    },

    NULL,

    [](AsyncWebServerRequest *request,
       uint8_t *data,
       size_t len,
       size_t index,
       size_t total) {
      DynamicJsonDocument doc(2048);

      DeserializationError err =
        deserializeJson(doc, data, len);

      if (err) {
        request->send(400, "text/plain", "Invalid JSON");
        return;
      }

      JsonArray arr = doc["schedules"];

      scheduleCount = 0;

      for (JsonObject item : arr) {

        if (scheduleCount >= MAX_SCHEDULES)
          break;

        schedules[scheduleCount].hour =
          item["hour"];

        schedules[scheduleCount].minute =
          item["minute"];

        strncpy(
          schedules[scheduleCount].action,
          item["action"] | "",
          sizeof(schedules[scheduleCount].action) - 1);

        schedules[scheduleCount].action[sizeof(schedules[scheduleCount].action) - 1] = '\0';

        scheduleCount++;
      }

      saveSettings();

      request->send(200, "text/plain", "OK");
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

  readLimits();

  ////////////////////////////////////////////////////////
  // CHECK CLOCK EVERY MINUTE
  ////////////////////////////////////////////////////////

  if (millis() - lastTimeCheck > 60000) {

    lastTimeCheck = millis();

    struct tm testTime;

    if (getLocalTime(&testTime, 1000)) {

      if (!clockReady) {

        clockReady = true;

        Serial.println("Clock synchronized");

        fetchSunTimes();
        if (sunriseTime != "--:--" && sunsetTime != "--:--") {
          lastSunFetch = millis();
        }
      }
    } else {

      if (clockReady)
        Serial.println("Clock lost");

      clockReady = false;
    }
  }

  ////////////////////////////////////////////////////////
  // DAILY SUN UPDATE
  ////////////////////////////////////////////////////////

  if (clockReady && millis() - lastSunFetch > 86400000UL) {

    fetchSunTimes();
    lastSunFetch = millis();
  }

  ////////////////////////////////////////////////////////
  // NO CLOCK = MANUAL MODE ONLY
  ////////////////////////////////////////////////////////

  if (!clockReady)
    return;

  ////////////////////////////////////////////////////////
  // GET CURRENT TIME
  ////////////////////////////////////////////////////////

  struct tm timeinfo;

  if (!getLocalTime(&timeinfo, 100))
    return;

  char now[6];

  sprintf(now,
          "%02d:%02d",
          timeinfo.tm_hour,
          timeinfo.tm_min);

  ////////////////////////////////////////////////////////
  // SUN AUTOMATION
  ////////////////////////////////////////////////////////

  if (currentMode == MODE_AUTO && sunAutomation) {

    String today = String(time(nullptr) / 86400);

    if (strcmp(now, sunriseTime.c_str()) == 0 && lastSunriseDay != today) {

      openBlind();
      lastSunriseDay = today;
    }

    if (strcmp(now, sunsetTime.c_str()) == 0 && lastSunsetDay != today) {

      closeBlind();
      lastSunsetDay = today;
    }
  }

  ////////////////////////////////////////////////////////
  // SCHEDULES
  ////////////////////////////////////////////////////////

  if (millis() - lastScheduleCheck > 1000) {

    lastScheduleCheck = millis();

    int currentHour = timeinfo.tm_hour;
    int currentMinute = timeinfo.tm_min;

    int currentKey =
      currentHour * 60 + currentMinute;

    if (currentKey != lastScheduleMinute) {

      lastScheduleMinute = currentKey;

      if (currentMode == MODE_AUTO) {

        for (int i = 0; i < scheduleCount; i++) {

          if (schedules[i].hour == currentHour && schedules[i].minute == currentMinute) {

            if (strcmp(schedules[i].action, "open") == 0)
              openBlind();

            else if (strcmp(schedules[i].action, "close") == 0)
              closeBlind();
          }
        }
      }
    }
  }
}