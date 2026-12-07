#ifndef DEVICE_SETTINGS_H
#define DEVICE_SETTINGS_H

#include <stddef.h>

namespace DeviceSettings {
bool provisionLocal();
bool readDashboardPassword(char* password, size_t capacity);
}

#endif
