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

    public record DeviceStatus(boolean online, String fw, String ip) {
    }

    private final Map<String, DeviceStatus> statuses = new ConcurrentHashMap<>();

    public void update(String deviceId, boolean online, String fw, String ip) {
        statuses.put(deviceId, new DeviceStatus(online, fw, ip));
    }

    /** null ako se uredjaj jos nije javio. */
    public DeviceStatus find(String deviceId) {
        return statuses.get(deviceId);
    }
}
