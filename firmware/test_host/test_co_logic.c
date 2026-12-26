// Test logike pragova na racunaru, bez ploce. Iz foldera firmware:
//   gcc -Wall -Icomponents/co_logic/include test_host/test_co_logic.c components/co_logic/co_logic.c -o /tmp/test_co && /tmp/test_co

#include <stdio.h>
#include "co_logic.h"

static int failed = 0;

static void check(const char *what, int got, int expected)
{
    if (got != expected) {
        failed++;
    }
    printf("%-4s %s\n", got == expected ? "OK" : "PAD", what);
}

static void step(co_logic_t *l, float ppm, co_level_t expected)
{
    char what[64];
    co_logic_update(l, ppm);
    snprintf(what, sizeof(what), "%6.1f ppm -> %s", (double)ppm, co_level_name(l->level));
    check(what, l->level, expected);
}

int main(void)
{
    co_logic_t l;
    co_logic_init(&l, 35, 100, 10);

    step(&l, 20, CO_LEVEL_OK);
    step(&l, 35, CO_LEVEL_WARNING);
    step(&l, 26, CO_LEVEL_WARNING); // jos nije ispod 25
    step(&l, 25, CO_LEVEL_OK);
    step(&l, 99, CO_LEVEL_WARNING);
    step(&l, 100, CO_LEVEL_ALARM);
    step(&l, 91, CO_LEVEL_ALARM);   // histereza drzi alarm
    step(&l, 90, CO_LEVEL_WARNING);
    step(&l, 99, CO_LEVEL_WARNING); // i ne pali ga ponovo pre 100
    step(&l, 150, CO_LEVEL_ALARM);
    step(&l, 10, CO_LEVEL_OK);

    // Nov prag vazi od sledeceg merenja.
    step(&l, 70, CO_LEVEL_WARNING);
    co_logic_set_limits(&l, 35, 60);
    step(&l, 70, CO_LEVEL_ALARM);

    check("35/100 se prihvata", co_logic_limits_ok(35, 100), 1);
    check("100/35 se odbija", co_logic_limits_ok(100, 35), 0);
    check("35/5000 se odbija", co_logic_limits_ok(35, 5000), 0);
    check("5/100 se odbija", co_logic_limits_ok(5, 100), 0);

    printf(failed ? "\nPALO: %d\n" : "\nSve proslo.\n", failed);
    return failed != 0;
}
