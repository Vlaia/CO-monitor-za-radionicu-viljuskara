#ifndef BUZZER_H
#define BUZZER_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

// Inicijalizuje pin i pokrece task zujalice.
esp_err_t buzzer_init(void);

// Direktno upravljanje (kao na vezbama).
esp_err_t buzzer_on(void);
esp_err_t buzzer_off(void);

// Alarm: isprekidan zvuk dok se ne ugasi.
// Alarm svira dok je ukljucen bar jedan izvor, pa kraj pokreta ne moze da ugasi
// alarm za CO. Pokret ima brzi ritam; ako su aktivna oba, cuje se ritam za CO.
typedef enum
{
    BUZZER_ALARM_CO = 1 << 0,
    BUZZER_ALARM_MOTION = 1 << 1,
} buzzer_alarm_t;

void buzzer_set_alarm(buzzer_alarm_t source, bool active);
bool buzzer_alarm_active(void);

// Utisava alarme koji trenutno sviraju na CONFIG_CO_MUTE_S sekundi. Alarm i dalje
// traje (ekran i server), a svaki novi alarm se ponovo cuje. Bez alarma ne radi nista.
void buzzer_mute(void);

// Kratki pisak `count` puta (npr. na promenu rezima). Ne blokira.
void buzzer_chirp(uint8_t count);

#endif
