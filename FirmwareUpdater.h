#ifndef FIRMWARE_UPDATER_H
#define FIRMWARE_UPDATER_H

class HardwareControls;

class FirmwareUpdater {
public:
    static void checkAtStartup(HardwareControls& controls, bool provisioningSucceeded);
};

#endif
