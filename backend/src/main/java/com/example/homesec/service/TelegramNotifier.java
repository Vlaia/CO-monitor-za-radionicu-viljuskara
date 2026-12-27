package com.example.homesec.service;

import com.example.homesec.config.TelegramProperties;
import lombok.extern.slf4j.Slf4j;
import org.springframework.beans.factory.DisposableBean;
import org.springframework.beans.factory.annotation.Autowired;
import org.springframework.http.MediaType;
import org.springframework.http.client.SimpleClientHttpRequestFactory;
import org.springframework.stereotype.Service;
import org.springframework.util.LinkedMultiValueMap;
import org.springframework.util.MultiValueMap;
import org.springframework.web.client.RestClient;
import org.springframework.web.client.RestClientException;
import org.springframework.web.client.RestClientResponseException;

import java.time.Duration;
import java.time.ZonedDateTime;
import java.time.format.DateTimeFormatter;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * Telegram poruka kada se CO alarm ukljuci i kada prestane. Salje se iz posebne niti, pa spor ili
 * nedostupan Telegram ne zadrzava prijem MQTT poruka; jedna nit cuva redosled poruka.
 */
@Service
@Slf4j
public class TelegramNotifier implements DisposableBean {

    private static final int ATTEMPTS = 3;
    private static final Duration TIMEOUT = Duration.ofSeconds(10);
    private static final DateTimeFormatter TIME = DateTimeFormatter.ofPattern("d.M. HH:mm:ss");

    private final TelegramProperties properties;
    private final Duration retryDelay;
    private final RestClient restClient;
    private final ExecutorService executor = Executors.newSingleThreadExecutor(task -> {
        Thread thread = new Thread(task, "telegram");
        thread.setDaemon(true);
        return thread;
    });

    @Autowired
    public TelegramNotifier(TelegramProperties properties) {
        this(properties, Duration.ofSeconds(5));
    }

    TelegramNotifier(TelegramProperties properties, Duration retryDelay) {
        this.properties = properties;
        this.retryDelay = retryDelay;

        SimpleClientHttpRequestFactory factory = new SimpleClientHttpRequestFactory();
        factory.setConnectTimeout(TIMEOUT);
        factory.setReadTimeout(TIMEOUT);
        this.restClient = RestClient.builder().requestFactory(factory).build();

        log.info("Telegram obavestenja: {}", properties.configured() ? "ukljucena" : "iskljucena (nema tokena ili chat id-a)");
    }

    /** Odmah se vraca; poruka se salje u pozadini. */
    public void coAlarm(String deviceId, boolean active, Float ppm, ZonedDateTime time) {
        if (properties.configured()) {
            String text = text(deviceId, active, ppm, time);
            executor.execute(() -> send(text));
        }
    }

    static String text(String deviceId, boolean active, Float ppm, ZonedDateTime time) {
        String where = "Uređaj " + deviceId + ", " + TIME.format(time.withZoneSameInstant(CoOverviewService.ZONE));

        if (active) {
            return "🔴 CO ALARM" + (ppm == null ? "" : ": " + format(ppm) + " ppm") + "\n" + where;
        }
        // Bez vrednosti uredjaj javlja kraj alarma samo posle ponovnog pokretanja, kad jos nije nista izmerio.
        if (ppm == null) {
            return "⚠️ Uređaj je ponovo pokrenut dok je trajao CO alarm. Novo merenje još nije stiglo.\n" + where;
        }
        return "🟢 CO alarm je prestao: " + format(ppm) + " ppm\n" + where;
    }

    private static String format(float ppm) {
        return String.format(Locale.GERMANY, "%.1f", ppm); // decimalni zarez, kao na panelu
    }

    private void send(String text) {
        MultiValueMap<String, String> form = new LinkedMultiValueMap<>();
        form.add("chat_id", properties.chatId());
        form.add("text", text);

        for (int attempt = 1; attempt <= ATTEMPTS; attempt++) {
            try {
                restClient.post()
                        .uri(properties.apiUrl() + "/bot" + properties.botToken() + "/sendMessage")
                        .contentType(MediaType.APPLICATION_FORM_URLENCODED)
                        .body(form)
                        .retrieve()
                        .toBodilessEntity();
                log.info("Telegram obavestenje poslato");
                return;
            } catch (RestClientException e) {
                // Poruka izuzetka sadrzi adresu sa tokenom, pa se ne upisuje u log.
                log.warn("Telegram obavestenje nije poslato, pokusaj {}/{}: {}", attempt, ATTEMPTS, reason(e));
            }

            if (attempt < ATTEMPTS) {
                try {
                    Thread.sleep(retryDelay.toMillis());
                } catch (InterruptedException e) {
                    return; // server se gasi
                }
            }
        }
    }

    private static String reason(RestClientException e) {
        return e instanceof RestClientResponseException response
                ? "HTTP " + response.getStatusCode().value()
                : e.getMostSpecificCause().getClass().getSimpleName();
    }

    @Override
    public void destroy() {
        executor.shutdownNow();
    }
}
