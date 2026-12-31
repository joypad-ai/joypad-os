#include <stdio.h>
static int passed, failed;
static void check(const char* what, int got, int want) {
    if (got == want) { passed++; return; }
    failed++; printf("FAIL %s: got 0x%x, want 0x%x\n", what, got, want);
}
static int done(const char* name) {
    printf("%s: %d/%d passed\n", name, passed, passed + failed);
    return failed != 0;
}
