#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <DNSServer.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecureBearSSL.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <time.h>

#define RELAY_PIN 5      // GPIO5 (D1 on NodeMCU ESP8266)
#define RESET_BTN_PIN 0  // GPIO0 (FLASH button - hold 3s to reset WiFi/login)

const char* BASE_URL = "https://plant-pal-be.vercel.app";
const char* AP_SSID  = "PlantPal-Setup";
const char* CONFIG_PATH = "/config.json";
const unsigned long POLL_INTERVAL_MS = 5000;
const unsigned long HEARTBEAT_INTERVAL_MS = 30000;

struct Config {
  String ssid;
  String wifiPass;
  String email;
  String password;
  String nickname;
  String token;
  String plantId;
};

struct PlantOption {
  String id;
  String name;
  String nickname;
};

Config cfg;
DNSServer dnsServer;
ESP8266WebServer server(80);

const int PLANTS_PAGE_SIZE = 5;

bool portalActive = false;
int setupStep = 1; // 1 = WiFi, 2 = Login, 3 = Choose Plant
String portalError = "";
PlantOption plantOptions[PLANTS_PAGE_SIZE];
int plantCount = 0;
int plantPage = 0;
bool hasMorePlants = false;

unsigned long lastPollMs = 0;
unsigned long lastHeartbeatMs = 0;
time_t lastLocalWaterEpoch = 0;

void relayOn() {
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);
}

void relayOff() {
  // High-impedance INPUT lets 5V active-LOW relays turn off cleanly on 3.3V boards
  pinMode(RELAY_PIN, INPUT);
}

String urlEncode(const String& str) {
  String encoded = "";
  char buf[4];
  for (size_t i = 0; i < str.length(); i++) {
    char c = str.charAt(i);
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      encoded += c;
    } else if (c == ' ') {
      encoded += "%20";
    } else {
      snprintf(buf, sizeof(buf), "%%%02X", (unsigned char)c);
      encoded += buf;
    }
  }
  return encoded;
}

String htmlEscape(const String& str) {
  String out = str;
  out.replace("&", "&amp;");
  out.replace("<", "&lt;");
  out.replace(">", "&gt;");
  out.replace("\"", "&quot;");
  return out;
}

bool loadConfig() {
  if (!LittleFS.exists(CONFIG_PATH)) return false;
  File f = LittleFS.open(CONFIG_PATH, "r");
  if (!f) return false;

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err) return false;

  cfg.ssid     = doc["ssid"]     | "";
  cfg.wifiPass = doc["wifiPass"] | "";
  cfg.email    = doc["email"]    | "";
  cfg.password = doc["password"] | "";
  cfg.nickname = doc["nickname"] | "";
  cfg.token    = doc["token"]    | "";
  cfg.plantId  = doc["plantId"]  | "";

  return cfg.ssid.length() > 0 && cfg.token.length() > 0 && cfg.plantId.length() > 0;
}

bool saveConfig() {
  File f = LittleFS.open(CONFIG_PATH, "w");
  if (!f) return false;

  JsonDocument doc;
  doc["ssid"]     = cfg.ssid;
  doc["wifiPass"] = cfg.wifiPass;
  doc["email"]    = cfg.email;
  doc["password"] = cfg.password;
  doc["nickname"] = cfg.nickname;
  doc["token"]    = cfg.token;
  doc["plantId"]  = cfg.plantId;

  serializeJson(doc, f);
  f.close();
  return true;
}

void clearConfigAndReboot() {
  Serial.println("Clearing config and restarting setup portal...");
  LittleFS.remove(CONFIG_PATH);
  delay(500);
  ESP.restart();
}

void checkResetButton() {
  if (digitalRead(RESET_BTN_PIN) == LOW) {
    unsigned long pressedAt = millis();
    while (digitalRead(RESET_BTN_PIN) == LOW) {
      if (millis() - pressedAt >= 3000) {
        clearConfigAndReboot();
      }
      delay(50);
    }
  }
}

bool connectWiFi(const String& ssid, const String& pass) {
  WiFi.mode(portalActive ? WIFI_AP_STA : WIFI_STA);
  WiFi.begin(ssid.c_str(), pass.c_str());
  Serial.print("Connecting to WiFi");
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  return WiFi.status() == WL_CONNECTED;
}

bool signIn(String& errorOut) {
  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  client.setBufferSizes(2048, 1024);
  HTTPClient http;

  String signinUrl = String(BASE_URL) + "/auth/v1/signin";
  if (!http.begin(client, signinUrl)) {
    errorOut = "Failed to connect to Plant-Pal server";
    return false;
  }
  http.addHeader("Content-Type", "application/json");

  JsonDocument reqDoc;
  reqDoc["email"] = cfg.email;
  reqDoc["password"] = cfg.password;
  String reqBody;
  serializeJson(reqDoc, reqBody);

  int code = http.POST(reqBody);
  String payload = http.getString();
  http.end();

  JsonDocument resDoc;
  deserializeJson(resDoc, payload);

  if (code != 200 && code != 201) {
    errorOut = resDoc["message"] | ("Login failed (HTTP " + String(code) + ")");
    return false;
  }

  cfg.token = resDoc["access_token"] | "";
  if (cfg.token.length() == 0) {
    errorOut = "No access_token returned";
    return false;
  }
  return true;
}

bool fetchPlantsList(String& errorOut) {
  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  client.setBufferSizes(2048, 1024);
  HTTPClient http;

  int skip = plantPage * PLANTS_PAGE_SIZE;
  int fetchLimit = PLANTS_PAGE_SIZE + 1; // +1 to detect if next page exists
  String plantUrl = String(BASE_URL) + "/api/v1/plant?skip=" + String(skip) + "&limit=" + String(fetchLimit);
  if (!http.begin(client, plantUrl)) {
    errorOut = "Failed to connect to Plant-Pal server";
    return false;
  }
  http.addHeader("Authorization", "Bearer " + cfg.token);

  int code = http.GET();
  String payload = http.getString();
  http.end();

  JsonDocument doc;
  deserializeJson(doc, payload);

  if (code != 200) {
    errorOut = doc["message"] | ("Failed to load plants (HTTP " + String(code) + ")");
    return false;
  }

  plantCount = 0;
  hasMorePlants = false;
  JsonArray arr = doc["plants"].as<JsonArray>();
  for (JsonObject p : arr) {
    if (plantCount >= PLANTS_PAGE_SIZE) {
      hasMorePlants = true;
      break;
    }
    String id = p["_id"] | "";
    if (id.length() > 0) {
      plantOptions[plantCount].id       = id;
      plantOptions[plantCount].name     = p["name"]     | "Unnamed";
      plantOptions[plantCount].nickname = p["nickname"] | "";
      plantCount++;
    }
  }
  return true;
}

String renderSetupPage() {
  String page = R"rawliteral(<!DOCTYPE html>
<html>
<head>
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>Plant Pal Setup</title>
  <style>
    *{box-sizing:border-box}
    body{font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;min-height:100vh;margin:0;padding:24px 16px;background:linear-gradient(180deg,#E8F5E9 0%,#FFFFFF 40%,#FAFAFA 100%);color:#212121;display:flex;align-items:center;justify-content:center}
    .wrap{width:100%;max-width:410px}
    .brand{text-align:center;margin-bottom:22px}
    .logo{width:76px;height:76px;margin:0 auto 12px;border-radius:22px;background:linear-gradient(135deg,#66BB6A,#43A047);box-shadow:0 8px 20px rgba(76,175,80,.28);display:flex;align-items:center;justify-content:center}
    .brand h1{margin:0;font-size:26px;font-weight:700;color:#2E7D32;letter-spacing:-.3px}
    .brand p{margin:4px 0 0;font-size:14px;color:#757575}
    .step-hdr{text-align:center;margin-bottom:14px}
    .step-badge{display:inline-block;padding:5px 12px;border-radius:999px;background:#E8F5E9;color:#2E7D32;font-size:12px;font-weight:700;margin-bottom:6px}
    .step-title{margin:0;font-size:16px;font-weight:600;color:#212121}
    .card{background:#fff;padding:22px;border-radius:20px;box-shadow:0 6px 24px rgba(0,0,0,.06);border:1px solid #F0F0F0}
    label.field-lbl{display:block;font-size:13px;font-weight:600;color:#616161;margin:14px 0 6px}
    label.field-lbl:first-of-type{margin-top:0}
    input[type=text],input[type=password],input[type=email]{width:100%;padding:14px 16px;border:1px solid #E0E0E0;border-radius:16px;font-size:15px;font-weight:500;color:#424242;background:#fff;outline:none;transition:border-color .2s,box-shadow .2s}
    input:focus{border:2px solid #43A047;padding:13px 15px;box-shadow:0 4px 10px rgba(165,214,167,.35)}
    .pw-wrap{position:relative}
    .pw-wrap input{padding-right:46px}
    .pw-wrap input:focus{padding-right:45px}
    .pw-eye{position:absolute;right:10px;top:50%;transform:translateY(-50%);width:32px;height:32px;margin:0;padding:0;border:0;border-radius:10px;background:transparent;box-shadow:none;color:#757575;display:flex;align-items:center;justify-content:center;cursor:pointer}
    .pw-eye:hover{background:#F5F5F5;color:#43A047}
    button.primary{width:100%;margin-top:20px;padding:15px;border:0;border-radius:16px;background:linear-gradient(135deg,#66BB6A,#43A047);color:#fff;font-size:16px;font-weight:600;cursor:pointer;box-shadow:0 6px 16px rgba(76,175,80,.3)}
    button.primary:active{transform:scale(.99)}
    button.primary:disabled{opacity:.7;cursor:wait}
    .err{padding:12px 14px;border-radius:14px;background:#FFEBEE;border:1px solid #EF9A9A;color:#C62828;margin-bottom:14px;font-size:13px;font-weight:500}
    .ok-pill{display:inline-block;padding:6px 12px;border-radius:999px;background:#E8F5E9;color:#2E7D32;font-size:12px;font-weight:600;margin-bottom:12px}
    .link{display:block;text-align:center;margin-top:14px;font-size:13px;font-weight:600;color:#43A047;text-decoration:none}
    .list-hdr{display:flex;align-items:center;justify-content:space-between;gap:10px;margin-bottom:12px}
    .list-hdr p{margin:0;font-size:14px;font-weight:600;color:#424242}
    .icon-btn{width:36px;height:36px;border-radius:12px;background:#E8F5E9;color:#2E7D32;display:inline-flex;align-items:center;justify-content:center;text-decoration:none;flex-shrink:0;transition:background .15s}
    .icon-btn:hover{background:#C8E6C9}
    .plant{display:flex;align-items:center;gap:12px;padding:13px 14px;border:1.5px solid #E0E0E0;border-radius:16px;margin-bottom:10px;cursor:pointer;background:#fff;transition:all .15s}
    .plant:has(input:checked){border-color:#43A047;background:#E8F5E9;box-shadow:0 3px 10px rgba(76,175,80,.15)}
    .plant input{accent-color:#43A047;width:18px;height:18px;margin:0}
    .plant b{font-size:15px;color:#212121;display:block}
    .plant small{font-size:12px;color:#757575}
    .pager{display:flex;align-items:center;justify-content:space-between;gap:8px;margin-top:6px}
    .pg-btn{padding:8px 14px;border-radius:12px;background:#F5F5F5;color:#424242;font-size:13px;font-weight:600;text-decoration:none}
    .pg-btn.off{opacity:.4;pointer-events:none}
    .pg-lbl{font-size:12px;font-weight:600;color:#757575}
  </style>
  <script>
    function togglePw(id, btn){
      var el = document.getElementById(id);
      var show = el.type === 'password';
      el.type = show ? 'text' : 'password';
      btn.style.color = show ? '#43A047' : '#757575';
    }
  </script>
</head>
<body>
  <div class="wrap">
    <div class="brand">
      <div class="logo">
        <svg width="38" height="38" viewBox="0 0 24 24" fill="none" stroke="#fff" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">
          <path d="M11 20A7 7 0 0 1 9.8 6.1C15.5 5 17 4.48 19 2c1 2 2 4.18 2 8 0 5.5-4.78 10-10 10Z"/>
          <path d="M2 21c0-3 1.85-5.36 5.08-6C9.5 14.52 12 13 13 12"/>
        </svg>
      </div>
      <h1>Plant Pal</h1>
      <p>Smart Pump Controller Setup</p>
    </div>
    <div class="step-hdr">
      <div class="step-badge">Step )rawliteral";

  page += String(setupStep) + " of 3</div>";
  if (setupStep == 1) {
    page += "<div class=\"step-title\">Connect the pot to your WiFi</div>";
  } else if (setupStep == 2) {
    page += "<div class=\"step-title\">Login to your PlantPal account</div>";
  } else {
    page += "<div class=\"step-title\">Choose the plant</div>";
  }
  page += "</div><div class=\"card\">";

  if (portalError.length() > 0) {
    page += "<div class=\"err\">" + htmlEscape(portalError) + "</div>";
  }

  const char* eyeSvg = "<svg width='18' height='18' viewBox='0 0 24 24' fill='none' stroke='currentColor' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'><path d='M1 12s4-8 11-8 11 8 11 8-4 8-11 8-11-8-11-8z'/><circle cx='12' cy='12' r='3'/></svg>";
  const char* refreshSvg = "<svg width='18' height='18' viewBox='0 0 24 24' fill='none' stroke='currentColor' stroke-width='2.2' stroke-linecap='round' stroke-linejoin='round'><polyline points='23 4 23 10 17 10'/><path d='M20.49 15a9 9 0 1 1-2.12-9.36L23 10'/></svg>";

  if (setupStep == 1) {
    page += R"rawliteral(
    <form method="POST" action="/wifi" onsubmit="var b=this.querySelector('button.primary');b.disabled=true;b.textContent='Connecting...';">
      <label class="field-lbl">WiFi Network (SSID)</label>
      <input type="text" name="ssid" required value=")rawliteral" + htmlEscape(cfg.ssid) + R"rawliteral(" placeholder="Enter WiFi name">
      <label class="field-lbl">WiFi Password</label>
      <div class="pw-wrap">
        <input id="wifiPw" type="password" name="wifiPass" placeholder="Enter WiFi password">
        <button type="button" class="pw-eye" onclick="togglePw('wifiPw',this)" aria-label="Show password">)rawliteral" + String(eyeSvg) + R"rawliteral(</button>
      </div>
      <button type="submit" class="primary">Connect WiFi</button>
    </form>)rawliteral";
  } else if (setupStep == 2) {
    page += "<div class=\"ok-pill\">WiFi: " + htmlEscape(cfg.ssid) + "</div>";
    page += R"rawliteral(
    <form method="POST" action="/login" onsubmit="var b=this.querySelector('button.primary');b.disabled=true;b.textContent='Signing in...';">
      <label class="field-lbl">Plant Pal Email</label>
      <input type="email" name="email" required value=")rawliteral" + htmlEscape(cfg.email) + R"rawliteral(" placeholder="you@example.com">
      <label class="field-lbl">Password</label>
      <div class="pw-wrap">
        <input id="acctPw" type="password" name="password" required placeholder="Enter your password">
        <button type="button" class="pw-eye" onclick="togglePw('acctPw',this)" aria-label="Show password">)rawliteral" + String(eyeSvg) + R"rawliteral(</button>
      </div>
      <button type="submit" class="primary">Sign In</button>
    </form>
    <a class="link" href="/back-wifi">Change WiFi Network</a>)rawliteral";
  } else {
    page += "<div class=\"list-hdr\"><p>Select which plant this pump waters:</p>";
    page += "<a class=\"icon-btn\" href=\"/refresh-plants\" onclick=\"this.style.opacity='.5';this.href='/refresh-plants?t='+Date.now();\" title=\"Refresh plants\" aria-label=\"Refresh plants\">" + String(refreshSvg) + "</a></div>";

    if (plantCount == 0) {
      page += "<p style='font-size:14px;color:#616161;margin:0 0 8px'>No active plants found on this page. Add a plant in the Plant Pal app first, then tap refresh.</p>";
      if (plantPage > 0) {
        page += "<div class=\"pager\"><a class=\"pg-btn\" href=\"/plants-prev\">&larr; Prev</a><span class=\"pg-lbl\">Page " + String(plantPage + 1) + "</span><span class=\"pg-btn off\">Next &rarr;</span></div>";
      }
      page += "<a class=\"link\" href=\"/back-login\">Use Another Account</a>";
    } else {
      page += "<form method=\"POST\" action=\"/select-plant\" onsubmit=\"var b=this.querySelector('button.primary');b.disabled=true;b.textContent='Saving...';\">";
      for (int i = 0; i < plantCount; i++) {
        page += "<label class=\"plant\">";
        page += "<input type=\"radio\" name=\"idx\" value=\"" + String(i) + "\"" + String(i == 0 ? " checked" : "") + ">";
        page += "<div><b>" + htmlEscape(plantOptions[i].name) + "</b>";
        if (plantOptions[i].nickname.length() > 0) {
          page += "<small>@" + htmlEscape(plantOptions[i].nickname) + "</small>";
        }
        page += "</div></label>";
      }
      if (plantPage > 0 || hasMorePlants) {
        page += "<div class=\"pager\">";
        page += (plantPage > 0) ? "<a class=\"pg-btn\" href=\"/plants-prev\">&larr; Prev</a>" : "<span class=\"pg-btn off\">&larr; Prev</span>";
        page += "<span class=\"pg-lbl\">Page " + String(plantPage + 1) + "</span>";
        page += hasMorePlants ? "<a class=\"pg-btn\" href=\"/plants-next\">Next &rarr;</a>" : "<span class=\"pg-btn off\">Next &rarr;</span>";
        page += "</div>";
      }
      page += "<button type=\"submit\" class=\"primary\">Save &amp; Start Pump</button></form>";
      page += "<a class=\"link\" href=\"/back-login\">Use Another Account</a>";
    }
  }

  page += "</div></div></body></html>";
  return page;
}

void handleRoot() {
  server.send(200, "text/html", renderSetupPage());
}

void handleWiFiStep() {
  portalError = "";
  cfg.ssid = server.arg("ssid");
  cfg.wifiPass = server.arg("wifiPass");
  cfg.ssid.trim();

  if (cfg.ssid.length() == 0) {
    portalError = "WiFi SSID is required";
    server.send(200, "text/html", renderSetupPage());
    return;
  }

  if (!connectWiFi(cfg.ssid, cfg.wifiPass)) {
    portalError = "Could not connect to \"" + cfg.ssid + "\". Make sure the password is right and use a 2.4 GHz WiFi network (5 GHz is not supported).";
    server.send(200, "text/html", renderSetupPage());
    return;
  }

  setupStep = 2;
  server.send(200, "text/html", renderSetupPage());
}

void handleLoginStep() {
  portalError = "";
  cfg.email = server.arg("email");
  cfg.password = server.arg("password");
  cfg.email.trim();

  String err;
  if (!signIn(err)) {
    portalError = err;
    server.send(200, "text/html", renderSetupPage());
    return;
  }

  plantPage = 0;
  if (!fetchPlantsList(err)) {
    portalError = err;
    server.send(200, "text/html", renderSetupPage());
    return;
  }

  setupStep = 3;
  server.send(200, "text/html", renderSetupPage());
}

void handleSelectPlant() {
  portalError = "";
  int idx = server.arg("idx").toInt();
  if (idx < 0 || idx >= plantCount) {
    portalError = "Please select a valid plant";
    server.send(200, "text/html", renderSetupPage());
    return;
  }

  cfg.plantId  = plantOptions[idx].id;
  cfg.nickname = plantOptions[idx].nickname;
  saveConfig();

  server.send(200, "text/html",
    "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'></head>"
    "<body style='font-family:-apple-system,sans-serif;min-height:100vh;margin:0;display:flex;align-items:center;justify-content:center;"
    "background:linear-gradient(180deg,#E8F5E9 0%,#FFFFFF 40%,#FAFAFA 100%);text-align:center;padding:24px'>"
    "<div style='background:#fff;padding:28px 24px;border-radius:20px;box-shadow:0 6px 24px rgba(0,0,0,.06);max-width:360px;width:100%'>"
    "<div style='width:56px;height:56px;margin:0 auto 12px;border-radius:16px;background:linear-gradient(135deg,#66BB6A,#43A047);color:#fff;font-size:28px;line-height:56px'>&#10003;</div>"
    "<h2 style='margin:0 0 8px;color:#2E7D32'>All Set!</h2>"
    "<p style='margin:0;color:#616161;font-size:14px'>Connected to <b>" + htmlEscape(plantOptions[idx].name) + "</b>. Starting pump controller...</p>"
    "</div></body></html>");
  delay(1500);
  ESP.restart();
}

void sendSetupHtml() {
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.send(200, "text/html", renderSetupPage());
}

void handleRefreshPlants() {
  portalError = "";
  setupStep = 3;
  plantPage = 0;
  String err;
  if (!fetchPlantsList(err)) {
    if (signIn(err) && fetchPlantsList(err)) {
      err = "";
    } else {
      portalError = err;
    }
  }
  sendSetupHtml();
}

void handlePlantsPrev() {
  portalError = "";
  if (plantPage > 0) plantPage--;
  String err;
  if (!fetchPlantsList(err)) {
    portalError = err;
  }
  server.send(200, "text/html", renderSetupPage());
}

void handlePlantsNext() {
  portalError = "";
  if (hasMorePlants) plantPage++;
  String err;
  if (!fetchPlantsList(err)) {
    portalError = err;
  }
  server.send(200, "text/html", renderSetupPage());
}

void handleBackWiFi() {
  portalError = "";
  setupStep = 1;
  server.send(200, "text/html", renderSetupPage());
}

void handleBackLogin() {
  portalError = "";
  setupStep = 2;
  server.send(200, "text/html", renderSetupPage());
}

void startCaptivePortal() {
  portalActive = true;
  setupStep = 1;
  portalError = "";

  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID);
  IPAddress apIP = WiFi.softAPIP();

  dnsServer.start(53, "*", apIP);
  server.on("/", HTTP_GET, handleRoot);
  server.on("/wifi", HTTP_POST, handleWiFiStep);
  server.on("/login", HTTP_POST, handleLoginStep);
  server.on("/select-plant", HTTP_POST, handleSelectPlant);
  server.on("/refresh-plants", HTTP_GET, handleRefreshPlants);
  server.on("/plants-prev", HTTP_GET, handlePlantsPrev);
  server.on("/plants-next", HTTP_GET, handlePlantsNext);
  server.on("/back-wifi", HTTP_GET, handleBackWiFi);
  server.on("/back-login", HTTP_GET, handleBackLogin);
  server.onNotFound(handleRoot);
  server.begin();

  Serial.print("Setup portal started. Connect to WiFi: ");
  Serial.print(AP_SSID);
  Serial.print(" -> http://");
  Serial.println(apIP);
}

void syncNTP() {
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
  Serial.print("Syncing NTP time");
  time_t now = time(nullptr);
  unsigned long start = millis();
  while (now < 1700000000 && millis() - start < 15000) {
    delay(500);
    Serial.print(".");
    now = time(nullptr);
  }
  Serial.println();
}

time_t parseIsoUtcToEpoch(const String& iso) {
  if (iso.length() < 19) return 0;
  struct tm t = {0};
  if (sscanf(iso.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d",
             &t.tm_year, &t.tm_mon, &t.tm_mday,
             &t.tm_hour, &t.tm_min, &t.tm_sec) != 6) {
    return 0;
  }
  t.tm_year -= 1900;
  t.tm_mon -= 1;
  return mktime(&t); // UTC because configTime(0, 0, ...) is set
}

String getUtcIsoNow() {
  time_t now = time(nullptr);
  struct tm* t = gmtime(&now);
  char buf[25];
  snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
           t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min, t->tm_sec);
  return String(buf);
}

bool clearWaterNow() {
  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  client.setBufferSizes(2048, 1024);
  HTTPClient http;

  String url = String(BASE_URL) + "/api/v1/water-now?plant_id=" + urlEncode(cfg.plantId);
  if (!http.begin(client, url)) return false;
  http.addHeader("Authorization", "Bearer " + cfg.token);

  int code = http.sendRequest("DELETE");
  http.end();
  Serial.printf("DELETE /api/v1/water-now -> HTTP %d\n", code);
  return code == 200;
}

void sendHeartbeat() {
  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  client.setBufferSizes(2048, 1024);
  HTTPClient http;

  String url = String(BASE_URL) + "/api/v1/pot-status";
  if (!http.begin(client, url)) return;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", "Bearer " + cfg.token);

  JsonDocument doc;
  doc["plant_id"] = cfg.plantId;
  String body;
  serializeJson(doc, body);

  int code = http.POST(body);
  http.end();
  Serial.printf("POST /api/v1/pot-status -> HTTP %d\n", code);
  if (code == 404) {
    Serial.println("Plant deleted on server, resetting setup...");
    clearConfigAndReboot();
  }
}

void logWatering(int durationSeconds) {
  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  client.setBufferSizes(2048, 1024);
  HTTPClient http;

  String url = String(BASE_URL) + "/api/v1/log-water";
  if (!http.begin(client, url)) return;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", "Bearer " + cfg.token);

  JsonDocument doc;
  doc["plant_id"] = cfg.plantId;
  doc["water"] = durationSeconds;
  doc["wateredAt"] = getUtcIsoNow();

  String body;
  serializeJson(doc, body);
  int code = http.POST(body);
  http.end();
  Serial.printf("POST /api/v1/log-water -> HTTP %d\n", code);
}

void runPumpForSeconds(int seconds) {
  if (seconds <= 0) return;
  if (seconds > 600) seconds = 600; // safety cap: 10 minutes

  Serial.printf("RELAY ON for %d seconds\n", seconds);
  relayOn();

  unsigned long targetMs = (unsigned long)seconds * 1000UL;
  unsigned long start = millis();
  while (millis() - start < targetMs) {
    checkResetButton();
    delay(100);
  }

  relayOff();
  Serial.println("RELAY OFF");
  time_t now = time(nullptr);
  if (now >= 1700000000) {
    lastLocalWaterEpoch = now;
  }
  logWatering(seconds);
}

void pollSchedule() {
  if (WiFi.status() != WL_CONNECTED) {
    connectWiFi(cfg.ssid, cfg.wifiPass);
    if (WiFi.status() != WL_CONNECTED) return;
  }

  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  client.setBufferSizes(2048, 1024);
  HTTPClient http;

  String url = (cfg.nickname.length() > 0)
    ? (String(BASE_URL) + "/api/v1/plant?nickname=" + urlEncode(cfg.nickname))
    : (String(BASE_URL) + "/api/v1/plant?limit=20");

  if (!http.begin(client, url)) return;
  http.addHeader("Authorization", "Bearer " + cfg.token);

  int code = http.GET();
  String payload = http.getString();
  http.end();

  if (code == 401) {
    Serial.println("Token rejected, signing in again...");
    String err;
    if (signIn(err)) {
      saveConfig();
    } else {
      Serial.println("Re-signin failed: " + err);
    }
    return;
  }

  if (code == 404) {
    Serial.println("Plant deleted on server, resetting setup...");
    clearConfigAndReboot();
  }

  if (code != 200) {
    Serial.printf("GET /api/v1/plant -> HTTP %d\n", code);
    return;
  }

  JsonDocument doc;
  if (deserializeJson(doc, payload)) {
    Serial.println("Failed to parse plant JSON");
    return;
  }

  JsonObject plant;
  if (cfg.nickname.length() > 0) {
    plant = doc["plant"];
  } else {
    for (JsonObject p : doc["plants"].as<JsonArray>()) {
      if (String(p["_id"] | "") == cfg.plantId) {
        plant = p;
        break;
      }
    }
  }
  if (plant.isNull()) {
    Serial.println("Plant not found in active plants, resetting setup...");
    clearConfigAndReboot();
  }

  String fetchedId = plant["_id"] | "";
  if (fetchedId.length() > 0) cfg.plantId = fetchedId;

  if (lastHeartbeatMs == 0 || millis() - lastHeartbeatMs >= HEARTBEAT_INTERVAL_MS) {
    lastHeartbeatMs = millis();
    sendHeartbeat();
  }

  bool waterNow = plant["waterNow"] | false;
  if (waterNow) {
    int manualSec = plant["waterNowDuration"] | (plant["waterDuration"] | 5);
    if (manualSec <= 0) manualSec = 5;
    if (clearWaterNow()) {
      runPumpForSeconds(manualSec);
    }
    return;
  }

  int waterIntervalDays = plant["waterInterval"] | 0; // 0 = Off, 1 = Daily, 2 = Every 2 days, 7 = Weekly
  if (waterIntervalDays <= 0) return;

  time_t nowEpoch = time(nullptr);
  if (nowEpoch < 1700000000) {
    syncNTP();
    return;
  }

  int waterDurationSec = plant["waterDuration"] | 5;
  if (waterDurationSec <= 0) waterDurationSec = 5;

  String wateredAt = plant["wateredAt"] | "";
  time_t lastEpoch = parseIsoUtcToEpoch(wateredAt);
  time_t effectiveLast = (lastLocalWaterEpoch > lastEpoch) ? lastLocalWaterEpoch : lastEpoch;
  long intervalSec = (long)waterIntervalDays * 86400L;

  if (effectiveLast == 0 || (nowEpoch - effectiveLast) >= intervalSec) {
    runPumpForSeconds(waterDurationSec);
  }
}

void setup() {
  Serial.begin(9600);
  pinMode(RESET_BTN_PIN, INPUT_PULLUP);
  relayOff();

  if (!LittleFS.begin()) {
    Serial.println("LittleFS mount failed, formatting...");
    LittleFS.format();
    LittleFS.begin();
  }

  if (!loadConfig()) {
    startCaptivePortal();
    return;
  }

  if (!connectWiFi(cfg.ssid, cfg.wifiPass)) {
    Serial.println("Saved WiFi failed, opening setup portal...");
    startCaptivePortal();
    return;
  }

  syncNTP();
  pollSchedule();
  lastPollMs = millis();
}

void loop() {
  checkResetButton();

  if (portalActive) {
    dnsServer.processNextRequest();
    server.handleClient();
    return;
  }

  if (millis() - lastPollMs >= POLL_INTERVAL_MS) {
    lastPollMs = millis();
    pollSchedule();
  }
}
