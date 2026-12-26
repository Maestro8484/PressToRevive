# PressToRevive

A single physical button that wakes an HTPC (a home theater PC) over the network.

![PressToRevive with its light solid green, which means the HTPC is on](docs/photo.jpg)

Two kids need to turn the HTPC on. The HTPC can't be woken by any keyboard, mouse or remote, at a firmware level, permanently. This is the button that fixes that.

**Status: VERIFIED** on the firmware as it stood before the December 2026 settings rework (the move of the setup values into `platformio.ini`, the single LED option and the extra ESP32 builds), which compiles but has not been flashed. Built, flashed, and watched waking the actual HTPC. It runs on an ESP8266 NodeMCU at a fixed address, reports whether the HTPC is awake, and can be updated over the air or from a browser with no cable.

What that word is standing on, so you can judge it yourself:

| Claim | How it was checked |
|---|---|
| Sends correct packets | Device's own log. Press and first packet in the **same millisecond**, three packets at exactly 100ms spacing, all reporting `ok` |
| Wakes the HTPC | Observed directly by the owner. The instrumented capture missed the transition, so this one rests on a human watching the TV come on, not on a log |
| Light tracks the HTPC | The device logged `HTPC now DOWN` at exactly the configured stale timeout. Measured back when that timeout was 15 seconds; it's 8 seconds now and hasn't been re-timed since |
| Survives WiFi loss | Lived through a real router firmware update. Lost the access point, reconnected unaided, took a new address, kept working |
| Updates over the air | 6 successful uploads, 1 failure (see "Over-the-air upload fails" under Troubleshooting) |
| Runs continuously | Longest observed 4h 09m, no crash, free memory flat |

**Not verified, so not claimed:** the recovery access point has never actually been raised. Neither the 3 second mash lockout nor the 45 second wake timeout has ever fired. All three are written and compile, none has been watched.

## The short version

You need an old ESP8266 NodeMCU or a classic ESP32 DevKit, a push button, an RGB LED module or one plain LED, and an old USB cable for power. Then:

1. Check that your PC wakes from a Wake-on-LAN app on your phone, and note its wired network card address (`getmac /v`).
2. Open this folder in VS Code with the PlatformIO extension.
3. Fill in the `[setup]` block at the top of `platformio.ini`: the PC's network card address, and a fixed address for the button.
4. Copy `include/secrets.h.example` to `include/secrets.h` and put in your wifi name and password.
5. Wire the button and the light, plug the board in and press Upload.
6. On the PC, double click `htpc/install.bat` so the light can tell whether the PC is on.

The rest of this page is the long version of those six steps, and the reasons behind them.

---

## Why this device has to exist

The short version: this particular HTPC can't be woken by USB, and it isn't a settings problem.

The machine here is a Minisforum UM790 Pro running Kodi. Its firmware exposes only Modern Standby, which Windows calls **S0 Low Power Idle**. The older sleep states S1, S2 and S3 are absent at the firmware level.

Worth being precise here, because the general rule is the opposite: Microsoft's own Modern Standby spec says user input should wake the machine, and on most Modern Standby laptops a USB keyboard does exactly that. On this box it doesn't, and the measurements below are why. If you're reading this because your own machine won't wake, run the same three checks before you build anything, because your answer may well be different.

Evidence, measured on the machine itself:

| Check | Command | Result |
|---|---|---|
| Which sleep states exist | `powercfg /a` | Only `Standby (S0 Low Power Idle)`. S1, S2 and S3 all reported as not supported by the firmware. |
| What can wake the machine | `powercfg /devicequery wake_from_any` | Zero physical USB devices in the list. |
| Is the keypad wake capable | registry `MSPower_DeviceWakeEnable` | The keypad (`VID_C0F4` / `PID_0DF5`) is not present in the list at all. |
| Is the keypad even power managed | registry `MSPower_DeviceEnable` | Both of its interfaces read `[off]`. |
| Is it a stale BIOS | vendor download page | BIOS 1.09 confirmed to be the latest for this board. |

On this machine that's a closed door. There's no Windows setting, no BIOS toggle and no driver that reopens it, because the capability isn't being disabled, it's absent.

What does work is **Wake-on-LAN**. The wired Realtek 2.5GbE adapter stays powered during S0 and will wake the machine on a magic packet. That was confirmed by waking the HTPC from the Yatse Android app before any of this was built.

So the machine can be woken. It just had no physical control that could do it. Soldering onto the motherboard power button pads was considered and rejected, the pads are too fine to work with reliably.

Hence: a button on the coffee table that sends the packet itself.

### Why it sends the packet itself

The button builds and broadcasts the magic packet directly over UDP. It doesn't call Home Assistant, Node-RED or any other middleman. If the home server is down, mid-update or unplugged, the button still works. The only things that have to be alive are the WiFi access point and the HTPC's network card.

If you already run Home Assistant, ESPHome has a `wake_on_lan` button platform and that's a shorter road to a button that sends a packet. What you don't get from it is the part below, where the light tells you whether the machine is actually awake, and you do get a dependency on the hub being up.

---

## Before you build anything

Two things to check first, because if either fails then nothing else here matters.

**1. Wake-on-LAN has to work on your target machine, over a wired connection.** Wake-on-LAN over WiFi doesn't work here and generally doesn't. The packet has to reach a network card that stays powered while the machine sleeps, and that's the wired one. On the target:

- Wake-on-LAN enabled in BIOS.
- In Device Manager, on the wired adapter's Power Management tab: "Allow this device to wake the computer" ticked. Under Advanced, "Wake on Magic Packet" enabled.
- Windows Fast Startup turned off. It puts the machine into a hibernate-like state that ignores wake packets.

Then prove it before you order parts. Any Wake-on-LAN app on a phone or another PC on the same network will do. If that can't wake it, this button won't either.

**2. You need the wired adapter's MAC address.** On the target machine:

```
getmac /v
```

Read the **Physical Address** of the wired ethernet adapter, not the WiFi one.

---

## How it behaves

| HTPC | Light | What's going on |
|---|---|---|
| On | **Solid green** | Heard from in the last 8 seconds. Nothing to do. |
| Off | **Slow dim red pulse** | Silent. Press me. Gentle on purpose, this is what it does all evening. |
| Waking | **Flashing green** | Wake sent, waiting for it to come back. Presses ignored until it arrives or 45 seconds pass. |
| Unknown, button is off the network | **Fast red flash** | The button itself has a problem and can't know anything. Presses are refused. |
| Recovery access point is up | **Slow magenta breathe** | It couldn't join your WiFi and has raised its own network so you can fix it. See below. |

Plus a bright green flash for 400ms the instant a press is accepted, so there's immediate feedback before any of the above takes over.

Red does two jobs, separated by rhythm: a slow gentle breathe means "off, press me", a fast hard flash means "broken". If those ever get confused in practice, change one line in `include/config.h` and the fault colour becomes blue.

The first packet leaves as soon as the 50ms debounce settles. Measured on the device's own clock, the press and the first packet land in the **same millisecond**, and the three packets are spaced at exactly 100ms.

A press is locked out for 3 seconds after one lands, and ignored entirely while a wake is already in flight. Kids will mash it.

---

## The board, and exactly which one to buy

This runs on an **ESP8266 NodeMCU with 4MB of flash**, the common dev board with the two rows of pins labelled D0 to D8 and a USB socket on the end. About $2 to $5 from the usual overseas sellers, more like $8 to $12 for a two-pack on Amazon.

**What to search for:** `NodeMCU ESP8266 CP2102` or `NodeMCU ESP8266 ESP-12E`. Either will land you on the right thing.

**What actually matters when you're picking a listing:**

- **4MB flash.** Nearly all of them are, but check. The firmware update page and the saved-credentials file need a filesystem partition, and 4MB is what the build assumes.
- **An onboard USB socket.** You want to plug a cable in and flash it, with no separate programmer.
- **The D0 to D8 pin header.** That's what makes the wiring section below match your board.

**Things that look like they matter and don't:**

- **V2 versus V3.** Ignore it. There's no official third-generation NodeMCU spec at all. "V3" is a name LoLin put on their own V2-with-minor-changes boards, and sellers use both numbers more or less at random. Both flash with the same PlatformIO board id, `nodemcuv2`, which PlatformIO calls "NodeMCU 1.0 (ESP-12E Module)". That's what's already set in this project.
- **ESP-12E versus ESP-12F.** The F has a slightly better antenna. At normal house distances you won't notice.
- **The USB-to-serial chip.** It'll be a CP2102 (Silicon Labs) or a CH340 / CH9102 (WCH). Both are fine. All it changes is which driver you install, see the flash procedure. CP2102 boards cost a little more. The one used here is a CP2102.
- **Physical width.** The LoLin-style boards are wider than the Amica-style ones and cover a whole breadboard with no free row either side. If you're breadboarding it first, that's annoying. In a box on the coffee table it makes no difference.

**One thing to avoid: don't buy an ESP-01.** It's the cheapest thing that comes up when you search ESP8266, and it's a tiny blue module with eight pins. No USB socket, so you need a separate programmer to flash it, and it doesn't bring out enough usable pins for a button plus three LED channels. Wrong part for this.

### Is the ESP8266 still the right chip in late 2026?

For this build, yes, and mostly because it's already built and running. If I were starting from scratch today I'd think harder about it, for three reasons.

**Price is no longer an argument.** A NodeMCU is around $2 to $5. An ESP32-C3 board is under $5 too. The gap that made the ESP8266 the obvious cheap choice has closed.

**Espressif's supply commitment for the ESP8266 runs out on 1 January 2029.** That's their published fifteen-year longevity commitment, counted from January 2014. For comparison the original ESP32 runs to January 2031 and the ESP32-C3 to January 2033. That's a guarantee about the chip staying orderable, not a switch-off date, and cheap dev boards will be around for years past it. But this project's whole design goal is "still working years from now with nobody looking at it", so the date is worth knowing.

**No WPA3.** The ESP8266 doesn't support it. If your router ever goes WPA3-only, this board can't join. Mixed WPA2/WPA3 mode is fine, and most home routers still default to that, but it's the one thing that could strand this device.

Against all that, the honest case for the ESP8266 here: it costs nothing, it's been running on the coffee table without trouble, and the parts of this project that make it worth having, the status page, the browser firmware upload and the recovery access point, are all written against ESP8266 libraries. Moving to an ESP32 means rewriting those three, because the web server and update server classes are different.

On WiFi reliability specifically I've got nothing solid to offer either way. I originally wrote in this README that the ESP8266's reconnect behaviour was weaker than the ESP32's, and I've taken that out, because I can't back it up. Forum reports point in both directions and some of them favour the ESP8266. What I can say is what this device did: it rode out a real router firmware update, lost the access point, reconnected on its own and carried on. That's one device and one incident, not a study.

The code also builds for a classic ESP32 DevKit v1 (pick `esp32doit-devkit-v1` in PlatformIO), an ESP32-C3 and an ESP32-S3. Those builds give you the button, the light and serial logging, and none of the web pages or the recovery portal. They compile cleanly, but the current firmware has not been run on one, so treat them as kept-current and not as tested. Their pins are different from the wiring below: button on GPIO21 and light on GPIO23, 22 and 19 for the classic ESP32, button on GPIO4 and light on GPIO5, 6 and 7 for the C3 and S3.

---

## Bill of materials

| Item | Notes |
|---|---|
| ESP8266 NodeMCU, 4MB flash | See above for what to search for. PlatformIO board id `nodemcuv2`. |
| Arcade button, momentary (24mm mounting hole) | Normally open. The illuminated kind is fine, see below. |
| KY-016 style RGB LED module | 5mm RGB LED on a small board, four pins R / G / B / GND, series resistors already fitted. |
| 5V USB wall adapter, 1A or better | Always on. The device never sleeps. |
| Micro USB cable | Power, and the initial flash. Must be a **data** cable, not a charge-only one. |
| Enclosure | A printable box and lid are in `cad/`, see "The enclosure" below. Mine went into a project box I already had. |
| 4 x M3 bolts, 8 to 12mm | Hold the lid to the box's corner posts. |

The build went through three LED plans before landing here, and the RGB module wins on every count. An illuminated button's own 5V lamp would need a transistor and gives one colour. Two discrete LEDs need two resistors and two holes. The RGB module needs no transistor, no loose resistors and one hole, and gives every colour.

If your button happens to be the illuminated kind, you don't have to use its lamp. Either leave it unwired, or run it straight to 5V through a resistor so it glows faintly all the time. That costs no GPIO and no code, and makes the button findable in a dark room while the RGB LED carries the actual meaning.

---

## GPIO map

Pin numbers in the code are always GPIO numbers. The NodeMCU's silkscreen prints D-labels instead, so both are given here. Getting those two confused is the single most common ESP8266 wiring mistake: the board says D5, the code says 14, and they're the same pin.

| GPIO | Silkscreen | Direction | Use |
|---|---|---|---|
| GPIO4 | **D2** | Input, internal pull-up | Button switch. Idle reads HIGH, pressed reads LOW. |
| GPIO14 | **D5** | Output, PWM | RGB module, R pin. |
| GPIO12 | **D6** | Output, PWM | RGB module, G pin. |
| GPIO13 | **D7** | Output, PWM | RGB module, B pin. |
| GND | G | | Switch return and the RGB module's ground pin. |

All four are set in `include/config.h` if you want to move them.

The ESP8266 has no hardware PWM peripheral, so brightness comes from `analogWrite`, which is software PWM driven by a timer interrupt. It can jitter very slightly under heavy WiFi activity. For an indicator LED that's invisible, and it's the only option on this chip.

### Pins to avoid, if you do move things

- **GPIO6 to GPIO11** are wired to the flash chip. Touching them stops the board booting.
- **GPIO0 (D3), GPIO2 (D4) and GPIO15 (D8)** are boot-mode strapping pins. Gloss: the chip reads their voltage at the instant of reset to decide how to start up. A button or an LED holding one at the wrong level means the board boots into flash mode, or doesn't boot at all. GPIO2 also drives the small onboard LED on most of these boards.
- **GPIO16 (D0)** has no internal pull-up, only a pull-down, so a plain switch-to-ground doesn't work on it without adding an external resistor.

D2, D5, D6 and D7 are free of all of that, which is why they're the ones used.

---

## Wiring

### Button switch

```
Arcade button switch terminal 1  to  D2  (GPIO4)
Arcade button switch terminal 2  to  G   (GND)
```

That's all. No resistor. The chip's internal pull-up holds the pin HIGH, and pressing the button shorts it to ground. The switch has no polarity, so either terminal can go to either place.

### RGB LED module

```
RGB module  R    to  D5  (GPIO14)
RGB module  G    to  D6  (GPIO12)
RGB module  B    to  D7  (GPIO13)
RGB module  -    to  G   (GND)
```

Four wires, nothing in between. The resistors are already on the module, which is the whole reason to use one of these instead of loose LEDs.

![Wiring: button to D2 and ground, RGB module to D5, D6, D7 and ground](docs/publish/presstorevive-wiring.png)

### One plain LED in place of the module

Wire the LED through its own 220 to 330 ohm resistor between D6 (GPIO12) and G, leave D5 and D7 empty, and set `led_single = 1` in `platformio.ini`. With one colour the light tells its story by rhythm: steady means the HTPC is on, a slow dim pulse means it's off, even flashing means waking, short blips mean the button is off the network, and a quicker, brighter pulse means it has put up its setup network. This builds, but the device here has the RGB module, so the single LED has not been watched on a board.

### Two things to check on the module before wiring

1. **Count the resistors.** There should be **three**, one per colour channel, as small black SMD parts near the header. Common markings are `151` (150 ohm) or `221` (220 ohm). If your board only has one, two channels are unprotected and you must add resistors in those lines yourself.
2. **Read the fourth pin's label.** `-` or `GND` means common cathode, which is the usual KY-016 and what the firmware assumes. `+` or `VCC` means common anode, in which case set `LED_ACTIVE_HIGH` to `0` in `include/config.h`. That single flag is the only change needed.

### Why there's no transistor

The module's own resistors set the current. The NodeMCU's pins drive at 3.3V, so with 150 ohm on the module:

```
red    (forward voltage about 2.0V):  (3.3 - 2.0) / 150  =  8.7mA
green  (forward voltage about 3.0V):  (3.3 - 3.0) / 150  =  2.0mA
```

The ESP8266's rated drive is **12mA** per pin. Every channel here sits under that, even with all three lit at once, so the pins drive the LED directly and nothing else is needed.

Green and blue come out dimmer than red because their forward voltage is higher and the module uses one resistor value for all three. That's normal and it's corrected in software, not in hardware: the colour definitions in `include/config.h` give green a higher number than red for the same apparent brightness. Trim them by eye once it's on the bench.

---

## Running without the LED

This was an explicit design requirement, so it's worth stating plainly.

**A missing, broken or unwired LED can't stop this button waking the HTPC.**

Three separate reasons:

1. **Structurally.** In `src/main.cpp` the LED functions all return `void`, none of them can delay or fail the send, and nothing in the send path reads any LED state. They're pure outputs, reporting on state they never influence.
2. **At compile time.** Set `LED_ENABLED` to `0` in `include/config.h` and every LED call, including the PWM setup, compiles away to nothing. The boot banner says so on serial. The button still sends. That's verified, not assumed: the firmware was built both ways and the `LED_ENABLED 0` build is 6,416 bytes smaller, which is the LED code genuinely being removed rather than sitting there unused.
3. **Electrically.** D5, D6 and D7 are outputs. Driving an output pin that's connected to nothing is harmless. You can run this board with nothing on any of them at all, indefinitely.

So if an LED dies, or you want to test the logic on a bare board with a single jumper wire between D2 and G, it works. On a bare board you get no visual feedback, so watch the serial monitor instead.

---

## Configure it for your setup

Everything you need to change lives in four places, and the first one covers most people. Nothing is buried in `src/main.cpp`.

### 1. The `[setup]` block at the top of `platformio.ini`

```ini
[setup]
target_mac = 58:47:CA:74:CA:59

use_static_ip = 1
static_ip = 192.168.1.146
gateway   = 192.168.1.1
subnet    = 255.255.255.0
dns       = 192.168.1.1

led_single = 0

build_pc_ip = 192.168.1.103
```

- `target_mac` is the one you must change. It's the wired adapter's address from `getmac /v` earlier, with colons or dashes.
- `static_ip`, `gateway`, `subnet` and `dns` give the button a fixed address. The values shipped are for a 192.168.1.x network. If yours is 192.168.0.x or 10.x, put your own free address in, or set `use_static_ip = 0` and let the router handle it. If you leave a wrong address in, expect the device to be unreachable at the address you look for it. The firmware has a fallback to DHCP after 90 seconds without a connection, but that has never been watched working, so don't lean on it. With `use_static_ip = 0`, over-the-air uploads still go to `static_ip`, so put the address the router gave the button there.
- `led_single` is `0` for the RGB module and `1` for one plain LED on the green pin (see Wiring).
- `build_pc_ip` is for over-the-air uploads. Put your build computer's own address here, or delete the two `upload_flags` lines at the bottom of the file. (This build machine has a VirtualBox adapter beside the real one, and without the address the uploader fails with "Listen Failed".)

A fixed address is worth setting properly. DHCP moved this device twice in one afternoon as routers were updated, and something that lives in a sealed enclosure and is only reachable over the network shouldn't wander. Put a matching reservation on your router too, so nothing else is ever handed that address.

### 2. `include/secrets.h` (you create this)

```
copy include\secrets.h.example include\secrets.h
```

Then fill in:

- `WIFI_SSID` and `WIFI_PASSWORD`. **2.4GHz only**, the ESP8266 has no 5GHz radio. If your password has a backslash or a double quote in it, escape it.
- `RECOVERY_AP_PASSWORD`. This is the password for the network the device raises when it can't join yours. It's WPA2, so it must be at least 8 characters. **Change it from the default.** Otherwise, on the one day it comes up, it's open to anyone in range. Write it down somewhere that isn't this device, because you'll need it on precisely the day the device is unreachable.

`secrets.h` is gitignored and never gets committed. The `.example` file is the committed template.

### 3. `include/config.h`, only if you want to

Pins, timings and colours live here: the debounce time, the mash-lockout window, how many packets go out and how far apart, the pin numbers for each board, the brightness levels, the reconnect backoff, the OTA hostname, and the heartbeat port and timeout. Nothing in it has to change for a first build.

One fallback to know about. `WOL_BROADCAST_OCTETS` is set to `255, 255, 255, 255`, the limited broadcast. If your access point won't forward that from a wireless client to the wired target, change it to the directed subnet broadcast for your network, for example `192, 168, 1, 255`.

### 4. `htpc/ptr_heartbeat.ps1`, if you're not on 192.168.1.x

Line 37 broadcasts to `192.168.1.255` and `255.255.255.255`. Change the first to your own subnet broadcast. Sending to both is deliberate, since some access points forward one and drop the other.

Two more values in that file, `$port` and `$magic`, have to match `HEARTBEAT_PORT` and `HEARTBEAT_MAGIC` in `include/config.h`. If you change one, change the other, or the light never turns green.

---

## Flash procedure

### 1. Install the USB serial driver

Boards ship with one of two USB serial chips and which one you get depends on the seller. Look at the small chip next to the USB socket.

- **CP2102**: driver from Silicon Labs (search "CP210x VCP driver"). This is what the board used here has.
- **CH340 or CH9102**: driver from WCH, `wch.cn` (search "CH341SER").

If Windows shows no new COM port when you plug the board in, **that's a missing driver, not a dead board.** This trips up nearly everyone once. Check Device Manager for an unknown device with a yellow warning triangle before you conclude the hardware is faulty.

Also check the cable. Plenty of micro USB cables are charge-only and carry no data lines at all.

### 2. Configure it

See "Configure it for your setup" above. At minimum: set `target_mac` in `platformio.ini`, either fix the address lines under it or set `use_static_ip = 0`, and create `include/secrets.h`.

### 3. Build

This needs PlatformIO, which is free. The usual way is VS Code with the PlatformIO IDE extension: open this folder, and Build, Upload and Monitor are buttons in the bar along the bottom. The commands below do the same from a PlatformIO terminal.

```
pio run
```

### 4. Upload

```
pio run --target upload
```

NodeMCU boards auto-reset into flash mode on their own, so there's no button to hold. If the upload aborts partway through, drop `upload_speed` in `platformio.ini` from 460800 to 115200 and try again. Slow but dependable.

### 5. Watch it come up

```
pio device monitor
```

You should see the boot banner, which prints every setting the firmware is running with, then a `WIFI connected` line with the address and signal strength. Press the button and you get three `SEND` lines with millisecond timestamps.

### 6. Later updates, over the air

Once it's been flashed over USB at least once:

```
pio run -e ota --target upload
```

No cable, no getting under the coffee table. Check `static_ip` and `build_pc_ip` in `[setup]` first, see the configure section above.

**OTA has no password.** That's a deliberate choice, not an oversight. It lives on a trusted home LAN and the worst case is somebody in the house reflashing a button. If it ever moves to a network you don't control, set a password in `include/config.h` and add `ArduinoOTA.setPassword()` in `setup()`.

---

## The HTPC heartbeat

For the light to say whether the HTPC is on, the button has to find that out somehow. A small beacon on the HTPC broadcasts a UDP packet every **2 seconds** while it's awake and someone is logged in. The button listens on UDP 40404. Heard in the last **8 seconds** means green, silence means red.

Eight seconds is four missed beats, not two, on purpose. WiFi broadcasts are never acknowledged or retried, so on a marginal link the odd one goes missing and the light mustn't flicker to red every time one does.

### Installing it

Copy the whole `htpc` folder onto the HTPC, anywhere, then **double click `install.bat`**. No administrator rights and nothing system wide. It:

1. Copies `ptr_heartbeat.ps1` into `%LOCALAPPDATA%\PressToRevive`
2. Writes a launcher into the Startup folder so it runs at every log on
3. Starts it immediately

The launcher is a two-line VBScript rather than a shortcut or a batch file, because that's the only way to start PowerShell with no window at all. A `.lnk` or a `.bat` flashes a black console window at every log on, which on a TV is very obvious.

**To remove it: double click `uninstall.bat`.** That stops it, deletes the launcher and deletes the folder. Nothing is left behind.

`install.ps1` and `uninstall.ps1` do the same jobs if you'd rather run PowerShell directly.

If you're not on a 192.168.1.x network, edit the broadcast address in `ptr_heartbeat.ps1` before you install it. See the configure section above.

### Why a beacon instead of pinging the HTPC

This is the interesting part, and it comes straight out of the same firmware quirk that caused the whole project.

The obvious design is for the button to ping the HTPC. On this machine that doesn't reliably work, because `powercfg /a` reports its only sleep state as:

```
Standby (S0 Low Power Idle) Network Connected
```

**Network Connected.** Windows is telling you outright that the network stack stays alive while the machine sleeps. A sleeping machine can answer pings and complete TCP handshakes, so neither of those distinguishes awake from asleep.

A beacon inverts the problem. Instead of asking the machine a question its network card can answer on its own, a process that's actually running announces itself. Modern Standby's Desktop Activity Moderator suspends user processes, and a suspended process can't send anything. **Silence is a real answer rather than an inferred one.**

That's also why the beacon must run **as the logged in user, not as a service or as SYSTEM**. Services keep running under Modern Standby, so a service version would keep beating while the machine slept and the light would lie.

### Two things it doesn't do

- **If the beacon crashes, the light lies**, showing red while the HTPC is actually on. The button still works, you just get a wrong colour. Pressing it in that state is harmless.
- **It says nothing about Kodi**, only about Windows being awake with a user logged in. If Kodi has crashed to the desktop the light still shows green.

### The no-install alternative, if you ever want it

Kodi's JSON-RPC port 9090 was measured open when Kodi runs, shut when Kodi is closed, and shut when the machine sleeps. A TCP connect probe to it needs nothing at all installed on the HTPC and would additionally prove Kodi is up rather than just Windows. It wasn't chosen because a listening socket could in principle survive a sleep state that hasn't been tested, whereas a suspended process definitively can't send.

---

## Troubleshooting

### The board never associates with the WiFi

The most common cause is band steering. Gloss: the router presents one SSID for both the 2.4GHz and 5GHz bands and decides for each device which one it gets. The ESP8266 has no 5GHz radio at all, and band steering can leave it unable to join. The RT-AX88U used here does this by default.

The fix is to create a separate 2.4GHz-only SSID on the router and point `include/secrets.h` at that. On an RT-AX88U it's under Wireless, and it means turning off "Smart Connect" or enabling the separate 2.4GHz SSID. Give it a distinct name such as `YourNetwork-IoT`.

Serial shows repeated `WIFI disconnected, reason=` lines while this is happening. Reason 201 means the access point wasn't found, which on a band-steering router usually means exactly this.

Also check WPA3. The ESP8266 doesn't support it. If your network is WPA3-only you need either a WPA2/WPA3 mixed mode or a separate 2.4GHz WPA2 SSID for it.

### The board resets on its own

Almost always an inadequate power supply. You'll see the boot banner print again for no reason.

Causes, in the order worth checking:

1. A thin or long USB cable. Try a short thick one first, this is the usual culprit.
2. A weak wall adapter. Use 1A or better.
3. Power taken from a USB hub or a TV's USB port rather than a proper adapter.

A 10 to 100uF capacitor across the board's 3V3 and GND pins is the standard fix if a better cable and adapter don't settle it. The radio pulls short hard current spikes when it transmits, and a supply that sags on those causes resets and odd WiFi behaviour that's much harder to diagnose.

### The button fires but the HTPC doesn't wake

The button side is working if you see three `SEND` lines with `ok`. So the problem is on the HTPC side or in the network. Check, in order:

- `target_mac` in `platformio.ini` matches the **wired** adapter, not the WiFi one.
- Wake-on-LAN enabled in BIOS.
- In Device Manager, on the wired adapter's Power Management tab: "Allow this device to wake the computer" ticked, and under Advanced, "Wake on Magic Packet" enabled.
- Windows Fast Startup turned off.
- Your access point actually forwards broadcasts from a wireless client to the wired network. If it doesn't, try the directed subnet broadcast instead of the limited one. See `WOL_BROADCAST_OCTETS` in the configure section.

### The light never turns green

The button is fine and the beacon isn't reaching it. In order of likelihood:

1. **The beacon isn't running on the HTPC.** Open Task Manager on the HTPC and look for a `powershell.exe`. Or just run `install.bat` again, it stops any existing copy first.
2. **Windows Defender or your execution policy blocked it.** `install.ps1` warns about this if the launcher ran but no process appeared.
3. **Wrong subnet in `ptr_heartbeat.ps1`.** Line 37. See the configure section.
4. **Port or magic string don't match** between `ptr_heartbeat.ps1` and `include/config.h`.
5. **The access point isn't forwarding broadcasts** from the wired HTPC to the wireless button. Client isolation or an AP isolation setting will do this.

The device's own serial log tells you which end is at fault. A line reading `HTPC listening for heartbeats on UDP 40404` means the button is listening and hearing nothing.

### Over-the-air upload fails with "Listen Failed"

Your build machine has more than one network adapter and the uploader picked the wrong one. Put your machine's real LAN address in `build_pc_ip` under `[setup]` in `platformio.ini`. See the configure section.

### No COM port appears

See step 1 of the flash procedure. It's a driver, or a charge-only cable.

---

## Reaching the device day to day

It lives at a fixed address set in the firmware rather than handed out by DHCP, `192.168.1.146` as shipped. Change `static_ip` in `platformio.ini` for your own network.

| I want to | Do this |
|---|---|
| See what it's doing | Browse to **http://192.168.1.146/** or **http://presstorevive.local/** |
| Update the firmware, no tools | Same page, **Upload a .bin**. Pick `.pio/build/nodemcuv2/firmware.bin` |
| Update from the project | `pio run -e ota --target upload` |
| Fix it after the WiFi password changes | Join its own network **PressToRevive-Setup**, browse to it, enter the new details |
| Read the serial log | Plug a **data** USB cable into the micro USB port, `pio device monitor` |

The recovery access point is the one that matters. If the device can't join your WiFi for three minutes, it raises its own network and serves a form for new credentials, which get saved to flash and override the ones compiled into the firmware. That's the answer to "you changed your WiFi password in two years and the enclosure has no data cable". It holds that network for ten minutes, then reboots and tries the real network again, so a router outage can't strand it there.

Two things to write down somewhere that isn't this device: the address above, and the recovery network's password, which is `RECOVERY_AP_PASSWORD` in your local `include/secrets.h`. You need the second one on precisely the day the device is unreachable, which is the day you can't look it up on the device.

---

## Notes on the implementation

### Prior art

The magic packet is built by **[a7md0/WakeOnLan](https://github.com/a7md0/WakeOnLan)** v1.1.7, MIT licensed, Copyright (c) 2019 a7md0. It's pinned to that exact version in `platformio.ini`.

The library's own repeat feature, `setRepeat(count, delayMs)`, is **not** used. Its repeat loop calls `delay()`, which would block the main loop for 200ms on every press and freeze the LED flash mid-press. The library is left at its default of one packet per call and the three-shot burst is driven by a non-blocking timer in `main.cpp` instead.

The firmware upload page is `ESP8266HTTPUpdateServer` from the core. The multipart parsing, the flash writing and the verification are all its job. What's written here is only the pages around it and the decision about when to raise the recovery AP.

### Versions are pinned on purpose

`platformio.ini` pins the platform version. This device is meant to still work years from now with nobody looking at it, and a floating version means a rebuild in 2029 quietly pulls a different core and behaves differently. As pinned: ESP8266 platform 4.2.1, which carries Arduino core 3.1.2. Verified by reading the installed toolchain.

### Nothing blocks

There's one `delay()` on the normal path, a 200ms wait in `setup()` before the boot banner so that USB serial has time to enumerate and the banner isn't lost. It runs once, before WiFi starts, and is nowhere near the button path.

WiFi state comes from event callbacks, not from polling `WiFi.status()` in the loop. The callbacks only set flags. All printing and all reconnect work happens back in `loop()` where it's safe.

Reconnection backs off 1s, 2s, 4s, 8s, 16s, then caps at 30s, so a router reboot doesn't produce a hammering retry storm or a wall of serial output.

### Radio sleep

Modem sleep parks the radio between beacons and costs tens of milliseconds to wake it. The device is mains powered, so there's nothing to save and every reason for the first packet to leave immediately. `WiFi.setSleepMode(WIFI_NONE_SLEEP)` turns it off. Note the spelling: on an ESP32 the same thing is `WiFi.setSleep(WIFI_PS_NONE)`, so a snippet copied from the wrong tutorial won't compile.

---

## The Modern Standby probe problem

**Historical. This is what led to the heartbeat above, kept because the reasoning is the interesting half of the story.**

The goal was for the LED to report whether the HTPC is actually up, rather than whether the button has WiFi. The LED side of that is trivial. The hard part is the question underneath it: **how does the button tell an awake machine apart from a sleeping one?**

On any normal PC you'd ping it. On this one, maybe not. Modern Standby is Microsoft's name for what used to be marketed as "connected standby". The machine isn't off. The network stack is deliberately kept alive so background tasks keep running while the screen is dark. **A machine in Modern Standby may well answer a ping perfectly happily**, in which case ping tells you nothing about whether Kodi is on the TV.

The three candidates that were weighed:

| Probe | Tells awake from Modern Standby? | Button side |
|---|---|---|
| ICMP ping | Unknown. Possibly not, see above. | Easy, but the answer might be worthless. |
| Kodi JSON-RPC request | Probably, if Kodi stops answering when suspended. Unverified. | Moderate. Needs Kodi's credentials in `secrets.h`. |
| Heartbeat from the HTPC | Yes, reliably. A process that's suspended stops sending. | Trivial. Listen on a UDP port. |

The heartbeat won because it's the only one of the three that's certain to work, since it depends on a process actually running rather than on a network stack answering. Its cost is a moving part on a machine the kids use, and a failure mode where the beacon dies and the LED lies about it.

Whichever probe you use, it has to be a pure input to the LED state, exactly as the LED is a pure output. It must never be able to delay or block a button press. That rules out the obvious Arduino ping wrappers whose `ping()` call returns a result directly, because returning a result means waiting for one, and waiting in `loop()` blows the budget.

---

## The enclosure

Three files in `cad/`. The two STLs and the laser drawing are all written by the two scripts beside them:

| File | What it is |
|---|---|
| `presstorevive_box.stl` | The box, 84 x 54 x 44mm. Print it open side up, floor on the bed. The four corner posts end underneath in a 45 degree slope, so it needs no supports. The one flat span is the 13.3mm top of the USB cable slot. **Not printed yet**, see the note below. |
| `presstorevive_lid.stl` | The lid, 79.2 x 49.2 x 3mm, with a 24.3mm hole for the arcade button, a 4.8mm hole for the LED and four holes for M3 bolts. |
| `presstorevive_lid.svg` | The same lid as a drawing for a laser cutter. Mine was cut to these sizes in 3mm acrylic. |

The lid drops into the box's lip and sits on a ledge 6mm below the rim. Four M3 bolts go down through the lid and cut their own thread in the 2.65mm holes in the posts.

One honest note: the box in the photo is an older project box I already had, and the box in `cad/` is a new one I drew to fit the same lid. Its bolt holes were checked against the lid's on the computer and line up, but it has not been printed.

`python cad/make_lid.py` writes the lid STL and the laser drawing from the numbers at the top of it. `python cad/make_box.py` takes its sizes from the lid and writes the box, and the numbers at the top of it (wall, height, cable slot) are there to be changed. Both need Python with `build123d`.

---

## Repository layout

```
platformio.ini            Build config. Your setup (target MAC, addresses, LED choice) is at the top. Versions pinned on purpose.
include/config.h          Pins, timings and colours.
include/secrets.h.example Template. Committed.
include/secrets.h         Your real credentials. Gitignored, you create it.
src/main.cpp              The firmware.
htpc/install.bat          Double click on the HTPC to install the beacon.
htpc/uninstall.bat        Double click to remove it completely.
htpc/install.ps1          Same job, PowerShell version.
htpc/uninstall.ps1        Same job, PowerShell version.
htpc/ptr_heartbeat.ps1    The beacon itself.
cad/                      The printable box and lid, the laser drawing, and the scripts that make them.
docs/photo.jpg            The finished button.
docs/publish/             The wiring picture and the script that draws it.
LICENSE                   MIT.
.gitignore
README.md
```

---

## Still to do

- **Test the recovery access point.** Point it at a WiFi network that doesn't exist, wait three minutes, watch the AP appear, set the real credentials back through the portal. Ten minutes and it needs no cable.
- **Final placement**, then re-read the signal strength from the status page. Everything recorded so far, -88dBm to -71dBm, was measured from an office two floors from where it will live. Treat it as a worst case.
- **Re-time the heartbeat evidence** under the current 8 second timeout. The figure quoted in the status table at the top was measured when it was 15.

---

## License

MIT, see `LICENSE`. That covers the firmware, the scripts for the HTPC, the box and lid in `cad/`, and this write-up. Use it, change it, print it; keep the notice.

The one dependency, a7md0/WakeOnLan, is MIT and is credited above.

## One thing that's public here

`platformio.ini` and `include/config.h` both hold the HTPC's wired MAC address. That's only useful to somebody already inside the network, so the risk is small, but it's a real detail about real hardware and anyone can see it. Replace it with a placeholder if you'd rather it weren't there.

The same two files also carry home network addresses (192.168.1.x), and the photo shows one on its label. No credentials are tracked. `include/secrets.h` is gitignored, and a scan of every tracked file found no WiFi credentials, no recovery password and no SSID.
