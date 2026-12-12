#include "Config.h"
#include "Peer.h"
#include <Arduino.h>

Peer::Peer(mac_addr mac, bool direct) : isDirect(direct), lastDirectMessageTimestamp(0) {
    memcpy(macAddress, mac.bytes, sizeof(macAddress));
    memset(nextHopTo, 0, sizeof(nextHopTo));
    memset(directPeers, 0, sizeof(directPeers));
}

bool Peer::popRxMessage(struct_message &out) {
    bool gotMessage = false;

    portENTER_CRITICAL(&rxRingMux);

    int queued = (int)rxHead - (int)rxTail;
    if (queued < 0) queued += RX_RING_SLOTS;
    if (queued > RX_JITTER_MAX_PACKETS) {
        // Latency crept up (burst or clock drift): skip the oldest audio instead of playing it late.
        while (queued > RX_JITTER_TARGET_PACKETS) {
            rxRing[rxTail].full = false;
            rxTail = (rxTail + 1) % RX_RING_SLOTS;
            --queued;
        }
        rxSequenceValid = false;
    }

    while (rxTail != rxHead && rxRing[rxTail].full) {
        const struct_message &message = rxRing[rxTail].msg;
        if (rxSequenceValid) {
            const int16_t distance = (int16_t)(message.sequence - rxExpectedSequence);
            if (distance > 0 && distance <= RX_PLC_MAX_FRAMES) {
                break;
            }
            if (distance < 0) {
                rxRing[rxTail].full = false;
                rxTail = (rxTail + 1) % RX_RING_SLOTS;
                continue;
            }
        }

        out = message;
        rxRing[rxTail].full = false;
        rxTail = (rxTail + 1) % RX_RING_SLOTS;
        rxExpectedSequence = out.sequence;
        rxSequenceValid = true;
        gotMessage = true;
        break;
    }

    if (rxSequenceValid) {
        rxExpectedSequence++;
    }

    portEXIT_CRITICAL(&rxRingMux);

    return gotMessage;
}

int Peer::rxQueueCount() {
    int count;

    portENTER_CRITICAL(&rxRingMux);
    count = (int)rxHead - (int)rxTail;
    if (count < 0) {
        count += RX_RING_SLOTS;
    }
    portEXIT_CRITICAL(&rxRingMux);

    return count;
}

bool Peer::pushRxMessage(struct_message &in) {
    portENTER_CRITICAL(&rxRingMux);

    const unsigned long now = millis();
    if (rxNewestSequenceValid && now - rxNewestSequenceTime >= RX_DECODER_IDLE_MS) {
        rxNewestSequenceValid = false;
    }
    const int16_t sequenceDistance = static_cast<int16_t>(in.sequence - rxNewestSequence);
    if (rxStreamGroup != in.talkGroup && rxNewestSequenceValid && sequenceDistance <= 0) {
        portEXIT_CRITICAL(&rxRingMux);
        return false;
    }
    if (!rxNewestSequenceValid || sequenceDistance > 0) {
        rxNewestSequence = in.sequence;
        rxNewestSequenceValid = true;
        rxNewestSequenceTime = now;
    }
    if (rxStreamGroup != in.talkGroup) {
        rxStreamGroup = in.talkGroup;
        ++rxStreamRevision;
        rxTail = rxHead;
        rxSequenceValid = false;
    }
    uint8_t nextHead = (rxHead + 1) % RX_RING_SLOTS;
    if (nextHead == rxTail){
        // Full: discard the oldest packet so the newest audio is kept.
        rxRing[rxTail].full = false;
        rxTail = (rxTail + 1) % RX_RING_SLOTS;
        rxSequenceValid = false;
    }

    rxRing[rxHead].full = false;
    memcpy(&rxRing[rxHead].msg, &in, sizeof(struct_message));
    rxRing[rxHead].full = true;
    rxHead = nextHead;

    portEXIT_CRITICAL(&rxRingMux);
    return true;
}

void Peer::getRxStream(uint8_t& group, uint32_t& revision) {
    portENTER_CRITICAL(&rxRingMux);
    group = rxStreamGroup;
    revision = rxStreamRevision;
    portEXIT_CRITICAL(&rxRingMux);
}

void Peer::resetRxSequence() {
    portENTER_CRITICAL(&rxRingMux);
    rxSequenceValid = false;
    portEXIT_CRITICAL(&rxRingMux);
}

void Peer::clearRxMessages() {
    portENTER_CRITICAL(&rxRingMux);
    rxTail = rxHead;
    rxSequenceValid = false;
    portEXIT_CRITICAL(&rxRingMux);
}

bool Peer::markDirect() {
    const bool becameDirect = !isDirect;
    lastDirectMessageTimestamp = millis();
    isDirect = true;
    memcpy(nextHopTo, macAddress, sizeof(nextHopTo));
    return becameDirect;
}

bool Peer::processDirectHealthMessage(health_message &msg) {
    (void)msg;
    return markDirect();
}
