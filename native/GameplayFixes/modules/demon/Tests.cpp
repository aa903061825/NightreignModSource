#include <cstdio>
#include "Decision.h"

struct Case {
    const char* name;
    bool originalIsExecutor;
    bool local;
    bool relic;
    bool prelude;
    bool active;
    bool expectedBorrow;
};

int main() {
    const Case cases[] = {
        {"ordinary_local", false, true, false, false, false, false},
        {"relic_only", false, true, true, false, false, false},
        {"prelude_without_relic", false, true, false, true, false, false},
        {"active_without_relic", false, true, false, false, true, false},
        {"relic_prelude_local", false, true, true, true, false, true},
        {"relic_active_local", false, true, true, false, true, true},
        {"relic_both_local", false, true, true, true, true, true},
        {"remote_never_borrows", false, false, true, true, true, false},
        {"executor_prelude_unchanged", true, true, true, true, false, false},
        {"executor_active_unchanged", true, true, true, false, true, false},
    };
    int failures = 0;
    for (const auto& c : cases) {
        const bool actual = DemonBeastShouldBorrowExecutorContext(
            c.originalIsExecutor, c.local, c.relic, c.prelude, c.active);
        std::printf("%s actual=%d expected=%d\n", c.name, actual ? 1 : 0, c.expectedBorrow ? 1 : 0);
        if (actual != c.expectedBorrow) {
            ++failures;
        }
    }
    if (failures != 0) {
        std::printf("FAIL failures=%d\n", failures);
        return 1;
    }
    std::puts("PASS cases=10");
    return 0;
}
