// Unit tests for Masters.h. Build:
//   g++ -std=c++14 -I linux/service/source/Tools -o test_masters linux/tools/test_masters.cpp
#include "Masters.h"

#include <cstdio>

using namespace chatrobot;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) { g_pass++; } else { g_fail++; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)

int main() {
    std::vector<std::string> ids;
    CHECK(masterListAdd(ids, "aaaa"));
    CHECK(!masterListAdd(ids, "aaaa"));
    CHECK(masterListAdd(ids, "bbbb"));
    CHECK(formatMasterList(ids) == "aaaa\nbbbb\n");
    CHECK(parseMasterList("aaaa\nbbbb\naaaa\n").size() == 2);
    CHECK(masterListHas(parseMasterList("aaaa\nbbbb\n"), "bbbb"));
    CHECK(masterListRemove(ids, "aaaa"));
    CHECK(!masterListHas(ids, "aaaa"));
    CHECK(masterListHas(ids, "bbbb"));
    CHECK(!masterListRemove(ids, "aaaa"));

    CHECK(std::string(blockStaffRefusal(true, false, false)) == "The creator can't be blocked.");
    CHECK(std::string(blockStaffRefusal(true, true, true)) == "The creator can't be blocked.");
    CHECK(std::string(blockStaffRefusal(false, true, false)) == "Only the creator can block a master.");
    CHECK(blockStaffRefusal(false, true, true) == nullptr);
    CHECK(blockStaffRefusal(false, false, false) == nullptr);
    CHECK(blockStaffRefusal(false, false, true) == nullptr);

    std::printf("%d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
