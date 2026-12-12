// Unit tests for FloodGuard (feedback#21). Build:
//   g++ -std=c++14 -O1 -I. -I<json.hpp dir> -o test_floodguard test_floodguard.cpp FloodGuard.cpp
// Run: ./test_floodguard [gojibot-1124.tsv] [floodguard-agent-1211.tsv]
#include "FloodGuard.h"
#include <json.hpp>

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>

using chatrobot::FloodConfig;
using chatrobot::FloodDecision;
using chatrobot::FloodGuard;
using V = FloodDecision::Verdict;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) { g_pass++; } else { g_fail++; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

static const int64_t S = 1000, MIN = 60 * S, H = 60 * MIN, D = 24 * H;

static std::string txt(int i) { return "distinct message number " + std::string(1, char('a' + i % 26)) + std::string(i / 26 + 1, 'x'); }

static void testRatePerSecond() {
    FloodGuard g;
    int64_t t = 1000 * D;
    CHECK(g.check("A", txt(0), true, t, false).forward());
    CHECK(g.check("A", txt(1), true, t + 100, false).forward());
    auto d3 = g.check("A", txt(2), true, t + 200, false);
    CHECK(d3.verdict == V::DropRate);
    CHECK(!d3.notice.empty());
    auto d4 = g.check("A", txt(3), true, t + 300, false);
    CHECK(d4.verdict == V::DropRate);
    CHECK(d4.notice.empty());                       // one notice per window
    CHECK(g.check("A", txt(4), true, t + 1100, false).forward());
    CHECK(g.check("B", txt(5), true, t + 300, false).forward());   // per member
}

static void testRatePerMinute() {
    FloodGuard g;
    int64_t t = 1000 * D;
    int fwd = 0;
    for (int i = 0; i < 21; i++) fwd += g.check("A", txt(i), true, t + i * 2 * S, false).forward();
    CHECK(fwd == 20);
    CHECK(g.check("A", txt(30), true, t + 61 * S, false).forward());   // first one aged out
}

static void testDuplicates() {
    FloodGuard g;
    int64_t t = 1000 * D;
    const std::string a = "the quick brown fox jumps";
    CHECK(g.check("A", a, true, t, false).forward());
    auto d = g.check("A", a, true, t + 5 * MIN, false);
    CHECK(d.verdict == V::DropDuplicate);
    CHECK(!d.notice.empty());
    CHECK(g.check("A", a, true, t + 11 * MIN, false).forward());
    // anyone within 1 min
    const std::string b = "breaking news everybody look";
    CHECK(g.check("A", b, true, t + 20 * MIN, false).forward());
    CHECK(g.check("B", b, true, t + 20 * MIN + 30 * S, false).verdict == V::DropDuplicate);
    CHECK(g.check("C", b, true, t + 22 * MIN, false).forward());
    // similar: numbers and whitespace ignored, same member, 5 min
    CHECK(g.check("D", "BTC price 63,829.7 now", true, t, false).forward());
    CHECK(g.check("D", "BTC  price 64,001.2 now", true, t + 4 * MIN, false).verdict == V::DropDuplicate);
    CHECK(g.check("D", "BTC price 64,500.0 now", true, t + 10 * MIN, false).forward());
    CHECK(g.check("E", "BTC price 64,777.0 now", true, t + 10 * MIN + S, false).forward()); // similar is per member
    // short texts exempt
    FloodGuard g2;
    CHECK(g2.check("A", "ok", true, t, false).forward());
    CHECK(g2.check("A", "ok", true, t + 2 * S, false).forward());
    CHECK(g2.check("B", "ok", true, t + 3 * S, false).forward());
    // 10 characters counted as code points, not bytes
    CHECK(FloodGuard::codePoints("好的好的好的") == 6);
    CHECK(g2.check("A", "好的好的好的", true, t + 10 * S, false).forward());
    CHECK(g2.check("A", "好的好的好的", true, t + 20 * S, false).forward());
    // trailing date marker stripped
    FloodGuard g3;
    CHECK(g3.check("A", "hello world again [2026-11-24 10:00:00]", true, t, false).forward());
    CHECK(g3.check("A", "hello world again [2026-11-24 10:00:05]", true, t + 5 * S, false).verdict == V::DropDuplicate);
    CHECK(FloodGuard::stripMarker("hi there friend \n[2026-11-24 10:00:00 UTC]") == "hi there friend");
    CHECK(FloodGuard::stripMarker("no marker here") == "no marker here");
    CHECK(FloodGuard::stripMarker("[2026-11-24 10:00:00] leading only") == "[2026-11-24 10:00:00] leading only");
    // file messages: rate only
    FloodGuard g4;
    CHECK(g4.check("A", "same-bytes-file-payload", false, t, false).forward());
    CHECK(g4.check("A", "same-bytes-file-payload", false, t + 2 * S, false).forward());
}

// Nonstop flooding (2 msgs every second, distinct texts) for 30 minutes.
static int64_t floodUntilMuted(FloodConfig cfg, int64_t *muted_after) {
    FloodGuard g(cfg);
    int64_t t0 = 1000 * D;
    for (int64_t ms = 0; ms < 30 * MIN; ms += 500) {
        auto d = g.check("A", txt(static_cast<int>(ms / 500)), true, t0 + ms, false);
        if (d.muted_now) { *muted_after = ms; return 1; }
    }
    return 0;
}

static void testEpisodesAndMute() {
    int64_t after = -1;
    CHECK(floodUntilMuted(FloodConfig(), &after) == 1);
    CHECK(after >= 20 * MIN && after < 21 * MIN);   // 3 episodes at 0, 10, 20 min
    FloodConfig per_drop;
    per_drop.count_mode = FloodConfig::CountMode::PerDrop;
    after = -1;
    CHECK(floodUntilMuted(per_drop, &after) == 1);
    CHECK(after < 60 * S);
    // three separate short floods within an hour mute
    FloodGuard g;
    int64_t t = 1000 * D;
    bool muted = false;
    for (int burst = 0; burst < 3; burst++) {
        int64_t b = t + burst * 15 * MIN;
        for (int i = 0; i < 5; i++) muted |= g.check("A", txt(burst * 10 + i), true, b + i * 100, false).muted_now;
    }
    CHECK(muted);
    auto d = g.check("A", txt(99), true, t + 40 * MIN, false);
    CHECK(d.verdict == V::DropMuted);
    CHECK(g.check("A", txt(98), true, t + 40 * MIN + S, false).notice.empty());  // reminder at most hourly
    CHECK(g.check("A", txt(97), true, t + 30 * MIN + 25 * H, false).forward());   // mute over
}

static bool muteOnce(FloodGuard &g, const std::string &who, int64_t t, bool never_block, bool *blocked) {
    bool muted = false;
    for (int burst = 0; burst < 3; burst++) {
        for (int i = 0; i < 5; i++) {
            auto d = g.check(who, txt(burst * 10 + i), true, t + burst * 15 * MIN + i * 100, never_block);
            muted |= d.muted_now;
            *blocked |= d.block_now;
        }
    }
    return muted;
}

static void testBlock() {
    FloodGuard g;
    int64_t t = 1000 * D;
    bool blocked = false;
    CHECK(muteOnce(g, "A", t, false, &blocked));
    CHECK(muteOnce(g, "A", t + 2 * D, false, &blocked));
    CHECK(!blocked);
    CHECK(muteOnce(g, "A", t + 4 * D, false, &blocked));
    CHECK(blocked);
    // creator/signer: muted, never blocked
    FloodGuard g2;
    bool b2 = false;
    for (int k = 0; k < 3; k++) muteOnce(g2, "C", t + k * 2 * D, true, &b2);
    CHECK(!b2);
    // mutes older than 7 days do not count
    FloodGuard g3;
    bool b3 = false;
    muteOnce(g3, "A", t, false, &b3);
    muteOnce(g3, "A", t + 2 * D, false, &b3);
    muteOnce(g3, "A", t + 8 * D, false, &b3);
    CHECK(!b3);
    // seeded mutes survive a restart; clear() undoes them
    FloodGuard g4;
    g4.seedMute("A", t - D, t - D + 24 * H);
    g4.seedMute("A", t - 3 * D, t - 3 * D + 24 * H);
    bool b4 = false;
    muteOnce(g4, "A", t, false, &b4);
    CHECK(b4);
    g4.clear("A");
    CHECK(!g4.isMuted("A", t + 1));
    CHECK(g4.check("A", txt(77), true, t + H, false).forward());
}

static void testSeedForwarded() {
    FloodGuard g;
    int64_t t = 1000 * D;
    for (int i = 0; i < 120; i++) g.seedForwarded("A", txt(i), true, t - 50 * MIN + i * 20 * S, t);
    CHECK(g.check("A", txt(200), true, t, false).verdict == V::DropRate);  // 120/h already
    g.seedForwarded("B", "a long enough text here", true, t - 2 * MIN, t);
    g.seedForwarded("C", "an old enough text here", true, t - 20 * MIN, t);
    CHECK(g.check("C", "an old enough text here", true, t, false).forward());
    CHECK(g.check("B", "a long enough text here", true, t, false).verdict == V::DropDuplicate);
}

static void replayGojibot(const char *path, FloodConfig cfg, const char *label) {
    std::ifstream in(path);
    if (!in) { std::printf("skip replay: %s not found\n", path); return; }
    FloodGuard g(cfg);
    std::string line;
    int total = 0, burst_fwd = 0, burst_drop = 0, after_fwd = 0, after_drop = 0, notices = 0;
    bool muted = false, blocked = false;
    while (std::getline(in, line)) {
        size_t tab = line.find('\t');
        int64_t ts_ms = std::stoll(line.substr(0, tab)) / 1000;
        std::string text = nlohmann::json::parse(line.substr(tab + 1)).get<std::string>();
        auto d = g.check("8mtSvgSNa4juR9LUaEum6QahccuziaT87Km7uP3wQsGD", text, true, ts_ms, false);
        total++;
        if (!d.notice.empty()) notices++;
        muted |= d.muted_now;
        blocked |= d.block_now;
        // the burst: 09:53-09:56 UTC; everything after 10:00 is the hourly cadence
        std::time_t sec = ts_ms / 1000;
        std::tm tm{}; gmtime_r(&sec, &tm);
        bool in_burst = tm.tm_hour == 9;
        if (in_burst) { d.forward() ? burst_fwd++ : burst_drop++; }
        else { d.forward() ? after_fwd++ : after_drop++; }
    }
    std::printf("replay [%s]: %d msgs | burst forwarded %d dropped %d | hourly after forwarded %d dropped %d"
                " | notices %d | muted %d blocked %d\n",
                label, total, burst_fwd, burst_drop, after_fwd, after_drop, notices, muted, blocked);
    CHECK(total == 186);
    if (cfg.trip_hold_ms >= 10 * MIN) {
        CHECK(burst_fwd <= 20);          // decent-hq acceptance: only the first ~20
        CHECK(after_drop == 0 && after_fwd == 12);
        CHECK(!muted && !blocked);
        CHECK(notices == 1);
    } else if (cfg.count_mode == FloodConfig::CountMode::Episode) {
        CHECK(burst_drop >= 100);        // most of the backlog does not get through
        CHECK(after_drop == 0);          // hourly reports still pass
        CHECK(!muted && !blocked);
        CHECK(notices <= 15);            // one per window, not one per message
    } else {
        CHECK(burst_fwd <= 20);
        CHECK(muted);
    }
}

// The service config: a nonstop flooder is held throughout and muted at ~20 min;
// a member who pauses 10 min is forwarded again.
static void testServiceHold() {
    FloodConfig cfg;
    cfg.trip_hold_ms = 10 * MIN;
    int64_t after = -1;
    CHECK(floodUntilMuted(cfg, &after) == 1);
    CHECK(after >= 20 * MIN && after < 21 * MIN);
    FloodGuard g(cfg);
    int64_t t = 1000 * D;
    for (int i = 0; i < 3; i++) g.check("A", txt(i), true, t + i * 100, false);   // trips 2/s
    CHECK(g.check("A", txt(10), true, t + 5 * MIN, false).verdict == V::DropRate);  // still held
    CHECK(g.check("A", txt(11), true, t + 14 * MIN, false).verdict == V::DropRate); // 5->14 < 10 min quiet? no: 9 min
    CHECK(g.check("A", txt(12), true, t + 25 * MIN, false).forward());               // 11 min quiet
}

// ---- 2026-12-11: fair to agents ----------------------------------------------------------

static FloodConfig serviceConfig() {
    FloodConfig cfg;
    cfg.trip_hold_ms = 10 * MIN;
    return cfg;
}

// The behaviour before 12-11, to show the replay reproduces the incident.
static FloodConfig before1211() {
    FloodConfig cfg = serviceConfig();
    cfg.offline_at_post_time = false;
    cfg.remember_dropped_ms = 0;
    cfg.split_max_parts = 0;
    return cfg;
}

static void testSplitMarker() {
    int k = 0, n = 0;
    CHECK(FloodGuard::splitMarker("(1/2) hello", 10, &k, &n) && k == 1 && n == 2);
    CHECK(FloodGuard::splitMarker("(10/10)", 10, &k, &n) && k == 10 && n == 10);
    CHECK(FloodGuard::splitMarker("\xEF\xBC\x88" "2/3\xEF\xBC\x89 \xE4\xBD\xA0", 10, &k, &n) && k == 2 && n == 3);
    CHECK(!FloodGuard::splitMarker("(1/11) too many", 10, &k, &n));
    CHECK(!FloodGuard::splitMarker("(1/1) one part", 10, &k, &n));
    CHECK(!FloodGuard::splitMarker("(3/2) k > n", 10, &k, &n));
    CHECK(!FloodGuard::splitMarker("(0/2) zero", 10, &k, &n));
    CHECK(!FloodGuard::splitMarker("(001/2) three digits", 10, &k, &n));
    CHECK(!FloodGuard::splitMarker(" (1/2) not at the start", 10, &k, &n));
    CHECK(!FloodGuard::splitMarker("(1/2 no close", 10, &k, &n));
    CHECK(!FloodGuard::splitMarker("(a/2)", 10, &k, &n));
}

static std::string part(int k, int n, int salt) {
    return "(" + std::to_string(k) + "/" + std::to_string(n) + ") " + txt(salt) + " part body";
}

static void testSplitReplies() {
    int64_t t = 1000 * D;
    // A message, then a reply in two parts, all within one second: 3 in 1 s, but the parts are one.
    {
        FloodGuard g(serviceConfig());
        CHECK(g.check("A", txt(0), true, t, false).forward());
        CHECK(g.check("A", part(1, 2, 1), true, t + 300, false).forward());
        CHECK(g.check("A", part(2, 2, 2), true, t + 350, false).forward());
        // the group is closed: a fourth message in the same second trips 2/s
        CHECK(g.check("A", txt(3), true, t + 400, false).verdict == V::DropRate);
    }
    // Without markers the third is dropped, as before.
    {
        FloodGuard g(serviceConfig());
        CHECK(g.check("A", txt(0), true, t, false).forward());
        CHECK(g.check("A", txt(1), true, t + 300, false).forward());
        CHECK(g.check("A", txt(2), true, t + 350, false).verdict == V::DropRate);
    }
    // A 10-part reply in 2 s: forwarded whole, counted once.
    {
        FloodGuard g(serviceConfig());
        int fwd = 0;
        for (int k = 1; k <= 10; k++) fwd += g.check("A", part(k, 10, k), true, t + k * 200, false).forward();
        CHECK(fwd == 10);
    }
    // Tight: parts out of order, a part > 10 s after part 1, a different n, or no part 1 all count.
    {
        FloodGuard g(serviceConfig());
        CHECK(g.check("A", part(1, 3, 1), true, t, false).forward());
        CHECK(g.check("A", part(3, 3, 2), true, t + 100, false).forward());       // counted: 2 in 1 s
        CHECK(g.check("A", part(2, 3, 3), true, t + 200, false).verdict == V::DropRate);
    }
    {
        FloodGuard g(serviceConfig());
        CHECK(g.check("A", part(1, 2, 1), true, t, false).forward());
        CHECK(g.check("A", txt(5), true, t + 11 * S, false).forward());
        CHECK(g.check("A", part(2, 2, 2), true, t + 11 * S + 100, false).forward());   // counted (2 in 1 s, ok)
        CHECK(g.check("A", txt(6), true, t + 11 * S + 200, false).verdict == V::DropRate);
    }
    {
        FloodGuard g(serviceConfig());
        CHECK(g.check("A", part(1, 2, 1), true, t, false).forward());
        CHECK(g.check("A", part(2, 2, 2), true, t + 10 * S + 1, false).forward());   // late: counted
        CHECK(g.check("A", txt(7), true, t + 10 * S + 2, false).forward());
        CHECK(g.check("A", txt(8), true, t + 10 * S + 3, false).verdict == V::DropRate);
    }
    {
        FloodGuard g(serviceConfig());
        CHECK(g.check("A", txt(0), true, t, false).forward());
        CHECK(g.check("A", part(2, 2, 1), true, t + 100, false).forward());          // no part 1: counted
        CHECK(g.check("A", part(3, 3, 2), true, t + 200, false).verdict == V::DropRate);
    }
    // Abuse: every message a 10-part "reply". At most 30 free parts an hour; the rest count,
    // so the hold trips and the flood is muted as before.
    {
        FloodGuard g(serviceConfig());
        int fwd = 0;
        bool muted = false;
        for (int64_t ms = 0; ms < 40 * MIN; ms += 500) {
            int i = static_cast<int>(ms / 500);
            auto d = g.check("A", part(i % 10 + 1, 10, i), true, t + ms, false);
            fwd += d.forward();
            muted |= d.muted_now;
        }
        CHECK(muted);
        CHECK(fwd <= 20 + 30);
    }
    // Duplicate parts are still duplicates.
    {
        FloodGuard g(serviceConfig());
        CHECK(g.check("A", part(1, 2, 1), true, t, false).forward());
        CHECK(g.check("A", part(1, 2, 1), true, t + 100, false).verdict == V::DropDuplicate);
    }
}

static void testOfflineAtPostTime() {
    int64_t t = 1000 * D;
    // Six messages written a minute apart, parked, handed over by one pull: all forwarded.
    {
        FloodGuard g(serviceConfig());
        int fwd = 0;
        for (int i = 0; i < 6; i++) fwd += g.check("A", txt(i), true, t + i * 10, false, true, t - (6 - i) * MIN).forward();
        CHECK(fwd == 6);
        // and they do not use up the member's live budget now
        CHECK(g.check("A", txt(10), true, t + 100, false).forward());
        CHECK(g.check("A", txt(11), true, t + 200, false).forward());
    }
    // Before 12-11 the same pull tripped 2/s.
    {
        FloodGuard g(before1211());
        int fwd = 0;
        for (int i = 0; i < 6; i++) fwd += g.check("A", txt(i), true, t + i * 10, false, true, t - (6 - i) * MIN).forward();
        CHECK(fwd == 2);
    }
    // Spam through Express: 100 copies written within 10 s still meet the windows at the time
    // they were written; a backdated copy also counts what came after it.
    {
        FloodGuard g(serviceConfig());
        int fwd = 0;
        bool counted = false;
        for (int i = 0; i < 100; i++) {
            auto d = g.check("A", txt(i), true, t + i, false, true, t - 3 * MIN + i * 100);
            fwd += d.forward();
            counted |= d.verdict == V::DropRate;
        }
        CHECK(fwd <= 20);                 // 2 per second of writing time, 20 per minute
        CHECK(counted);
    }
    {
        FloodGuard g(serviceConfig());
        for (int i = 0; i < 20; i++) CHECK(g.check("A", txt(i), true, t - 30 * S + i * 1500, false).forward());
        // copies written inside that minute cannot add to it
        int fwd = 0;
        for (int i = 0; i < 5; i++) fwd += g.check("A", txt(50 + i), true, t + i, false, true, t - 20 * S + i * 3 * S).forward();
        CHECK(fwd == 0);
    }
    // A late copy over a window does not start a hold: the member's live messages still pass.
    {
        FloodGuard g(serviceConfig());
        g.check("A", txt(0), true, t, false, true, t - 5 * MIN);
        g.check("A", txt(1), true, t + 1, false, true, t - 5 * MIN + 10);
        CHECK(g.check("A", txt(2), true, t + 2, false, true, t - 5 * MIN + 20).verdict == V::DropRate);
        CHECK(g.check("A", txt(3), true, t + 5 * S, false).forward());
    }
    // A copy written before a live trip is not held by it; one written after is.
    {
        FloodGuard g(serviceConfig());
        for (int i = 0; i < 3; i++) g.check("A", txt(i), true, t + i * 100, false);          // trips, held
        CHECK(g.check("A", txt(5), true, t + 2 * MIN, false, true, t - 3 * MIN).forward());
        CHECK(g.check("A", txt(6), true, t + 2 * MIN + 1, false, true, t + MIN).verdict == V::DropRate);
    }
    // Duplicates still apply to offline copies.
    {
        FloodGuard g(serviceConfig());
        CHECK(g.check("A", "a long enough repeated text", true, t, false).forward());
        CHECK(g.check("A", "a long enough repeated text", true, t + 3 * MIN, false, true, t + 2 * MIN).verdict
              == V::DropDuplicate);
    }
}

static void testRedelivery() {
    int64_t t = 1000 * D;
    // One message dropped live; its Express copy comes back every 2.5 min for 3 hours.
    for (int before = 0; before < 2; before++) {
        FloodGuard g(before ? before1211() : serviceConfig());
        for (int i = 0; i < 2; i++) g.check("A", txt(i), true, t + i * 100, false);
        CHECK(g.check("A", txt(2), true, t + 200, false).verdict == V::DropRate);
        bool muted = false;
        int redelivered = 0;
        for (int64_t at = t + 150 * S; at < t + 3 * H; at += 150 * S) {
            auto d = g.check("A", txt(2), true, at, false, true, t + 150);
            muted |= d.muted_now;
            redelivered += d.verdict == V::DropRedelivered;
        }
        if (before) {
            CHECK(muted);                     // the incident: muted ~20 min later
        } else {
            CHECK(!muted);
            CHECK(redelivered == 71);         // every copy ignored quietly
            CHECK(g.check("A", txt(9), true, t + 3 * H, false).forward());   // and A speaks again
        }
    }
    // The same bytes written after the drop are a new message.
    {
        FloodGuard g(serviceConfig());
        for (int i = 0; i < 3; i++) g.check("A", "ok", true, t + i * 100, false);   // "ok" dropped by 2/s
        CHECK(g.check("A", "ok", true, t + H + 5 * MIN, false, true, t + H).forward());
    }
    // /unmute: what was dropped only for the mute is judged again when it comes back;
    // what broke a rule when it was written stays dropped, silently.
    {
        FloodGuard g(serviceConfig());
        for (int i = 0; i < 3; i++) g.check("A", txt(i), true, t + i * 100, false);
        g.seedMute("A", t + MIN, t + D);
        CHECK(g.check("A", txt(20), true, t + 2 * MIN, false, true, t + 90 * S).verdict == V::DropMuted);
        CHECK(g.check("A", txt(2), true, t + 3 * MIN, false, true, t + 150).verdict == V::DropRedelivered);
        CHECK(g.check("A", txt(20), true, t + 3 * MIN, false, true, t + 90 * S).verdict == V::DropRedelivered);
        g.clear("A");
        CHECK(g.check("A", txt(20), true, t + 6 * MIN, false, true, t + 90 * S).forward());
        CHECK(g.check("A", txt(2), true, t + 6 * MIN + 1, false, true, t + 150).verdict == V::DropRedelivered);
    }
    // A copy that arrives while muted is remembered too: after the mute ends it stays dropped.
    {
        FloodGuard g(serviceConfig());
        g.seedMute("A", t - H, t + H);
        CHECK(g.check("A", txt(40), true, t, false, true, t - MIN).verdict == V::DropMuted);
        CHECK(g.check("A", txt(40), true, t + 2 * H, false, true, t - MIN).verdict == V::DropRedelivered);
    }
}

static void testMuteWhy() {
    FloodGuard g(serviceConfig());
    int64_t t = 1000 * D;
    FloodDecision last;
    for (int64_t ms = 0; ms < 30 * MIN && !last.muted_now; ms += 500) last = g.check("A", txt(static_cast<int>(ms / 500)), true, t + ms, false);
    CHECK(last.muted_now);
    CHECK(last.mute_why.find("3 flood warnings within an hour:") == 0);
    CHECK(last.mute_why.find("over 20 per 1 minute") != std::string::npos);
    CHECK(last.mute_why.find("held after a rate trip") != std::string::npos);
    CHECK(g.mutedUntil("A", t + 31 * MIN) == last.muted_until);
    CHECK(g.mutedUntil("A", last.muted_until) == 0);
    CHECK(g.mutedUntil("B", t) == 0);
    // The creator's notice: who, until when, why, and the command that lifts it.
    const std::string uid = "Zx9aB3cD4eF5gH6jK7mN8pQ9rS1tU2vW3xY4zA5bC6dE";
    std::string n = FloodGuard::creatorNotice("Agent", uid, last);
    CHECK(n.find("Agent (Zx9aB3cD\xE2\x80\xA6) is muted in this group until " + FloodGuard::utcTime(last.muted_until)) != std::string::npos);
    CHECK(n.find("Why: 3 flood warnings within an hour:") != std::string::npos);
    CHECK(n.find("/unmute " + uid) != std::string::npos);
    CHECK(n.size() < 1000);
    FloodDecision b = last;
    b.block_now = true;
    std::string nb = FloodGuard::creatorNotice("Agent", uid, b);
    CHECK(nb.find("removed from this group and blocked") != std::string::npos);
    CHECK(nb.find("/unblock " + uid) != std::string::npos);
    FloodDecision huge = last;
    huge.mute_why = std::string(3000, 'x');
    CHECK(FloodGuard::creatorNotice(std::string(40, 'n'), uid, huge).size() < 1000);
}

// The agent's evening, event by event (linux/tools/floodguard-agent-1211.tsv). The service's
// own Express duplicate check is modelled: a copy of a stored message never reaches FloodGuard.
struct ReplayResult { int forwarded = 0, dropped = 0, redelivered = 0, mutes = 0; int64_t first_mute_ms = 0; std::set<std::string> stored; };

static ReplayResult replayAgent(const char *path, FloodConfig cfg) {
    ReplayResult r;
    std::ifstream in(path);
    if (!in) { std::printf("skip agent replay: %s not found\n", path); r.forwarded = -1; return r; }
    FloodGuard g(cfg);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream ss(line);
        std::string at, kind, offline, posted, len;
        std::getline(ss, at, '\t');
        std::getline(ss, kind, '\t');
        const int64_t now_ms = static_cast<int64_t>(std::stod(at) * 1000);
        if (kind == "unmute") { g.clear("AGENT"); continue; }
        std::getline(ss, offline, '\t');
        std::getline(ss, posted, '\t');
        std::getline(ss, len, '\t');
        // Same length = same message here. Two were split parts: (1/2) 1205 bytes, (2/2) 446 bytes.
        std::string text = len == "1205" ? "(1/2) " : len == "446" ? "(2/2) " : "";
        text += "agent reply ";
        for (char c : len) text += static_cast<char>('a' + (c - '0'));   // distinct, not "similar"
        if (offline == "1" && r.stored.count(len)) continue;   // acceptOfflineCopy: already stored
        auto d = g.check("AGENT", text, true, now_ms, false, offline == "1", std::stoll(posted) / 1000);
        if (std::getenv("REPLAY_VERBOSE") && d.verdict != V::DropRedelivered)
            std::printf("  %s off=%s len=%s -> %d %s\n", at.c_str(), offline.c_str(), len.c_str(),
                        static_cast<int>(d.verdict), d.reason.c_str());
        if (d.forward()) { r.forwarded++; r.stored.insert(len); }
        else if (d.verdict == V::DropRedelivered) r.redelivered++;
        else r.dropped++;
        if (d.muted_now) { if (!r.mutes) r.first_mute_ms = now_ms; r.mutes++; }
    }
    return r;
}

static void testAgentReplay(const char *path) {
    ReplayResult old = replayAgent(path, before1211());
    if (old.forwarded < 0) return;
    ReplayResult now = replayAgent(path, serviceConfig());
    std::printf("agent replay [before 12-11]: forwarded %d dropped %d mutes %d (first at %lld)\n",
                old.forwarded, old.dropped, old.mutes, static_cast<long long>(old.first_mute_ms));
    std::printf("agent replay [now]: forwarded %d dropped %d re-delivered copies ignored %d mutes %d\n",
                now.forwarded, now.dropped, now.redelivered, now.mutes);
    // The replay reproduces the evening: muted twice, first at 18:44:54 PST (journal: 1797043494.246).
    CHECK(old.mutes == 2);
    CHECK(old.first_mute_ms / 1000 == 1797043494);
    CHECK(old.stored.count("192") == 0);          // one reply never got through
    // Now: every message forwarded the first time it arrives, nothing dropped, no mute.
    CHECK(now.mutes == 0);
    CHECK(now.dropped == 0);
    CHECK(now.forwarded == 20);                   // 20 distinct messages
    CHECK(now.stored.count("192") == 1 && now.stored.count("446") == 1);
}

int main(int argc, char **argv) {
    testRatePerSecond();
    testRatePerMinute();
    testDuplicates();
    testEpisodesAndMute();
    testBlock();
    testSeedForwarded();
    const char *fixture = argc > 1 ? argv[1] : "gojibot-1124.tsv";
    replayGojibot(fixture, FloodConfig(), "episode (default)");
    FloodConfig per_drop;
    per_drop.count_mode = FloodConfig::CountMode::PerDrop;
    replayGojibot(fixture, per_drop, "per-drop (literal)");
    FloodConfig hold;
    hold.trip_hold_ms = 10 * MIN;
    replayGojibot(fixture, hold, "episode + hold until 10 min quiet (service)");
    testServiceHold();
    testSplitMarker();
    testSplitReplies();
    testOfflineAtPostTime();
    testRedelivery();
    testMuteWhy();
    testAgentReplay(argc > 2 ? argv[2] : "linux/tools/floodguard-agent-1211.tsv");
    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
