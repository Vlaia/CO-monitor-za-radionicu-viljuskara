#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "esp_log.h"
#include "esp_err.h"
#include "esp_netif_sntp.h"
#include "esp_timer.h"
#include "sdkconfig.h"

#include "storage.h"
#include "wifi_manager.h"
#include "mqtt_link.h"
#include "services.h"
#include "buzzer.h"
#include "pir.h"
#include "mq7.h"
#include "co_logic.h"
#include "guard_logic.h"
#include "display.h"

static const char *TAG = "MAIN";

#define VALID_EPOCH 1700000000 // manje od ovoga = sat nije sinhronizovan

// Dogadjaji koje taskovi senzora salju tasku za slanje telemetrije.
typedef enum
{
    EV_CO_SAMPLE,
    EV_CO_ALARM,
    EV_MOTION,
    EV_MOTION_ALARM,
} app_event_type_t;

typedef struct
{
    app_event_type_t type;
    time_t ts;
    float ppm;
    int sensor_mv;
    bool active; // alarmi: ukljucen; EV_MOTION: pocetak pokreta
} app_event_t;

static QueueHandle_t event_queue = NULL;
static QueueHandle_t pir_queue = NULL;

static device_settings_t settings = {
    .co_alarm_ppm = CONFIG_CO_ALARM_PPM,
    .mq7_r0_ohm = CONFIG_MQ7_R0_OHM,
};

// Rezim rada zadaje server (MQTT task), a citaju ga taskovi senzora.
static volatile bool guard_mode = false;

static const char *mode_name(bool guard)
{
    return guard ? "cuvanje" : "radno";
}

static time_t now_ts(void)
{
    time_t now = time(NULL);
    return now > VALID_EPOCH ? now : 0;
}

static void post_event(const app_event_t *ev, TickType_t wait)
{
    if (xQueueSend(event_queue, ev, wait) != pdTRUE) {
        ESP_LOGW(TAG, "Red dogadjaja je pun, dogadjaj %d odbacen", ev->type);
    }
}

// ---------------------------------------------------------------- CO senzor

static void measure_co(co_logic_t *logic)
{
    mq7_reading_t reading;
    esp_err_t err = mq7_read(&reading);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Greska pri citanju MQ-7: %s", esp_err_to_name(err));

        display_state_t error_state = {
            .mode = DISPLAY_SENSOR_ERROR,
            .level = logic->level,
            .guard = guard_mode,
        };

        display_update(&error_state);
        return;
    }

    ESP_LOGI(TAG, "CO: %.1f ppm (AOUT %d mV, Rs %.0f ohm)",
             (double)reading.ppm, reading.sensor_mv, (double)reading.rs_ohm);

    time_t ts = now_ts();

    app_event_t sample = {
        .type = EV_CO_SAMPLE,
        .ts = ts,
        .ppm = reading.ppm,
        .sensor_mv = reading.sensor_mv,
    };

    // Periodicno merenje: ako je red pun, novo merenje se odbacuje.
    post_event(&sample, 0);

    bool was_alarm = logic->level == CO_LEVEL_ALARM;

    if (co_logic_update(logic, reading.ppm)) {
        ESP_LOGW(TAG, "CO nivo: %s (%.1f ppm, pragovi %u / %u ppm)",
                 co_level_name(logic->level), (double)reading.ppm,
                 logic->warn_ppm, logic->alarm_ppm);
    }

    bool alarm = logic->level == CO_LEVEL_ALARM;

    // Upozorenje ide samo na ekran; zujalica i server dobijaju alarm.
    if (alarm != was_alarm) {
        buzzer_set_alarm(BUZZER_ALARM_CO, alarm);

        app_event_t ev = {
            .type = EV_CO_ALARM,
            .ts = ts,
            .ppm = reading.ppm,
            .active = alarm,
        };

        post_event(&ev, pdMS_TO_TICKS(100));
    }

    display_state_t state = {
        .mode = DISPLAY_MEASURING,
        .ppm = reading.ppm,
        .level = logic->level,
        .guard = guard_mode,
        .ts = ts,
    };

    display_update(&state);
}

static void co_task(void *pvParameters)
{
    (void)pvParameters;

    co_logic_t logic;
    co_logic_init(&logic, CONFIG_CO_WARN_PPM, settings.co_alarm_ppm, CONFIG_CO_HYSTERESIS_PPM);

    const TickType_t sample_period = pdMS_TO_TICKS(CONFIG_MQ7_SAMPLE_PERIOD_MS);

    // Grejac modula je stalno ukljucen; senzoru treba malo vremena da se zagreje.
    ESP_LOGI(TAG, "MQ-7: zagrevanje %d s", CONFIG_MQ7_WARMUP_S);
    vTaskDelay(pdMS_TO_TICKS(CONFIG_MQ7_WARMUP_S * 1000));

    TickType_t last_wake = xTaskGetTickCount();

    while (1) {
        measure_co(&logic);
        vTaskDelayUntil(&last_wake, sample_period);
    }
}

// ---------------------------------------------------------------- PIR

static void pir_task(void *pvParameters)
{
    (void)pvParameters;

    pir_edge_t edge;
    bool motion = false;

    guard_logic_t logic;
    guard_logic_init(&logic, guard_mode, CONFIG_GUARD_EXIT_DELAY_S * 1000,
                     CONFIG_GUARD_SIREN_S * 1000, esp_timer_get_time() / 1000);

    while (1) {
        // Budi se i bez pokreta, zbog promene rezima i isteka alarma.
        bool received = xQueueReceive(pir_queue, &edge, pdMS_TO_TICKS(500)) == pdTRUE;

        // Smetnje mogu da daju vise prekida za isti nivo.
        if (received && edge.motion != motion) {
            motion = edge.motion;

            ESP_LOGI(TAG, "%s", motion ? "Detektovan pokret!" : "Pokret prestao.");

            app_event_t ev = {
                .type = EV_MOTION,
                .ts = now_ts(),
                .active = motion,
            };

            post_event(&ev, pdMS_TO_TICKS(100));
        }

        if (guard_logic_update(&logic, guard_mode, motion, esp_timer_get_time() / 1000)) {
            ESP_LOGW(TAG, "Alarm za pokret: %s", logic.alarm ? "UKLJUCEN" : "iskljucen");

            buzzer_set_alarm(BUZZER_ALARM_MOTION, logic.alarm);

            app_event_t ev = {
                .type = EV_MOTION_ALARM,
                .ts = now_ts(),
                .active = logic.alarm,
            };

            post_event(&ev, pdMS_TO_TICKS(100));
        }
    }
}

// ---------------------------------------------------------------- komande

// Komanda je retained, pa stize i posle svakog povezivanja; tada nema promene.
static void on_command(const char *name, const char *value)
{
    bool guard = strcmp(value, mode_name(true)) == 0;

    if (strcmp(name, "rezim") != 0 || (!guard && strcmp(value, mode_name(false)) != 0)) {
        ESP_LOGW(TAG, "Nepoznata komanda %s = %s", name, value);
        return;
    }

    if (guard == guard_mode) {
        return;
    }

    guard_mode = guard;
    ESP_LOGI(TAG, "Rezim rada: %s", mode_name(guard));

    settings.guard_mode = guard;
    esp_err_t err = storage_save_settings(&settings);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Rezim nije sacuvan u NVS: %s", esp_err_to_name(err));
    }

    buzzer_chirp(guard ? 1 : 2);
    mqtt_link_set_mode(mode_name(guard));
}

// ---------------------------------------------------------------- telemetrija

static void telemetry_task(void *pvParameters)
{
    (void)pvParameters;

    app_event_t ev;

    while (1) {
        if (xQueueReceive(event_queue, &ev, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        esp_err_t err = ESP_OK;

        switch (ev.type) {
        case EV_CO_SAMPLE:
            if (!mqtt_link_is_connected()) {
                ESP_LOGW(TAG, "Nema veze sa brokerom, merenje nije poslato");
                continue;
            }
            err = send_co_measurement(ev.ppm, ev.sensor_mv, ev.ts);
            break;

        case EV_CO_ALARM:
            err = send_co_alarm(ev.active, ev.ppm, ev.ts);
            break;

        case EV_MOTION_ALARM:
            err = send_motion_alarm(ev.active, ev.ts);
            break;

        case EV_MOTION:
            err = send_motion_detected(ev.active, ev.ts);
            break;
        }

        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Slanje dogadjaja %d nije uspelo: %s",
                     ev.type, esp_err_to_name(err));
        }
    }
}

// ---------------------------------------------------------------- init

static void time_init(bool wait)
{
    esp_sntp_config_t sntp_cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_err_t err = esp_netif_sntp_init(&sntp_cfg);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SNTP nije pokrenut: %s", esp_err_to_name(err));
        return;
    }

    // Bez veze SNTP pokusava u pozadini i sinhronizuje se kada se mreza pojavi.
    if (wait && esp_netif_sntp_sync_wait(pdMS_TO_TICKS(10000)) == ESP_OK) {
        ESP_LOGI(TAG, "Vreme sinhronizovano");
    } else {
        ESP_LOGW(TAG, "Vreme jos nije sinhronizovano, server ce koristiti vreme prijema");
    }
}

// Greska mreze ne sme da zaustavi uredjaj: merenje i alarm vec rade.
static void network_start(void)
{
    esp_err_t err = wifi_manager_init();

    if (err == ESP_OK) {
        err = wifi_manager_start();
    }

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "WiFi nije pokrenut (%s). Merenje i alarm rade bez mreze.",
                 esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "Cekam Wi-Fi konekciju...");

    bool connected = wifi_manager_wait_connected(15000) == ESP_OK;

    if (connected) {
        ESP_LOGI(TAG, "Wi-Fi je povezan.");
    } else {
        ESP_LOGW(TAG, "Wi-Fi jos nije povezan. Aplikacija nastavlja rad.");
    }

    time_init(connected);

    mqtt_link_set_command_handler(on_command);
    err = mqtt_link_start();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "MQTT nije pokrenut: %s", esp_err_to_name(err));
        return;
    }

    // Ako je uredjaj ostao bez struje usred alarma, server jos misli da alarm traje.
    if (!buzzer_alarm_active()) {
        send_co_alarm(false, -1.0f, now_ts());
        send_motion_alarm(false, now_ts());
    }
}

static bool start_task(TaskFunction_t fn, const char *name, uint32_t stack, UBaseType_t prio)
{
    if (xTaskCreate(fn, name, stack, NULL, prio, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Ne mogu da kreiram %s", name);
        return false;
    }
    return true;
}

void app_main(void)
{
    esp_err_t err = initialize_nvs();

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Ne mogu da inicijalizujem NVS: %s", esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "NVS je inicijalizovan.");

    setenv("TZ", CONFIG_TIMEZONE, 1);
    tzset();

    // Pragovi iz NVS-a; pri prvom pokretanju upisuju se podrazumevane vrednosti.
    storage_load_settings(&settings);
    storage_save_settings(&settings);
    guard_mode = settings.guard_mode;
    mqtt_link_set_mode(mode_name(guard_mode));
    ESP_LOGI(TAG, "Prag alarma: %u ppm, R0: %lu ohm, rezim: %s",
             settings.co_alarm_ppm, (unsigned long)settings.mq7_r0_ohm, mode_name(guard_mode));

    ESP_ERROR_CHECK(buzzer_init());

    // Ekran nije neophodan: bez njega merenje i alarm rade dalje.
    err = display_start();

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Ekran nije pokrenut: %s", esp_err_to_name(err));
    }

    display_update(&(display_state_t){.mode = DISPLAY_WARMUP, .guard = guard_mode});

    event_queue = xQueueCreate(16, sizeof(app_event_t));
    pir_queue = xQueueCreate(8, sizeof(pir_edge_t));

    if (event_queue == NULL || pir_queue == NULL) {
        ESP_LOGE(TAG, "Ne mogu da kreiram redove.");
        return;
    }

    ESP_ERROR_CHECK(mq7_init(settings.mq7_r0_ohm));
    ESP_ERROR_CHECK(pir_init(pir_queue));

    if (!start_task(telemetry_task, "telemetry_task", 4096, 4) ||
        !start_task(co_task, "co_task", 4096, 5) ||
        !start_task(pir_task, "pir_task", 3072, 5)) {
        return;
    }

    ESP_LOGI(TAG, "FreeRTOS zadaci su uspesno pokrenuti.");

    network_start();
}
