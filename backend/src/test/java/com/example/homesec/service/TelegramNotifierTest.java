package com.example.homesec.service;

import com.example.homesec.config.TelegramProperties;
import com.sun.net.httpserver.HttpServer;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;

import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.URLDecoder;
import java.nio.charset.StandardCharsets;
import java.time.Duration;
import java.time.ZonedDateTime;
import java.util.concurrent.BlockingQueue;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;

import static org.assertj.core.api.Assertions.assertThat;

/** Umesto Telegrama odgovara mali HTTP server; prava poruka se nikad ne salje. */
class TelegramNotifierTest {

    private static final ZonedDateTime TIME = ZonedDateTime.parse("2026-12-27T22:30:05Z");

    private final BlockingQueue<String> requests = new LinkedBlockingQueue<>();
    private volatile int failures = 0;   // koliko prvih zahteva vraca gresku
    private volatile long delayMs = 0;
    private HttpServer telegram;
    private TelegramNotifier notifier;

    @BeforeEach
    void setUp() throws Exception {
        telegram = HttpServer.create(new InetSocketAddress(InetAddress.getLoopbackAddress(), 0), 0);
        telegram.createContext("/", exchange -> {
            String body = new String(exchange.getRequestBody().readAllBytes(), StandardCharsets.UTF_8);
            requests.add(exchange.getRequestURI() + " " + URLDecoder.decode(body, StandardCharsets.UTF_8));
            try {
                Thread.sleep(delayMs);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
            exchange.sendResponseHeaders(failures-- > 0 ? 500 : 200, -1);
            exchange.close();
        });
        telegram.start();
        notifier = notifier("123:tajna", "42");
    }

    private TelegramNotifier notifier(String token, String chatId) {
        String url = "http://127.0.0.1:" + telegram.getAddress().getPort();
        return new TelegramNotifier(new TelegramProperties(url, token, chatId), Duration.ofMillis(10));
    }

    @AfterEach
    void tearDown() {
        notifier.destroy();
        telegram.stop(0);
    }

    @Test
    void sendsStartAndEndInOrder() throws Exception {
        notifier.coAlarm("radiona1", true, 120.4f, TIME);
        notifier.coAlarm("radiona1", false, 88f, TIME);

        // Vreme se prikazuje po Beogradu, i kad server radi u UTC-u.
        assertThat(requests.poll(5, TimeUnit.SECONDS)).startsWith("/bot123:tajna/sendMessage ")
                .contains("chat_id=42", "CO ALARM: 120,4 ppm", "radiona1, 27.12. 23:30:05");
        assertThat(requests.poll(5, TimeUnit.SECONDS)).contains("CO alarm je prestao: 88,0 ppm");
    }

    @Test
    void slowTelegramDoesNotBlockCaller() {
        delayMs = 2000;
        long start = System.nanoTime();

        notifier.coAlarm("radiona1", true, 120f, TIME);
        notifier.coAlarm("radiona1", false, 80f, TIME);

        assertThat(Duration.ofNanos(System.nanoTime() - start)).isLessThan(Duration.ofMillis(500));
    }

    @Test
    void retriesAfterError() throws Exception {
        failures = 2;

        notifier.coAlarm("radiona1", true, 120f, TIME);

        for (int i = 0; i < 3; i++) {
            assertThat(requests.poll(5, TimeUnit.SECONDS)).contains("CO ALARM");
        }
        assertThat(requests.poll(200, TimeUnit.MILLISECONDS)).isNull();
    }

    @Test
    void withoutTokenNothingIsSent() throws Exception {
        TelegramNotifier off = notifier("", "42");

        off.coAlarm("radiona1", true, 120f, TIME);

        assertThat(requests.poll(200, TimeUnit.MILLISECONDS)).isNull();
        off.destroy();
    }

    @Test
    void endWithoutValueMeansRestart() {
        assertThat(TelegramNotifier.text("radiona1", false, null, TIME)).contains("ponovo pokrenut")
                .doesNotContain("prestao");
    }
}
