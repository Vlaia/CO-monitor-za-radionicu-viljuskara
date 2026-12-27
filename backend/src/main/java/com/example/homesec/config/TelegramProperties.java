package com.example.homesec.config;

import org.springframework.boot.context.properties.ConfigurationProperties;

/**
 * Podesavanja za obavestenja (telegram.*). Token i chat id dolaze iz promenljivih okruzenja,
 * nikad iz fajla koji ide na git; bez njih se obavestenja ne salju.
 */
@ConfigurationProperties(prefix = "telegram")
public record TelegramProperties(String apiUrl, String botToken, String chatId) {

    public boolean configured() {
        return botToken != null && !botToken.isBlank() && chatId != null && !chatId.isBlank();
    }
}
