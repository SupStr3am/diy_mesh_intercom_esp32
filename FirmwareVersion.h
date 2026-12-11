#ifndef FIRMWARE_VERSION_H
#define FIRMWARE_VERSION_H

#include <stddef.h>
#include <string.h>

#if __has_include("FirmwareBuildVersion.h")
#include "FirmwareBuildVersion.h"
#endif

#if !defined(FIRMWARE_VERSION) && __has_include(<LocalConfig.h>)
#include <LocalConfig.h>
#endif

inline const char* runningFirmwareVersion() {
#ifdef FIRMWARE_VERSION
    return FIRMWARE_VERSION;
#elif defined(LOCAL_FIRMWARE_VERSION)
    return LOCAL_FIRMWARE_VERSION;
#else
    return "";
#endif
}

struct FirmwareVersion {
    const char* parts[3];
    size_t lengths[3];
};

inline bool parseFirmwareVersion(const char* tag, FirmwareVersion& version) {
    static const char prefix[] = "release-v";
    if (tag == nullptr || strncmp(tag, prefix, sizeof(prefix) - 1) != 0) return false;
    const char* cursor = tag + sizeof(prefix) - 1;
    for (int i = 0; i < 3; ++i) {
        version.parts[i] = cursor;
        while (*cursor >= '0' && *cursor <= '9') ++cursor;
        version.lengths[i] = static_cast<size_t>(cursor - version.parts[i]);
        if (version.lengths[i] == 0 ||
            (version.lengths[i] > 1 && version.parts[i][0] == '0')) return false;
        if (i < 2) {
            if (*cursor != '.') return false;
            ++cursor;
        } else if (*cursor != '\0') {
            return false;
        }
    }
    return true;
}

inline int compareFirmwareVersions(const FirmwareVersion& left, const FirmwareVersion& right) {
    for (int i = 0; i < 3; ++i) {
        if (left.lengths[i] != right.lengths[i]) return left.lengths[i] > right.lengths[i] ? 1 : -1;
        const int result = memcmp(left.parts[i], right.parts[i], left.lengths[i]);
        if (result != 0) return result > 0 ? 1 : -1;
    }
    return 0;
}

#endif
