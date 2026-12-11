#include "bs_engine_internal.h"

static inline uint64_t bs_rng_next_u64(bs_rng_t *rng) {
    uint64_t z = (rng->state += UINT64_C(0x9e3779b97f4a7c15));
    z = (z ^ (z >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94d049bb133111eb);
    return z ^ (z >> 31);
}

void bs_rng_seed(bs_rng_t *rng, uint64_t seed) {
    rng->state = seed;
}

uint32_t bs_rng_int_range(bs_rng_t *rng, uint32_t bound) {
    if (rng->test_hook != NULL) {
        return rng->test_hook(rng->test_hook_ctx, bound);
    }
    if (bound <= 1u) {
        return 0u;
    }
    uint32_t threshold = (uint32_t)(0u - bound) % bound;
    for (;;) {
        uint32_t r = (uint32_t)(bs_rng_next_u64(rng) >> 32);
        if (r >= threshold) {
            return r % bound;
        }
    }
}
