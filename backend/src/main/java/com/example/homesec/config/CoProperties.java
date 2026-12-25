package com.example.homesec.config;

import org.springframework.boot.context.properties.ConfigurationProperties;

/**
 * Pragovi za prikaz na web panelu (co.*). O alarmu odlucuje uredjaj, pa ove
 * vrednosti treba da budu iste kao u menuconfig-u firmvera.
 */
@ConfigurationProperties(prefix = "co")
public record CoProperties(int warnPpm, int alarmPpm) {
}
