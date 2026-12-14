// ESP32 Room Controller skeleton with reset endpoints
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <WiFiManager.h>

Preferences prefs;
AsyncWebServer server(80);

/////////////////////////////////////////////////
// RGB PINS
/////////////////////////////////////////////////

#define RED_PIN 16
#define GREEN_PIN 17
#define BLUE_PIN 18

/////////////////////////////////////////////////
// RELAYS
/////////////////////////////////////////////////

#define RELAY1_PIN 27
#define RELAY2_PIN 26
#define RELAY3_PIN 25
#define RELAY4_PIN 33

/////////////////////////////////////////////////
// RGB STATE
/////////////////////////////////////////////////

uint8_t redValue = 255;
uint8_t greenValue = 0;
uint8_t blueValue = 0;

bool rgbEnabled = false;

/////////////////////////////////////////////////
// RELAY STATE
/////////////////////////////////////////////////

bool relay1 = false;
bool relay2 = false;
bool relay3 = false;
bool relay4 = false;

/////////////////////////////////////////////////
// ANIMATION
/////////////////////////////////////////////////

enum AnimationMode {
  ANIM_NONE,
  ANIM_PULSE,
  ANIM_RAINBOW
};

AnimationMode currentAnimation = ANIM_NONE;

unsigned long previousMillis = 0;
int pulseBrightness = 255;
int pulseDirection = 1;

float rainbowHue = 0;

/////////////////////////////////////////////////
// SAVE SETTINGS
/////////////////////////////////////////////////

void saveSettings() {
  prefs.putUChar("r", redValue);
  prefs.putUChar("g", greenValue);
  prefs.putUChar("b", blueValue);

  prefs.putBool("rgb", rgbEnabled);

  prefs.putBool("relay1", relay1);
  prefs.putBool("relay2", relay2);
  prefs.putBool("relay3", relay3);
  prefs.putBool("relay4", relay4);

  prefs.putInt("anim", currentAnimation);
}

/////////////////////////////////////////////////
// LOAD SETTINGS
/////////////////////////////////////////////////

void loadSettings() {
  redValue = prefs.getUChar("r", 255);
  greenValue = prefs.getUChar("g", 0);
  blueValue = prefs.getUChar("b", 0);

  rgbEnabled = prefs.getBool("rgb", false);

  relay1 = prefs.getBool("relay1", false);
  relay2 = prefs.getBool("relay2", false);
  relay3 = prefs.getBool("relay3", false);
  relay4 = prefs.getBool("relay4", false);

  currentAnimation =
    (AnimationMode)prefs.getInt("anim", ANIM_NONE);
}

/////////////////////////////////////////////////
// APPLY RELAYS
/////////////////////////////////////////////////

void updateRelays() {
  digitalWrite(RELAY1_PIN, !relay1);
  digitalWrite(RELAY2_PIN, !relay2);
  digitalWrite(RELAY3_PIN, !relay3);
  digitalWrite(RELAY4_PIN, !relay4);
}

/////////////////////////////////////////////////
// RGB OUTPUT
/////////////////////////////////////////////////

void setRGB(uint8_t r, uint8_t g, uint8_t b) {
  if (!rgbEnabled) {
    ledcWrite(RED_PIN, 0);
    ledcWrite(GREEN_PIN, 0);
    ledcWrite(BLUE_PIN, 0);
    return;
  }

  ledcWrite(RED_PIN, r);
  ledcWrite(GREEN_PIN, g);
  ledcWrite(BLUE_PIN, b);
}

/////////////////////////////////////////////////
// HEX -> RGB
/////////////////////////////////////////////////

void setColorFromHex(String hex) {

  if (hex.length() != 6)
    return;

  long value = strtol(hex.c_str(), NULL, 16);

  redValue = (value >> 16) & 0xFF;
  greenValue = (value >> 8) & 0xFF;
  blueValue = value & 0xFF;

  currentAnimation = ANIM_NONE;

  setRGB(redValue, greenValue, blueValue);

  saveSettings();
}

/////////////////////////////////////////////////
// HSV -> RGB
/////////////////////////////////////////////////

void hsvToRgb(float h, float s, float v,
              uint8_t &r, uint8_t &g, uint8_t &b) {
  int i = int(h * 6);
  float f = h * 6 - i;
  float p = v * (1 - s);
  float q = v * (1 - f * s);
  float t = v * (1 - (1 - f) * s);

  switch (i % 6) {
    case 0:
      r = v * 255;
      g = t * 255;
      b = p * 255;
      break;
    case 1:
      r = q * 255;
      g = v * 255;
      b = p * 255;
      break;
    case 2:
      r = p * 255;
      g = v * 255;
      b = t * 255;
      break;
    case 3:
      r = p * 255;
      g = q * 255;
      b = v * 255;
      break;
    case 4:
      r = t * 255;
      g = p * 255;
      b = v * 255;
      break;
    case 5:
      r = v * 255;
      g = p * 255;
      b = q * 255;
      break;
  }
}

/////////////////////////////////////////////////
// ANIMATIONS
/////////////////////////////////////////////////

void runAnimations() {

  if (!rgbEnabled)
    return;

  if (millis() - previousMillis < 20)
    return;

  previousMillis = millis();

  switch (currentAnimation) {
    case ANIM_PULSE:
      {
        pulseBrightness += pulseDirection * 3;

        if (pulseBrightness >= 255) {
          pulseBrightness = 255;
          pulseDirection = -1;
        }

        if (pulseBrightness <= 30) {
          pulseBrightness = 30;
          pulseDirection = 1;
        }

        setRGB(
          (redValue * pulseBrightness) / 255,
          (greenValue * pulseBrightness) / 255,
          (blueValue * pulseBrightness) / 255);
        break;
      }

    case ANIM_RAINBOW:
      {
        rainbowHue += 0.005;

        if (rainbowHue > 1.0)
          rainbowHue = 0;

        uint8_t r, g, b;
        hsvToRgb(rainbowHue, 1, 1, r, g, b);
        setRGB(r, g, b);
        break;
      }

    default:
      break;
  }
}

/////////////////////////////////////////////////
// SETUP
/////////////////////////////////////////////////

void setup() {
  Serial.begin(115200);

  prefs.begin("roomctrl", false);

  loadSettings();

  pinMode(RELAY1_PIN, OUTPUT);
  pinMode(RELAY2_PIN, OUTPUT);
  pinMode(RELAY3_PIN, OUTPUT);
  pinMode(RELAY4_PIN, OUTPUT);

  pinMode(RED_PIN, OUTPUT);
  pinMode(GREEN_PIN, OUTPUT);
  pinMode(BLUE_PIN, OUTPUT);

  updateRelays();

  ledcAttach(RED_PIN, 5000, 8);
  ledcAttach(GREEN_PIN, 5000, 8);
  ledcAttach(BLUE_PIN, 5000, 8);

  setRGB(redValue, greenValue, blueValue);

  WiFiManager wm;

  bool connected = wm.autoConnect("RoomController");

  if (!connected) {
    Serial.println("Failed to connect");
    ESP.restart();
  }

  Serial.println();
  Serial.print("IP address: ");
  Serial.println(WiFi.localIP());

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

  server.on("/test", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              Serial.println("/test endpoint hit");
              request->send(200, "text/plain", "ESP32 OK");
            });

  //////////////////////////////////////////////////////
  // RGB COLOR
  //////////////////////////////////////////////////////

  server.on("/api/rgb", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              if (request->hasParam("hex")) {
                setColorFromHex(request->getParam("hex")->value());
              }

              request->send(200, "text/plain", "OK");
            });

  //////////////////////////////////////////////////////
  // RGB POWER
  //////////////////////////////////////////////////////

  server.on("/api/rgb/power", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              if (request->hasParam("on")) {
                rgbEnabled =
                  request->getParam("on")->value().toInt();

                setRGB(redValue, greenValue, blueValue);

                saveSettings();
              }

              request->send(200, "text/plain", "OK");
            });

  //////////////////////////////////////////////////////
  // ANIMATION
  //////////////////////////////////////////////////////

  server.on("/api/rgb/anim", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              if (request->hasParam("mode")) {
                String mode = request->getParam("mode")->value();

                if (mode == "pulse")
                  currentAnimation = ANIM_PULSE;

                else if (mode == "rainbow")
                  currentAnimation = ANIM_RAINBOW;

                else
                  currentAnimation = ANIM_NONE;

                saveSettings();
              }

              request->send(200, "text/plain", "OK");
            });

  //////////////////////////////////////////////////////
  // RELAYS
  //////////////////////////////////////////////////////

  server.on("/api/relay", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              if (request->hasParam("id") && request->hasParam("on")) {
                int id =
                  request->getParam("id")->value().toInt();

                bool state =
                  request->getParam("on")->value().toInt();

                switch (id) {
                  case 1: relay1 = state; break;
                  case 2: relay2 = state; break;
                  case 3: relay3 = state; break;
                  case 4: relay4 = state; break;
                }

                updateRelays();
                saveSettings();
              }

              request->send(200, "text/plain", "OK");
            });

  //////////////////////////////////////////////////////
  // OVERALL STATUS
  //////////////////////////////////////////////////////

  server.on("/api/state", AsyncWebRequestMethod::HTTP_GET,
            [](AsyncWebServerRequest *request) {
              String animation = "none";

              switch (currentAnimation) {
                case ANIM_PULSE: animation = "pulse"; break;
                case ANIM_RAINBOW: animation = "rainbow"; break;
                default: break;
              }

              char color[8];
              sprintf(color, "#%02X%02X%02X",
                      redValue,
                      greenValue,
                      blueValue);

              String json = "{";
              json += "\"rgbOn\":" + String(rgbEnabled ? "true" : "false");
              json += ",\"color\":\"" + String(color) + "\"";
              json += ",\"animation\":\"" + animation + "\"";
              json += ",\"relay1\":" + String(relay1 ? "true" : "false");
              json += ",\"relay2\":" + String(relay2 ? "true" : "false");
              json += ",\"relay3\":" + String(relay3 ? "true" : "false");
              json += ",\"relay4\":" + String(relay4 ? "true" : "false");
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
    request->send(404, "text/plain", "Not found");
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

/////////////////////////////////////////////////
// LOOP
/////////////////////////////////////////////////

void loop() {
  runAnimations();
}
