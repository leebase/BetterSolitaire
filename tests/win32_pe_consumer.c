#include "bs_engine.h"
#include <stdio.h>

int main(void) {
    char err[256];
    bs_engine_t *eng = bs_engine_create(BS_BACKEND_S7, "upstream/aisleriot/games", err, sizeof(err));
    if (!eng) {
        fprintf(stderr, "Failed: %s\n", err);
        return 1;
    }
    bs_engine_destroy(eng);
    printf("win32 consumer ok\n");
    return 0;
}
