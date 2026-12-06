#include "pit_time.h"
#include <assert.h>

int main(void)
{
    assert(pit_ticks_to_ms(0, 1193) == 0);
    assert(pit_ticks_to_ms(1, 1193) == 0);
    assert(pit_ticks_to_ms(2, 1193) == 1);
    assert(pit_ticks_to_ms(1000, 1193) == 999);
    assert(pit_ticks_to_ms(6555, 1193) == 6554);
    assert(pit_ticks_to_ms(6556, 1193) == 6554);
    assert(pit_ticks_to_ms(6557, 1193) == 6555);
    assert(pit_ticks_to_ms(1193182, 1193) == 1193000);
    assert(pit_ticks_to_ms(1193182, 1) == 1000);
    assert(pit_ticks_to_ms(10, 2386) == 19);
    assert(pit_ticks_to_ms(1ULL << 48, 1193) == 281432042400750ULL);
    assert(pit_ticks_to_ms(UINT64_MAX, 1193) == 18443930330775602612ULL);
    return 0;
}
