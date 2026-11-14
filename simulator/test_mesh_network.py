import time
import subprocess
import tempfile
import unittest
from pathlib import Path

import host_build
from mesh_network import MeshNetwork, load_config


def wait_for(condition, timeout, interval=0.1):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if condition():
            return True
        time.sleep(interval)
    return False


class ConfigTests(unittest.TestCase):
    def test_pins_come_from_firmware_config(self):
        config = load_config()
        self.assertEqual(config["PIN_ENCODER_CLK"], 34)
        self.assertEqual(config["PIN_ENCODER_DT"], 35)
        self.assertEqual(config["PIN_ENCODER_SW"], 32)
        self.assertEqual(config["PIN_MUTE_BUTTON"], 13)
        self.assertEqual((config["PIN_LED_1"], config["PIN_LED_2"], config["PIN_LED_3"]), (12, 14, 27))
        self.assertEqual(config["MAX_VOLUME"], 50)
        self.assertEqual(config["BATTERY_MAX_VOLTAGE"], 4.15)


class AudioQueueTests(unittest.TestCase):
    def test_loss_late_frames_and_sequence_wrap(self):
        root = host_build.PROJECT_ROOT
        host = host_build.HOST_DIR
        with tempfile.TemporaryDirectory() as temporary:
            executable = Path(temporary) / "test_audio_queue.exe"
            subprocess.run([
                host_build.find_compiler(), "-std=gnu++17", "-DHOST_BUILD",
                "-I", str(host / "shim"), "-I", str(root),
                "-I", str(host_build.find_list_library()),
                str(host / "test_audio_queue.cpp"), str(root / "Peer.cpp"),
                "-o", str(executable), "-static",
            ], check=True)
            subprocess.run([str(executable)], check=True)

    def test_sound_effects_mix_with_existing_audio(self):
        root = host_build.PROJECT_ROOT
        host = host_build.HOST_DIR
        with tempfile.TemporaryDirectory() as temporary:
            executable = Path(temporary) / "test_sound_effects.exe"
            subprocess.run([
                host_build.find_compiler(), "-std=gnu++17", "-DHOST_BUILD",
                "-I", str(host / "shim"), "-I", str(root),
                "-I", str(host_build.find_list_library()),
                str(host / "test_sound_effects.cpp"), str(root / "SoundEffects.cpp"),
                "-o", str(executable), "-static",
            ], check=True)
            subprocess.run([str(executable)], check=True)


class TopologyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.network = MeshNetwork()
        for _ in range(4):
            cls.network.add_device()

    @classmethod
    def tearDownClass(cls):
        cls.network.close()

    def test_presets_and_toggle(self):
        names = list(self.network.devices)
        self.network.apply_preset("line")
        self.assertEqual(len(self.network.links), 3)
        self.assertTrue(self.network.is_linked(names[0], names[1]))
        self.assertFalse(self.network.is_linked(names[0], names[2]))
        self.network.apply_preset("ring")
        self.assertEqual(len(self.network.links), 4)
        self.network.apply_preset("full")
        self.assertEqual(len(self.network.links), 6)
        self.network.toggle_link(names[0], names[1])
        self.assertFalse(self.network.is_linked(names[1], names[0]))
        self.assertEqual(sorted(self.network.neighbors(names[0])), sorted([names[2], names[3]]))

    def test_unique_macs(self):
        macs = {device.mac for device in self.network.devices.values()}
        self.assertEqual(len(macs), 4)


class ControlsTests(unittest.TestCase):
    def test_dashboard_and_four_press_led_feedback(self):
        root = host_build.PROJECT_ROOT
        host = host_build.HOST_DIR
        with tempfile.TemporaryDirectory() as temporary:
            executable = Path(temporary) / "test_web_dashboard.exe"
            subprocess.run([
                host_build.find_compiler(), "-std=gnu++17", "-DHOST_BUILD",
                "-I", str(host / "shim"), "-I", str(root),
                "-I", str(host_build.find_list_library()),
                str(host / "test_web_dashboard.cpp"), str(root / "HardwareControls.cpp"),
                str(root / "WebDashboard.cpp"), "-o", str(executable), "-static",
            ], check=True)
            subprocess.run([str(executable)], check=True)

    def test_dashboard_toggle_preserves_mesh_traffic(self):
        network = MeshNetwork()
        try:
            device = network.add_device()
            peer = network.add_device()
            network.set_link(device.name, peer.name, True)
            network.wait_ready()
            self.assertTrue(wait_for(lambda: device.sent["audio"] > 0, 5))
            self.assertTrue(wait_for(lambda: device.audio_from.get(peer.mac_hex, {}).get("packets", 0) > 5, 5))
            self.assertTrue(wait_for(lambda: device.audio_out_bytes > 0, 5))
            for _ in range(4):
                network.press_encoder_button(device.name)
                time.sleep(0.13)
            self.assertTrue(wait_for(lambda: any(
                line.startswith("Dashboard enabled: IC_" + device.mac_hex)
                for line in device.logs), 3))
            sent = device.sent["audio"]
            received = device.audio_from[peer.mac_hex]["packets"]
            played = device.audio_out_bytes
            network.beep(peer.name)
            self.assertTrue(wait_for(lambda: device.sent["audio"] > sent, 3))
            self.assertTrue(wait_for(lambda: device.audio_from[peer.mac_hex]["packets"] > received, 3))
            self.assertTrue(wait_for(lambda: device.audio_out_bytes > played, 3))
            time.sleep(0.7)
            for _ in range(4):
                network.press_encoder_button(device.name)
                time.sleep(0.13)
            self.assertTrue(wait_for(lambda: "Dashboard disabled" in device.logs, 3))
            sent = device.sent["audio"]
            received = device.audio_from[peer.mac_hex]["packets"]
            played = device.audio_out_bytes
            network.beep(peer.name)
            self.assertTrue(wait_for(lambda: device.sent["audio"] > sent, 3))
            self.assertTrue(wait_for(lambda: device.audio_from[peer.mac_hex]["packets"] > received, 3))
            self.assertTrue(wait_for(lambda: device.audio_out_bytes > played, 3))
        finally:
            network.close()

    def test_topology_snapshot_tracks_direct_and_advertised_links(self):
        network = MeshNetwork()
        try:
            first, second, third = (network.add_device() for _ in range(3))
            network.set_link(first.name, second.name, True)
            network.set_link(second.name, third.name, True)
            network.wait_ready()
            self.assertTrue(wait_for(lambda: first.topology.get(second.mac_hex, (False, []))[0], 8))
            self.assertTrue(wait_for(lambda: third.mac_hex in first.topology.get(second.mac_hex, (False, []))[1], 15))
            self.assertTrue(wait_for(lambda: third.mac_hex in first.topology, 15))
            self.assertFalse(first.topology[third.mac_hex][0])
            network.set_link(first.name, second.name, False)
            self.assertTrue(wait_for(lambda: not first.topology.get(second.mac_hex, (True, []))[0], 6))
        finally:
            network.close()

    def test_decoder_initialization_failure_retries_and_recovers(self):
        network = MeshNetwork()
        try:
            device, peer = network.add_device(), network.add_device()
            network.wait_ready()
            device.send("DECODER_FAIL 1")
            time.sleep(0.1)
            network.set_link(device.name, peer.name, True)
            self.assertTrue(wait_for(lambda: any(
                "Opus decoder initialization failed" in line for line in device.logs), 8))
            time.sleep(2.2)
            failures = [line for line in device.logs if "Opus decoder initialization failed" in line]
            self.assertLessEqual(len(failures), 4, failures)
            played = device.audio_out_bytes
            device.send("DECODER_FAIL 0")
            time.sleep(1.1)
            network.beep(peer.name)
            self.assertTrue(wait_for(lambda: device.audio_out_bytes > played, 5))
        finally:
            network.close()

    def test_battery_refresh_success_then_failure_uses_latest_value(self):
        root = host_build.PROJECT_ROOT
        host = host_build.HOST_DIR
        with tempfile.TemporaryDirectory() as temporary:
            executable = Path(temporary) / "test_battery_refresh.exe"
            subprocess.run([
                host_build.find_compiler(), "-std=gnu++17", "-DHOST_BUILD",
                "-I", str(host / "shim"), "-I", str(root),
                "-I", str(host_build.find_list_library()),
                str(host / "test_battery_refresh.cpp"), str(root / "HardwareControls.cpp"),
                "-o", str(executable), "-static",
            ], check=True)
            subprocess.run([str(executable)], check=True)

    def test_startup_and_mute_sounds_without_received_audio(self):
        network = MeshNetwork()
        try:
            device = network.add_device()
            network.wait_ready()
            time.sleep(0.5)
            self.assertEqual(device.audio_out_bytes, 0)
            self.assertTrue(wait_for(lambda: device.audio_out_bytes > 0, 3))
            time.sleep(0.6)
            before_mute = device.audio_out_bytes

            network.set_mute_pressed(device.name, True)
            self.assertTrue(wait_for(lambda: device.muted, 3))
            self.assertTrue(wait_for(lambda: device.audio_out_bytes > before_mute, 3))
            time.sleep(0.3)
            before_unmute = device.audio_out_bytes

            network.set_mute_pressed(device.name, False)
            self.assertTrue(wait_for(lambda: not device.muted, 3))
            self.assertTrue(wait_for(lambda: device.audio_out_bytes > before_unmute, 3))
            self.assertEqual(device.sent["audio"], 0)
        finally:
            network.close()

    def test_boot_battery_voltage_drives_led_thresholds(self):
        network = MeshNetwork()
        try:
            cases = [
                (920, (0, 0, 0)),
                (969, (0, 0, 0)),
                (970, (0, 0, 16)),
                (1020, (0, 0, 16)),
                (1021, (0, 16, 16)),
                (1070, (0, 16, 16)),
                (1071, (16, 16, 16)),
                (1220, (16, 16, 16)),
            ]
            devices = [(network.add_device(battery_millivolts=mv), expected) for mv, expected in cases]
            network.wait_ready()
            for (millivolts, _), (device, expected) in zip(cases, devices):
                with self.subTest(millivolts=millivolts):
                    self.assertTrue(any("Battery:" in line for line in device.logs), list(device.logs))
                    self.assertEqual(network.led_values(device.name), expected)
        finally:
            network.close()

    def test_boot_battery_display_expires_and_is_cached(self):
        network = MeshNetwork()
        try:
            start = time.monotonic()
            device = network.add_device(battery_millivolts=1220)
            self.assertTrue(wait_for(lambda: network.led_values(device.name) == (16, 16, 16), 3))
            network.wait_ready()
            network.set_battery_millivolts(device.name, 920)
            time.sleep(max(0, 4.0 - (time.monotonic() - start)))
            self.assertEqual(network.led_values(device.name), (16, 16, 16))
            self.assertTrue(wait_for(lambda: network.led_values(device.name) == (0, 0, 0), 3))
            self.assertLess(time.monotonic() - start, 6.5)

            for _ in range(3):
                network.press_encoder_button(device.name)
                time.sleep(0.1)
            self.assertTrue(wait_for(lambda: network.led_values(device.name) == (16, 16, 16), 3))
            self.assertTrue(any("Battery ADC read failed" in line for line in device.logs))
            self.assertTrue(any("Using last successful battery reading" in line for line in device.logs))
        finally:
            network.close()

    def test_volumes_restore_after_device_restart(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "settings.txt"
            network = MeshNetwork()
            try:
                device = network.add_device(preferences_path=path)
                network.wait_ready()
                self.assertTrue(wait_for(lambda: device.output_volume == 25 and device.mic_volume == 25, 3))
                network.press_encoder_button(device.name)
                time.sleep(0.2)
                network.turn_encoder(device.name, 1)
                self.assertTrue(wait_for(lambda: device.output_volume == 26 and path.exists(), 3))
                time.sleep(0.7)
                network.press_encoder_button(device.name)
                time.sleep(0.15)
                network.press_encoder_button(device.name)
                time.sleep(0.2)
                network.turn_encoder(device.name, -1)
                self.assertTrue(wait_for(lambda: device.mic_volume == 24, 3))
                network.remove_device(device.name)

                restarted = network.add_device(preferences_path=path)
                network.wait_ready()
                self.assertTrue(wait_for(lambda: restarted.output_volume is not None, 3))
                self.assertEqual((restarted.output_volume, restarted.mic_volume), (26, 24))
            finally:
                network.close()

    def test_invalid_saved_volumes_use_defaults(self):
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "settings.txt"
            path.write_text("intercom.volumes 65535\n", encoding="ascii")
            network = MeshNetwork()
            try:
                device = network.add_device(preferences_path=path)
                network.wait_ready()
                self.assertTrue(wait_for(lambda: device.output_volume is not None, 3))
                self.assertEqual((device.output_volume, device.mic_volume), (25, 25))
                self.assertTrue(any("Invalid saved volume settings" in line for line in device.logs))
            finally:
                network.close()

    def test_volume_save_failure_is_reported(self):
        with tempfile.TemporaryDirectory() as temporary:
            network = MeshNetwork()
            try:
                device = network.add_device(preferences_path=Path(temporary))
                network.wait_ready()
                network.press_encoder_button(device.name)
                time.sleep(0.2)
                network.turn_encoder(device.name, 1)
                self.assertTrue(wait_for(lambda: device.output_volume == 26, 3))
                self.assertTrue(wait_for(lambda: any(
                    "Failed to save volume settings" in line or "settings not saved" in line
                    for line in device.logs), 3))
            finally:
                network.close()

    def test_encoder_button_mute_and_leds_run_in_firmware(self):
        network = MeshNetwork()
        try:
            name = network.add_device().name
            network.wait_ready()
            device = network.devices[name]
            self.assertTrue(wait_for(lambda: device.output_volume == 25, 5))

            # Turning without an active volume mode must not change anything.
            network.turn_encoder(name, 1)
            time.sleep(0.5)
            self.assertEqual(device.output_volume, 25)

            network.press_encoder_button(name)
            time.sleep(0.2)
            network.turn_encoder(name, 1)
            self.assertTrue(wait_for(lambda: device.output_volume == 26, 3))
            self.assertTrue(wait_for(lambda: network.led_values(name) == (16, 8, 0), 3))
            network.turn_encoder(name, -1)
            self.assertTrue(wait_for(lambda: device.output_volume == 25, 3))

            # Two quick presses select the mic volume (mirrored LED bar).
            time.sleep(0.7)
            network.press_encoder_button(name)
            time.sleep(0.2)
            network.press_encoder_button(name)
            time.sleep(0.2)
            network.turn_encoder(name, -1)
            self.assertTrue(wait_for(lambda: device.mic_volume == 24, 3))
            self.assertEqual(device.output_volume, 25)
            self.assertTrue(wait_for(lambda: network.led_values(name) == (0, 6, 16), 3))

            network.set_mute_pressed(name, True)
            self.assertTrue(wait_for(lambda: device.muted, 3))
            time.sleep(0.2)
            self.assertTrue(device.muted)
            network.set_mute_pressed(name, False)
            self.assertTrue(wait_for(lambda: not device.muted, 3))

            # The volume mode ends 2 seconds after the last turn and the LEDs switch off.
            self.assertTrue(wait_for(lambda: network.led_values(name) == (0, 0, 0), 5))
            network.turn_encoder(name, 1)
            time.sleep(0.5)
            self.assertEqual(device.mic_volume, 24)
        finally:
            network.close()

    def test_mute_position_at_startup_and_audio_transmission(self):
        network = MeshNetwork()
        try:
            muted = network.add_device(mute_pressed=True)
            other = network.add_device()
            network.set_link(muted.name, other.name, True)
            network.wait_ready()
            self.assertTrue(wait_for(lambda: muted.muted, 3))
            self.assertTrue(wait_for(lambda: network.reachable_via(muted.name).get(other.name) == "direct", 10))
            time.sleep(0.3)
            self.assertEqual(muted.sent["audio"], 0)

            network.set_mute_pressed(muted.name, False)
            self.assertTrue(wait_for(lambda: not muted.muted, 3))
            self.assertTrue(wait_for(lambda: muted.sent["audio"] > 0, 3))

            network.set_mute_pressed(muted.name, True)
            self.assertTrue(wait_for(lambda: muted.muted, 3))
            time.sleep(0.15)
            sent_when_muted = muted.sent["audio"]
            time.sleep(0.3)
            self.assertEqual(muted.sent["audio"], sent_when_muted)
        finally:
            network.close()


class MultiHopTests(unittest.TestCase):
    def test_audio_is_relayed_over_intermediate_device(self):
        network = MeshNetwork()
        try:
            a = network.add_device().name
            b = network.add_device().name
            c = network.add_device().name
            network.apply_preset("line", [a, b, c])
            network.wait_ready()
            dev_a, dev_c = network.devices[a], network.devices[c]

            self.assertTrue(
                wait_for(lambda: network.reachable_via(c).get(a) == f"via {b}", 40),
                network.reachable_via(c),
            )
            self.assertEqual(network.reachable_via(a)[b], "direct")

            time.sleep(0.5)
            before_audio = dev_c.audio_out_bytes
            network.beep(a)
            self.assertTrue(wait_for(lambda: dev_a.mac_hex in dev_c.audio_from, 10))
            self.assertEqual(dev_c.audio_from[dev_a.mac_hex]["via"], b)
            self.assertTrue(wait_for(lambda: dev_c.audio_out_bytes > before_audio, 5))

            # Cutting the middle link makes C unreachable for A.
            network.set_link(b, c, False)
            self.assertTrue(
                wait_for(lambda: network.reachable_via(a).get(c) == "unreachable", 30),
                network.reachable_via(a),
            )
        finally:
            network.close()


if __name__ == "__main__":
    unittest.main()
