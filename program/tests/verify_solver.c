#include "bot.c"
#include <stdio.h>
#include <stdlib.h>

static int plain(Mask m)
{
    int e, best = -127;
    if (m == full_mask) return 0;
    for (e = 0; e < NE; ++e) {
        Mask m2; int g, v;
        if (m & BIT(e)) continue;
        m2 = m | BIT(e); g = gain_of(m2, e);
        v = g > 0 ? g + plain(m2) : -plain(m2);
        if (v > best) best = v;
    }
    return best;
}

int main(void)
{
    int t, bad = 0, checked = 0;
    srand(99);
    init_tables();
    for (t = 0; t < 1500; ++t) {
        Mask m = 0; int free_target = 4 + rand() % 6, e;
        while (NE - POP(m) > free_target) { e = rand() % NE; m |= BIT(e); }
        nodes = 0; aborted = 0;
        if (solve(m, -127, 127) != plain(m)) ++bad;
        ++checked;
    }
    printf("solver vs brute-force minimax: %d positions, %d mismatches\n", checked, bad);
    return bad != 0;
}