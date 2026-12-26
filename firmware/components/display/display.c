#include "display.h"

#include <math.h>
#include <stdbool.h>
#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "sdkconfig.h"

#include "eink.h"

#define MARGIN_X 10
#define PPM_MAX  9999.0f // najvise 4 cifre velikog fonta staje pored "ppm"

static const char *TAG = "DISPLAY";

// Red duzine 1: uvek cuva samo poslednje stanje.
static QueueHandle_t state_queue = NULL;

// ---------------------------------------------------------------- crtanje

static const char *title(co_level_t level)
{
    switch (level) {
    case CO_LEVEL_ALARM:
        return "ALARM! Visok CO";
    case CO_LEVEL_WARNING:
        return "UPOZORENJE: CO";
    default:
        return "CO monitor: OK";
    }
}

static void draw_measurement(const display_state_t *s)
{
    char text[32];
    float ppm = s->ppm < PPM_MAX ? s->ppm : PPM_MAX;

    eink_text(MARGIN_X, 8, title(s->level), EINK_FONT_24);

    snprintf(text, sizeof(text), ppm < 99.95f ? "%.1f" : "%.0f", (double)ppm);
    eink_text(MARGIN_X, 40, text, EINK_FONT_48);
    eink_text(200, 60, "ppm", EINK_FONT_24);

    // Slika ostaje i bez napajanja, pa vreme pokazuje koliko je merenje staro.
    if (s->ts > 0) {
        struct tm tm;
        localtime_r(&s->ts, &tm);
        strftime(text, sizeof(text), "Izmereno %d.%m. u %H:%M", &tm);
        eink_text(MARGIN_X, 98, text, EINK_FONT_16);
    }

    if (s->level == CO_LEVEL_ALARM) {
        // Debele linije gore i dole, da se alarm vidi i izdaleka.
        eink_fill_rect(0, 0, EINK_WIDTH, 6);
        eink_fill_rect(0, EINK_HEIGHT - 6, EINK_WIDTH, 6);
    }
}

static void draw(const display_state_t *s)
{
    eink_clear();

    if (s->guard) {
        eink_text(184, 38, "CUVANJE", EINK_FONT_16);
    }

#ifdef CONFIG_CO_TEST_MODE
    eink_text(200, 86, "PROBA", EINK_FONT_16);
#endif

    switch (s->mode) {
    case DISPLAY_WARMUP:
        eink_text(MARGIN_X, 8, "CO monitor", EINK_FONT_24);
        eink_text(MARGIN_X, 50, "Senzor se zagreva", EINK_FONT_16);
        eink_text(MARGIN_X, 70, "Merenje jos nije pocelo", EINK_FONT_16);
        break;

    case DISPLAY_MEASURING:
        draw_measurement(s);
        break;

    case DISPLAY_SENSOR_ERROR:
        // Bez merenja se ne tvrdi da je OK; poslednje upozorenje ili alarm ostaje.
        eink_text(MARGIN_X, 8, s->level == CO_LEVEL_OK ? "CO monitor" : title(s->level), EINK_FONT_24);
        eink_text(MARGIN_X, 50, "GRESKA SENZORA", EINK_FONT_24);
        eink_text(MARGIN_X, 80, "CO se trenutno ne meri", EINK_FONT_16);
        break;
    }
}

// ---------------------------------------------------------------- task

static bool refresh_needed(const display_state_t *state, const display_state_t *shown,
                           TickType_t elapsed)
{
    if (state->mode != shown->mode || state->level != shown->level ||
        state->guard != shown->guard) {
        return true;
    }

    if (elapsed >= pdMS_TO_TICKS(CONFIG_DISPLAY_REFRESH_S * 1000)) {
        return true; // da prikazano vreme merenja ne zastari
    }

    if (elapsed < pdMS_TO_TICKS(CONFIG_DISPLAY_MIN_INTERVAL_S * 1000)) {
        return false;
    }

    // Primetno: bar CHANGE_PPM, a kod velikih vrednosti bar 10 %.
    float threshold = fmaxf((float)CONFIG_DISPLAY_CHANGE_PPM, shown->ppm * 0.1f);

    return state->mode == DISPLAY_MEASURING && fabsf(state->ppm - shown->ppm) >= threshold;
}

static void display_task(void *pvParameters)
{
    (void)pvParameters;

    display_state_t state;
    display_state_t shown = {0};
    TickType_t last_refresh = 0;
    int partials = 0;
    bool full_needed = true; // na pocetku i posle greske
    bool first = true;

    while (1) {
        if (xQueueReceive(state_queue, &state, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        TickType_t elapsed = xTaskGetTickCount() - last_refresh;

        // Posle greske se pokusava ponovo na MIN_INTERVAL_S, i bez promene.
        bool retry = full_needed && elapsed >= pdMS_TO_TICKS(CONFIG_DISPLAY_MIN_INTERVAL_S * 1000);

        if (!first && !retry && !refresh_needed(&state, &shown, elapsed)) {
            continue; // sledece merenje stize za nekoliko sekundi
        }

        bool full = full_needed || partials >= CONFIG_DISPLAY_PARTIALS_PER_FULL;

        draw(&state);
        esp_err_t err = full ? eink_show() : eink_show_partial();

        if (err == ESP_OK) {
            partials = full ? 0 : partials + 1;
        } else {
            // Merenje i alarm rade dalje i bez ekrana.
            ESP_LOGW(TAG, "Prikaz nije osvezen: %s", esp_err_to_name(err));
        }

        full_needed = err != ESP_OK;
        shown = state;
        first = false;
        last_refresh = xTaskGetTickCount();
    }
}

esp_err_t display_start(void)
{
    esp_err_t err = eink_init();

    if (err != ESP_OK) {
        return err;
    }

    state_queue = xQueueCreate(1, sizeof(display_state_t));

    if (state_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    // Nizi prioritet od merenja, alarma i telemetrije.
    if (xTaskCreate(display_task, "display_task", 4096, NULL, 2, NULL) != pdPASS) {
        vQueueDelete(state_queue);
        state_queue = NULL;
        return ESP_ERR_NO_MEM;
    }

    return ESP_OK;
}

void display_update(const display_state_t *state)
{
    if (state_queue != NULL) {
        xQueueOverwrite(state_queue, state);
    }
}
