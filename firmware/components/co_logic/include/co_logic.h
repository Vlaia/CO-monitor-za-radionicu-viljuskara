#ifndef CO_LOGIC_H
#define CO_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

// Logika praga za CO, odvojena od hardvera da bi se lako prosirila
// i testirala. Nivo raste cim vrednost dostigne prag, a pada tek kada se
// spusti ispod praga za histerezu, da ne bi treperio oko granice.

typedef enum
{
    CO_LEVEL_OK = 0,
    CO_LEVEL_WARNING,
    CO_LEVEL_ALARM,
} co_level_t;

typedef struct
{
    uint16_t warn_ppm;
    uint16_t alarm_ppm;
    uint16_t hysteresis_ppm;
    co_level_t level;
} co_logic_t;

void co_logic_init(co_logic_t *logic, uint16_t warn_ppm, uint16_t alarm_ppm,
                   uint16_t hysteresis_ppm);
void co_logic_set_limits(co_logic_t *logic, uint16_t warn_ppm, uint16_t alarm_ppm);

// Pragovi koje uredjaj prihvata: MQ-7 meri od 20 ppm, a alarm iznad 200 ppm bi kasnio.
#define CO_LIMIT_MIN_PPM 20
#define CO_LIMIT_MAX_PPM 200
bool co_logic_limits_ok(uint32_t warn_ppm, uint32_t alarm_ppm);

// Obradjuje novo merenje; vraca true ako se nivo promenio.
bool co_logic_update(co_logic_t *logic, float ppm);

const char *co_level_name(co_level_t level);

#endif
