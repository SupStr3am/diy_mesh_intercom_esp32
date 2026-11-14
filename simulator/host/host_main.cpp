// Runs the real firmware (the .ino plus its .cpp files) as a host process.
// Usage: intercom_device.exe --mac 02AABBCCDDEE [--tone 440] [--seed 1]
#include "Arduino.h"
#include <string>

// The sketch is compiled as a normal translation unit, unchanged.
#include "../../diy_mesh_intercom_esp32.ino"

static_assert(SAMPLE_RATE == 24000, "host runtime generates audio at 24 kHz");

static std::string hex6(const uint8_t* mac) {
    char text[16];
    snprintf(text, sizeof(text), "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return text;
}

static void send_peer_snapshot() {
    std::string line = "PEERS";
    for (int i = 0; i < meshManager.getPeerCount(); ++i) {
        Peer* peer = meshManager.getPeerAt(i);
        if (peer == nullptr) continue;
        static const uint8_t zero[6] = {};
        const bool hasRoute = memcmp(peer->nextHopTo, zero, 6) != 0;
        line += " " + hex6(peer->macAddress) + "," + (peer->isDirect ? "D" : "I") + "," +
                (hasRoute ? hex6(peer->nextHopTo) : std::string("-"));
    }
    host_send_line(line.c_str());
    TopologySnapshot topology;
    meshManager.getTopologySnapshot(topology);
    std::string map = "TOPOLOGY";
    for (int i = 0; i < topology.count; ++i) {
        const TopologyNode& node = topology.nodes[i];
        map += " " + hex6(node.mac.bytes) + "," + (node.direct ? "D" : "I");
        for (int j = 0; j < node.neighborCount; ++j) map += "," + hex6(node.neighbors[j].bytes);
    }
    host_send_line(map.c_str());
}

static void send_state(int out, int mic, bool muted) {
    char line[64];
    snprintf(line, sizeof(line), "STATE %d %d %d", out, mic, muted ? 1 : 0);
    host_send_line(line);
}

int main(int argc, char** argv) {
    uint8_t mac[6] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x01};
    double tone = 440.0;
    uint32_t seed = 1;
    bool mutePressed = false;
    uint32_t batteryMillivolts = 1050;

    for (int i = 1; i + 1 < argc; i += 2) {
        std::string key = argv[i];
        std::string value = argv[i + 1];
        if (key == "--mac" && value.size() == 12) {
            for (int b = 0; b < 6; ++b) mac[b] = (uint8_t)strtoul(value.substr(b * 2, 2).c_str(), nullptr, 16);
        } else if (key == "--tone") {
            tone = atof(value.c_str());
        } else if (key == "--seed") {
            seed = (uint32_t)strtoul(value.c_str(), nullptr, 10);
        } else if (key == "--mute-pressed") {
            mutePressed = (value == "1");
        } else if (key == "--battery-mv") {
            batteryMillivolts = (uint32_t)strtoul(value.c_str(), nullptr, 10);
        }
    }

    host_set_mac(mac);
    host_set_tone_hz(tone);
    host_start(seed);
    host_set_input_pin(PIN_MUTE_BUTTON, mutePressed ? HIGH : LOW);
    host_set_adc_millivolts(PIN_BATTERY_ADC, batteryMillivolts);

    host_cpu_acquire();
    setup();
    host_send_line((std::string("READY ") + std::to_string(sizeof(health_message)) + " " +
                    std::to_string(sizeof(lsa_message)) + " " + std::to_string(sizeof(struct_message))).c_str());

    unsigned long lastSnapshot = 0;
    int lastOut = -1, lastMic = -1;
    bool lastMuted = false;

    while (true) {
        loop();

        const int out = hardwareControls.getOutputVolume();
        const int mic = hardwareControls.getMicVolume();
        const bool muted = hardwareControls.isMicMuted();
        if (out != lastOut || mic != lastMic || muted != lastMuted) {
            lastOut = out;
            lastMic = mic;
            lastMuted = muted;
            send_state(out, mic, muted);
        }

        if (millis() - lastSnapshot >= 500) {
            lastSnapshot = millis();
            send_peer_snapshot();
        }

        delay(1);
    }
}
