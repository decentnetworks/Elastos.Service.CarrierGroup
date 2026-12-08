// Express pull watermarks (express_state.dat) and offline-command identity.
// A watermark is microseconds since the epoch. The stuck values (~1.3e14,
// about 1974 if read as microseconds) are not, and a slash command is never
// stored, so the same pulled command was run on every poll.
#ifndef CHATROBOT_EXPRESS_CURSOR_H
#define CHATROBOT_EXPRESS_CURSOR_H

#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace chatrobot {

    // 10^15 microseconds is 2001-09-09. Anything smaller is not a microsecond
    // watermark. Anything more than a day past now is not one either.
    constexpr uint64_t kExpressCursorMinUs = 1000000000000000ULL;

    inline bool expressCursorPlausible(uint64_t ts, uint64_t now_us) {
        if (ts < kExpressCursorMinUs) return false;
        if (now_us > 0 && ts > now_us + 86400ULL * 1000000ULL) return false;
        return true;
    }

    struct ExpressStateLine {
        std::string hostport;
        uint64_t last_ts = 0;
        uint64_t pending_del = 0;
        bool ok = false;
    };

    // "<host>:<port> <last_timestamp> <pending_del>"
    inline ExpressStateLine parseExpressStateLine(const std::string &line) {
        ExpressStateLine r;
        std::istringstream in(line);
        std::string host;
        if (!(in >> host >> r.last_ts >> r.pending_del)) return r;
        if (host.find(':') == std::string::npos) return r;
        r.hostport = host;
        r.ok = true;
        return r;
    }

    // A bad cursor becomes now, in microseconds, and its pending delete is
    // dropped. A good cursor is copied through. `repaired` counts lines changed.
    inline std::string repairExpressState(const std::string &body, uint64_t now_us, int &repaired) {
        repaired = 0;
        std::string out;
        std::istringstream in(body);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            ExpressStateLine row = parseExpressStateLine(line);
            if (!row.ok) {
                if (!line.empty()) out += line + "\n";
                continue;
            }
            uint64_t ts = row.last_ts;
            uint64_t pend = row.pending_del;
            if (!expressCursorPlausible(ts, now_us)) {
                ts = now_us;
                pend = 0;
                repaired++;
            } else if (pend != 0 && !expressCursorPlausible(pend, now_us)) {
                pend = 0;
                repaired++;
            }
            out += row.hostport + " " + std::to_string(ts) + " " + std::to_string(pend) + "\n";
        }
        return out;
    }

    inline uint64_t expressBodyHash(const std::string &body) {
        uint64_t h = 14695981039346656037ULL;
        for (unsigned char c : body) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        return h;
    }

    struct ExpressCommandKey {
        std::string from;
        int64_t post_us = 0;
        uint64_t hash = 0;
    };

    inline bool expressCommandSeen(const std::vector<ExpressCommandKey> &seen, const ExpressCommandKey &k) {
        for (const auto &s : seen) {
            if (s.from == k.from && s.post_us == k.post_us && s.hash == k.hash) return true;
        }
        return false;
    }

    // First time: remember it and run it. The same batch again: do not run it.
    inline bool runOfflineCommandOnce(std::vector<ExpressCommandKey> &seen, const ExpressCommandKey &k) {
        if (expressCommandSeen(seen, k)) return false;
        seen.push_back(k);
        return true;
    }

}  // namespace chatrobot

#endif
