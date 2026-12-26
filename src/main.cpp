// PressToRevive
// A single physical button that wakes an HTPC over the network.
//
// Why this exists: the HTPC's firmware only offers Modern Standby (S0 Low
// Power Idle). S1/S2/S3 do not exist on that board, so no USB device on the
// machine is wake capable, so no keyboard, mouse or keypad can ever wake it.
// Wake-on-LAN does work. This is the physical button that fires it.
//
// Builds for both ESP8266 (NodeMCU, the board that is actually built) and
// ESP32. All the platform differences live in the compatibility section
// below, so the body of the program reads the same for either.
//
// Design rules this file obeys:
//   1. Nothing in loop() blocks. No delay(), no while-waiting, no
//      WiFi.waitForConnectResult(). A button press must be able to fire the
//      first packet within 200ms of the debounce settling, always.
//   2. WiFi state comes from event callbacks, not from polling WiFi.status()
//      in loop().
//   3. The LED is a pure output. Nothing in the send path reads it, and
//      nothing in the send path can fail because of it. Building with
//      LED_ENABLED 0, or simply not wiring an LED, changes nothing about
//      whether the HTPC wakes.
//   4. Event callbacks are not the place to do work. They only set flags.
//      All printing and all reconnect logic happens in loop().

#include <Arduino.h>

#if defined(ESP8266)
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#else
#include <WiFi.h>
#endif

#include <WiFiUdp.h>
#include <WakeOnLan.h>

#include "config.h"
#include "secrets.h"

#if OTA_ENABLED
#include <ArduinoOTA.h>
#endif

// The web interface and recovery AP are ESP8266 only. The ESP32 has different
// classes for both and is not the board in service, so it simply skips them.
#if defined(ESP8266) && WEB_ENABLED
#include <ESP8266HTTPUpdateServer.h>
#include <ESP8266WebServer.h>
#include <LittleFS.h>
#define WEB_ON 1
#else
#define WEB_ON 0
#endif

#if WEB_ON && RECOVERY_AP_ENABLED
#include <DNSServer.h>
#define AP_ON 1
#else
#define AP_ON 0
#endif

// ---------------------------------------------------------------------------
// Platform compatibility
//
// Three things differ between the two boards: how PWM is set up, how the
// radio is told not to sleep, and how WiFi events are subscribed to. Each is
// wrapped here once so the rest of the file never has to care.
// ---------------------------------------------------------------------------

#if defined(ESP8266)

// ESP8266 has no LEDC peripheral. analogWrite is software PWM on a timer.
#define PWM_BEGIN(pin, ch) pinMode((pin), OUTPUT)
#define PWM_SET(pin, ch, duty) analogWrite((pin), (duty))
#define WIFI_NO_SLEEP() WiFi.setSleepMode(WIFI_NONE_SLEEP)

#elif ESP_ARDUINO_VERSION_MAJOR >= 3

#define PWM_BEGIN(pin, ch) ledcAttach((pin), LED_PWM_FREQ_HZ, LED_PWM_RES_BITS)
#define PWM_SET(pin, ch, duty) ledcWrite((pin), (duty))
#define WIFI_NO_SLEEP() WiFi.setSleep(WIFI_PS_NONE)

#else

// ESP32 Arduino core 2.x. The LEDC calls changed shape in core 3.x, which is
// why this is guarded rather than written inline.
#define PWM_BEGIN(pin, ch)                                     \
  do {                                                         \
    ledcSetup((ch), LED_PWM_FREQ_HZ, LED_PWM_RES_BITS);        \
    ledcAttachPin((pin), (ch));                                \
  } while (0)
#define PWM_SET(pin, ch, duty) ledcWrite((ch), (duty))
#define WIFI_NO_SLEEP() WiFi.setSleep(WIFI_PS_NONE)

#endif

// ---------------------------------------------------------------------------
// Globals
// ---------------------------------------------------------------------------

static WiFiUDP udp;
static WakeOnLan wol(udp);

// Live WiFi credentials. These start as the ones compiled in from secrets.h
// and are replaced at boot if a set has been saved through the recovery
// portal, so changing your WiFi password never requires a rebuild.
static char wifiSsid[33] = WIFI_SSID;
static char wifiPass[65] = WIFI_PASSWORD;
static bool usingSavedCreds = false;

#if WEB_ON
static ESP8266WebServer webServer(WEB_PORT);
static ESP8266HTTPUpdateServer httpUpdater;
static bool webStarted = false;
static bool fsMounted = false;
#endif

#if AP_ON
static DNSServer dnsServer;
static bool apActive = false;
static uint32_t apStartedMs = 0;
#endif

// Written by the WiFi event callback, read by loop(). volatile so the
// compiler does not cache them in a register and miss the change.
static volatile bool wifiUp = false;
static volatile bool evtGotIp = false;
static volatile bool evtDisconnected = false;
static volatile uint8_t lastDisconnectReason = 0;

static uint32_t wifiBackoffMs = WIFI_BACKOFF_START_MS;
static uint32_t wifiRetryAt = 0;
static uint32_t wifiDownSince = 0;

// Set once if the static address has failed for long enough that we have
// given up on it and reverted to DHCP. Never reset without a reboot, so we do
// not flap between the two.
static bool staticDropped = false;

#if defined(ESP8266)
// These handler objects must stay alive for the subscription to stay alive.
// Letting them go out of scope silently unsubscribes the callback.
static WiFiEventHandler hGotIp;
static WiFiEventHandler hDisconnected;
#endif

#if OTA_ENABLED
static bool otaStarted = false;
#endif

// Button debounce state.
static int btnRaw = HIGH;
static int btnStable = HIGH;
static uint32_t btnLastChangeMs = 0;

// Lockout state. hasFiredOnce exists so that the very first press after boot
// is not swallowed by the lockout window (millis() starts at 0, so a naive
// "now - lastFire >= 3000" test is false for the first three seconds).
static bool hasFiredOnce = false;
static uint32_t lastFireMs = 0;

// Send burst state.
static bool burstActive = false;
static uint8_t burstSent = 0;
static uint32_t burstNextAt = 0;

// LED state. Only the flash needs memory. Everything else is computed fresh
// from millis() each pass, which is simpler and cannot drift out of step.
static uint32_t ledFlashUntil = 0;

static uint32_t lastStatusAt = 0;

// HTPC state, learned from the heartbeat broadcast.
#if HEARTBEAT_ENABLED
static WiFiUDP hbUdp;
static bool hbListening = false;
static bool heartbeatSeen = false;
static uint32_t lastHeartbeatMs = 0;
static bool pcWasUp = false;
static char hbBuf[64];
#endif

// A wake is "pending" from the moment the button is pressed until either the
// heartbeat comes back or we give up. Presses are ignored throughout.
static bool wakePending = false;
static uint32_t wakePendingUntil = 0;
static uint32_t wakeStartedMs = 0;

enum PcState : uint8_t { PC_UNKNOWN, PC_DOWN, PC_WAKING, PC_UP };

static PcState pcState(uint32_t now) {
#if HEARTBEAT_ENABLED
  if (heartbeatSeen && (now - lastHeartbeatMs) < HEARTBEAT_TIMEOUT_MS) {
    return PC_UP;
  }
  if (wakePending && (int32_t)(now - wakePendingUntil) < 0) return PC_WAKING;
  return PC_DOWN;
#else
  (void)now;
  return PC_UNKNOWN;
#endif
}

// ---------------------------------------------------------------------------
// LED
//
// Every function here is a dead end. They take state and drive pins. None of
// them return a status, none of them are called from the send path, and with
// LED_ENABLED 0 they all compile away to nothing.
// ---------------------------------------------------------------------------

static inline void ledWrite(uint8_t pin, uint8_t ch, uint8_t duty) {
#if LED_ENABLED
#if LED_ACTIVE_HIGH
  PWM_SET(pin, ch, duty);
#else
  PWM_SET(pin, ch, (uint8_t)(255 - duty));
#endif
#else
  (void)pin;
  (void)ch;
  (void)duty;
#endif
}

// Takes a colour as three channel levels, so call sites read as colours:
//   ledRGB(LED_COLOUR_READY);
static inline void ledRGB(uint8_t r, uint8_t g, uint8_t b) {
#if LED_SINGLE
  // One plain LED on the green pin: its brightness is the brightest channel.
  uint8_t v = r > g ? r : g;
  if (b > v) v = b;
  ledWrite(PIN_LED_GREEN, LED_PWM_CHANNEL_GREEN, v);
#else
  ledWrite(PIN_LED_RED, LED_PWM_CHANNEL_RED, r);
  ledWrite(PIN_LED_GREEN, LED_PWM_CHANNEL_GREEN, g);
  ledWrite(PIN_LED_BLUE, LED_PWM_CHANNEL_BLUE, b);
#endif
}

static void ledBegin() {
#if LED_ENABLED
#if defined(ESP8266)
  // Match the duty range the rest of the code assumes. Without this the
  // ESP8266 default range is 255 in current cores but has not always been,
  // so it is set explicitly rather than relied upon.
  analogWriteRange(255);
  analogWriteFreq(LED_PWM_FREQ_HZ);
#endif
#if !LED_SINGLE
  PWM_BEGIN(PIN_LED_RED, LED_PWM_CHANNEL_RED);
  PWM_BEGIN(PIN_LED_BLUE, LED_PWM_CHANNEL_BLUE);
#endif
  PWM_BEGIN(PIN_LED_GREEN, LED_PWM_CHANNEL_GREEN);
  ledRGB(LED_COLOUR_OFF);
#endif
}

// Stateless blink. Derived from millis() rather than from a toggle flag, so
// there is no phase state to get out of step and nothing to reset.
static inline bool blinkPhase(uint32_t now, uint32_t onMs, uint32_t offMs) {
  return (now % (onMs + offMs)) < onMs;
}

// Smooth breathe between two levels, also stateless.
//
// The squaring step matters. Eyes respond to brightness roughly
// logarithmically, so a straight linear ramp looks like it snaps on and then
// crawls. Squaring the triangle wave first makes the fade look even.
static uint8_t breathe(uint32_t now, uint32_t periodMs, uint8_t lo,
                       uint8_t hi) {
  const uint32_t half = periodMs / 2;
  const uint32_t phase = now % periodMs;
  const uint32_t tri = (phase < half) ? phase : (periodMs - phase);
  uint32_t v = (tri * 255) / half;  // 0..255 triangle
  v = (v * v) / 255;                // gamma
  return (uint8_t)(lo + ((uint32_t)(hi - lo) * v) / 255);
}

static void ledUpdate(uint32_t now) {
#if LED_ENABLED
  // 1. Press confirmation wins over everything while it is running.
  if ((int32_t)(now - ledFlashUntil) < 0) {
    ledRGB(LED_COLOUR_SENDING);
    return;
  }

  // 2. Recovery access point is up and waiting for you. Magenta breathe:
  //    neither red nor green, so it cannot be mistaken for either a fault or
  //    a normal state. It means "I need a human, and I have put up a network
  //    for you to reach me on".
#if AP_ON
  if (apActive) {
    const uint8_t v = breathe(now, LED_AP_PERIOD_MS, 8, 130);
    ledRGB(v, 0, v);
    return;
  }
#endif

  // 3. Off the network. The device knows nothing about anything and must not
  //    pretend otherwise. Fast red flash, deliberately hard and urgent so it
  //    does not read like the gentle red pulse below.
  if (!wifiUp) {
    if (blinkPhase(now, LED_BLINK_ON_MS, LED_BLINK_OFF_MS)) {
      ledRGB(LED_COLOUR_FAULT);
    } else {
      ledRGB(LED_COLOUR_OFF);
    }
    return;
  }

  // 3. On the network, so report what the HTPC is doing.
#if HEARTBEAT_ENABLED
  switch (pcState(now)) {
    case PC_UP:
      // Heard from recently. Solid green.
      ledRGB(LED_COLOUR_PC_UP);
      return;

    case PC_WAKING:
      // Wake sent, still silent. Flashing green, "working on it".
      if (blinkPhase(now, LED_WAKING_ON_MS, LED_WAKING_OFF_MS)) {
        ledRGB(LED_COLOUR_WAKING);
      } else {
        ledRGB(LED_COLOUR_OFF);
      }
      return;

    case PC_DOWN:
    default:
      // Silent. Slow dim red breathe, "press me". This is the state it sits
      // in all evening, so it is deliberately gentle.
      ledRGB(breathe(now, LED_PC_DOWN_PERIOD_MS, LED_PC_DOWN_RED_LO,
                     LED_PC_DOWN_RED_HI),
             0, 0);
      return;
  }
#else
  // No heartbeat compiled in, so the firmware genuinely does not know what
  // the HTPC is doing. Say only "button ready" rather than guess.
  ledRGB(LED_COLOUR_READY);
#endif
#else
  (void)now;
#endif
}

static inline void ledStartFlash(uint32_t now) {
#if LED_ENABLED
  ledFlashUntil = now + LED_FLASH_MS;
#else
  (void)now;
#endif
}

// ---------------------------------------------------------------------------
// Stored credentials
//
// The compiled-in SSID and password from secrets.h are the fallback. If a set
// has been saved through the recovery portal it wins, so the day your WiFi
// password changes you do not need a rebuild, a cable, or this repo.
// ---------------------------------------------------------------------------

static void credentialsLoad() {
#if WEB_ON
  fsMounted = LittleFS.begin();
  if (!fsMounted) {
    Serial.println("FS    mount failed, using compiled-in credentials");
    return;
  }
  if (!LittleFS.exists(WIFI_CFG_PATH)) {
    Serial.println("FS    no saved credentials, using compiled-in ones");
    return;
  }

  File f = LittleFS.open(WIFI_CFG_PATH, "r");
  if (!f) return;
  String s = f.readStringUntil('\n');
  String p = f.readStringUntil('\n');
  f.close();
  s.trim();
  p.trim();

  if (s.length() == 0 || s.length() >= sizeof(wifiSsid) ||
      p.length() >= sizeof(wifiPass)) {
    Serial.println("FS    saved credentials look wrong, ignoring them");
    return;
  }

  strncpy(wifiSsid, s.c_str(), sizeof(wifiSsid) - 1);
  wifiSsid[sizeof(wifiSsid) - 1] = '\0';
  strncpy(wifiPass, p.c_str(), sizeof(wifiPass) - 1);
  wifiPass[sizeof(wifiPass) - 1] = '\0';
  usingSavedCreds = true;
  Serial.printf("FS    using saved credentials, SSID %s\n", wifiSsid);
#endif
}

#if WEB_ON
static bool credentialsSave(const String& s, const String& p) {
  if (!fsMounted) return false;
  File f = LittleFS.open(WIFI_CFG_PATH, "w");
  if (!f) return false;
  f.println(s);
  f.println(p);
  f.close();
  return true;
}
#endif

// ---------------------------------------------------------------------------
// WiFi
// ---------------------------------------------------------------------------

// Both platforms end up calling these two. Set flags only. Do not print here,
// do not send here, do not touch the LED here.
static void wifiOnGotIp() {
  wifiUp = true;
  evtGotIp = true;
}

static void wifiOnDisconnected(uint8_t reason) {
  wifiUp = false;
  evtDisconnected = true;
  lastDisconnectReason = reason;
}

#if !defined(ESP8266)
static void onWiFiEvent(arduino_event_id_t event, arduino_event_info_t info) {
  switch (event) {
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
      wifiOnGotIp();
      break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
      wifiOnDisconnected(info.wifi_sta_disconnected.reason);
      break;
    default:
      break;
  }
}
#endif

static void wifiBegin() {
#if defined(ESP8266)
  hGotIp = WiFi.onStationModeGotIP(
      [](const WiFiEventStationModeGotIP&) { wifiOnGotIp(); });
  hDisconnected = WiFi.onStationModeDisconnected(
      [](const WiFiEventStationModeDisconnected& e) {
        wifiOnDisconnected((uint8_t)e.reason);
      });
#else
  WiFi.onEvent(onWiFiEvent);
#endif

  WiFi.mode(WIFI_STA);
  WiFi.setHostname(OTA_HOSTNAME);

#if USE_STATIC_IP
  // Must be called before begin(). Passing all zeros later reverts to DHCP,
  // which is what the fallback in wifiTick() does.
  if (!staticDropped) {
    IPAddress ip, gw, sn, d1, d2;
    // fromString returns false on a mistyped address; say so and use DHCP.
    if (ip.fromString(STATIC_IP_STR) && gw.fromString(STATIC_GATEWAY_STR) &&
        sn.fromString(STATIC_SUBNET_STR) && d1.fromString(STATIC_DNS1_STR) &&
        d2.fromString(STATIC_DNS2_STR)) {
      WiFi.config(ip, gw, sn, d1, d2);
    } else {
      Serial.println("WIFI  a [setup] address in platformio.ini is not a valid address, using DHCP");
    }
  }
#endif

  // The reconnect backoff below calls WiFi.begin() repeatedly. With persist
  // enabled, every one of those writes the credentials to flash. Over months
  // of a flaky access point that is real flash wear for no benefit, because
  // the credentials are compiled in anyway.
  WiFi.persistent(false);

  // Modem sleep parks the radio between beacons and costs tens of
  // milliseconds to wake. The device is mains powered, so there is nothing to
  // save and every reason for the first packet to leave immediately.
  WIFI_NO_SLEEP();

  WiFi.setAutoReconnect(true);
  WiFi.begin(wifiSsid, wifiPass);
}

// Non-blocking reconnect with backoff. Called every loop, does nothing until
// the backoff timer expires.
static void wifiTick(uint32_t now) {
  if (wifiUp) return;
  if ((int32_t)(now - wifiRetryAt) < 0) return;

#if USE_STATIC_IP
  // The static address is wrong the instant the subnet changes. Rather than
  // sit there failing forever, give up on it and let DHCP have a go.
  if (!staticDropped && wifiDownSince &&
      (now - wifiDownSince) >= STATIC_FALLBACK_MS) {
    staticDropped = true;
    WiFi.config(IPAddress(0, 0, 0, 0), IPAddress(0, 0, 0, 0), IPAddress(0, 0, 0, 0));
    Serial.printf("[%8lu] WIFI  static address failed for %us, falling back to DHCP\n",
                  (unsigned long)now, (unsigned)(STATIC_FALLBACK_MS / 1000));
  }
#endif

  Serial.printf("[%8lu] WIFI  retry, next backoff %lums\n",
                (unsigned long)now, (unsigned long)wifiBackoffMs);

  WiFi.disconnect();
  WiFi.begin(wifiSsid, wifiPass);

  wifiRetryAt = now + wifiBackoffMs;
  wifiBackoffMs *= 2;
  if (wifiBackoffMs > WIFI_BACKOFF_MAX_MS) wifiBackoffMs = WIFI_BACKOFF_MAX_MS;
}

// ---------------------------------------------------------------------------
// HTPC heartbeat listener
//
// Listens for the UDP broadcast sent by htpc/ptr_heartbeat.ps1. Entirely
// non-blocking: parsePacket() returns 0 immediately when there is nothing
// waiting, so this costs almost nothing per loop and can never stall a press.
// ---------------------------------------------------------------------------

#if HEARTBEAT_ENABLED

static void heartbeatBegin(uint32_t now) {
  if (hbListening) return;
  if (hbUdp.begin(HEARTBEAT_PORT)) {
    hbListening = true;
    Serial.printf("[%8lu] HTPC  listening for heartbeats on UDP %u\n",
                  (unsigned long)now, (unsigned)HEARTBEAT_PORT);
  } else {
    Serial.printf("[%8lu] HTPC  FAILED to open UDP %u\n", (unsigned long)now,
                  (unsigned)HEARTBEAT_PORT);
  }
}

static void heartbeatTick(uint32_t now) {
  if (!hbListening) return;

  for (int sz = hbUdp.parsePacket(); sz > 0; sz = hbUdp.parsePacket()) {
    int n = hbUdp.read(hbBuf, sizeof(hbBuf) - 1);
    if (n < 0) n = 0;
    hbBuf[n] = '\0';

    // Anything on this port that does not start with the magic string is
    // somebody else's broadcast traffic. Ignore it rather than trust it.
    if (strncmp(hbBuf, HEARTBEAT_MAGIC, strlen(HEARTBEAT_MAGIC)) != 0) continue;

    heartbeatSeen = true;
    lastHeartbeatMs = now;

    if (wakePending) {
      wakePending = false;
      Serial.printf("[%8lu] WAKE  confirmed. %lums from button press to HTPC alive\n",
                    (unsigned long)now, (unsigned long)(now - wakeStartedMs));
    }
  }
}

// Reports the up/down edge to serial so the log shows state changes rather
// than only the once-a-minute heartbeat line.
static void heartbeatReport(uint32_t now) {
  const bool up = (pcState(now) == PC_UP);

  if (up != pcWasUp) {
    pcWasUp = up;
    Serial.printf("[%8lu] HTPC  now %s  (last heartbeat %lums ago)\n",
                  (unsigned long)now, up ? "UP" : "DOWN",
                  heartbeatSeen ? (unsigned long)(now - lastHeartbeatMs) : 0UL);
  }

  // Give up on a wake that never arrived, and say so rather than silently
  // dropping back to red.
  if (wakePending && (int32_t)(now - wakePendingUntil) >= 0) {
    wakePending = false;
    Serial.printf("[%8lu] WAKE  gave up after %ums, no heartbeat\n",
                  (unsigned long)now, (unsigned)WAKE_PENDING_TIMEOUT_MS);
  }
}

#endif  // HEARTBEAT_ENABLED

// ---------------------------------------------------------------------------
// Web interface and recovery access point
//
// The firmware upload itself is ESP8266HTTPUpdateServer, which is part of the
// core. It does the multipart parsing, the flash writing and the verification.
// None of that is reimplemented here. What is written here is only the pages
// around it and the decision about when to raise the recovery AP.
// ---------------------------------------------------------------------------

#if WEB_ON

static String upTime(uint32_t ms) {
  uint32_t s = ms / 1000;
  char buf[32];
  snprintf(buf, sizeof(buf), "%lud %luh %lum %lus", (unsigned long)(s / 86400),
           (unsigned long)((s % 86400) / 3600), (unsigned long)((s % 3600) / 60),
           (unsigned long)(s % 60));
  return String(buf);
}

static String row(const char* k, const String& v) {
  return "<tr><td>" + String(k) + "</td><td>" + v + "</td></tr>";
}

static void handleRoot() {
  const uint32_t now = millis();

  String pc = F("not compiled in");
#if HEARTBEAT_ENABLED
  switch (pcState(now)) {
    case PC_UP:     pc = F("UP");     break;
    case PC_WAKING: pc = F("WAKING"); break;
    default:        pc = F("DOWN");   break;
  }
#endif

  String h = F(
      "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
      "<title>PressToRevive</title><style>"
      "body{font-family:system-ui,-apple-system,sans-serif;margin:0;padding:1.5rem;"
      "background:#14161a;color:#e8e8e8;max-width:36rem}"
      "h1{font-size:1.25rem;margin:0 0 .25rem}"
      "p.sub{color:#8b8f96;margin:0 0 1.25rem;font-size:.9rem}"
      "table{border-collapse:collapse;width:100%;font-size:.95rem}"
      "td{padding:.4rem .5rem;border-bottom:1px solid #262a30}"
      "td:first-child{color:#8b8f96;width:10rem}"
      "h2{font-size:1rem;margin:1.75rem 0 .5rem}"
      "input{width:100%;box-sizing:border-box;padding:.55rem;margin:.2rem 0 .8rem;"
      "background:#1c1f24;color:#e8e8e8;border:1px solid #333;border-radius:.3rem;font-size:1rem}"
      "a.btn,button{display:inline-block;padding:.6rem 1.1rem;background:#2e7d32;color:#fff;"
      "border:0;border-radius:.3rem;text-decoration:none;font-size:1rem;cursor:pointer}"
      "small{color:#8b8f96}</style>"
      "<h1>PressToRevive</h1>");

  h += F("<p class=sub>Wake-on-LAN button</p><table>");
  h += row("HTPC", pc);
  h += row("Mode", WiFi.getMode() == WIFI_AP_STA || WiFi.getMode() == WIFI_AP
                       ? F("recovery AP")
                       : F("normal"));
  h += row("SSID", String(wifiSsid) + (usingSavedCreds ? F(" (saved)") : F(" (built in)")));
  h += row("IP", WiFi.localIP().toString());
  h += row("Signal", String(WiFi.RSSI()) + " dBm");
  h += row("Uptime", upTime(now));
  h += row("Free memory", String(ESP.getFreeHeap()) + " bytes");
  h += row("Wake target", F(WOL_TARGET_MAC));
  h += row("Built", F(__DATE__ " " __TIME__));
  h += F("</table>");

  h += F("<h2>Update firmware</h2><a class=btn href='" WEB_UPDATE_PATH
         "'>Upload a .bin</a><br><small>Pick firmware.bin from the project's "
         ".pio build folder. A failed upload is harmless, the old firmware "
         "keeps running until a new one verifies.</small>");

  h += F("<h2>WiFi</h2><form method=POST action='/wifi'>"
         "<label>Network name</label><input name=s maxlength=32 required>"
         "<label>Password</label><input name=p type=password maxlength=63>"
         "<button type=submit>Save and restart</button></form>"
         "<small>Saved to flash. Overrides the credentials compiled into the "
         "firmware, so this survives updates.</small>");

  webServer.send(200, "text/html", h);
}

static void handleWifiSave() {
  const String s = webServer.arg("s");
  const String p = webServer.arg("p");

  if (s.length() == 0 || s.length() > 32 || p.length() > 63) {
    webServer.send(400, "text/html",
                   F("<meta name=viewport content='width=device-width,initial-scale=1'>"
                     "<body style='font-family:sans-serif;padding:1.5rem'>"
                     "Network name must be 1 to 32 characters and the password "
                     "at most 63. <a href='/'>Back</a>"));
    return;
  }

  const bool ok = credentialsSave(s, p);
  Serial.printf("WEB   credentials for \"%s\" %s\n", s.c_str(),
                ok ? "saved, restarting" : "FAILED TO SAVE");

  webServer.send(ok ? 200 : 500, "text/html",
                 ok ? F("<meta name=viewport content='width=device-width,initial-scale=1'>"
                        "<body style='font-family:sans-serif;padding:1.5rem'>"
                        "Saved. Restarting now and joining that network. If it "
                        "does not come back within a few minutes, the recovery "
                        "access point will reappear.")
                    : F("<body style='font-family:sans-serif;padding:1.5rem'>"
                        "Could not write to flash. <a href='/'>Back</a>"));

  if (ok) {
    webServer.client().stop();
    delay(300);  // let the response actually leave before we reboot
    ESP.restart();
  }
}

static void handleNotFound() {
#if AP_ON
  // In AP mode, send everything to the status page. That is what makes phones
  // pop up the "sign in to network" notification instead of silently failing.
  if (apActive) {
    webServer.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/",
                         true);
    webServer.send(302, "text/plain", "");
    return;
  }
#endif
  webServer.send(404, "text/plain", "not found");
}

static void webBegin(uint32_t now) {
  if (webStarted) return;
  httpUpdater.setup(&webServer, WEB_UPDATE_PATH);
  webServer.on("/", handleRoot);
  webServer.on("/wifi", HTTP_POST, handleWifiSave);
  webServer.onNotFound(handleNotFound);
  webServer.begin();
  webStarted = true;
  Serial.printf("[%8lu] WEB   http://%s.local/  and  %s%s\n", (unsigned long)now,
                OTA_HOSTNAME, WiFi.localIP().toString().c_str(), WEB_UPDATE_PATH);
}

#endif  // WEB_ON

#if AP_ON

static void apStart(uint32_t now) {
  // AP_STA rather than AP: the station side keeps retrying the real network in
  // the background, so if the router simply comes back we recover on our own.
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(RECOVERY_AP_SSID, RECOVERY_AP_PASSWORD);
  dnsServer.start(53, "*", WiFi.softAPIP());
  apActive = true;
  apStartedMs = now;
  webBegin(now);  // no-op if it is already running

  Serial.printf("[%8lu] AP    recovery AP up. Join \"%s\" then browse to http://%s/\n",
                (unsigned long)now, RECOVERY_AP_SSID,
                WiFi.softAPIP().toString().c_str());
}

static void apStop(uint32_t now) {
  dnsServer.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  apActive = false;
  Serial.printf("[%8lu] AP    recovery AP down, back on the real network\n",
                (unsigned long)now);
}

static void recoveryTick(uint32_t now) {
  if (wifiUp) {
    if (apActive) apStop(now);
    return;
  }

  if (!apActive) {
    if (wifiDownSince && (now - wifiDownSince) >= RECOVERY_AP_AFTER_MS) {
      apStart(now);
    }
    return;
  }

  dnsServer.processNextRequest();

  // Do not sit in AP mode forever. If nothing has happened after the hold
  // time, reboot and try the real network again, because the most likely
  // explanation is a router that was simply down for a while.
  if ((now - apStartedMs) >= RECOVERY_AP_HOLD_MS) {
    Serial.printf("[%8lu] AP    held %umin with no fix, restarting to retry WiFi\n",
                  (unsigned long)now, (unsigned)(RECOVERY_AP_HOLD_MS / 60000));
    delay(50);
    ESP.restart();
  }
}

#endif  // AP_ON

// ---------------------------------------------------------------------------
// Wake-on-LAN
// ---------------------------------------------------------------------------

static void sendOnePacket(uint32_t now, uint8_t index) {
  // The WakeOnLan library builds the standard 102 byte magic packet: six 0xFF
  // bytes followed by the target MAC repeated sixteen times. We do not use its
  // setRepeat(), because that repeats with a blocking delay(). Our repeat is
  // the burst timer in loop().
  bool ok = wol.sendMagicPacket(WOL_TARGET_MAC, WOL_PORT);

  Serial.printf("[%8lu] SEND  packet %u/%u to %s port %u  %s\n",
                (unsigned long)now, index, (unsigned)WOL_REPEAT_COUNT,
                WOL_TARGET_MAC, (unsigned)WOL_PORT,
                ok ? "ok" : "FAILED");
}

static void burstStart(uint32_t now) {
  burstActive = true;
  burstSent = 0;
  hasFiredOnce = true;
  lastFireMs = now;

  // First packet goes out on this same loop pass. Nothing is scheduled, queued
  // or waited on, so the only latency between the debounced press and the
  // packet is the time to build 102 bytes and hand them to the UDP stack.
  burstSent++;
  sendOnePacket(now, burstSent);
  burstNextAt = now + WOL_REPEAT_SPACING_MS;

  if (burstSent >= WOL_REPEAT_COUNT) burstActive = false;

  wakePending = true;
  wakeStartedMs = now;
  wakePendingUntil = now + WAKE_PENDING_TIMEOUT_MS;

  ledStartFlash(now);
}

static void burstTick(uint32_t now) {
  if (!burstActive) return;
  if ((int32_t)(now - burstNextAt) < 0) return;

  burstSent++;
  sendOnePacket(now, burstSent);
  burstNextAt += WOL_REPEAT_SPACING_MS;

  if (burstSent >= WOL_REPEAT_COUNT) burstActive = false;
}

// ---------------------------------------------------------------------------
// Button
// ---------------------------------------------------------------------------

static void buttonTick(uint32_t now) {
  int reading = digitalRead(PIN_BUTTON);

  if (reading != btnRaw) {
    btnRaw = reading;
    btnLastChangeMs = now;
    return;
  }

  if ((now - btnLastChangeMs) < BUTTON_DEBOUNCE_MS) return;
  if (reading == btnStable) return;

  btnStable = reading;

  // INPUT_PULLUP: LOW is pressed.
  if (btnStable != LOW) return;

  // A wake already in flight swallows presses for the whole attempt, not just
  // the flat lockout. Otherwise a kid pressing again at four seconds restarts
  // the timer and the light never settles.
  if (wakePending && (int32_t)(now - wakePendingUntil) < 0) {
    Serial.printf("[%8lu] PRESS ignored, wake already in progress (%lums in)\n",
                  (unsigned long)now, (unsigned long)(now - wakeStartedMs));
    return;
  }

  if (hasFiredOnce && (now - lastFireMs) < BUTTON_LOCKOUT_MS) {
    Serial.printf("[%8lu] PRESS ignored, lockout (%lums of %ums elapsed)\n",
                  (unsigned long)now, (unsigned long)(now - lastFireMs),
                  (unsigned)BUTTON_LOCKOUT_MS);
    return;
  }

  if (!wifiUp) {
    Serial.printf("[%8lu] PRESS ignored, WiFi down. Not sending.\n",
                  (unsigned long)now);
    return;
  }

  Serial.printf("[%8lu] PRESS accepted\n", (unsigned long)now);
  burstStart(now);
}

// ---------------------------------------------------------------------------
// Serial reporting
// ---------------------------------------------------------------------------

static void reportWiFiEvents(uint32_t now) {
  if (evtGotIp) {
    evtGotIp = false;
    wifiBackoffMs = WIFI_BACKOFF_START_MS;
    wifiRetryAt = 0;

    Serial.printf("[%8lu] WIFI  connected  SSID=%s  IP=%s  RSSI=%ddBm  ch=%d\n",
                  (unsigned long)now, WiFi.SSID().c_str(),
                  WiFi.localIP().toString().c_str(), WiFi.RSSI(),
                  WiFi.channel());
    if (wifiDownSince) {
      Serial.printf("[%8lu] WIFI  outage lasted %lums\n", (unsigned long)now,
                    (unsigned long)(now - wifiDownSince));
      wifiDownSince = 0;
    }

#if OTA_ENABLED
    if (!otaStarted) {
      ArduinoOTA.begin();
      otaStarted = true;
      Serial.printf("[%8lu] OTA   listening as %s.local (no password)\n",
                    (unsigned long)now, OTA_HOSTNAME);
    }
#endif
#if HEARTBEAT_ENABLED
    heartbeatBegin(now);
#endif
#if WEB_ON
    webBegin(now);
#endif
  }

  if (evtDisconnected) {
    evtDisconnected = false;
    if (!wifiDownSince) wifiDownSince = now;
    Serial.printf("[%8lu] WIFI  disconnected, reason=%u\n", (unsigned long)now,
                  (unsigned)lastDisconnectReason);
    wifiRetryAt = now + wifiBackoffMs;
  }
}

static void statusTick(uint32_t now) {
#if STATUS_INTERVAL_MS > 0
  if ((now - lastStatusAt) < STATUS_INTERVAL_MS) return;
  lastStatusAt = now;

  // The HTPC state is included on purpose. Without it, a quiet log is
  // ambiguous: it could mean everything is fine or it could mean the state
  // change happened before the capture started. Now any single status line
  // says what the device currently believes.
  const char* pc;
  switch (pcState(now)) {
    case PC_UP:    pc = "UP";      break;
    case PC_WAKING:pc = "WAKING";  break;
    case PC_DOWN:  pc = "DOWN";    break;
    default:       pc = "unknown"; break;
  }

  if (wifiUp) {
    Serial.printf("[%8lu] STAT  up %lus  IP=%s  RSSI=%ddBm  heap=%u  HTPC=%s\n",
                  (unsigned long)now, (unsigned long)(now / 1000),
                  WiFi.localIP().toString().c_str(), WiFi.RSSI(),
                  (unsigned)ESP.getFreeHeap(), pc);
  } else {
    Serial.printf("[%8lu] STAT  up %lus  WiFi DOWN  heap=%u  HTPC=%s\n",
                  (unsigned long)now, (unsigned long)(now / 1000),
                  (unsigned)ESP.getFreeHeap(), pc);
  }
#else
  (void)now;
#endif
}

// ---------------------------------------------------------------------------
// Setup and loop
// ---------------------------------------------------------------------------

void setup() {
  Serial.begin(SERIAL_BAUD);
  delay(200);  // Only delay on the normal path (the other two sit right before a deliberate reboot). Lets USB serial enumerate
               // so the banner below is not lost. Runs once, before WiFi.

  Serial.println();
  Serial.println("=====================================");
  Serial.println(" PressToRevive");
#if defined(ESP8266)
  Serial.println("  board        ESP8266 / NodeMCU");
#else
  Serial.println("  board        ESP32 DevKit v1");
#endif
  Serial.printf("  target MAC   %s\n", WOL_TARGET_MAC);
  Serial.printf("  port         %u\n", (unsigned)WOL_PORT);
  Serial.printf("  burst        %u packets, %ums apart\n",
                (unsigned)WOL_REPEAT_COUNT, (unsigned)WOL_REPEAT_SPACING_MS);
  Serial.printf("  button       GPIO%u, debounce %ums, lockout %ums\n",
                (unsigned)PIN_BUTTON, (unsigned)BUTTON_DEBOUNCE_MS,
                (unsigned)BUTTON_LOCKOUT_MS);
#if LED_ENABLED
  Serial.printf("  RGB LED      R GPIO%u, G GPIO%u, B GPIO%u, common %s\n",
                (unsigned)PIN_LED_RED, (unsigned)PIN_LED_GREEN,
                (unsigned)PIN_LED_BLUE,
                LED_ACTIVE_HIGH ? "cathode" : "anode");
#else
  Serial.println("  RGB LED      DISABLED at compile time (button still works)");
#endif
#if HEARTBEAT_ENABLED
  Serial.printf("  heartbeat    UDP %u, magic \"%s\", stale after %ums\n",
                (unsigned)HEARTBEAT_PORT, HEARTBEAT_MAGIC,
                (unsigned)HEARTBEAT_TIMEOUT_MS);
#else
  Serial.println("  heartbeat    DISABLED (LED cannot report HTPC state)");
#endif
#if OTA_ENABLED
  Serial.printf("  OTA          enabled, hostname %s\n", OTA_HOSTNAME);
#else
  Serial.println("  OTA          disabled");
#endif
#if USE_STATIC_IP
  Serial.printf("  address      static %s, DHCP fallback after %us\n",
                STATIC_IP_STR,
                (unsigned)(STATIC_FALLBACK_MS / 1000));
#else
  Serial.println("  address      DHCP");
#endif
#if WEB_ON
  Serial.printf("  web          http://%s.local/ and %s\n", OTA_HOSTNAME,
                WEB_UPDATE_PATH);
#endif
#if AP_ON
  Serial.printf("  recovery AP  \"%s\" after %umin offline\n", RECOVERY_AP_SSID,
                (unsigned)(RECOVERY_AP_AFTER_MS / 60000));
#endif
  Serial.printf("  built        %s %s\n", __DATE__, __TIME__);
  Serial.println("=====================================");

  pinMode(PIN_BUTTON, INPUT_PULLUP);
  btnRaw = digitalRead(PIN_BUTTON);
  btnStable = btnRaw;
  btnLastChangeMs = millis();

  ledBegin();

  wol.setBroadcastAddress(IPAddress(WOL_BROADCAST_OCTETS));
  // Library repeat left at count 1, delay 0. Our own non-blocking burst does
  // the repeating, because the library's version repeats with delay().
  wol.setRepeat(1, 0);

#if OTA_ENABLED
  ArduinoOTA.setHostname(OTA_HOSTNAME);
  // No password by design. See the note in include/config.h.
  ArduinoOTA.onStart([]() { Serial.println("OTA   update starting"); });
  ArduinoOTA.onEnd([]() { Serial.println("OTA   update done, rebooting"); });
  ArduinoOTA.onError([](ota_error_t e) {
    Serial.printf("OTA   error %u\n", (unsigned)e);
  });
  // ArduinoOTA.begin() is deliberately NOT called here. It needs an IP.
  // It is called once, on the first GOT_IP event.
#endif

  // Treat boot as the start of an outage. Without this, the recovery AP timer
  // would never start on a device that has never managed to connect at all,
  // which is exactly the case it exists for.
  wifiDownSince = millis();

  credentialsLoad();  // must run before wifiBegin, it chooses which SSID
  wifiBegin();
  // No wait for connection. loop() starts immediately and the LED blinks
  // until the got-IP event lands.
}

void loop() {
  const uint32_t now = millis();

  reportWiFiEvents(now);
  wifiTick(now);

  // Button and burst come before everything else so that a press is acted on
  // at the earliest possible point in the pass.
  buttonTick(now);
  burstTick(now);

#if HEARTBEAT_ENABLED
  heartbeatTick(now);
  heartbeatReport(now);
#endif

#if OTA_ENABLED
  if (otaStarted) ArduinoOTA.handle();
#endif

#if WEB_ON
  // Returns immediately when no client is waiting. It only takes real time
  // during an actual firmware upload, which is a deliberate act.
  if (webStarted) webServer.handleClient();
#endif

#if AP_ON
  recoveryTick(now);
#endif

  ledUpdate(now);
  statusTick(now);
}
