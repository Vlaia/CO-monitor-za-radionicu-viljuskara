#ifndef MQTT_LINK_H
#define MQTT_LINK_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

// Veza sa MQTT brokerom. Teme su oblika <prefiks>/<id uredjaja>/<podtema>,
// npr. radiona/radiona1/co. Na temi "status" se drzi retained poruka
// {"online":true/false}; false salje broker (Last Will) kada uredjaj nestane.

// Poruka sa teme cmd/<name>. Zove se iz MQTT taska. retained = stara poruka koju
// broker salje pri povezivanju.
typedef void (*mqtt_command_cb_t)(const char *name, const char *value, bool retained);

// Pozvati pre mqtt_link_start().
void mqtt_link_set_command_handler(mqtt_command_cb_t handler);

// Rezim rada koji se javlja u poruci "status"; string mora trajno da postoji.
void mqtt_link_set_mode(const char *mode);

// Pragovi koji se javljaju u poruci "status"; tako server vidi sta uredjaj stvarno koristi.
void mqtt_link_set_limits(uint16_t warn_ppm, uint16_t alarm_ppm);

esp_err_t mqtt_link_start(void);
bool mqtt_link_is_connected(void);

// qos 0: salje se samo ako je veza aktivna (periodicna merenja).
// qos 1: ide u outbox i salje se i posle ponovnog povezivanja (dogadjaji).
esp_err_t mqtt_link_publish(const char *subtopic, const char *json, int qos, bool retain);

#endif
