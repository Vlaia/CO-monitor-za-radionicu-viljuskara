#ifndef EINK_H
#define EINK_H

#include "esp_err.h"

// Waveshare 2.13" e-Paper HAT+ (V4), crno-beli, koristi se polozeno.
#define EINK_WIDTH  250
#define EINK_HEIGHT 122

typedef enum
{
    EINK_FONT_16, // 8x16, svi ASCII znakovi, 31 znak u redu
    EINK_FONT_24, // 12x24, svi ASCII znakovi, 20 znakova u redu
    EINK_FONT_48, // 39x48, samo cifre, tacka, minus i razmak
} eink_font_t;

// Podesava pinove i SPI i proverava da li je zica BUSY povezana.
esp_err_t eink_init(void);

// Crtanje ide u bafer u memoriji; na ekranu se vidi tek posle eink_show().
// Koordinata (0, 0) je gornji levi ugao.
void eink_clear(void);
void eink_text(int x, int y, const char *text, eink_font_t font);
void eink_fill_rect(int x, int y, int w, int h);

// Budi ekran, salje bafer, osvezava i vraca ekran u spavanje.
// Blokira nekoliko sekundi, pa je zvati iz posebnog taska. Slika ostaje i bez napajanja.
//   ESP_ERR_TIMEOUT          - BUSY je ostao na HIGH
//   ESP_ERR_INVALID_RESPONSE - ekran nije reagovao na komandu za osvezavanje
esp_err_t eink_show(void);

// Isto, ali bez treptanja i znatno krace: menja samo razliku u odnosu na
// prethodnu sliku. Ostavlja blede tragove, pa povremeno treba zvati eink_show().
//   ESP_ERR_INVALID_STATE - nema ispravne prethodne slike, prvo ide eink_show()
esp_err_t eink_show_partial(void);

#endif
