#include "GroupName.h"
#include <cstdio>
#include <string>

static int g_failed = 0;

static void expect(const char *label, const std::string &got, const std::string &want) {
    if (got == want) return;
    std::fprintf(stderr, "FAIL %s\n  got  (%zu) [%s]\n  want (%zu) [%s]\n",
                 label, got.size(), got.c_str(), want.size(), want.c_str());
    g_failed++;
}

int main() {
    using chatrobot::sanitizeGroupName;
    expect("trim", sanitizeGroupName("  healthcare  "), "healthcare");
    expect("newline", sanitizeGroupName("health\ncare\r"), "healthcare");
    expect("blank", sanitizeGroupName("  \n\t"), "");
    expect("quote", sanitizeGroupName("O'Brien"), "O'Brien");
    expect("words", sanitizeGroupName("CSTU Internship"), "CSTU Internship");
    expect("cap ascii", sanitizeGroupName(std::string(80, 'x')), std::string(63, 'x'));

    std::string zh(22, '\0');
    zh.clear();
    for (int i = 0; i < 22; i++) zh += "\xe4\xb8\xad";
    std::string zh_keep(21, '\0');
    zh_keep.clear();
    for (int i = 0; i < 21; i++) zh_keep += "\xe4\xb8\xad";
    expect("cap utf8", sanitizeGroupName(zh), zh_keep);

    std::string mixed;
    for (int i = 0; i < 20; i++) mixed += "\xe4\xb8\xad";
    mixed += "\xf0\x9f\x98\x80";
    std::string mixed_keep;
    for (int i = 0; i < 20; i++) mixed_keep += "\xe4\xb8\xad";
    expect("drop split emoji", sanitizeGroupName(mixed), mixed_keep);

    if (g_failed != 0) {
        std::fprintf(stderr, "%d failed\n", g_failed);
        return 1;
    }
    std::printf("group name sanitize: ok\n");
    return 0;
}
