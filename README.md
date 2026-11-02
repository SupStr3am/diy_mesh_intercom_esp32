# diy_mesh_intercom_esp32
A DIY Solution for an event intercom system using an esp32 and es8388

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
  LEDs), encoder switch (toggles output/mic volume), mute button, battery slider, peer table
  (direct / via X / unreachable) and who it currently hears via which hop.
- **Listen**: choose a device (or all) to hear on your headphones. Each device sends its own beep.
- Routes need about 10-15 s to converge after changing the topology.

The controls live in the firmware (`HardwareControls.h/.cpp`); pins and limits are in `Config.h`:
mute button GPIO13, encoder CLK/DT/SW 34/35/32, LEDs 12/14/27.

Limitations: Opus is replaced by a mu-law stand-in, and the simulated CPU is cooperatively
scheduled, so timing differs from the ESP32.

Tests: `cd simulator; python -m unittest test_mesh_network -v`