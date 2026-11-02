import time
import unittest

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
    def test_encoder_button_mute_and_leds_run_in_firmware(self):
        network = MeshNetwork()
        try:
            name = network.add_device().name
            network.wait_ready()
            device = network.devices[name]
            self.assertTrue(wait_for(lambda: device.output_volume == 25, 5))

            network.turn_encoder(name, 1)
            self.assertTrue(wait_for(lambda: device.output_volume == 26, 3))
            self.assertTrue(wait_for(lambda: network.led_values(name) == (16, 8, 0), 3))
            network.turn_encoder(name, -1)
            self.assertTrue(wait_for(lambda: device.output_volume == 25, 3))

            network.press_encoder_button(name)
            time.sleep(0.3)
            network.turn_encoder(name, -1)
            self.assertTrue(wait_for(lambda: device.mic_volume == 24, 3))
            self.assertEqual(device.output_volume, 25)

            network.press_mute_button(name)
            self.assertTrue(wait_for(lambda: device.muted, 3))
            network.press_mute_button(name)
            self.assertTrue(wait_for(lambda: not device.muted, 3))

            # LEDs switch off by themselves after the timeout.
            self.assertTrue(wait_for(lambda: network.led_values(name) == (0, 0, 0), 8))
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

            network.beep(a)
            self.assertTrue(wait_for(lambda: dev_a.mac_hex in dev_c.audio_from, 10))
            self.assertEqual(dev_c.audio_from[dev_a.mac_hex]["via"], b)
            self.assertTrue(wait_for(lambda: dev_c.audio_out_bytes > 0, 5))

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
