#include "guard_logic.h"

void guard_logic_init(guard_logic_t *logic, bool guard, uint32_t exit_delay_ms,
                      uint32_t siren_ms, int64_t now_ms)
{
    *logic = (guard_logic_t){
        .exit_delay_ms = exit_delay_ms,
        .siren_ms = siren_ms,
        .guard = guard,
        // I posle ukljucenja struje se ceka: PIR-u treba vreme da se smiri.
        .armed_at_ms = now_ms + exit_delay_ms,
    };
}

bool guard_logic_update(guard_logic_t *logic, bool guard, bool motion, int64_t now_ms)
{
    if (guard && !logic->guard) {
        logic->armed_at_ms = now_ms + logic->exit_delay_ms;
    }

    logic->guard = guard;
    logic->motion = motion;

    bool alarm = logic->alarm;

    if (!guard) {
        alarm = false;
    } else if (motion && now_ms >= logic->armed_at_ms) {
        logic->last_motion_ms = now_ms;
        alarm = true;
    } else if (alarm && now_ms - logic->last_motion_ms >= logic->siren_ms) {
        alarm = false;
    }

    bool changed = alarm != logic->alarm;
    logic->alarm = alarm;
    return changed;
}
