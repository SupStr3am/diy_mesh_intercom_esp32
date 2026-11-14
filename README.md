# diy_mesh_intercom_esp32
A DIY Solution for an event intercom system using an esp32 and es8388

The mesh audio packet carries up to 219 Opus bytes, matching the loopback packet limit.
All intercom devices must run firmware with the same audio packet layout; update every
device together when upgrading from the earlier 200-byte payload.

## Host simulator

Runs the **real firmware code** (`.ino`, `MeshManager`, `AudioManager`, `HardwareControls`, ...)
on Windows, one process per simulated device. Arduino, ESP-NOW and I2S are replaced by small
shims in `simulator/host/shim`; the firmware itself is not changed for this.

Prerequisites: Python 3 (with Tkinter), MinGW-w64 `g++` (on `PATH` or in `C:\gcc\mingw64\bin`)
and the Arduino `List` library (`~/Documents/Arduino/libraries/List`, or set `ARDUINO_LIBRARIES`).

Run: pick **Intercom simulator - 4 devices** (or 3) in VS Code Run and Debug, or
`python simulator/intercom_simulator.py --devices 4`. The first start compiles
`simulator/host/build/intercom_device.exe` (rebuilt when sources change;
`python simulator/host_build.py --force` to force).

- **Topology map**: click one node, then another, to connect/disconnect them physically. Packets
  only travel along connected links, so audio between non-neighbours is relayed by the devices
  in between. Presets: Line, Ring, Full, None. Drag nodes to move. Active links light up orange.
- **Per device**: random MAC, LED brightness, rotary encoder (`<` `>` or mouse wheel over the
  LEDs), encoder switch (1 press: output volume, 2: mic volume, 3: battery; turning only works while a volume mode is shown), latching mute switch, battery input slider, peer table
  (direct / via X / unreachable) and who it currently hears via which hop.
- **Listen**: choose a device (or all) to hear on your headphones. Each device sends its own beep.
- Routes need about 10-15 s to converge after changing the topology.

The controls live in the firmware (`HardwareControls.h/.cpp`); pins and limits are in `Config.h`:
mute button GPIO13, encoder CLK/DT/SW 34/35/32, LEDs 12/14/27.
The microphone is muted when the mute switch reads HIGH on GPIO13, including at startup.
Output and microphone volume settings are saved to nonvolatile storage on each change and
restored after reboot. Missing or invalid settings use the default volume; storage errors
are reported on the serial log. The simulator retains settings per simulated MAC address
within a simulator session only.

## On-demand phone dashboard

Press the rotary encoder button four times in quick succession (no more than 500 ms between
presses) to enable the local dashboard. The LEDs flash four times when it starts. Connect
your phone to the open Wi-Fi network `IC_` followed by the device's station MAC address
in uppercase without colons (for example `IC_021122334455`), then open
**http://192.168.4.1/** in a browser. The network has no internet connection; a phone may
warn about this or ask whether to remain connected. Four quick presses again turn it off.
It is off after every boot.

The page is read-only and shows the connected device's output volume, mic gain, mute
switch, last successful battery reading and its age, MAC address, Wi-Fi channel and
uptime. It refreshes every two seconds while open. A topology map uses already received
health and link-state messages, refreshing every five seconds without sending extra mesh
messages. Solid lines are current direct links to this device; dashed lines are last
reported links between other nodes and can be stale. Nodes in advertised neighbor lists
can appear before their own link-state message arrives. Other nodes' settings are not
available. Three-press battery behavior still occurs on the way to four presses.
The access point uses the mesh radio's current channel, without intentionally changing
the station interface. Wi-Fi clients and ESP-NOW share airtime, so activating or using the
page may cause audio interruptions or degradation; test with the intended number of nodes.
The host simulator does not model radio contention.
While the dashboard is enabled, serial output every five seconds reports the current and
expected channel, connected AP clients, received health/audio packet counts, and immediate
audio send errors, plus free heap, largest heap block, and audio task stack high-water marks
(bytes). HTTP request and response-error counts help diagnose browser
connectivity. These counters help distinguish phone association from mesh reception; they do not
report DHCP lease success. Decoder initialization failures log heap availability and retry
at most once per second per peer.
The TX and RX task stack reservations are configured in `Config.h`; their current sizes were
reduced to preserve heap for Wi-Fi and Opus after measuring stack use on the device. Monitor
the reported high-water marks under the intended number of talkers and audio conditions.

**Anyone nearby can connect to this password-free network and view the status page.**
Use it only where that is acceptable and turn it off when finished. No remote controls
are exposed.

Short synthesized startup, mute, and unmute chimes play locally through the speaker.
They are mixed with incoming audio, follow the output volume, and are not transmitted.
The startup chime is requested 1.5 seconds after the audio tasks start without blocking
the main loop; a new sound request replaces any chime still playing.

The battery divider is connected to GPIO2 (ADC2). On the original ESP32, Wi-Fi reserves
ADC2, so the firmware reads and caches the battery level before starting Wi-Fi and
ESP-NOW, displaying it for five seconds. Three encoder button presses attempt a fresh
reading; if successful it replaces the cached value, otherwise the last successful
reading is displayed. The cache is reset on reboot. LED3 lights at 25%, LED2 at 50%,
and LED1 at 75%. If no reading succeeds, the serial log reports the error and the battery
LEDs remain off. The legacy ADC driver and calibration coexist with the legacy I2S audio
driver. The simulator models ADC2 being unavailable after Wi-Fi starts: moving the battery
slider after startup does not change the cached level.

Limitations: Opus is replaced by a mu-law stand-in, and the simulated CPU is cooperatively
scheduled, so timing differs from the ESP32.

Tests: `cd simulator; python -m unittest test_mesh_network -v`