# diy_mesh_intercom_esp32
A DIY Solution for an event intercom system using an esp32 and es8388

## Building and flashing

For a 4 MB ESP32, select **Minimal SPIFFS (1.9MB APP with OTA/128KB
SPIFFS)** as the partition scheme. The default scheme's 1.25 MiB application
slots are too small for this firmware. In Arduino IDE, choose it under
**Tools > Partition Scheme**.

Existing devices need the new partition table and firmware flashed over USB
once before OTA updates can work. Changing the partition table destroys data
in the old filesystem layout.

Local builds use `LOCAL_FIRMWARE_VERSION` in `Config.h` for update checks.
Update it as appropriate to the version the locally flashed firmware should be
treated as, in `release-vMAJOR.MINOR.PATCH` format. Only newer releases are
installed, so local changes can be replaced by a newer release. GitHub release
builds always use their release tag instead. An invalid version skips the
update check.

During the startup update check, the three LEDs bounce back and forth while
the device scans for `ICUpdate`, checks for a release, and installs an update.
They return to their normal display if the check finishes without a restart.
The update Wi-Fi must provide Internet access, working DNS, and outbound UDP
port 123 for clock synchronization. If synchronization times out, check those
requirements and that the network does not require a captive-portal login.