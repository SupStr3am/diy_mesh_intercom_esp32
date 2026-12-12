# DIY ESP32 mesh intercom

An experimental, battery-powered voice intercom for ESP32 boards with an ES8388 audio codec. Devices discover one another over ESP-NOW, exchange Opus audio, and relay traffic across known mesh links. No router is needed for intercom operation.

The firmware also provides physical volume and mute controls, a battery indicator, an optional local web dashboard, and startup firmware updates from GitHub releases. Radio range, audio quality, reliability, and practical network size depend on hardware and testing; this is not a safety-critical communication system.

## Hardware

The default configuration targets a 4 MB ESP32 with an ES8388, headset, rotary encoder with push button, mute switch, three LEDs, and a battery voltage divider. Verify your board wiring and electrical limits before connecting power. Pins and audio settings are in `Config.h`.

| Signal | ESP32 GPIO |
| --- | ---: |
| ES8388 I2C SDA / SCL | 21 / 22 |
| ES8388 I2S MCLK / BCLK / LRCLK | 0 / 18 / 25 |
| ES8388 I2S data out / data in | 33 / 26 |
| Encoder CLK / DT / push button | 34 / 35 / 32 |
| Mute switch | 13 |
| LEDs 1 / 2 / 3 | 12 / 14 / 27 |
| Battery ADC | 39 |

The encoder's CLK/DT inputs require external pull-ups. The battery measurement assumes a 27 kΩ / 10 kΩ divider and maps 3.40–4.15 V to 0–100%; adjust for your hardware. GPIO 0 and 12 are boot-strapping pins: connected circuits must not prevent the ESP32 from booting.

## Controls

Press the encoder button in quick succession (at most 2 seconds between presses):

| Presses | Action |
| --- | --- |
| 1 | Show output volume; turn the encoder to adjust |
| 2 | Show microphone gain; turn the encoder to adjust |
| 3 | Show battery level |
| 4 | Select talk group; turn to preview, then wait for the window to close |

Hold the encoder button for 5 seconds to toggle the dashboard access point. Keep holding until 10 seconds to reset output volume and microphone gain to their defaults and talk group to 1. All three LEDs flash rapidly for 2 seconds, then the device restarts. A reset also toggles the dashboard at 5 seconds; it does not erase dashboard credentials or other settings.
The first press still selects output volume immediately.

Volumes range from 0 to 60 and default to 20. Volumes and the active talk group are saved in persistent storage. There are three talk groups, numbered 1 to 3; group 1 is the default. In group selection, the LED corresponding to the previewed group blinks. Turning wraps between groups 1 and 3. The selection becomes active when the window closes, initially after 5 seconds or 2 seconds after the last turn. A dashboard selection takes effect immediately and cancels any encoder preview.

The three LEDs show a volume bar, mirrored for microphone gain. Battery LEDs 3, 2, and 1 light at 25%, 50%, and 75%, respectively. The physical mute switch mutes the microphone; startup, mute, and unmute play short tones. On dashboard activation the LEDs climb from 1 to 123, then flash three times. On deactivation they flash three times, then descend from 123 to 1 and turn off before the normal LED display resumes.

When the displayed battery level falls to 10% or lower, a short warning plays once after any current tone. It re-arms when the displayed level rises above 10%. No warning sound plays if the device starts at 10% or lower; it must first rise above 10% and then fall again. Below 5%, all LEDs blink once per second, temporarily yielding to control displays and other LED indications.

Both warnings use the existing smoothed battery reading, sampled every 5 seconds. The displayed value and warnings can therefore lag behind a sudden voltage drop.

## Local build and USB flash

Install the ESP32 Arduino core and libraries used by the release build:

- ESP32 Arduino core **3.3.12**
- Arduino libraries **PCMFlow 0.2.1** and **PCMFlowOpus 0.2.0**

Open the sketch in VS Code with your Arduino tooling, select the ESP32 board and serial port, and choose **Minimal SPIFFS (1.9MB APP with OTA/128KB SPIFFS)** for a 4 MB board. Do not enable flash erase for ordinary uploads. Other settings used for releases are listed in `.github/workflows/release.yml`.

Create `LocalConfig.h` next to the sketch. It is ignored by Git:

```cpp
#pragma once
#define LOCAL_DASHBOARD_AP_PASSWORD "choose-a-unique-password"
#define LOCAL_FIRMWARE_VERSION "release-v1.2.3"
```

Replace the example password with your own **8–63 printable ASCII characters**. Choose the local baseline version deliberately in `release-vMAJOR.MINOR.PATCH` form: OTA installs only releases newer than this value, and can replace local modifications. If the local version is missing or invalid, the OTA check is skipped. Release builds use their own tag instead.

Upload once normally over USB. On startup the local build saves the password to device persistent storage **before** checking for OTA updates. Later release firmware reads that saved password and leaves it unchanged. To change it, edit the ignored local file and upload locally again. If storage or the password is unavailable, the dashboard stays disabled and serial output explains why.

The previous dashboard password was tracked in Git history: **replace it**, even though it has been removed from the current source. Ignoring `LocalConfig.h` does not encrypt it; local firmware images and build output may also contain the password. Do not share them. Flash erase or repartitioning can erase persistent settings and require another local provisioning flash. Devices with an older partition layout need the new partition table flashed over USB; that migration can destroy existing filesystem data.

## Dashboard

Hold the encoder button for 5 seconds to enable the AP. Connect to `IC_` followed by the device MAC address using the provisioned password, then open the captive portal or the address printed in the serial monitor. Only one Wi-Fi client is allowed.

The local view shows battery, microphone state, Wi-Fi channel, uptime, MAC address, running firmware version, adjustable volumes, talk group buttons, and memory/audio diagnostics for the connected device. Heap and stack values are in bytes; stack headroom is the minimum observed since boot, and decoder initialization failures are counted since boot. These are not a complete error log. The network view shows each node's last advertised talk group and other status; the topology map shows discovered nodes and links. Remote status updates periodically, and stale or incomplete data is indicated. Network status is read-only. Hold the encoder button for 5 seconds again to disable the dashboard.

The dashboard uses HTTP, not HTTPS, and anyone connected to its AP can adjust local volumes. ESP-NOW mesh traffic is not encrypted. Use a unique password and do not rely on the system for confidential communication.

## OTA updates

At startup, the serial monitor shows the running firmware version, even if the update check is skipped. When battery is at least 50% and the running firmware has a valid version, the device scans for an Internet-connected Wi-Fi network named `ICUpdate` (password `icupdate`). These update-network credentials are public defaults in the firmware, not the dashboard password. The updater synchronizes time, checks the latest GitHub release, and installs a newer `intercom-esp32.bin` into the inactive OTA application slot before restarting.

The update network needs Internet access, working DNS, outbound UDP port 123 for time synchronization, and no captive-portal login. The LEDs animate during the check and return to normal if it completes without an update. A failed check leaves the current firmware running. The update downloads over HTTPS using the ESP32 certificate bundle; this project does not add a separate firmware-signature verification step.

GitHub release tags must be `release-vMAJOR.MINOR.PATCH`. The release workflow embeds the tag, builds with the OTA partition scheme, checks the application slot size, and publishes the application and USB-flashing images. An OTA update does not edit `LocalConfig.h`: the running image uses the version embedded in that image. Every eligible startup still performs an update check even if the image is current; scanning, connecting, and clock synchronization can delay startup without an update being installed.

## Mesh and audio

Nodes broadcast health messages every 500 ms and status/link advertisements every 5 seconds. A neighbour counts as direct while any frame from it (health, advertisement or audio) was heard within the last 3 seconds; advertisements are considered stale after 30 seconds. ESP-NOW runs at 12 Mbit/s instead of the 1 Mbit/s default so that audio from four or more devices does not saturate the channel; audio is only relayed through other nodes when a peer is not heard directly. Audio is captured as 24 kHz mono and, while a peer is reachable, encoded in 40 ms Opus frames at a configured 32 kbit/s. Frames are not sent while the microphone expander is closed (`TX_SILENCE_SUPPRESSION`), and a receiver frees a talker's Opus decoder after 3 seconds of silence to save heap. Audio is routed to known peers with a hop limit, buffered for jitter (queues deeper than 5 packets are trimmed to keep latency low), and mixed for playback. The microphone expander reduces quiet background noise; its thresholds are configurable and may need headset-specific tuning.

Only audio from the currently selected talk group is played. Nodes still send and relay audio for all groups, so a node in another group can relay between two matching nodes. Talk groups do not reduce mesh traffic and are not encryption or private channels.

All devices must use this firmware version and share the same Wi-Fi channel. Audio and status advertisement packet formats have changed; mixed old and new firmware is unsupported and can break discovery, audio and relaying. Older nodes cannot enforce talk-group isolation. The dashboard uses the mesh channel. Discovery and throughput are limited by ESP-NOW peer capacity, memory, radio conditions, and traffic; topology may be incomplete or temporarily stale. Known peer records and their audio decoders are retained until reboot, so many different devices appearing over time can exhaust resources. There is no guarantee that every advertised node is reachable.

## Tests and troubleshooting

Run the host tests with Node.js and a C++ compiler on `PATH`:

```sh
node --test tests/*.test.cjs
```

If your shell does not expand wildcards, pass the test filenames individually. The release workflow shows the full `arduino-cli` build command. Host tests do not replace testing with real devices.

- Use the serial monitor at **115200 baud** for initialization, OTA, mesh, audio, and dashboard diagnostics.
- If OTA is skipped, check the local baseline version, battery reading, update network, and partition scheme. A release must be newer than the running baseline.
- If the dashboard will not start, verify local provisioning, password format, free heap, and the serial error; enable it by holding the encoder button for 5 seconds.
- If nodes disconnect or audio fails, check power, headset/codec wiring, Wi-Fi channel and radio range, then test one node, two nodes, and a third joining. Record serial errors and dashboard heap/channel diagnostics for investigation.
