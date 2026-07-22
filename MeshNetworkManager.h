#include <Arduino.h>
#include "PeerManager.h"
#include "ESPNOWManager.h"

#ifndef MESH_NETWORK_MANAGER_H
#define MESH_NETWORK_MANAGER_H

class MeshNetworkManager {
    public:
        static uint8_t broadcast_mac[6];
        static void init_network();
        static void add_broadcast_peer();
};

#endif
