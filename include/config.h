#pragma once

// PressToRevive configuration.
//
// The values most people change (the PC's network card address, the button's
// own fixed address, RGB or single LED) are set in platformio.ini under
// [setup]. The lines below marked "set in platformio.ini" are only the
// fallbacks used if this is built some other way.
//
// Everything else tunable lives in this file. src/main.cpp contains no magic
// numbers and no hardware addresses.

// ---------------------------------------------------------------------------
// Wake target
// ---------------------------------------------------------------------------

// The HTPC here: Minisforum UM790 Pro, Realtek Gaming 2.5GbE adapter.
// Format is colon separated hex, case insensitive. Get it on the target with:
//   getmac /v
// and read the "Physical Address" of the WIRED adapter, not the WiFi one.
// Wake-on-LAN over WiFi does not work here, the packet must go to the NIC
// that stays powered while the machine sleeps.
#ifndef WOL_TARGET_MAC  // set in platformio.ini [setup] target_mac
#define WOL_TARGET_MAC "58:47:CA:74:CA:59"
#endif

// Subnet broadcast. 255.255.255.255 is the limited broadcast address and is
// correct for a flat 192.168.1.0/24 with no VLANs. Written as four octets
// so main.cpp can build an IPAddress from it.
//
// FALLBACK: if the router will not forward the limited broadcast from a
// wireless client to the wired HTPC, try the directed subnet broadcast
// instead:  192, 168, 1, 255
#define WOL_BROADCAST_OCTETS 255, 255, 255, 255

// Port 9 (discard) is the conventional WoL port. 7 also works on most NICs.
#define WOL_PORT 9

// ---------------------------------------------------------------------------
// Send burst
// ---------------------------------------------------------------------------

// UDP is fire and forget, so a single dropped frame means a dead button press
// and a confused child. Three shots costs nothing.
// NOTE: this repeat is driven by our own non-blocking timer in main.cpp, NOT
// by the WakeOnLan library's setRepeat(), because that one uses delay().
#define WOL_REPEAT_COUNT 3
#define WOL_REPEAT_SPACING_MS 100

// ---------------------------------------------------------------------------
// Button
// ---------------------------------------------------------------------------

// One leg to this pin, other leg to GND. Internal pull-up means idle reads
// HIGH and a press reads LOW. No external resistor needed.
//
// Pin numbers are GPIO numbers. On a NodeMCU the silkscreen prints D-labels
// instead, so the label is given in the comment. Getting these two confused
// is the single most common ESP8266 wiring mistake: the board says D5, the
// code says 14, and they are the same pin.
#if defined(ESP8266)
#define PIN_BUTTON 4  // NodeMCU silkscreen D2
#elif defined(CONFIG_IDF_TARGET_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32S3)
#define PIN_BUTTON 4  // ESP32-C3 and ESP32-S3 boards
#else
#define PIN_BUTTON 21  // classic ESP32 DevKit
#endif

// Mechanical contacts chatter for a few milliseconds on close. Ignore any
// change that has not held steady this long.
#define BUTTON_DEBOUNCE_MS 50

// A kid will mash this. One accepted press per lockout window.
#define BUTTON_LOCKOUT_MS 3000

// ---------------------------------------------------------------------------
// RGB LED
//
// One KY-016 style RGB LED module: a single 5mm RGB LED on a small board with
// the series resistors already fitted. Four pins, R / G / B / GND. Each
// colour pin goes straight to a GPIO, the ground pin to GND. Nothing else.
//
// No transistor. The module's own resistors (typically 150 ohm) set the
// current, and at 3.3V that is about 8.7mA on red and around 2mA on green and
// blue, which have a higher forward voltage. All well under the 12mA nominal
// ceiling for an ESP8266 pin.
// ---------------------------------------------------------------------------

// Set to 0 to build with no LED at all. The button still wakes the HTPC, it
// just does so silently. See README "Running without the LED".
#define LED_ENABLED 1

#if defined(ESP8266)
#define PIN_LED_RED 14    // NodeMCU silkscreen D5
#define PIN_LED_GREEN 12  // NodeMCU silkscreen D6
#define PIN_LED_BLUE 13   // NodeMCU silkscreen D7
#elif defined(CONFIG_IDF_TARGET_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32S3)
#define PIN_LED_RED 5     // ESP32-C3 and ESP32-S3 boards
#define PIN_LED_GREEN 6
#define PIN_LED_BLUE 7
#else
#define PIN_LED_RED 23    // classic ESP32 DevKit
#define PIN_LED_GREEN 22
#define PIN_LED_BLUE 19
#endif

// One plain LED in place of the RGB module. Set to 1, wire the LED (with its
// own resistor, 220 to 330 ohm) between the GREEN pin above and GND, and leave
// the red and blue pins empty. The light then tells its story by rhythm alone:
// steady = HTPC on, slow dim pulse = HTPC off, even flashing = waking,
// short blips = the button is off the network, quicker brighter pulse = it
// has put up its setup network.
#ifndef LED_SINGLE  // set in platformio.ini [setup] led_single
#define LED_SINGLE 0
#endif

// 1 = GPIO HIGH turns that colour ON. Correct for a common cathode module,
// which is what the fourth pin being labelled "-" or "GND" means. If your
// module is common anode instead (fourth pin labelled "+" or "VCC"), set this
// to 0. That is the only change needed.
#define LED_ACTIVE_HIGH 1

// PWM is how brightness is set. The two boards do it differently and
// main.cpp hides the difference:
//
//   ESP32   LEDC, a hardware peripheral. Brightness is generated by silicon
//           and does not care how busy the CPU is.
//   ESP8266 analogWrite, which is software PWM driven by a timer interrupt.
//           It can jitter very slightly under heavy WiFi activity. For an
//           indicator LED that is invisible, and it is the only option.
//
// The channel numbers below are ESP32 only and are ignored on ESP8266.
#define LED_PWM_CHANNEL_RED 0
#define LED_PWM_CHANNEL_GREEN 1
#define LED_PWM_CHANNEL_BLUE 2
#define LED_PWM_FREQ_HZ 5000
#define LED_PWM_RES_BITS 8  // 8 bits = duty range 0 to 255

// Colours, written as R, G, B triples so they read like colours rather than
// like three unrelated numbers. Values are 0 to 255 per channel.
//
// Green is deliberately given a higher number than red at the same apparent
// brightness, because the module's fixed resistor gives green far less
// current than red. Trim these by eye once it is on the bench.

#define LED_COLOUR_OFF 0, 0, 0

// HTPC is up and usable. Solid green.
#define LED_COLOUR_PC_UP 0, 110, 0

// Wake sent, waiting for the HTPC to come back. Flashing green.
#define LED_COLOUR_WAKING 0, 255, 0

// HTPC is off. Slow dim red pulse, breathing between the two levels below.
// Deliberately gentle: this is the normal resting state and it sits in a
// dark living room all evening.
#define LED_PC_DOWN_RED_LO 6
#define LED_PC_DOWN_RED_HI 70
#define LED_PC_DOWN_PERIOD_MS 4000

// Something is wrong with the button itself, meaning it is off the network
// and therefore knows nothing. Fast red flash.
//
// Note: red is doing two jobs here, separated only by rhythm. Slow gentle
// pulse means "TV box off, press me", fast hard flash means "broken". That
// was a deliberate choice. If the two ever get confused in practice, change
// this line to  0, 0, 200  for blue and they become impossible to mix up.
#define LED_COLOUR_FAULT 200, 0, 0

// Press confirmed. Bright green, briefly, before the waiting flash begins.
#define LED_COLOUR_SENDING 0, 255, 0

// Fallback used only when HEARTBEAT_ENABLED is 0, in which case the firmware
// has no idea what the HTPC is doing and says only "button ready".
#define LED_COLOUR_READY 0, 90, 0

// Bright flash confirming a press. Deliberately longer than the 200ms burst
// so the flash is still clearly visible after the last packet leaves.
#define LED_FLASH_MS 400

// Fault blink. Fast enough to read as "wrong", not "waiting".
#define LED_BLINK_ON_MS 150
#define LED_BLINK_OFF_MS 350

// Waiting-for-wake flash. Slower and even, reads as "working on it".
#define LED_WAKING_ON_MS 250
#define LED_WAKING_OFF_MS 250

// ---------------------------------------------------------------------------
// HTPC heartbeat
//
// The HTPC broadcasts a small UDP packet every few seconds while it is awake
// and someone is logged in. This device listens for it. Heard recently means
// the TV box is up, silence means it is off.
//
// Why a heartbeat rather than the button pinging the HTPC: this machine only
// has Modern Standby, which Windows itself labels "Network Connected". A
// sleeping machine can still answer pings and still accept TCP connections,
// so neither of those reliably tells an awake machine from a sleeping one. A
// process that has been suspended cannot send anything, so silence is a real
// answer rather than an inferred one.
//
// The sender is htpc/ptr_heartbeat.ps1 in this repo.
// ---------------------------------------------------------------------------

// Set to 0 to ignore heartbeats entirely. The LED then falls back to showing
// only whether the button itself is ready, and the button still works.
#define HEARTBEAT_ENABLED 1

// UDP port to listen on. Must match the port in htpc/ptr_heartbeat.ps1.
#define HEARTBEAT_PORT 40404

// Every heartbeat packet must start with this, so stray broadcast traffic on
// the same port cannot be mistaken for the HTPC. Must match the script.
#define HEARTBEAT_MAGIC "PTR-ALIVE"

// Silence longer than this means the HTPC is off.
//
// The script beats every 2 seconds, so this is four missed beats before we
// believe it. Four rather than two on purpose: WiFi broadcasts are never
// acknowledged or retried, so on a marginal link the odd one will go missing
// and the light must not flicker to red every time one does.
//
// The beat interval is what sets how fast the light turns green once the
// HTPC is alive, so if that ever feels sluggish, shorten the interval in
// htpc/ptr_heartbeat.ps1 rather than this number.
#define HEARTBEAT_TIMEOUT_MS 8000

// After a press, how long to sit in the flashing-green "waking" state before
// giving up and going back to red. The measured resume was near instant once
// it happened, so this is generous rather than tight.
#define WAKE_PENDING_TIMEOUT_MS 45000

// ---------------------------------------------------------------------------
// Static IP
//
// DHCP moved this device twice in one afternoon: a router firmware update
// cleared the leases and it came back on a different address each time. For
// something that lives in a sealed enclosure and is reached over the network,
// that is not acceptable. A fixed address also shaves the DHCP round trip off
// every reconnect.
//
// Set the same address as a reservation on the router too. Belt and braces,
// and it stops anything else being handed this address.
// ---------------------------------------------------------------------------

#ifndef USE_STATIC_IP  // set in platformio.ini [setup] use_static_ip
#define USE_STATIC_IP 1
#endif

// All four are set in platformio.ini [setup], written the usual dotted way.
#ifndef STATIC_IP_STR
#define STATIC_IP_STR "192.168.1.146"
#endif
#ifndef STATIC_GATEWAY_STR
#define STATIC_GATEWAY_STR "192.168.1.1"
#endif
#ifndef STATIC_SUBNET_STR
#define STATIC_SUBNET_STR "255.255.255.0"
#endif
#ifndef STATIC_DNS1_STR
#define STATIC_DNS1_STR "192.168.1.1"
#endif
#define STATIC_DNS2_STR "1.1.1.1"

// Safety net. A static address is wrong the moment the subnet changes, and a
// device that cannot get on the network is exactly what we are trying to
// avoid. If a static configuration has not connected within this long, fall
// back to DHCP and keep trying that instead. Costs nothing when the static
// address is correct, because we never get here.
#define STATIC_FALLBACK_MS 90000

// ---------------------------------------------------------------------------
// WiFi reconnect backoff
// ---------------------------------------------------------------------------

// On a drop we retry after 1s, then 2, 4, 8, 16, capped at 30s. Backing off
// stops a rebooting router being hammered, and stops the serial log filling
// with failures while the AP is down.
#define WIFI_BACKOFF_START_MS 1000
#define WIFI_BACKOFF_MAX_MS 30000

// ---------------------------------------------------------------------------
// OTA (over-the-air firmware update)
// ---------------------------------------------------------------------------

// Deliberately no password. This was a considered choice, not an oversight:
// the device lives on a trusted home LAN and the worst case is somebody in
// the house reflashing a button. If this ever moves to a network you do not
// control, set a password here and in ArduinoOTA.setPassword() in main.cpp.
#define OTA_ENABLED 1
#define OTA_HOSTNAME "presstorevive"

// ---------------------------------------------------------------------------
// Web interface and recovery access point
//
// ESP8266 only. The ESP32 build skips all of this, because its web server and
// update server are different classes and that board is not the one in use.
//
// Two jobs:
//
//   1. On your normal network, http://presstorevive.local/ shows status and
//      offers a firmware upload at /update. Works from a phone. This is
//      convenience, since ArduinoOTA already covers updates from the dev
//      machine.
//
//   2. If the device cannot join your WiFi at all, it raises its own access
//      point serving the same pages plus a form to enter new credentials.
//      This is the part that matters. It is the answer to "you changed your
//      WiFi password in two years and the enclosure has no data cable".
// ---------------------------------------------------------------------------

#define WEB_ENABLED 1
#define WEB_PORT 80
#define WEB_UPDATE_PATH "/update"

#define RECOVERY_AP_ENABLED 1

// How long WiFi must be continuously unavailable before we give up and raise
// the recovery AP. Deliberately long: a router reboot or firmware update
// should never trigger this, only a real configuration problem.
#define RECOVERY_AP_AFTER_MS 180000  // 3 minutes

// How long to hold the AP up before rebooting and
// retrying the real network. Without this, a five minute router outage would
// strand the device in AP mode forever.
#define RECOVERY_AP_HOLD_MS 600000  // 10 minutes

#define RECOVERY_AP_SSID "PressToRevive-Setup"
// The AP's password lives in secrets.h, because it is a credential.

// Where portal-entered credentials are stored. If this file exists its
// contents win over the compiled-in WIFI_SSID and WIFI_PASSWORD, so a
// password change never needs a rebuild.
#define WIFI_CFG_PATH "/wifi.cfg"

// Distinct colour while the recovery AP is up, so it is obvious at a glance
// that the device is waiting for you rather than simply broken. Magenta:
// not green, not red, cannot be confused with any normal state.
#define LED_COLOUR_AP 130, 0, 130
#define LED_AP_PERIOD_MS 2000

// ---------------------------------------------------------------------------
// Serial
// ---------------------------------------------------------------------------

#define SERIAL_BAUD 115200

// Periodic "still alive" line with uptime and signal strength. Set to 0 to
// turn the heartbeat off.
#define STATUS_INTERVAL_MS 60000
