#include "Peer.h"
#include <cassert>

uint32_t host_millis() { return 0; }

static void push(Peer& peer, uint16_t sequence) {
    struct_message message = {};
    message.sequence = sequence;
    message.packetBytes = OPUS_PACKET_CAPACITY;
    assert(peer.pushRxMessage(message));
}

int main() {
    static_assert(OPUS_PACKET_CAPACITY == 219, "Match the loopback packet limit");
    static_assert(sizeof(struct_message) <= 250, "ESP-NOW packet too large");

    Peer peer(mac_addr{}, false);
    struct_message message = {};

    push(peer, 100);
    push(peer, 102);
    assert(peer.popRxMessage(message) && message.sequence == 100);
    assert(!peer.popRxMessage(message));
    assert(peer.rxQueueCount() == 1);
    assert(peer.popRxMessage(message) && message.sequence == 102);

    assert(!peer.popRxMessage(message));
    push(peer, 103);
    push(peer, 104);
    assert(peer.popRxMessage(message) && message.sequence == 104);

    push(peer, 110);
    assert(peer.popRxMessage(message) && message.sequence == 110);

    peer.resetRxSequence();
    push(peer, 65535);
    push(peer, 0);
    assert(peer.popRxMessage(message) && message.sequence == 65535);
    assert(peer.popRxMessage(message) && message.sequence == 0);

    peer.resetRxSequence();
    push(peer, 2);
    assert(peer.popRxMessage(message) && message.sequence == 2);
}
