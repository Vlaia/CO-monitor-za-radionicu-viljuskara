#include "eink.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_log.h"
#include "sdkconfig.h"

#include "eink_fonts.h"

// Komande i redosled su iz Waveshare primera EPD_2in13_V4.c.

#define PIN_SCK  ((gpio_num_t)CONFIG_EINK_SCK_GPIO)
#define PIN_MOSI ((gpio_num_t)CONFIG_EINK_MOSI_GPIO)
#define PIN_CS   ((gpio_num_t)CONFIG_EINK_CS_GPIO)
#define PIN_DC   ((gpio_num_t)CONFIG_EINK_DC_GPIO)
#define PIN_RST  ((gpio_num_t)CONFIG_EINK_RST_GPIO)
#define PIN_BUSY ((gpio_num_t)CONFIG_EINK_BUSY_GPIO)

#define SPI_HOST_ID  SPI2_HOST
#define SPI_CLOCK_HZ (2 * 1000 * 1000) // sporije nego sto ekran moze, zbog dugih zica

// Ekran je fizicki uspravan: 122 x 250, a red u memoriji ima 16 bajtova (128 bita).
#define PANEL_W   122
#define PANEL_H   250
#define ROW_BYTES 16

#define RESET_TIMEOUT_MS   2000
#define REFRESH_TIMEOUT_MS 15000
#define REACTION_MS        300

static const char *TAG = "EINK";

static spi_device_handle_t spi = NULL;
static bool busy_floating = false;

// 1 = belo, 0 = crno
DMA_ATTR static uint8_t framebuffer[ROW_BYTES * PANEL_H];

// Slika koja je trenutno na ekranu; parcijalno osvezavanje crta razliku.
DMA_ATTR static uint8_t previous[ROW_BYTES * PANEL_H];
static bool previous_valid = false;

typedef struct
{
    const uint8_t *data;
    const char *chars; // NULL = svi znakovi od razmaka do '~'
    int width;
    int height;
} font_def_t;

static const font_def_t fonts[] = {
    [EINK_FONT_16] = {font_16, NULL, 8, 16},
    [EINK_FONT_24] = {font_24, NULL, 12, 24},
    [EINK_FONT_48] = {font_48, " -.0123456789", 39, 48},
};

// ---------------------------------------------------------------- SPI

static esp_err_t spi_send(int dc_level, const void *data, size_t len)
{
    spi_transaction_t t = {
        .length = len * 8,
        .tx_buffer = data,
    };

    // DC: 0 = komanda, 1 = podaci
    gpio_set_level(PIN_DC, dc_level);

    return spi_device_polling_transmit(spi, &t);
}

static esp_err_t send_command(uint8_t cmd, const uint8_t *data, size_t len)
{
    esp_err_t err = spi_send(0, &cmd, 1);

    if (err == ESP_OK && len > 0) {
        err = spi_send(1, data, len);
    }

    return err;
}

#define COMMAND(cmd, ...)                                                      \
    do {                                                                       \
        const uint8_t bytes_[] = {__VA_ARGS__};                                \
        ESP_RETURN_ON_ERROR(send_command((cmd), bytes_, sizeof(bytes_)),       \
                            TAG, "SPI greska, komanda 0x%02X", (cmd));         \
    } while (0)

// ---------------------------------------------------------------- BUSY

// Ceka da BUSY dobije trazeni nivo. BUSY je HIGH dok ekran radi.
static bool wait_busy_level(int level, int timeout_ms)
{
    TickType_t start = xTaskGetTickCount();

    while (gpio_get_level(PIN_BUSY) != level) {
        if (xTaskGetTickCount() - start > pdMS_TO_TICKS(timeout_ms)) {
            return false;
        }
        vTaskDelay(1);
    }

    return true;
}

// Ako pin prati i pull-up i pull-down, na njemu nista nije povezano.
static bool busy_is_floating(void)
{
    gpio_set_pull_mode(PIN_BUSY, GPIO_PULLUP_ONLY);
    vTaskDelay(pdMS_TO_TICKS(20));
    int with_pullup = gpio_get_level(PIN_BUSY);

    gpio_set_pull_mode(PIN_BUSY, GPIO_PULLDOWN_ONLY);
    vTaskDelay(pdMS_TO_TICKS(20));
    int with_pulldown = gpio_get_level(PIN_BUSY);

    return with_pullup == 1 && with_pulldown == 0;
}

// ---------------------------------------------------------------- ekran

static esp_err_t panel_wake(void)
{
    gpio_set_level(PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_LOGI(TAG, "Reset poslat");

    if (!wait_busy_level(0, RESET_TIMEOUT_MS)) {
        ESP_LOGE(TAG, "BUSY je ostao HIGH posle reseta. Proveri RST (GPIO%d), pa BUSY (GPIO%d).",
                 PIN_RST, PIN_BUSY);
        return ESP_ERR_TIMEOUT;
    }

    COMMAND(0x12); // softverski reset
    vTaskDelay(pdMS_TO_TICKS(20));

    if (!wait_busy_level(0, RESET_TIMEOUT_MS)) {
        ESP_LOGE(TAG, "BUSY je ostao HIGH posle softverskog reseta. Proveri BUSY (GPIO%d).",
                 PIN_BUSY);
        return ESP_ERR_TIMEOUT;
    }

    ESP_LOGI(TAG, "BUSY je slobodan");

    COMMAND(0x01, (PANEL_H - 1) & 0xFF, (PANEL_H - 1) >> 8, 0x00); // broj redova
    COMMAND(0x11, 0x03);                                          // X i Y rastu
    COMMAND(0x44, 0x00, (PANEL_W - 1) / 8);                       // opseg X, u bajtovima
    COMMAND(0x45, 0x00, 0x00, (PANEL_H - 1) & 0xFF, (PANEL_H - 1) >> 8); // opseg Y
    COMMAND(0x4E, 0x00);                                          // pocetni X
    COMMAND(0x4F, 0x00, 0x00);                                    // pocetni Y
    COMMAND(0x3C, 0x05);                                          // ivica ekrana
    COMMAND(0x21, 0x00, 0x80);
    COMMAND(0x18, 0x80); // ugradjeni senzor temperature

    if (!wait_busy_level(0, RESET_TIMEOUT_MS)) {
        ESP_LOGE(TAG, "BUSY je ostao HIGH posle inicijalizacije");
        return ESP_ERR_TIMEOUT;
    }

    ESP_LOGI(TAG, "Inicijalizacija poslata");
    return ESP_OK;
}

static esp_err_t panel_refresh(bool partial)
{
    COMMAND(0x22, partial ? 0xFF : 0xF7);
    COMMAND(0x20);

    TickType_t start = xTaskGetTickCount();

    // Ispravan ekran odmah dize BUSY i drzi ga dok crta.
    if (!wait_busy_level(1, REACTION_MS)) {
        if (busy_floating) {
            ESP_LOGE(TAG, "Ekran se ne javlja. Proveri BUSY (GPIO%d), pa VCC (5V) i GND.",
                     PIN_BUSY);
        } else {
            ESP_LOGE(TAG, "Ekran ne prima komande. Proveri DIN (GPIO%d), CLK (GPIO%d), "
                          "CS (GPIO%d), DC (GPIO%d) i da li je prekidac BS na 0.",
                     PIN_MOSI, PIN_SCK, PIN_CS, PIN_DC);
        }
        return ESP_ERR_INVALID_RESPONSE;
    }

    ESP_LOGI(TAG, "%s osvezavanje je pocelo", partial ? "Parcijalno" : "Puno");

    if (!wait_busy_level(0, REFRESH_TIMEOUT_MS)) {
        ESP_LOGE(TAG, "Osvezavanje se nije zavrsilo za %d s. Proveri VCC (5V) i GND.",
                 REFRESH_TIMEOUT_MS / 1000);
        return ESP_ERR_TIMEOUT;
    }

    ESP_LOGI(TAG, "Osvezavanje gotovo za %lu ms",
             (unsigned long)pdTICKS_TO_MS(xTaskGetTickCount() - start));
    return ESP_OK;
}

// ---------------------------------------------------------------- crtanje

static void set_pixel(int x, int y)
{
    if (x < 0 || x >= EINK_WIDTH || y < 0 || y >= EINK_HEIGHT) {
        return;
    }

    // Iz polozenih koordinata u uspravnu memoriju ekrana.
#ifdef CONFIG_EINK_ROTATE_180
    int px = y;
    int py = PANEL_H - 1 - x;
#else
    int px = PANEL_W - 1 - y;
    int py = x;
#endif

    framebuffer[py * ROW_BYTES + px / 8] &= ~(0x80 >> (px % 8));
}

void eink_clear(void)
{
    memset(framebuffer, 0xFF, sizeof(framebuffer));
}

void eink_fill_rect(int x, int y, int w, int h)
{
    for (int row = y; row < y + h; row++) {
        for (int col = x; col < x + w; col++) {
            set_pixel(col, row);
        }
    }
}

void eink_text(int x, int y, const char *text, eink_font_t font)
{
    const font_def_t *f = &fonts[font];
    int row_bytes = (f->width + 7) / 8;

    for (; *text != '\0'; text++, x += f->width) {
        int index;

        if (f->chars != NULL) {
            const char *found = strchr(f->chars, *text);
            index = found != NULL ? (int)(found - f->chars) : -1;
        } else {
            index = (*text >= ' ' && *text <= '~') ? *text - ' ' : -1;
        }

        // Znak koji ne postoji u fontu ostaje prazno mesto.
        if (index < 0) {
            continue;
        }

        const uint8_t *glyph = f->data + index * row_bytes * f->height;

        for (int row = 0; row < f->height; row++) {
            for (int col = 0; col < f->width; col++) {
                if (glyph[row * row_bytes + col / 8] & (0x80 >> (col % 8))) {
                    set_pixel(x + col, y + row);
                }
            }
        }
    }
}

// ---------------------------------------------------------------- javne funkcije

esp_err_t eink_init(void)
{
    if (spi != NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    // RST je na HIGH pre nego sto pin postane izlaz.
    gpio_set_level(PIN_RST, 1);

    gpio_config_t outputs = {
        .pin_bit_mask = (1ULL << PIN_DC) | (1ULL << PIN_RST),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&outputs), TAG, "Greska pri konfiguraciji DC i RST");

    gpio_config_t input = {
        .pin_bit_mask = 1ULL << PIN_BUSY,
        .mode = GPIO_MODE_INPUT,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&input), TAG, "Greska pri konfiguraciji BUSY");

    spi_bus_config_t bus = {
        .mosi_io_num = PIN_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = PIN_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = sizeof(framebuffer),
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI_HOST_ID, &bus, SPI_DMA_CH_AUTO),
                        TAG, "SPI magistrala nije pokrenuta");

    spi_device_interface_config_t device = {
        .clock_speed_hz = SPI_CLOCK_HZ,
        .mode = 0,
        .spics_io_num = PIN_CS,
        .queue_size = 1,
    };
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI_HOST_ID, &device, &spi),
                        TAG, "Ekran nije dodat na SPI");

    eink_clear();

    busy_floating = busy_is_floating();

    if (busy_floating) {
        ESP_LOGW(TAG, "Na BUSY (GPIO%d) nema signala: zica nije spojena ili ekran nema napajanje "
                      "(VCC, GND).", PIN_BUSY);
    } else {
        ESP_LOGI(TAG, "BUSY je povezan, nivo %d", gpio_get_level(PIN_BUSY));
    }

    ESP_LOGI(TAG, "SCK=%d MOSI=%d CS=%d DC=%d RST=%d BUSY=%d",
             PIN_SCK, PIN_MOSI, PIN_CS, PIN_DC, PIN_RST, PIN_BUSY);
    return ESP_OK;
}

static esp_err_t show(bool partial)
{
    if (spi == NULL || (partial && !previous_valid)) {
        return ESP_ERR_INVALID_STATE;
    }

    // Ako nesto ne uspe, ne zna se sta je na ekranu; sledece mora biti puno.
    previous_valid = false;

    ESP_RETURN_ON_ERROR(panel_wake(), TAG, "Ekran se nije probudio");

    if (partial) {
        COMMAND(0x3C, 0x80); // ivica ekrana se ne menja
        ESP_RETURN_ON_ERROR(send_command(0x26, previous, sizeof(previous)),
                            TAG, "Prethodna slika nije poslata");
    }

    ESP_RETURN_ON_ERROR(send_command(0x24, framebuffer, sizeof(framebuffer)),
                        TAG, "Slika nije poslata");
    ESP_RETURN_ON_ERROR(panel_refresh(partial), TAG, "Ekran nije osvezen");

    memcpy(previous, framebuffer, sizeof(previous));
    previous_valid = true;

    // Duboko spavanje; iz njega se izlazi samo preko RST. BUSY tada ostaje HIGH.
    COMMAND(0x10, 0x01);
    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_LOGI(TAG, "Ekran spava");
    return ESP_OK;
}

esp_err_t eink_show(void)
{
    return show(false);
}

esp_err_t eink_show_partial(void)
{
    return show(true);
}
