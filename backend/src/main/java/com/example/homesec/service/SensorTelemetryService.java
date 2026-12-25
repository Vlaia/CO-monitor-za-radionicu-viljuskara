package com.example.homesec.service;

import com.example.homesec.persistence.SensorTelemetry;
import com.example.homesec.persistence.SensorType;
import com.example.homesec.repository.SensorTelemetryDAO;
import jakarta.annotation.Resource;
import lombok.AllArgsConstructor;
import org.springframework.stereotype.Service;

import java.time.ZonedDateTime;
import java.util.List;
import java.util.Optional;

@Service
@AllArgsConstructor
public class SensorTelemetryService {

    @Resource
    private SensorTelemetryDAO sensorTelemetryDAO;

    public SensorTelemetry saveCo(String deviceId, float ppm, Integer sensorMv, ZonedDateTime created) {
        SensorTelemetry sensorTelemetry = SensorTelemetry.builder()
                .deviceId(deviceId)
                .sensorType(SensorType.MQ7)
                .coPpm(ppm)
                .coMv(sensorMv)
                .created(created)
                .build();

        return sensorTelemetryDAO.save(sensorTelemetry);
    }

    /** Vraca false ako je isti dogadjaj vec sacuvan: MQTT QoS 1 sme da isporuci poruku vise puta. */
    public boolean saveMotion(String deviceId, boolean motion, ZonedDateTime created) {
        if (sensorTelemetryDAO.existsByDeviceIdAndSensorTypeAndMotionDetectedAndCreated(
                deviceId, SensorType.PIR, motion, created)) {
            return false;
        }

        SensorTelemetry sensorTelemetry = SensorTelemetry.builder()
                .deviceId(deviceId)
                .sensorType(SensorType.PIR)
                .motionDetected(motion)
                .created(created)
                .build();

        sensorTelemetryDAO.save(sensorTelemetry);
        return true;
    }

    public Optional<SensorTelemetry> findLastCo(String deviceId) {
        return sensorTelemetryDAO.findFirstByDeviceIdAndSensorTypeOrderByCreatedDesc(deviceId, SensorType.MQ7);
    }

    public List<SensorTelemetry> findSince(String deviceId, SensorType type, ZonedDateTime since) {
        return sensorTelemetryDAO.findByDeviceIdAndSensorTypeAndCreatedAfterOrderByCreatedAsc(deviceId, type, since);
    }

}
