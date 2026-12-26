package com.example.homesec.config;

import org.springframework.boot.context.properties.ConfigurationProperties;

/**
 * Pragovi za prikaz na web panelu (co.*) dok uredjaj ne javi svoje u statusu.
 * O alarmu odlucuje uredjaj.
 */
@ConfigurationProperties(prefix = "co")
public record CoProperties(int warnPpm, int alarmPpm) {
}
