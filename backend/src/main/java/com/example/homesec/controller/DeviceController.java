package com.example.homesec.controller;

import com.example.homesec.config.CoProperties;
import com.example.homesec.mqtt.MqttSubscriber;
import com.example.homesec.persistence.AlarmEvent;
import com.example.homesec.persistence.SensorTelemetry;
import com.example.homesec.persistence.SensorType;
import com.example.homesec.service.AlarmEventService;
import com.example.homesec.service.CoOverviewService;
import com.example.homesec.service.DeviceStatusService;
import com.example.homesec.service.SensorTelemetryService;
import jakarta.annotation.Resource;
import org.springframework.http.HttpStatus;
import org.springframework.web.bind.annotation.*;
import org.springframework.web.server.ResponseStatusException;

import java.time.ZonedDateTime;
import java.util.List;
import java.util.Set;

/**
 * Citanje sacuvanih podataka. Uredjaj vise ne salje podatke HTTP-om nego preko MQTT-a.
 */
@RestController
@RequestMapping("/device")
public class DeviceController {

    private static final Set<String> MODES = Set.of("radno", "cuvanje");

    // Iste granice kao CO_LIMIT_MIN_PPM i CO_LIMIT_MAX_PPM u firmveru.
    private static final int LIMIT_MIN_PPM = 20;
    private static final int LIMIT_MAX_PPM = 200;

    private static final int MAX_DAYS = 31;

    @Resource
    private MqttSubscriber mqttSubscriber;

    @Resource
    private SensorTelemetryService sensorTelemetryService;

    @Resource
    private AlarmEventService alarmEventService;

    @Resource
    private DeviceStatusService deviceStatusService;

    @Resource
    private CoOverviewService coOverviewService;

    @Resource
    private CoProperties coProperties;

    /** online je null dok se uredjaj ne javi; lastCo je null ako jos nema merenja. */
    public record DeviceState(Boolean online, String fw, String ip, String mode, CoPoint lastCo,
                              boolean alarmActive, boolean motionAlarmActive, int warnPpm, int alarmPpm) {
    }

    /** mode: "radno" ili "cuvanje". */
    public record ModeRequest(String mode) {
    }

    /** 20 <= warnPpm < alarmPpm <= 200 */
    public record LimitsRequest(Integer warnPpm, Integer alarmPpm) {
    }

    public record CoPoint(ZonedDateTime time, Float ppm, Integer mv) {
    }

    public record MotionPoint(ZonedDateTime time, Boolean motion) {
    }

    public record AlarmEntry(ZonedDateTime time, String source, Boolean active, Float ppm) {
    }

    @GetMapping("/{deviceId}/co")
    public List<CoPoint> co(@PathVariable String deviceId,
                            @RequestParam(defaultValue = "60") int minutes) {
        List<SensorTelemetry> rows = sensorTelemetryService.findSince(
                deviceId, SensorType.MQ7, ZonedDateTime.now().minusMinutes(minutes));

        return rows.stream()
                .map(t -> new CoPoint(t.getCreated(), t.getCoPpm(), t.getCoMv()))
                .toList();
    }

    @GetMapping("/{deviceId}/co/pregled")
    public CoOverviewService.Overview coOverview(@PathVariable String deviceId,
                                                 @RequestParam(defaultValue = "60") int minutes) {
        return coOverviewService.overview(deviceId, minutes);
    }

    /** Maksimum, prosek i vreme iznad trenutnog praga alarma, po danima. */
    @GetMapping("/{deviceId}/co/dnevno")
    public CoOverviewService.DailyOverview daily(@PathVariable String deviceId,
                                                 @RequestParam(defaultValue = "7") int days) {
        if (days < 1 || days > MAX_DAYS) {
            throw new ResponseStatusException(HttpStatus.BAD_REQUEST, "Neispravan broj dana");
        }

        return coOverviewService.daily(deviceId, days, alarmPpm(deviceStatusService.find(deviceId)));
    }

    @GetMapping("/{deviceId}/stanje")
    public DeviceState state(@PathVariable String deviceId) {
        DeviceStatusService.DeviceStatus status = deviceStatusService.find(deviceId);

        CoPoint lastCo = sensorTelemetryService.findLastCo(deviceId)
                .map(t -> new CoPoint(t.getCreated(), t.getCoPpm(), t.getCoMv()))
                .orElse(null);

        return new DeviceState(
                status != null ? status.online() : null,
                status != null ? status.fw() : null,
                status != null ? status.ip() : null,
                status != null ? status.mode() : null,
                lastCo,
                alarmEventService.isActive(deviceId, "co"),
                alarmEventService.isActive(deviceId, "pokret"),
                status != null && status.warnPpm() != null ? status.warnPpm() : coProperties.warnPpm(),
                alarmPpm(status));
    }

    private int alarmPpm(DeviceStatusService.DeviceStatus status) {
        return status != null && status.alarmPpm() != null ? status.alarmPpm() : coProperties.alarmPpm();
    }

    /** Salje komandu uredjaju; novi rezim se vidi u /stanje tek kad ga uredjaj potvrdi. */
    @PutMapping("/{deviceId}/rezim")
    @ResponseStatus(HttpStatus.ACCEPTED)
    public void setMode(@PathVariable String deviceId, @RequestBody ModeRequest request) {
        if (request.mode() == null || !MODES.contains(request.mode())) {
            throw new ResponseStatusException(HttpStatus.BAD_REQUEST, "Neispravan rezim");
        }

        send(deviceId, "rezim", request.mode(), true);
    }

    /** Kao i rezim: novi pragovi se vide u /stanje tek kad ih uredjaj potvrdi. */
    @PutMapping("/{deviceId}/prag")
    @ResponseStatus(HttpStatus.ACCEPTED)
    public void setLimits(@PathVariable String deviceId, @RequestBody LimitsRequest request) {
        Integer warn = request.warnPpm();
        Integer alarm = request.alarmPpm();

        if (warn == null || alarm == null || warn < LIMIT_MIN_PPM || warn >= alarm || alarm > LIMIT_MAX_PPM) {
            throw new ResponseStatusException(HttpStatus.BAD_REQUEST, "Neispravni pragovi");
        }

        send(deviceId, "prag", warn + "/" + alarm, true);
    }

    /** Utisava alarm koji trenutno svira. Nije retained: stara komanda ne sme da utisa kasniji alarm. */
    @PostMapping("/{deviceId}/utisaj")
    @ResponseStatus(HttpStatus.ACCEPTED)
    public void mute(@PathVariable String deviceId) {
        DeviceStatusService.DeviceStatus status = deviceStatusService.find(deviceId);

        if (status == null || !status.online()) {
            throw new ResponseStatusException(HttpStatus.CONFLICT, "Uredjaj nije na mrezi");
        }

        send(deviceId, "utisaj", "1", false);
    }

    private void send(String deviceId, String name, String value, boolean retained) {
        // Znakovi / + # imaju posebno znacenje u MQTT temama.
        if (!deviceId.matches("[A-Za-z0-9_-]+")) {
            throw new ResponseStatusException(HttpStatus.BAD_REQUEST, "Neispravan uredjaj");
        }

        if (!mqttSubscriber.sendCommand(deviceId, name, value, retained)) {
            throw new ResponseStatusException(HttpStatus.SERVICE_UNAVAILABLE, "MQTT broker nije dostupan");
        }
    }

    @GetMapping("/{deviceId}/pokret")
    public List<MotionPoint> motion(@PathVariable String deviceId,
                                    @RequestParam(defaultValue = "24") int hours) {
        List<SensorTelemetry> rows = sensorTelemetryService.findSince(
                deviceId, SensorType.PIR, ZonedDateTime.now().minusHours(hours));

        return rows.stream()
                .map(t -> new MotionPoint(t.getCreated(), t.getMotionDetected()))
                .toList();
    }

    @GetMapping("/{deviceId}/alarm")
    public List<AlarmEntry> alarms(@PathVariable String deviceId,
                                   @RequestParam(defaultValue = "24") int hours) {
        List<AlarmEvent> rows = alarmEventService.findSince(deviceId, ZonedDateTime.now().minusHours(hours));

        return rows.stream()
                .map(a -> new AlarmEntry(a.getCreated(), a.getSource(), a.getActive(), a.getCoPpm()))
                .toList();
    }
}
