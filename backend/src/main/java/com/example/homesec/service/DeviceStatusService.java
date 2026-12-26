package com.example.homesec.service;

import org.springframework.stereotype.Service;

import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;

/**
 * Poslednji poznati status uredjaja. Cuva se samo u memoriji: broker drzi status kao
 * retained poruku, pa ga backend ponovo dobije cim se poveze.
 */
@Service
public class DeviceStatusService {

    public record DeviceStatus(boolean online, String fw, String ip, String mode,
                               Integer warnPpm, Integer alarmPpm) {
    }

    private final Map<String, DeviceStatus> statuses = new ConcurrentHashMap<>();

    public void update(String deviceId, boolean online, String fw, String ip, String mode,
                       Integer warnPpm, Integer alarmPpm) {
        // Poruka "offline" (salje je broker) nema rezim i pragove, pa ostaju poslednji poznati.
        statuses.compute(deviceId, (id, old) -> new DeviceStatus(online, fw, ip,
                mode == null && old != null ? old.mode() : mode,
                warnPpm == null && old != null ? old.warnPpm() : warnPpm,
                alarmPpm == null && old != null ? old.alarmPpm() : alarmPpm));
    }

    /** null ako se uredjaj jos nije javio. */
    public DeviceStatus find(String deviceId) {
        return statuses.get(deviceId);
    }
}
