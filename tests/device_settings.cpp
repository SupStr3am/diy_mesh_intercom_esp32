#include <cassert>
#include <cstring>
#include <string>

std::string storedPassword;
bool failOpen = false;
bool failRead = false;
bool failWrite = false;
int writes = 0;

#include <Arduino.h>
#include <Preferences.h>

SerialType Serial;

bool Preferences::begin(const char*, bool) { return !failOpen; }
void Preferences::end() {}
bool Preferences::isKey(const char*) { return !storedPassword.empty(); }
size_t Preferences::getString(const char*, char* out, size_t capacity) {
    if (failRead || storedPassword.empty() || storedPassword.size() + 1 > capacity) return 0;
    memcpy(out, storedPassword.c_str(), storedPassword.size() + 1);
    return storedPassword.size() + 1;
}
size_t Preferences::putString(const char*, const char* value) {
    if (failWrite) return 0;
    ++writes;
    storedPassword = value;
    return storedPassword.size();
}

namespace LocalSettings {
bool provisionLocal();
bool readDashboardPassword(char*, size_t);
}
namespace ReleaseSettings {
bool provisionLocal();
bool readDashboardPassword(char*, size_t);
}
namespace InvalidSettings {
bool provisionLocal();
}

int main() {
    char password[64] = {};
    assert(!ReleaseSettings::readDashboardPassword(password, sizeof(password)));
    assert(LocalSettings::provisionLocal());
    assert(storedPassword == "local-password");
    assert(LocalSettings::provisionLocal() && writes == 1);
    assert(ReleaseSettings::provisionLocal() && writes == 1);
    assert(ReleaseSettings::readDashboardPassword(password, sizeof(password)));
    assert(strcmp(password, "local-password") == 0);
    assert(!InvalidSettings::provisionLocal());
    assert(storedPassword == "local-password");
    failOpen = true;
    assert(!LocalSettings::provisionLocal());
    assert(!ReleaseSettings::readDashboardPassword(password, sizeof(password)));
    failOpen = false;
    failRead = true;
    assert(!LocalSettings::provisionLocal());
    assert(!ReleaseSettings::readDashboardPassword(password, sizeof(password)));
    failRead = false;
    storedPassword = "another-password";
    failWrite = true;
    assert(!LocalSettings::provisionLocal());
    assert(storedPassword == "another-password");
    failWrite = false;
    storedPassword = "bad";
    assert(!ReleaseSettings::readDashboardPassword(password, sizeof(password)));
}
