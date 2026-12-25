package com.example.homesec.service;

import com.example.homesec.persistence.AlarmEvent;
import com.example.homesec.repository.AlarmEventDAO;
import jakarta.annotation.Resource;
import lombok.AllArgsConstructor;
import org.springframework.stereotype.Service;

import java.time.ZonedDateTime;
import java.util.List;

@Service
@AllArgsConstructor
public class AlarmEventService {

    @Resource
    private AlarmEventDAO alarmEventDAO;

    /** Vraca false ako je isti dogadjaj vec sacuvan: MQTT QoS 1 sme da isporuci poruku vise puta. */
    public boolean save(String deviceId, String source, boolean active, Float ppm, ZonedDateTime created) {
        if (alarmEventDAO.existsByDeviceIdAndSourceAndActiveAndCreated(deviceId, source, active, created)) {
            return false;
        }

        AlarmEvent event = AlarmEvent.builder()
                .deviceId(deviceId)
                .source(source)
                .active(active)
                .coPpm(ppm)
                .created(created)
                .build();

        alarmEventDAO.save(event);
        return true;
    }

    /** Da li je poslednji poznati dogadjaj ovog izvora ukljucenje alarma. */
    public boolean isActive(String deviceId, String source) {
        return alarmEventDAO.findFirstByDeviceIdAndSourceOrderByCreatedDescIdDesc(deviceId, source)
                .map(AlarmEvent::getActive)
                .orElse(false);
    }

    public List<AlarmEvent> findSince(String deviceId, ZonedDateTime since) {
        return alarmEventDAO.findByDeviceIdAndCreatedAfterOrderByCreatedDesc(deviceId, since);
    }
}
