#include <Arduino.h>
#include "PeerManager.h"
#include "ESPNOWManager.h"

#ifndef MESH_NETWORK_MANAGER_H
#define MESH_NETWORK_MANAGER_H

class MeshNetworkManager {
    public:
        static void init_network();
        static void send_broadcast_messages(PeerManager &peerManager);
};

#endif
