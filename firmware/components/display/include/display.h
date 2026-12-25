#ifndef DISPLAY_H
#define DISPLAY_H

#include <stdbool.h>
#include <time.h>
#include "esp_err.h"
#include "co_logic.h"

// Prikaz stanja uredjaja na e-ink ekranu. Puno osvezavanje traje oko 2,3 s, pa ga
// radi poseban task; pozivaoci samo ostave novo stanje i ne cekaju.

typedef enum
{
    DISPLAY_WARMUP,       // senzor se zagreva
    DISPLAY_MEASURING,    // ppm i nivo su vazeci
    DISPLAY_SENSOR_ERROR, // merenje nije uspelo
} display_mode_t;

typedef struct
{
    display_mode_t mode;
    float ppm;
    co_level_t level;
    bool guard; // rezim cuvanja
    time_t ts; // vreme merenja; 0 = sat nije sinhronizovan
} display_state_t;

esp_err_t display_start(void);

// Promena stanja, rezima rada ili nivoa (ok, upozorenje, alarm) se prikazuje odmah. Primetna
// promena ppm se prikazuje najcesce na CONFIG_DISPLAY_MIN_INTERVAL_S, a bez nje
// se prikaz obnavlja na CONFIG_DISPLAY_REFRESH_S. Ne radi nista bez ekrana.
void display_update(const display_state_t *state);

#endif
