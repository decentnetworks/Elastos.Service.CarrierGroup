// Unit tests for ExpressCursor.h. Build:
//   g++ -std=c++14 -I linux/service/source/Tools -o test_express_cursor linux/tools/test_express_cursor.cpp
#include "ExpressCursor.h"

#include <cstdio>

using namespace chatrobot;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) { g_pass++; } else { g_fail++; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

int main() {
    const uint64_t now = 1796800000000000ULL;   // a 2026 microsecond timestamp
    CHECK(expressCursorPlausible(1796759083308110ULL, now));
    CHECK(!expressCursorPlausible(130521640487899ULL, now));    // group 14's stuck cursor
    CHECK(!expressCursorPlausible(0, now));

    const std::string body =
        "lens.beagle.chat:443 1796759083308110 0\n"
        "express.beagle.chat:443 130521640487899 0\n";
    int repaired = 0;
    const std::string fixed = repairExpressState(body, now, repaired);
    CHECK(repaired == 1);
    CHECK(fixed.find("lens.beagle.chat:443 1796759083308110 0\n") != std::string::npos);
    CHECK(fixed.find("express.beagle.chat:443 " + std::to_string(now) + " 0\n") != std::string::npos);
    int again = 99;
    CHECK(repairExpressState(fixed, now, again) == fixed);
    CHECK(again == 0);

    // The same offline /pending, pulled twice, runs once.
    std::vector<ExpressCommandKey> seen;
    ExpressCommandKey pending{"B1zRzxrqTXqGkjffoojHFuU8FrF8XdpMzaf8YQsYNwcv",
                              1796700000000000LL, expressBodyHash("/pending")};
    int replies = 0;
    if (runOfflineCommandOnce(seen, pending)) replies++;
    if (runOfflineCommandOnce(seen, pending)) replies++;
    CHECK(replies == 1);
    ExpressCommandKey other = pending;
    other.hash = expressBodyHash("/list");
    CHECK(runOfflineCommandOnce(seen, other));

    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
