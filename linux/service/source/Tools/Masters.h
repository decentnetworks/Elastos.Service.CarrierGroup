// Masters a group's creator appoints. One userid per line in service_text
// "group.masters". A master who is no longer a member is not a master.
#ifndef CHATROBOT_MASTERS_H
#define CHATROBOT_MASTERS_H

#include <algorithm>
#include <string>
#include <vector>

namespace chatrobot {

    inline std::vector<std::string> parseMasterList(const std::string &text) {
        std::vector<std::string> out;
        size_t i = 0;
        while (i < text.size()) {
            size_t nl = text.find('\n', i);
            if (nl == std::string::npos) nl = text.size();
            std::string line = text.substr(i, nl - i);
            i = nl + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            bool dup = false;
            for (const auto &e : out) if (e == line) dup = true;
            if (!dup) out.push_back(line);
        }
        return out;
    }

    inline std::string formatMasterList(const std::vector<std::string> &ids) {
        std::string out;
        for (const auto &id : ids) {
            if (id.empty()) continue;
            out += id;
            out += '\n';
        }
        return out;
    }

    inline bool masterListHas(const std::vector<std::string> &ids, const std::string &id) {
        for (const auto &e : ids) if (e == id) return true;
        return false;
    }

    inline bool masterListAdd(std::vector<std::string> &ids, const std::string &id) {
        if (id.empty() || masterListHas(ids, id)) return false;
        ids.push_back(id);
        return true;
    }

    inline bool masterListRemove(std::vector<std::string> &ids, const std::string &id) {
        const size_t n = ids.size();
        ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
        return ids.size() != n;
    }

    // A master may not block the creator or another master. The creator may
    // block a master. nullptr means the block may proceed.
    inline const char *blockStaffRefusal(bool target_is_creator, bool target_is_master,
                                         bool sender_is_creator) {
        if (target_is_creator) return "The creator can't be blocked.";
        if (target_is_master && !sender_is_creator) return "Only the creator can block a master.";
        return nullptr;
    }

}  // namespace chatrobot

#endif
