#ifndef DASHBOARDENCODING_H
#define DASHBOARDENCODING_H

#include <ctype.h>
#include <string.h>

inline bool acceptsGzip(const char* header) {
    const char* token = header;
    while (*token) {
        while (*token == ' ' || *token == '\t' || *token == ',') ++token;
        const char* end = strchr(token, ',');
        if (end == nullptr) end = token + strlen(token);
        const char* nameEnd = token;
        while (nameEnd < end && *nameEnd != ';' && *nameEnd != ' ' && *nameEnd != '\t') ++nameEnd;
        if (nameEnd - token == 4 &&
            tolower(static_cast<unsigned char>(token[0])) == 'g' &&
            tolower(static_cast<unsigned char>(token[1])) == 'z' &&
            tolower(static_cast<unsigned char>(token[2])) == 'i' &&
            tolower(static_cast<unsigned char>(token[3])) == 'p') {
            const char* parameter = nameEnd;
            while (parameter < end) {
                while (parameter < end && (*parameter == ';' || *parameter == ' ' || *parameter == '\t')) ++parameter;
                if (parameter < end && (*parameter == 'q' || *parameter == 'Q')) {
                    const char* number = parameter + 1;
                    while (number < end && (*number == ' ' || *number == '\t')) ++number;
                    if (number < end && *number == '=') {
                        ++number;
                        while (number < end && (*number == ' ' || *number == '\t')) ++number;
                        if (number == end || (*number != '0' && *number != '1')) return false;
                        const bool one = *number++ == '1';
                        bool nonzero = one;
                        if (number < end && *number == '.') {
                            ++number;
                            int digits = 0;
                            while (number < end && *number >= '0' && *number <= '9') {
                                if (++digits > 3 || (one && *number != '0')) return false;
                                if (*number != '0') nonzero = true;
                                ++number;
                            }
                        }
                        while (number < end && (*number == ' ' || *number == '\t')) ++number;
                        return nonzero && (number == end || *number == ';');
                    }
                }
                while (parameter < end && *parameter != ';') ++parameter;
            }
            return true;
        }
        token = *end ? end + 1 : end;
    }
    return false;
}

#endif
