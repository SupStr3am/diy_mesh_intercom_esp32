"""GUI for the host mesh simulator.

Every device runs the real firmware code (see host_build.py). This window edits the
physical connections between devices and emulates the hardware: rotary encoder,
mute button and the three LEDs.
"""

import argparse
import math
import time
import tkinter as tk
from tkinter import ttk

from audio_monitor import MONITOR_ALL, MONITOR_OFF, AudioMonitor
from mesh_network import MeshNetwork

NODE_RADIUS = 26
REFRESH_MS = 150


class DevicePanel(ttk.LabelFrame):
    def __init__(self, parent, app, name):
        super().__init__(parent, text=name)
        self.app, self.name = app, name
        net = app.network

        self.info = ttk.Label(self, text="", justify="left")
        self.info.grid(row=0, column=0, columnspan=4, sticky="w")

        self.leds = tk.Canvas(self, width=120, height=34, highlightthickness=0)
        self.leds.grid(row=1, column=0, columnspan=2, sticky="w")
        self.led_items = [self.leds.create_oval(8 + i * 38, 4, 34 + i * 38, 30, fill="#222", outline="#888")
                          for i in range(3)]

        ttk.Button(self, text="<", width=3, command=lambda: net.turn_encoder(name, -1)).grid(row=1, column=2)
        ttk.Button(self, text=">", width=3, command=lambda: net.turn_encoder(name, 1)).grid(row=1, column=3)
        ttk.Button(self, text="Encoder SW (1× out, 2× mic, 3× battery)", command=lambda: net.press_encoder_button(name)
                   ).grid(row=2, column=0, columnspan=2, sticky="we")
        self.mute_pressed = tk.BooleanVar(value=False)
        ttk.Checkbutton(self, text="Mute (pressed)", variable=self.mute_pressed,
                        command=lambda: net.set_mute_pressed(name, self.mute_pressed.get())
                        ).grid(row=2, column=2, columnspan=2, sticky="we")
        ttk.Button(self, text="Beep", command=lambda: net.beep(name)).grid(row=3, column=0, sticky="we")

        self.battery = tk.IntVar(value=1050)
        ttk.Scale(self, from_=800, to=1250, variable=self.battery, orient="horizontal",
                  command=lambda _v: net.set_battery_millivolts(name, self.battery.get())
                  ).grid(row=3, column=1, columnspan=3, sticky="we")

        self.peers = ttk.Label(self, text="", justify="left", foreground="#333")
        self.peers.grid(row=4, column=0, columnspan=4, sticky="w")

        def wheel(event):
            net.turn_encoder(name, 1 if event.delta > 0 else -1)
        for widget in (self.leds, self.info):
            widget.bind("<MouseWheel>", wheel)

    def refresh(self):
        net = self.app.network
        device = net.devices.get(self.name)
        if device is None:
            return
        mac = ":".join(device.mac_hex[i:i + 2] for i in range(0, 12, 2))
        self.info.config(text=f"MAC {mac}\nVolume out {device.output_volume}  mic {device.mic_volume}  "
                              f"{'MUTED' if device.muted else 'live'}")
        top = max(1, net.config.get("MAX_LED_BRIGHTNESS", 16))
        for item, value in zip(self.led_items, net.led_values(self.name)):
            level = min(255, int(255 * value / top))
            self.leds.itemconfig(item, fill=f"#{level:02x}{level // 3:02x}00" if level else "#222")
        lines = [f"{peer}: {state}" for peer, state in sorted(net.reachable_via(self.name).items())]
        now = time.monotonic()
        for source, info in list(device.audio_from.items()):
            if now - info["time"] < 1.0:
                lines.append(f"hearing {net.name_of(source)} via {info['via']}")
        self.peers.config(text="Peers:\n" + ("\n".join(lines) if lines else "(none)"))


class SimulatorApp:
    def __init__(self, root, device_count):
        self.root = root
        root.title("DIY mesh intercom simulator")
        self.network = MeshNetwork()
        self.monitor = AudioMonitor()
        self.network.audio_listeners.append(self.monitor.hear)
        self.positions, self.panels = {}, {}
        self.selected = None
        self.dragging = None
        self.moved = False

        left = ttk.Frame(root)
        left.pack(side="left", fill="both", expand=True)
        bar = ttk.Frame(left)
        bar.pack(fill="x")
        for label, kind in (("Line", "line"), ("Ring", "ring"), ("Full", "full"), ("None", "none")):
            ttk.Button(bar, text=label, command=lambda k=kind: self.network.apply_preset(k)).pack(side="left")
        ttk.Button(bar, text="Add device", command=self.add_device).pack(side="left", padx=6)
        ttk.Button(bar, text="Remove selected", command=self.remove_selected).pack(side="left")
        ttk.Label(bar, text="  Listen:").pack(side="left")
        self.listen = ttk.Combobox(bar, state="readonly", width=14, values=[MONITOR_OFF, MONITOR_ALL])
        self.listen.set(MONITOR_OFF)
        self.listen.pack(side="left")
        self.listen.bind("<<ComboboxSelected>>", lambda _e: self.monitor.set_target(self.listen.get()))

        ttk.Label(left, text="Click a node, then another node, to connect/disconnect them. Drag to move.",
                  foreground="#555").pack(anchor="w")
        self.canvas = tk.Canvas(left, width=520, height=460, bg="#fafafa")
        self.canvas.pack(fill="both", expand=True)
        self.canvas.bind("<Button-1>", self.on_press)
        self.canvas.bind("<B1-Motion>", self.on_drag)
        self.canvas.bind("<ButtonRelease-1>", self.on_release)

        self.panel_frame = ttk.Frame(root)
        self.panel_frame.pack(side="right", fill="y")

        for _ in range(device_count):
            self.add_device(layout=False)
        self.network.apply_preset("line")
        self.layout()
        root.protocol("WM_DELETE_WINDOW", self.close)
        self.tick()

    def layout(self):
        names = list(self.network.devices)
        for index, name in enumerate(names):
            angle = 2 * math.pi * index / max(1, len(names)) - math.pi / 2
            self.positions[name] = (260 + 170 * math.cos(angle), 230 + 170 * math.sin(angle))

    def update_listen_choices(self):
        self.listen.config(values=[MONITOR_OFF, MONITOR_ALL, *self.network.devices])

    def add_device(self, layout=True):
        device = self.network.add_device()
        panel = DevicePanel(self.panel_frame, self, device.name)
        panel.pack(fill="x", padx=4, pady=2)
        self.panels[device.name] = panel
        self.positions[device.name] = (260, 230)
        self.update_listen_choices()
        if layout:
            self.layout()

    def remove_selected(self):
        name = self.selected
        if not name:
            return
        self.selected = None
        self.network.remove_device(name)
        self.panels.pop(name).destroy()
        self.positions.pop(name, None)
        self.update_listen_choices()
        if self.listen.get() == name:
            self.listen.set(MONITOR_OFF)
            self.monitor.set_target(MONITOR_OFF)

    def node_at(self, x, y):
        for name, (nx, ny) in self.positions.items():
            if (x - nx) ** 2 + (y - ny) ** 2 <= NODE_RADIUS ** 2:
                return name
        return None

    def on_press(self, event):
        self.dragging = self.node_at(event.x, event.y)
        self.moved = False
        if self.dragging is None:
            self.selected = None

    def on_drag(self, event):
        if self.dragging:
            self.moved = True
            self.positions[self.dragging] = (event.x, event.y)

    def on_release(self, _event):
        name, self.dragging = self.dragging, None
        if name is None or self.moved:
            return
        if self.selected and self.selected != name:
            self.network.toggle_link(self.selected, name)
            self.selected = None
        else:
            self.selected = name

    def draw(self):
        canvas = self.canvas
        canvas.delete("all")
        now = time.monotonic()
        for link in list(self.network.links):
            first, second = tuple(link)
            if first not in self.positions or second not in self.positions:
                continue
            activity = self.network.link_activity.get(link)
            active = activity is not None and now - activity[0] < 0.3
            canvas.create_line(*self.positions[first], *self.positions[second],
                               width=5 if active else 2, fill="#e67e00" if active else "#555")
        for name, (x, y) in self.positions.items():
            device = self.network.devices.get(name)
            speaking = device is not None and now - device.last_audio_out < 0.3
            chosen = name == self.selected
            canvas.create_oval(x - NODE_RADIUS, y - NODE_RADIUS, x + NODE_RADIUS, y + NODE_RADIUS,
                               fill="#9be59b" if speaking else "#cfe3ff",
                               outline="#d00" if chosen else "#345", width=3 if chosen else 1)
            canvas.create_text(x, y, text=name.replace("Device ", "D"))

    def tick(self):
        self.draw()
        for panel in self.panels.values():
            panel.refresh()
        self.root.after(REFRESH_MS, self.tick)

    def close(self):
        self.monitor.stop()
        self.network.close()
        self.root.destroy()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--devices", type=int, default=4, help="number of simulated devices")
    args = parser.parse_args()
    root = tk.Tk()
    SimulatorApp(root, max(1, args.devices))
    root.mainloop()


if __name__ == "__main__":
    main()
