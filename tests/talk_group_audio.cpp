#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <new>
#include "Peer.h"

SerialType Serial;
volatile uint32_t g_decoderFailures = 0;
static unsigned long clockMs = 100;
unsigned long millis() { return clockMs; }
using esp_err_t = int;
constexpr int ESP_OK = 0;
constexpr int portMAX_DELAY = 0;
constexpr int MALLOC_CAP_8BIT = 0;
unsigned heap_caps_get_free_size(int) { return 100000; }
unsigned heap_caps_get_largest_free_block(int) { return 50000; }

static int writes = 0;
static int plc = 0;
esp_err_t i2s_write(i2s_port_t, int16_t*, size_t size, size_t* written, int) {
    ++writes;
    *written = size;
    return ESP_OK;
}

RxOpusDecoder::~RxOpusDecoder() {}
bool RxOpusDecoder::begin(uint32_t, uint8_t) { return true; }
size_t RxOpusDecoder::decodePacket(const uint8_t* data, size_t, int16_t* out, size_t frames) {
    if (data == nullptr) ++plc;
    std::fill(out, out + frames, 100);
    return frames;
}

struct PCMFormat { uint32_t sampleRate; uint8_t channels; uint8_t bits; };
namespace SoundEffects { size_t mix(int32_t*, size_t) { return 0; } }

class HardwareControls {
public:
    uint32_t state = DEFAULT_TALK_GROUP;
    int getOutputVolume() const { return DEFAULT_VOLUME; }
    uint32_t getTalkGroupState() const { return state; }
    void group(uint8_t value) { state = ((state & ~0xffu) + 0x100u) | value; }
};

class MeshManager {
public:
    Peer peer;
    explicit MeshManager(mac_addr mac) : peer(mac, true) {}
    int getPeerCount() const { return 1; }
    Peer* getPeerAt(int) { return &peer; }
};

class AudioManager {
public:
    explicit AudioManager(MeshManager& mesh, HardwareControls& control)
        : meshManager(mesh), controls(&control) {}
    MeshManager& meshManager;
    HardwareControls* controls;
    int16_t rxAudioBuffer[AUDIO_BUFFER_SAMPLES] = {};
    int16_t monoDecodedBuffer[OPUS_FRAME_SAMPLES] = {};
    int32_t mixBuffer[OPUS_FRAME_SAMPLES] = {};
    struct_message rxWorkMessage = {};
    void processRxAudio();
};

#include "../Peer.cpp"
#include "audio_rx.inc"

static void packet(Peer& peer, uint8_t group, uint16_t sequence) {
    struct_message msg = {};
    msg.talkGroup = group;
    msg.sequence = sequence;
    msg.packetBytes = 1;
    msg.payload[0] = 1;
    peer.pushRxMessage(msg);
}

int main() {
    mac_addr mac = {};
    MeshManager mesh(mac);
    HardwareControls controls;
    AudioManager audio(mesh, controls);
    packet(mesh.peer, 2, 1);
    packet(mesh.peer, 2, 2);
    audio.processRxAudio();
    assert(writes == 0 && plc == 0);

    packet(mesh.peer, 1, 3);
    packet(mesh.peer, 1, 4);
    audio.processRxAudio();
    assert(writes == 1);
    packet(mesh.peer, 2, 5);
    packet(mesh.peer, 1, 4);
    audio.processRxAudio();
    assert(writes == 1 && plc == 0);

    controls.group(2);
    audio.processRxAudio();
    assert(writes == 1 && plc == 0);
    packet(mesh.peer, 2, 6);
    packet(mesh.peer, 2, 7);
    audio.processRxAudio();
    assert(writes == 2);
    controls.group(1);
    controls.group(2);
    audio.processRxAudio();
    assert(writes == 2 && plc == 0);

    Peer reordered(mac, true);
    packet(reordered, 1, 65535);
    packet(reordered, 2, 0);
    packet(reordered, 1, 65535);
    uint8_t group;
    uint32_t revision;
    reordered.getRxStream(group, revision);
    assert(group == 2 && revision == 2 && reordered.rxQueueCount() == 1);
    clockMs += RX_DECODER_IDLE_MS;
    packet(reordered, 1, 0);
    reordered.getRxStream(group, revision);
    assert(group == 1 && revision == 3);
}
