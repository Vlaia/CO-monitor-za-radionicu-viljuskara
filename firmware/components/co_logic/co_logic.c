#include "co_logic.h"

#include <stddef.h>

void co_logic_init(co_logic_t *logic, uint16_t warn_ppm, uint16_t alarm_ppm,
                   uint16_t hysteresis_ppm)
{
    logic->warn_ppm = warn_ppm;
    logic->hysteresis_ppm = hysteresis_ppm;
    logic->alarm_ppm = alarm_ppm;
    logic->level = CO_LEVEL_OK;
}

void co_logic_set_limits(co_logic_t *logic, uint16_t warn_ppm, uint16_t alarm_ppm)
{
    logic->warn_ppm = warn_ppm;
    logic->alarm_ppm = alarm_ppm;
}

bool co_logic_limits_ok(uint32_t warn_ppm, uint32_t alarm_ppm)
{
    return warn_ppm >= CO_LIMIT_MIN_PPM && warn_ppm < alarm_ppm &&
           alarm_ppm <= CO_LIMIT_MAX_PPM;
}

// Da li je nivo sa datim pragom aktivan, ako je do sada bio (active) ili nije.
static bool above(float ppm, uint16_t threshold, uint16_t hysteresis, bool active)
{
    // Histereza je najvise pola praga, da bi nivo uvek mogao da se spusti.
    float h = hysteresis < threshold / 2 ? hysteresis : threshold / 2;

    return active ? ppm > (float)threshold - h || ppm >= (float)threshold
                  : ppm >= (float)threshold;
}

bool co_logic_update(co_logic_t *logic, float ppm)
{
    co_level_t new_level = CO_LEVEL_OK;

    if (above(ppm, logic->alarm_ppm, logic->hysteresis_ppm, logic->level == CO_LEVEL_ALARM)) {
        new_level = CO_LEVEL_ALARM;
    } else if (above(ppm, logic->warn_ppm, logic->hysteresis_ppm, logic->level != CO_LEVEL_OK)) {
        new_level = CO_LEVEL_WARNING;
    }

    if (new_level == logic->level) {
        return false;
    }

    logic->level = new_level;
    return true;
}

const char *co_level_name(co_level_t level)
{
    switch (level) {
    case CO_LEVEL_OK:
        return "ok";
    case CO_LEVEL_WARNING:
        return "upozorenje";
    case CO_LEVEL_ALARM:
        return "alarm";
    default:
        return "nepoznato";
    }
}
