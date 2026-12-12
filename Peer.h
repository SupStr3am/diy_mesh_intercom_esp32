#ifndef PEER_H
#define PEER_H

#include "RxOpusDecoder.h"
#include "Config.h"
#include <Arduino.h>

class Peer {
    public:
        uint8_t macAddress[6];
        bool isDirect;
        unsigned long lastDirectMessageTimestamp;
        mac_addr directPeers[MAX_LSA_PEERS];
        uint8_t directPeerCount = 0;
        volatile uint8_t rxHead = 0;
        volatile uint8_t rxTail = 0;
        RxMessageSlot rxRing[RX_RING_SLOTS] = {};
        portMUX_TYPE rxRingMux = portMUX_INITIALIZER_UNLOCKED;
        uint8_t rxStreamGroup = 0;
        uint32_t rxStreamRevision = 0;
        uint16_t rxNewestSequence = 0;
        bool rxNewestSequenceValid = false;
        unsigned long rxNewestSequenceTime = 0;
        uint8_t nextHopTo[6]; // MAC address of the next hop to reach this peer.
        uint8_t lastLSASequence = 0;
        bool hasLSA = false;
        bool lsaRoutingExpired = false;
        unsigned long lastLSATimestamp = 0;
        int8_t battery = -1;
        uint8_t outputVolume = 0;
        uint8_t micVolume = 0;
        uint8_t talkGroup = 0;
        bool muted = false;

        // Audio playback state, only touched by the audio RX task.
        RxOpusDecoder* decoder = nullptr; // Created on the first received audio packet.
        unsigned long decoderRetryTime = 0;
        bool decoderRetryPending = false;
        bool rxPlaying = false;
        unsigned long lastAudioTime = 0;
        uint8_t plcFramesLeft = 0;
        bool rxSequenceValid = false;
        uint16_t rxExpectedSequence = 0;
        uint32_t playbackGroupState = UINT32_MAX;
        uint32_t playbackStreamRevision = 0;

        Peer(mac_addr mac, bool direct);
        bool popRxMessage(struct_message &out);
        void resetRxSequence();
        int rxQueueCount();
        bool pushRxMessage(struct_message &in);
        void getRxStream(uint8_t& group, uint32_t& revision);
        void clearRxMessages();
        // Returns true if the peer just became directly reachable.
        bool markDirect();
        bool processDirectHealthMessage(health_message &msg);
};

#endif