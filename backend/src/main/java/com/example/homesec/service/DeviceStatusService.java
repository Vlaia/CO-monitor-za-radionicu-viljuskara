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

    public record DeviceStatus(boolean online, String fw, String ip, String mode) {
    }

    private final Map<String, DeviceStatus> statuses = new ConcurrentHashMap<>();

    public void update(String deviceId, boolean online, String fw, String ip, String mode) {
        // Poruka "offline" (salje je broker) nema rezim, pa ostaje poslednji poznati.
        statuses.compute(deviceId, (id, old) -> new DeviceStatus(online, fw, ip,
                mode == null && old != null ? old.mode() : mode));
    }

    /** null ako se uredjaj jos nije javio. */
    public DeviceStatus find(String deviceId) {
        return statuses.get(deviceId);
    }
}
