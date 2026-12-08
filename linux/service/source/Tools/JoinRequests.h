// Join requests held for the creator's approval (Weili 2026-11-24: "anyone ...
// need approval by the group admin"). Pure text helpers, unit-tested in
// linux/tools/test_join_requests.cpp. Storage: DatabaseProxy join_request_table.
#ifndef CHATROBOT_JOIN_REQUESTS_H
#define CHATROBOT_JOIN_REQUESTS_H

#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "MemberList.h"

namespace chatrobot {

    struct JoinRequest {
        int64_t id = 0;            // the number /approve and /reject take
        std::string friendid;      // never shown to the creator in the notice text
        std::string name;
        std::string hello;
        int64_t requested_at_ms = 0;
    };

    constexpr size_t kJoinPendingMax = 200;       // held at once per group; more are dropped
    constexpr size_t kJoinPageSize = 10;
    constexpr size_t kJoinNameBytes = 32;
    constexpr size_t kJoinHelloBytes = 300;       // in the notice
    constexpr size_t kJoinHelloListBytes = 40;    // in /pending
    constexpr size_t kJoinStoredBytes = 512;      // name / hello as stored
    constexpr int64_t kJoinRejectQuietMs = 7LL * 24 * 60 * 60 * 1000;   // after /reject

    // Per-group join mode (Weili: "configurable by admin, other groups are open").
    // Stored in service_text "join.mode"; anything but "approve" is open.
    inline bool joinModeIsApprove(const std::string &stored) { return stored == "approve"; }

    // "/join" -> "" (show), "/join open" -> "open", "/join approve" -> "approve",
    // anything else -> "?" (usage).
    inline std::string joinModeArg(const std::vector<std::string> &args) {
        if (args.size() < 3) return "";
        std::string a = args[1];
        for (auto &c : a) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (a == "open" || a == "approve") return a;
        return "?";
    }

    inline std::string joinModeText(bool approve) {
        return approve ? "Joining this group needs your approval (/join approve). "
                         "Requests wait in /pending. Type /join open to let anyone in."
                       : "Anyone can join this group (/join open). "
                         "Type /join approve to approve each join request yourself.";
    }

    // "/approve 12" -> 12; -1 when missing or not a positive number.
    // Do() appends the sender's userid, so the number is args[1] of 3.
    inline int64_t joinRequestNumberArg(const std::vector<std::string> &args) {
        if (args.size() < 3) return -1;
        std::string a = args[1];
        if (!a.empty() && a[0] == '#') a = a.substr(1);
        if (a.empty() || a.size() > 12) return -1;
        for (char c : a) if (c < '0' || c > '9') return -1;
        const long long v = std::atoll(a.c_str());
        return v < 1 ? -1 : static_cast<int64_t>(v);
    }

    // One-line card the app renders as Approve / Reject. The send text is the
    // same /approve and /reject the creator can still type. Spec: beagle-buttons.
    inline std::string joinRequestButtons(const std::string &n) {
        return std::string("\n```beagle-buttons\n")
               + "{\"v\":1,\"type\":\"beagle_buttons\",\"buttons\":["
               + "{\"label\":\"Approve\",\"label_zh\":\"\xe5\x90\x8c\xe6\x84\x8f\","
               + "\"send\":\"/approve " + n + "\",\"style\":\"primary\"},"
               + "{\"label\":\"Reject\",\"label_zh\":\"\xe6\x8b\x92\xe7\xbb\x9d\","
               + "\"send\":\"/reject " + n + "\",\"style\":\"danger\"}]}\n```";
    }

    inline std::string joinRequestNotice(const JoinRequest &r) {
        const std::string n = std::to_string(r.id);
        const std::string fence = joinRequestButtons(n);
        const std::string tail = "\nType /approve " + n + " to let them in, /reject " + n +
                                 " to drop it. /pending lists all.";
        const std::string head = "Join request #" + n + " from " + memberListName(r.name, kJoinNameBytes);
        std::string hello_part;
        if (!r.hello.empty()) {
            const size_t used = head.size() + tail.size() + fence.size();
            // ": \"" + hello + "\"" is 4 bytes plus the hello. memberListName may add "…".
            const size_t room = (used + 4 < 1024) ? (1023 - used - 4) : 0;
            size_t cap = room > 3 ? room - 3 : 0;
            if (cap > kJoinHelloBytes) cap = kJoinHelloBytes;
            if (cap > 0) {
                const std::string hello = memberListName(r.hello, cap);
                if (used + 4 + hello.size() < 1024) hello_part = ": \"" + hello + "\"";
            }
        }
        return head + hello_part + tail + fence;
    }

    inline std::string joinPendingSummary(size_t count) {
        return std::to_string(count) + (count == 1 ? " join request is" : " join requests are") +
               " waiting for you. Type /pending.";
    }

    inline std::string formatPendingPage(const std::vector<JoinRequest> &all, size_t page) {
        if (all.empty()) return "No join requests waiting.";
        const size_t total = all.size();
        const size_t pages = (total + kJoinPageSize - 1) / kJoinPageSize;
        if (page < 1) page = 1;
        if (page > pages) {
            return "No page " + std::to_string(page) + ". " + std::to_string(total) + " join requests, " +
                   std::to_string(pages) + (pages == 1 ? " page" : " pages") + ". Type /pending 1.";
        }
        const size_t first = (page - 1) * kJoinPageSize;
        const size_t last = first + kJoinPageSize < total ? first + kJoinPageSize : total;
        std::string out = "Join requests " + std::to_string(first + 1) + "\xE2\x80\x93" + std::to_string(last) +
                          " of " + std::to_string(total) + ":\n";
        for (size_t i = first; i < last; i++) {
            const JoinRequest &r = all[i];
            out += "#" + std::to_string(r.id) + " " + memberListName(r.name, kJoinNameBytes);
            if (!r.hello.empty()) out += ": " + memberListName(r.hello, kJoinHelloListBytes);
            out += "\n";
        }
        if (last < total) {
            out += "\xE2\x80\xA6 and " + std::to_string(total - last) + " more. Type /pending " +
                   std::to_string(page + 1) + ".\n";
        }
        out += "Type /approve <n> or /reject <n>.";
        return out;
    }

    // A group created after this change has initial-join-mode.txt ("approve")
    // written before the service starts. An old group has no file. A missing
    // join.mode stays open; a mode already stored is left as it is.
    inline std::string joinModeAfterCreate(const std::string &existing, const std::string &file_text) {
        if (!existing.empty()) return existing;
        size_t b = file_text.find_first_not_of(" \t\r\n");
        if (b == std::string::npos) return "";
        size_t e = file_text.find_last_not_of(" \t\r\n");
        const std::string t = file_text.substr(b, e - b + 1);
        return t == "approve" ? t : "";
    }

    // One decided request: "#<id> approved by <name>" is what the other staff see.
    struct JoinDecision {
        int64_t id = 0;
        std::string verb;   // "approved" or "rejected"
        std::string by;
    };

    inline std::vector<JoinDecision> parseJoinDecisions(const std::string &text) {
        std::vector<JoinDecision> out;
        size_t i = 0;
        while (i < text.size()) {
            size_t nl = text.find('\n', i);
            if (nl == std::string::npos) nl = text.size();
            const std::string line = text.substr(i, nl - i);
            i = nl + 1;
            if (line.empty()) continue;
            const size_t s1 = line.find(' ');
            const size_t s2 = s1 == std::string::npos ? std::string::npos : line.find(' ', s1 + 1);
            if (s1 == std::string::npos || s2 == std::string::npos) continue;
            JoinDecision d;
            d.id = std::atoll(line.substr(0, s1).c_str());
            d.verb = line.substr(s1 + 1, s2 - s1 - 1);
            d.by = line.substr(s2 + 1);
            if (d.id > 0 && (d.verb == "approved" || d.verb == "rejected") && !d.by.empty()) out.push_back(d);
        }
        return out;
    }

    inline std::string formatJoinDecisions(const std::vector<JoinDecision> &rows) {
        std::string out;
        for (const auto &d : rows) {
            out += std::to_string(d.id) + " " + d.verb + " " + d.by + "\n";
        }
        return out;
    }

    inline bool findJoinDecision(const std::vector<JoinDecision> &rows, int64_t id, JoinDecision &out) {
        for (const auto &d : rows) if (d.id == id) { out = d; return true; }
        return false;
    }

    // The second tap, once the request is gone.
    inline std::string joinHandledReply(int64_t id) {
        return "#" + std::to_string(id) + " already handled.";
    }

    inline std::string joinDecisionNotice(int64_t id, const std::string &verb, const std::string &by) {
        return "#" + std::to_string(id) + " " + verb + " by " + by;
    }

    // Cut what a stranger sends before it is stored (UTF-8 safe, no "…").
    inline std::string joinStoredText(const std::string &s) {
        if (s.size() <= kJoinStoredBytes) return s;
        size_t n = kJoinStoredBytes;
        while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) n--;
        return s.substr(0, n);
    }

}  // namespace chatrobot

#endif
