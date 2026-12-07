#include "DeviceSettings.h"
#include "FirmwareVersion.h"
#include <Arduino.h>
#include <Preferences.h>
#include <string.h>

namespace {
constexpr char SETTINGS_NAMESPACE[] = "ic-dashboard";
constexpr char PASSWORD_KEY[] = "password";
constexpr size_t PASSWORD_CAPACITY = 64;

bool validPassword(const char* password) {
    const size_t length = strlen(password);
    if (length < 8 || length >= PASSWORD_CAPACITY) return false;
    for (size_t i = 0; i < length; ++i) {
        const unsigned char c = static_cast<unsigned char>(password[i]);
        if (c < 0x20 || c > 0x7e) return false;
    }
    return true;
}
}

bool DeviceSettings::provisionLocal() {
#if !defined(FIRMWARE_VERSION) && defined(LOCAL_DASHBOARD_AP_PASSWORD)
    const char* password = LOCAL_DASHBOARD_AP_PASSWORD;
    if (!validPassword(password)) {
        Serial.println("Dashboard: local password must be 8-63 printable ASCII characters");
        return false;
    }
    Preferences settings;
    if (!settings.begin(SETTINGS_NAMESPACE, false)) {
        Serial.println("Dashboard: password storage initialization failed");
        return false;
    }
    char existing[PASSWORD_CAPACITY] = {};
    if (settings.isKey(PASSWORD_KEY)) {
        if (settings.getString(PASSWORD_KEY, existing, sizeof(existing)) == 0) {
            Serial.println("Dashboard: unable to read saved password");
            settings.end();
            return false;
        }
        if (strcmp(existing, password) == 0) {
            settings.end();
            return true;
        }
    }
    const bool saved = settings.putString(PASSWORD_KEY, password) == strlen(password);
    settings.end();
    if (!saved) Serial.println("Dashboard: failed to save local password");
    return saved;
#else
    return true;
#endif
}

bool DeviceSettings::readDashboardPassword(char* password, size_t capacity) {
    Preferences settings;
    if (!settings.begin(SETTINGS_NAMESPACE, true)) {
        Serial.println("Dashboard: password storage unavailable; provision by USB");
        return false;
    }
    const size_t read = settings.getString(PASSWORD_KEY, password, capacity);
    settings.end();
    if (read == 0 || !validPassword(password)) {
        Serial.println("Dashboard: saved password missing or invalid; provision by USB");
        return false;
    }
    return true;
}
