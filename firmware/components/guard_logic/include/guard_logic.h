#ifndef GUARD_LOGIC_H
#define GUARD_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

// Rezim cuvanja: pokret ukljucuje alarm. U radnom vremenu pokret ne radi nista.
// Odvojeno od hardvera da bi se lako testiralo; vreme (ms) daje pozivalac.

typedef struct
{
    uint32_t exit_delay_ms; // vreme za izlazak posle ukljucenja cuvanja
    uint32_t siren_ms;      // koliko alarm traje posle poslednjeg pokreta
    bool guard;
    bool motion;
    bool alarm;
    int64_t armed_at_ms;
    int64_t last_motion_ms;
} guard_logic_t;

void guard_logic_init(guard_logic_t *logic, bool guard, uint32_t exit_delay_ms,
                      uint32_t siren_ms, int64_t now_ms);

// Zadaje trenutni rezim i stanje PIR-a; vraca true ako se logic->alarm promenio.
// Zvati na svaku promenu i povremeno, da bi alarm mogao da istekne.
bool guard_logic_update(guard_logic_t *logic, bool guard, bool motion, int64_t now_ms);

#endif
