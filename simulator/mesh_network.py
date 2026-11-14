"""Headless core of the simulator.

Every simulated device is the real firmware compiled for the host (see host_build.py).
This module starts one process per device, routes their ESP-NOW frames along an
editable topology of physical links and keeps the state reported by the devices.
"""

import queue
import os
import random
import re
import subprocess
import tempfile
import threading
import time
from collections import deque
from itertools import combinations
from pathlib import Path

import host_build

BROADCAST = "FFFFFFFFFFFF"
TONE_FREQUENCIES = (440, 494, 523, 587, 659, 784, 880, 988)
ENCODER_STEP_SECONDS = 0.006
ACTIVITY_SECONDS = 0.5

_CONSTANT = re.compile(r"static\s+constexpr\s+[\w:]+\s+(\w+)\s*=\s*(-?[0-9.]+)f?\s*;")


def load_config(path=None):
    """Reads the numeric constants (pins, volumes, ...) from the firmware's Config.h."""
    path = Path(path) if path else host_build.PROJECT_ROOT / "Config.h"
    config = {}
    for name, value in _CONSTANT.findall(path.read_text(encoding="utf-8")):
        config[name] = float(value) if "." in value else int(value)
    return config


def random_mac(used=()):
    """Random locally administered unicast MAC address."""
    while True:
        mac = bytearray(random.randbytes(6))
        mac[0] = (mac[0] & 0xFE) | 0x02
        if bytes(mac) not in used:
            return bytes(mac)


def link_key(first, second):
    return frozenset((first, second))


class Device:
    def __init__(self, name, mac, tone):
        self.name = name
        self.mac = mac
        self.tone = tone
        self.process = None
        self.write_lock = threading.Lock()
        self.ready = threading.Event()
        self.pins_out = {}
        self.output_volume = None
        self.mic_volume = None
        self.muted = False
        self.peers = {}  # mac hex -> (direct, next hop mac hex or None)
        self.topology = {}  # mac hex -> (direct, advertised direct neighbors)
        self.audio_from = {}  # source mac hex -> {"time", "via", "packets"}
        self.audio_out_bytes = 0
        self.last_audio_out = 0.0
        self.sent = {"health": 0, "lsa": 0, "audio": 0}
        self.logs = deque(maxlen=300)
        self.encoder_lock = threading.Lock()

    @property
    def mac_hex(self):
        return self.mac.hex().upper()

    def send(self, line):
        with self.write_lock:
            try:
                self.process.stdin.write((line + "\n").encode())
                self.process.stdin.flush()
            except (OSError, ValueError):
                pass


class MeshNetwork:
    def __init__(self, executable=None, config=None):
        self.executable = Path(executable) if executable else host_build.build()
        self.config = config or load_config()
        self.devices = {}
        self.links = set()
        self.link_activity = {}
        self.audio_listeners = []
        self.frame_sizes = None
        self._preferences_dir = tempfile.TemporaryDirectory(prefix="intercom-prefs-")
        self._lock = threading.RLock()
        self._tone_cursor = random.randrange(len(TONE_FREQUENCIES))

    # ------------------------------------------------------------ devices

    def add_device(self, name=None, mac=None, tone=None, mute_pressed=False, battery_millivolts=1050,
                   preferences_path=None):
        with self._lock:
            if name is None:
                number = next(n for n in range(1, 1000) if f"Device {n}" not in self.devices)
                name = f"Device {number}"
            if name in self.devices:
                raise ValueError(f"Device name already in use: {name}")
            used = {device.mac for device in self.devices.values()}
            mac = mac or random_mac(used)
            if tone is None:
                tone = TONE_FREQUENCIES[self._tone_cursor % len(TONE_FREQUENCIES)]
                self._tone_cursor += 1
            device = Device(name, mac, tone)
            self.devices[name] = device

        environment = os.environ.copy()
        if preferences_path is None:
            preferences_path = Path(self._preferences_dir.name) / f"{device.mac_hex}.txt"
        environment["INTERCOM_PREFS_FILE"] = str(preferences_path)
        device.process = subprocess.Popen(
            [str(self.executable), "--mac", device.mac_hex, "--tone", str(tone),
             "--seed", str(int.from_bytes(mac[:4], "big")),
             "--mute-pressed", "1" if mute_pressed else "0",
             "--battery-mv", str(battery_millivolts)],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, env=environment,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        )
        threading.Thread(target=self._read_loop, args=(device,), daemon=True).start()
        return device

    def remove_device(self, name):
        with self._lock:
            device = self.devices.pop(name, None)
            self.links = {link for link in self.links if name not in link}
        if device is not None:
            self._stop(device)

    def _stop(self, device):
        device.send("QUIT")
        try:
            device.process.wait(timeout=2)
        except subprocess.TimeoutExpired:
            device.process.kill()
        for stream in (device.process.stdin, device.process.stdout):
            try:
                stream.close()
            except OSError:
                pass

    def wait_ready(self, timeout=10.0):
        deadline = time.monotonic() + timeout
        for device in list(self.devices.values()):
            if not device.ready.wait(max(0.0, deadline - time.monotonic())):
                raise TimeoutError(f"{device.name} did not start")

    def close(self):
        for name in list(self.devices):
            self.remove_device(name)
        self._preferences_dir.cleanup()

    def name_of(self, mac_hex):
        for device in self.devices.values():
            if device.mac_hex == mac_hex.upper():
                return device.name
        return mac_hex

    # ------------------------------------------------------------ topology

    def is_linked(self, first, second):
        return link_key(first, second) in self.links

    def set_link(self, first, second, connected):
        if first == second or first not in self.devices or second not in self.devices:
            return
        with self._lock:
            if connected:
                self.links.add(link_key(first, second))
            else:
                self.links.discard(link_key(first, second))

    def toggle_link(self, first, second):
        self.set_link(first, second, not self.is_linked(first, second))

    def neighbors(self, name):
        with self._lock:
            return [next(iter(link - {name})) for link in self.links if name in link]

    def apply_preset(self, kind, names=None):
        names = list(names if names is not None else self.devices)
        with self._lock:
            self.links = set()
            if kind == "line":
                pairs = zip(names, names[1:])
            elif kind == "ring":
                pairs = zip(names, names[1:] + names[:1]) if len(names) > 2 else zip(names, names[1:])
            elif kind == "full":
                pairs = combinations(names, 2)
            elif kind == "none":
                pairs = ()
            else:
                raise ValueError(f"Unknown preset: {kind}")
            for first, second in pairs:
                self.links.add(link_key(first, second))

    # ------------------------------------------------------------ device output handling

    def _read_loop(self, device):
        for raw in device.process.stdout:
            line = raw.decode("utf-8", errors="replace").strip()
            if line:
                self._handle(device, line)

    def _handle(self, device, line):
        command, _, rest = line.partition(" ")
        if command == "TX":
            dest, _, payload = rest.partition(" ")
            self._route(device, dest, bytes.fromhex(payload))
        elif command == "AUDIO_OUT":
            pcm = bytes.fromhex(rest)
            device.audio_out_bytes += len(pcm)
            device.last_audio_out = time.monotonic()
            for listener in list(self.audio_listeners):
                listener(device.name, pcm)
        elif command == "PIN":
            pin, value = rest.split()
            device.pins_out[int(pin)] = int(value)
        elif command == "STATE":
            out, mic, muted = (int(v) for v in rest.split())
            device.output_volume, device.mic_volume, device.muted = out, mic, bool(muted)
        elif command == "PEERS":
            peers = {}
            for token in rest.split():
                mac, kind, hop = token.split(",")
                peers[mac] = (kind == "D", None if hop == "-" else hop)
            device.peers = peers
        elif command == "TOPOLOGY":
            nodes = {}
            for token in rest.split():
                fields = token.split(",")
                nodes[fields[0]] = (fields[1] == "D", fields[2:])
            device.topology = nodes
        elif command == "READY":
            sizes = rest.split()
            if len(sizes) == 3:
                self.frame_sizes = {"health": int(sizes[0]), "lsa": int(sizes[1]), "audio": int(sizes[2])}
            device.ready.set()
        elif command == "LOG":
            device.logs.append(rest)

    def _classify(self, frame):
        sizes = self.frame_sizes or {"health": 7, "lsa": 56, "audio": 236}
        for kind, size in sizes.items():
            if len(frame) == size:
                return kind
        return "other"

    def _route(self, source, dest_mac, frame):
        """Delivers a frame to the devices that are physically linked to the sender."""
        kind = self._classify(frame)
        if kind in source.sent:
            source.sent[kind] += 1
        now = time.monotonic()
        for neighbor_name in self.neighbors(source.name):
            neighbor = self.devices.get(neighbor_name)
            if neighbor is None or (dest_mac != BROADCAST and neighbor.mac_hex != dest_mac):
                continue
            neighbor.send(f"RX {source.mac_hex} {frame.hex().upper()}")
            self.link_activity[link_key(source.name, neighbor.name)] = (now, kind)
            if kind == "audio" and frame[6:12] == neighbor.mac:
                origin = frame[0:6].hex().upper()
                info = neighbor.audio_from.setdefault(origin, {"packets": 0})
                info.update(time=now, via=source.name)
                info["packets"] += 1

    # ------------------------------------------------------------ controls

    def set_pin(self, name, pin, level):
        self.devices[name].send(f"PIN {pin} {1 if level else 0}")

    def tap(self, name, pin, hold=0.06):
        """Presses a button (active low) for a short time."""
        def run():
            self.set_pin(name, pin, 0)
            time.sleep(hold)
            self.set_pin(name, pin, 1)
        threading.Thread(target=run, daemon=True).start()

    def turn_encoder(self, name, direction):
        """Emulates one detent of the rotary encoder as a quadrature signal."""
        device = self.devices[name]
        clk, dt = self.config["PIN_ENCODER_CLK"], self.config["PIN_ENCODER_DT"]
        steps = ([(clk, 0), (dt, 0), (clk, 1), (dt, 1)] if direction > 0
                 else [(dt, 0), (clk, 0), (dt, 1), (clk, 1)])

        def run():
            with device.encoder_lock:
                for pin, level in steps:
                    self.set_pin(name, pin, level)
                    time.sleep(ENCODER_STEP_SECONDS)
        threading.Thread(target=run, daemon=True).start()

    def press_encoder_button(self, name):
        self.tap(name, self.config["PIN_ENCODER_SW"])

    def set_mute_pressed(self, name, pressed):
        self.set_pin(name, self.config["PIN_MUTE_BUTTON"], 1 if pressed else 0)

    def beep(self, name):
        self.devices[name].send("BEEP")

    def set_battery_millivolts(self, name, millivolts):
        self.devices[name].send(f"ADC {self.config['PIN_BATTERY_ADC']} {int(millivolts)}")

    def led_values(self, name):
        pins = (self.config["PIN_LED_1"], self.config["PIN_LED_2"], self.config["PIN_LED_3"])
        return tuple(self.devices[name].pins_out.get(pin, 0) for pin in pins)

    # ------------------------------------------------------------ queries

    def reachable_via(self, name):
        """Peer table of a device as {peer name: ('direct' | 'via <name>' | 'unreachable')}."""
        table = {}
        for mac, (direct, hop) in dict(self.devices[name].peers).items():
            if direct:
                table[self.name_of(mac)] = "direct"
            elif hop:
                table[self.name_of(mac)] = f"via {self.name_of(hop)}"
            else:
                table[self.name_of(mac)] = "unreachable"
        return table
