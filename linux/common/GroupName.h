//
// A group name is the nickname stored for the group and the Carrier profile
// friends see. ElaUserInfo.name holds ELA_MAX_USER_NAME_LEN (63) bytes plus NUL,
// so 63 is the longest name that can be stored and shown as the same string.
//

#ifndef CHATROBOT_GROUP_NAME_H
#define CHATROBOT_GROUP_NAME_H

#include <string>

namespace chatrobot {

constexpr size_t kMaxGroupNameBytes = 63;

inline std::string sanitizeGroupName(const std::string &raw) {
    std::string cleaned;
    cleaned.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); i++) {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c < 0x20 || c == 0x7f) {
            continue;
        }
        cleaned.push_back(static_cast<char>(c));
    }
    size_t begin = 0;
    while (begin < cleaned.size() &&
           (cleaned[begin] == ' ' || cleaned[begin] == '\t')) {
        begin++;
    }
    size_t end = cleaned.size();
    while (end > begin &&
           (cleaned[end - 1] == ' ' || cleaned[end - 1] == '\t')) {
        end--;
    }
    cleaned = cleaned.substr(begin, end - begin);
    if (cleaned.size() <= kMaxGroupNameBytes) {
        return cleaned;
    }

    size_t i = 0;
    size_t keep = 0;
    while (i < cleaned.size() && keep < kMaxGroupNameBytes) {
        unsigned char c = static_cast<unsigned char>(cleaned[i]);
        size_t need = 1;
        if ((c & 0x80) == 0x00) need = 1;
        else if ((c & 0xE0) == 0xC0) need = 2;
        else if ((c & 0xF0) == 0xE0) need = 3;
        else if ((c & 0xF8) == 0xF0) need = 4;
        else break;
        if (i + need > cleaned.size() || keep + need > kMaxGroupNameBytes) break;
        bool ok = true;
        for (size_t j = 1; j < need; j++) {
            unsigned char cont = static_cast<unsigned char>(cleaned[i + j]);
            if ((cont & 0xC0) != 0x80) {
                ok = false;
                break;
            }
        }
        if (!ok) break;
        i += need;
        keep = i;
    }
    return cleaned.substr(0, keep);
}

}

#endif
