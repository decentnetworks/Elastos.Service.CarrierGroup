#include "FloodGuard.h"

#include <algorithm>
#include <initializer_list>
#include <ctime>
#include <regex>

namespace chatrobot {

    std::string FloodGuard::utcTime(int64_t ms) {
        std::time_t t = static_cast<std::time_t>(ms / 1000);
        std::tm tm{};
        gmtime_r(&t, &tm);
        char buf[32];
        std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M UTC", &tm);
        return buf;
    }

    namespace {
        std::string clockTime(int64_t ms) {   // "21:09 UTC"
            std::time_t t = static_cast<std::time_t>(ms / 1000);
            std::tm tm{};
            gmtime_r(&t, &tm);
            char buf[16];
            std::strftime(buf, sizeof(buf), "%H:%M UTC", &tm);
            return buf;
        }

        std::string humanWait(int64_t ms) {
            int64_t s = (ms + 999) / 1000;
            if (s < 60) return std::to_string(s) + " s";
            if (s < 3600) return std::to_string((s + 59) / 60) + " min";
            if (s < 86400) return std::to_string((s + 3599) / 3600) + " h";
            return std::to_string((s + 86399) / 86400) + " days";
        }

        template <typename Map>
        void pruneOlder(Map &map, int64_t cutoff) {
            for (auto it = map.begin(); it != map.end();) {
                if (it->second <= cutoff) it = map.erase(it); else ++it;
            }
        }
    }

    FloodGuard::FloodGuard(FloodConfig config) : mConfig(std::move(config)) {}

    std::string FloodGuard::stripMarker(const std::string &text) {
        // Only the tail can hold the marker; never run the regex over a 5 MB text.
        static const std::regex kMarker(
                R"(\s*\[\d{4}[-/]\d{2}[-/]\d{2}[ T]\d{2}:\d{2}(:\d{2})?( ?[A-Za-z]{1,5}| ?[+-]\d{2}:?\d{2})?\]\s*$)");
        size_t start = text.size() > 64 ? text.size() - 64 : 0;
        std::string tail = text.substr(start);
        std::smatch m;
        std::string out = text;
        if (std::regex_search(tail, m, kMarker)) {
            out = text.substr(0, start + static_cast<size_t>(m.position(0)));
        }
        size_t end = out.find_last_not_of(" \t\r\n");
        return end == std::string::npos ? std::string() : out.substr(0, end + 1);
    }

    std::string FloodGuard::similarKey(const std::string &s) {
        std::string out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); i++) {
            unsigned char c = static_cast<unsigned char>(s[i]);
            if ((c >= '0' && c <= '9') || c == ' ' || c == '\t' || c == '\n' || c == '\r'
                || c == '\v' || c == '\f') {
                continue;
            }
            // Fullwidth digits U+FF10..FF19 (EF BC 90..99), ideographic space U+3000 (E3 80 80),
            // no-break space U+00A0 (C2 A0).
            if (c == 0xEF && i + 2 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0xBC
                && static_cast<unsigned char>(s[i + 2]) >= 0x90
                && static_cast<unsigned char>(s[i + 2]) <= 0x99) {
                i += 2;
                continue;
            }
            if (c == 0xE3 && i + 2 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0x80
                && static_cast<unsigned char>(s[i + 2]) == 0x80) {
                i += 2;
                continue;
            }
            if (c == 0xC2 && i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0xA0) {
                i += 1;
                continue;
            }
            out += s[i];
        }
        return out;
    }

    size_t FloodGuard::codePoints(const std::string &s) {
        size_t n = 0;
        for (unsigned char c : s) {
            if ((c & 0xC0) != 0x80) n++;
        }
        return n;
    }

    bool FloodGuard::isMuted(const std::string &sender, int64_t now_ms) const {
        auto it = mMembers.find(sender);
        return it != mMembers.end() && it->second.muted_until > now_ms;
    }

    int64_t FloodGuard::mutedUntil(const std::string &sender, int64_t now_ms) const {
        auto it = mMembers.find(sender);
        return it != mMembers.end() && it->second.muted_until > now_ms ? it->second.muted_until : 0;
    }

    std::string FloodGuard::creatorNotice(const std::string &name, const std::string &userid,
                                          const FloodDecision &d) {
        std::string why = d.mute_why.empty() ? d.reason : d.mute_why;
        if (why.size() > 500) {
            size_t n = 500;
            while (n > 0 && (static_cast<unsigned char>(why[n]) & 0xC0) == 0x80) n--;
            why = why.substr(0, n) + "\xE2\x80\xA6";
        }
        const std::string who = name + " (" + (userid.size() > 8 ? userid.substr(0, 8) + "\xE2\x80\xA6" : userid) + ")";
        if (d.block_now) {
            return "Flood guard: " + who + " was removed from this group and blocked: muted 3 times within 7 days."
                   "\nLast mute: " + why +
                   "\nTo let them back: /unblock " + userid;
        }
        return "Flood guard: " + who + " is muted in this group until " + utcTime(d.muted_until) + "."
               "\nWhy: " + why +
               "\nTo lift it now: /unmute " + userid;
    }

    bool FloodGuard::splitMarker(const std::string &text, int max_n, int *k, int *n) {
        // "(" or fullwidth "（" (EF BC 88), 1-2 digits, "/", 1-2 digits, ")" or "）" (EF BC 89).
        size_t i = 0;
        if (text.compare(0, 1, "(") == 0) i = 1;
        else if (text.compare(0, 3, "\xEF\xBC\x88") == 0) i = 3;
        else return false;
        auto number = [&](int *out) {
            size_t start = i;
            int v = 0;
            while (i < text.size() && i - start < 2 && text[i] >= '0' && text[i] <= '9') v = v * 10 + (text[i++] - '0');
            if (i == start || (i < text.size() && text[i] >= '0' && text[i] <= '9')) return false;
            *out = v;
            return true;
        };
        int a = 0, b = 0;
        if (!number(&a) || i >= text.size() || text[i] != '/') return false;
        i++;
        if (!number(&b)) return false;
        if (!(text.compare(i, 1, ")") == 0 || text.compare(i, 3, "\xEF\xBC\x89") == 0)) return false;
        if (b < 2 || b > max_n || a < 1 || a > b) return false;
        *k = a;
        *n = b;
        return true;
    }

    uint64_t FloodGuard::bodyHash(const std::string &text) {
        uint64_t h = 1469598103934665603ULL;   // FNV-1a
        for (unsigned char c : text) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        return h;
    }

    void FloodGuard::prune(Member &m, int64_t now_ms) {
        const int64_t longest = mConfig.windows.empty() ? 0 : mConfig.windows.back().ms;
        while (!m.forwarded.empty() && m.forwarded.front() <= now_ms - longest) m.forwarded.pop_front();
        while (!m.violations.empty() && m.violations.front().first <= now_ms - mConfig.violation_window_ms)
            m.violations.pop_front();
        while (!m.mutes.empty() && m.mutes.front() <= now_ms - mConfig.mute_history_ms) m.mutes.pop_front();
        while (!m.split_free.empty() && m.split_free.front() <= now_ms - 3600LL * 1000) m.split_free.pop_front();
        pruneDropped(m.dropped, now_ms);
        pruneDropped(m.dropped_muted, now_ms);
        if (m.exact.size() > 32) pruneOlder(m.exact, now_ms - mConfig.dup_same_member_ms);
        if (m.similar.size() > 32) pruneOlder(m.similar, now_ms - mConfig.similar_same_member_ms);
        if (m.window_notice_until.size() != mConfig.windows.size())
            m.window_notice_until.assign(mConfig.windows.size(), 0);
    }

    void FloodGuard::pruneDropped(std::unordered_map<uint64_t, int64_t> &dropped, int64_t now_ms) {
        if (dropped.size() <= mConfig.remember_dropped_max) return;
        pruneOlder(dropped, now_ms - mConfig.remember_dropped_ms);
        if (dropped.size() <= mConfig.remember_dropped_max) return;
        // Still full: forget the older half.
        std::vector<int64_t> times;
        times.reserve(dropped.size());
        for (const auto &e : dropped) times.push_back(e.second);
        std::nth_element(times.begin(), times.begin() + times.size() / 2, times.end());
        pruneOlder(dropped, times[times.size() / 2]);
    }

    void FloodGuard::pruneGlobal(int64_t now_ms) {
        if (now_ms - mLastGlobalPrune < 10000 && mAnyone.size() < 4096) return;
        mLastGlobalPrune = now_ms;
        pruneOlder(mAnyone, now_ms - mConfig.dup_anyone_ms);
    }

    void FloodGuard::record(Member &m, const std::string &stripped, bool dup_eligible, int64_t ts_ms,
                            bool count_rate) {
        if (!count_rate) {
            // a split part: the group counted once, at part 1
        } else if (m.forwarded.empty() || m.forwarded.back() <= ts_ms) {
            m.forwarded.push_back(ts_ms);
        } else {
            m.forwarded.insert(std::upper_bound(m.forwarded.begin(), m.forwarded.end(), ts_ms), ts_ms);
        }
        if (dup_eligible) {
            int64_t &e = m.exact[stripped];
            e = std::max(e, ts_ms);
            int64_t &s = m.similar[similarKey(stripped)];
            s = std::max(s, ts_ms);
            int64_t &a = mAnyone[stripped];
            a = std::max(a, ts_ms);
        }
    }

    void FloodGuard::seedForwarded(const std::string &sender, const std::string &text, bool is_text,
                                   int64_t ts_ms, int64_t now_ms) {
        Member &m = mMembers[sender];
        if (m.window_notice_until.size() != mConfig.windows.size())
            m.window_notice_until.assign(mConfig.windows.size(), 0);
        const int64_t dup_horizon = std::max(mConfig.dup_same_member_ms,
                                             std::max(mConfig.dup_anyone_ms, mConfig.similar_same_member_ms));
        const bool recent = now_ms - ts_ms < dup_horizon;
        std::string stripped = is_text && recent ? stripMarker(text) : std::string();
        record(m, stripped, recent && is_text && codePoints(stripped) >= mConfig.min_dup_chars, ts_ms);
    }

    void FloodGuard::seedMute(const std::string &sender, int64_t muted_at_ms, int64_t muted_until_ms) {
        Member &m = mMembers[sender];
        m.mutes.insert(std::upper_bound(m.mutes.begin(), m.mutes.end(), muted_at_ms), muted_at_ms);
        m.muted_until = std::max(m.muted_until, muted_until_ms);
    }

    void FloodGuard::clear(const std::string &sender) {
        auto it = mMembers.find(sender);
        if (it == mMembers.end()) return;
        Member &m = it->second;
        m.violations.clear();
        m.mutes.clear();
        m.muted_until = 0;
        m.muted_notice_until = 0;
        m.episode_last_drop = -1;
        m.dup_notice_until = 0;
        m.hold_until = 0;
        m.hold_since = 0;
        // What was dropped only for the mute may come again from the Express nodes and is then
        // judged afresh: the creator lifted the mute to hear this member. What broke a rate or
        // duplicate rule at the time it was written stays dropped.
        m.dropped_muted.clear();
        m.window_notice_until.assign(mConfig.windows.size(), 0);
    }

    FloodDecision FloodGuard::drop(Member &m, FloodDecision d, int64_t now_ms, bool never_block,
                                   uint64_t body_hash) {
        if (mConfig.remember_dropped_ms > 0) {
            (d.verdict == FloodDecision::Verdict::DropMuted ? m.dropped_muted : m.dropped)[body_hash] = now_ms;
        }
        m.split_n = 0;
        if (d.verdict == FloodDecision::Verdict::DropMuted) return d;
        bool counted = false;
        if (mConfig.count_mode == FloodConfig::CountMode::PerDrop) {
            counted = true;
        } else if (m.episode_last_drop < 0 || now_ms - m.episode_last_drop > mConfig.episode_ms) {
            counted = true;                       // a new flood episode
            m.episode_last_count = now_ms;
        } else if (now_ms - m.episode_last_count >= mConfig.episode_ms) {
            counted = true;                       // the same episode, still going
            m.episode_last_count = now_ms;
        }
        m.episode_last_drop = now_ms;
        if (counted) m.violations.emplace_back(now_ms, d.reason);
        while (!m.violations.empty() && m.violations.front().first <= now_ms - mConfig.violation_window_ms)
            m.violations.pop_front();

        if (static_cast<int>(m.violations.size()) >= mConfig.violations_to_mute) {
            d.mute_why = std::to_string(m.violations.size()) + " flood warnings within an hour:";
            for (size_t i = 0; i < m.violations.size(); i++) {
                d.mute_why += (i ? "; " : " ") + m.violations[i].second + " (" + clockTime(m.violations[i].first) + ")";
            }
            m.violations.clear();
            m.episode_last_drop = -1;
            m.muted_until = now_ms + mConfig.mute_ms;
            m.muted_notice_until = now_ms + mConfig.muted_notice_ms;
            m.mutes.push_back(now_ms);
            while (!m.mutes.empty() && m.mutes.front() <= now_ms - mConfig.mute_history_ms)
                m.mutes.pop_front();
            d.muted_now = true;
            d.muted_until = m.muted_until;
            d.reason += "; muted";
            d.notice = "You are muted in this group until " + utcTime(m.muted_until)
                       + ": " + std::to_string(mConfig.violations_to_mute)
                       + " flood warnings within an hour. Nothing you send is forwarded until then.";
            if (!never_block && static_cast<int>(m.mutes.size()) >= mConfig.mutes_to_block) {
                d.block_now = true;
                d.reason += "; blocked";
                d.notice = "You have been removed from this group: muted "
                           + std::to_string(m.mutes.size()) + " times within 7 days for flooding.";
            }
        }
        return d;
    }

    FloodDecision FloodGuard::check(const std::string &sender, const std::string &text, bool is_text,
                                    int64_t now_ms, bool never_block, bool offline, int64_t posted_ms) {
        Member &m = mMembers[sender];
        prune(m, now_ms);
        pruneGlobal(now_ms);
        FloodDecision d;
        const uint64_t body_hash = bodyHash(text);

        // 5. The Express nodes re-deliver a parked message on every pull. A copy of one we
        // already dropped is not news: no violation, no hold, no notice. A copy written after
        // that drop (5 min of slack for node clocks) is a new message with the same bytes.
        if (offline && mConfig.remember_dropped_ms > 0) {
            for (const auto *dropped : {&m.dropped, &m.dropped_muted}) {
                auto it = dropped->find(body_hash);
                if (it != dropped->end() && now_ms - it->second < mConfig.remember_dropped_ms
                    && (posted_ms <= 0 || posted_ms <= it->second + 5LL * 60 * 1000)) {
                    d.verdict = FloodDecision::Verdict::DropRedelivered;
                    d.reason = "copy of a message already dropped";
                    return d;
                }
            }
        }

        if (m.muted_until > now_ms) {
            d.verdict = FloodDecision::Verdict::DropMuted;
            d.reason = "muted until " + utcTime(m.muted_until);
            if (now_ms >= m.muted_notice_until) {
                m.muted_notice_until = now_ms + mConfig.muted_notice_ms;
                d.notice = "You are muted in this group until " + utcTime(m.muted_until)
                           + " for flooding. This message was not forwarded.";
            }
            return drop(m, d, now_ms, never_block, body_hash);
        }

        // 4. When the message was written: an offline copy's node time, if it is sane.
        const bool backdated = offline && mConfig.offline_at_post_time && posted_ms > 0 && posted_ms < now_ms
                               && (mConfig.windows.empty() || now_ms - posted_ms < mConfig.windows.back().ms);
        const int64_t t = backdated ? posted_ms : now_ms;

        // A copy written before the trip is not part of the burst that started the hold.
        if (m.hold_until > now_ms && t >= m.hold_since) {
            m.hold_until = now_ms + mConfig.trip_hold_ms;   // held until a quiet pause
            d.verdict = FloodDecision::Verdict::DropRate;
            d.reason = "held after a rate trip";
            return drop(m, d, now_ms, never_block, body_hash);
        }

        // 6. A later part of a split reply that opened within split_window_ms.
        int part_k = 0, part_n = 0;
        const bool marked = is_text && mConfig.split_max_parts > 0
                            && splitMarker(text, mConfig.split_max_parts, &part_k, &part_n);
        const bool continuation = marked && part_k >= 2 && m.split_n == part_n && part_k == m.split_next
                                  && t >= m.split_start && t - m.split_start <= mConfig.split_window_ms
                                  && static_cast<int>(m.split_free.size()) < mConfig.split_free_per_hour;

        // 1. Rate limits: the window that frees up last decides the notice. A backdated copy
        // counts what was forwarded on both sides of its time, so it cannot add to the
        // live messages next to it.
        int worst = -1;
        int64_t worst_free_at = 0;
        for (size_t w = 0; w < mConfig.windows.size() && !continuation; w++) {
            const auto &win = mConfig.windows[w];
            auto first = std::upper_bound(m.forwarded.begin(), m.forwarded.end(), t - win.ms);
            auto last = backdated ? std::lower_bound(m.forwarded.begin(), m.forwarded.end(), t + win.ms)
                                  : m.forwarded.end();
            int64_t count = last - first;
            if (count >= win.limit) {
                // The slot frees when the (count-limit+1)-th oldest in the window ages out.
                int64_t free_at = *(first + (count - win.limit)) + win.ms;
                if (worst < 0 || free_at > worst_free_at) {
                    worst = static_cast<int>(w);
                    worst_free_at = free_at;
                }
            }
        }
        if (worst >= 0) {
            const auto &win = mConfig.windows[worst];
            // A late copy over a window says nothing about what the member does now: no hold.
            const bool hold = mConfig.trip_hold_ms > 0 && !backdated;
            if (hold) {
                m.hold_until = now_ms + mConfig.trip_hold_ms;
                m.hold_since = now_ms;
            }
            d.verdict = FloodDecision::Verdict::DropRate;
            d.reason = "over " + std::to_string(win.limit) + " per " + win.name;
            if (backdated) d.reason += " (offline copy, at its post time)";
            if (now_ms >= m.window_notice_until[worst]) {
                m.window_notice_until[worst] = now_ms + win.ms;
                d.notice = "Not forwarded: more than " + std::to_string(win.limit)
                           + " messages in " + win.name + ". "
                           + (hold
                              ? "Nothing more from you is forwarded until you pause for "
                                + humanWait(mConfig.trip_hold_ms) + "."
                              : "You can send again in "
                                + humanWait(std::max<int64_t>(0, worst_free_at - t)) + ".");
            }
            return drop(m, d, now_ms, never_block, body_hash);
        }

        // 2. Duplicates.
        const std::string stripped = is_text ? stripMarker(text) : std::string();
        const bool dup_eligible = is_text && codePoints(stripped) >= mConfig.min_dup_chars;
        if (dup_eligible) {
            const char *why = nullptr;
            auto e = m.exact.find(stripped);
            auto a = mAnyone.find(stripped);
            if (e != m.exact.end() && now_ms - e->second < mConfig.dup_same_member_ms) {
                why = "same text from this member within 10 min";
            } else if (a != mAnyone.end() && now_ms - a->second < mConfig.dup_anyone_ms) {
                why = "same text from anyone within 1 min";
            } else {
                auto s = m.similar.find(similarKey(stripped));
                if (s != m.similar.end() && now_ms - s->second < mConfig.similar_same_member_ms) {
                    why = "similar text from this member within 5 min";
                }
            }
            if (why) {
                d.verdict = FloodDecision::Verdict::DropDuplicate;
                d.reason = why;
                if (now_ms >= m.dup_notice_until) {
                    m.dup_notice_until = now_ms + mConfig.dup_notice_ms;
                    d.notice = "Not forwarded: this repeats a recent message.";
                }
                return drop(m, d, now_ms, never_block, body_hash);
            }
        }

        record(m, stripped, dup_eligible, t, !continuation);
        if (continuation) {
            m.split_free.push_back(now_ms);
            m.split_next++;
            if (m.split_next > m.split_n) m.split_n = 0;
        } else if (marked && part_k == 1) {
            m.split_n = part_n;
            m.split_next = 2;
            m.split_start = t;
        } else {
            m.split_n = 0;
        }
        return d;
    }

}
