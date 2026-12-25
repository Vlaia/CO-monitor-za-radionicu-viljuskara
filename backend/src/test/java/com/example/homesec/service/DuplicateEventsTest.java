package com.example.homesec.service;

import com.example.homesec.persistence.AlarmEvent;
import com.example.homesec.persistence.SensorType;
import com.example.homesec.repository.AlarmEventDAO;
import com.example.homesec.repository.SensorTelemetryDAO;
import org.junit.jupiter.api.Test;

import java.time.ZonedDateTime;
import java.util.Optional;

import static org.assertj.core.api.Assertions.assertThat;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.*;

/** MQTT QoS 1 sme da isporuci istu poruku vise puta; u bazi treba da bude jednom. */
class DuplicateEventsTest {

    private final ZonedDateTime time = ZonedDateTime.now();

    @Test
    void repeatedAlarmIsNotSaved() {
        AlarmEventDAO dao = mock(AlarmEventDAO.class);
        AlarmEventService service = new AlarmEventService(dao);

        when(dao.existsByDeviceIdAndSourceAndActiveAndCreated("r1", "co", true, time)).thenReturn(false, true);

        assertThat(service.save("r1", "co", true, 120f, time)).isTrue();
        assertThat(service.save("r1", "co", true, 120f, time)).isFalse();
        verify(dao, times(1)).save(any());
    }

    @Test
    void alarmOffIsSavedOnlyIfAlarmWasOn() {
        AlarmEventDAO dao = mock(AlarmEventDAO.class);
        AlarmEventService service = new AlarmEventService(dao);

        assertThat(service.save("r1", "co", false, null, time)).isFalse();

        when(dao.findFirstByDeviceIdAndSourceOrderByCreatedDescIdDesc("r1", "co"))
                .thenReturn(Optional.of(AlarmEvent.builder().active(true).build()));
        assertThat(service.save("r1", "co", false, null, time)).isTrue();
    }

    @Test
    void repeatedMotionIsNotSaved() {
        SensorTelemetryDAO dao = mock(SensorTelemetryDAO.class);
        SensorTelemetryService service = new SensorTelemetryService(dao);

        when(dao.existsByDeviceIdAndSensorTypeAndMotionDetectedAndCreated("r1", SensorType.PIR, true, time))
                .thenReturn(false, true);

        assertThat(service.saveMotion("r1", true, time)).isTrue();
        assertThat(service.saveMotion("r1", true, time)).isFalse();
        verify(dao, times(1)).save(any());
    }
}
