#pragma once

#include "Arduino.h"
#include <fstream>
#include <map>
#include <string>

class Preferences {
    inline static std::map<std::string, uint32_t> values;
    std::string name;
    std::string path;

public:
    bool begin(const char* namespaceName, bool = false) {
        name = namespaceName;
        const char* configuredPath = std::getenv("INTERCOM_PREFS_FILE");
        path = configuredPath ? configuredPath : "";
        if (!path.empty()) {
            values.clear();
            std::ifstream input(path);
            std::string key;
            uint32_t value;
            while (input >> key >> value) values[key] = value;
            if (input.bad()) return false;
        }
        return true;
    }

    bool isKey(const char* key) { return values.count(name + "." + key) != 0; }

    uint32_t getUInt(const char* key, uint32_t fallback = 0) {
        const auto it = values.find(name + "." + key);
        return it == values.end() ? fallback : it->second;
    }

    size_t putUInt(const char* key, uint32_t value) {
        values[name + "." + key] = value;
        if (!path.empty()) {
            std::ofstream output(path, std::ios::trunc);
            if (!output) return 0;
            for (const auto& entry : values) output << entry.first << ' ' << entry.second << '\n';
            output.close();
            if (!output) return 0;
        }
        return sizeof(value);
    }
};
