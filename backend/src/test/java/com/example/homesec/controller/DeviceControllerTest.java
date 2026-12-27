package com.example.homesec.controller;

import com.example.homesec.config.CoProperties;
import com.example.homesec.mqtt.MqttSubscriber;
import com.example.homesec.service.AlarmEventService;
import com.example.homesec.service.CoOverviewService;
import com.example.homesec.service.DeviceStatusService;
import com.example.homesec.service.SensorTelemetryService;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;
import org.springframework.http.MediaType;
import org.springframework.test.util.ReflectionTestUtils;
import org.springframework.test.web.servlet.MockMvc;
import org.springframework.test.web.servlet.setup.MockMvcBuilders;

import java.util.Optional;

import static org.mockito.ArgumentMatchers.*;
import static org.mockito.Mockito.*;
import static org.springframework.test.web.servlet.request.MockMvcRequestBuilders.*;
import static org.springframework.test.web.servlet.result.MockMvcResultMatchers.*;

class DeviceControllerTest {

    private MqttSubscriber mqtt;
    private DeviceStatusService statuses;
    private CoOverviewService overview;
    private MockMvc mvc;

    @BeforeEach
    void setUp() {
        mqtt = mock(MqttSubscriber.class);
        when(mqtt.sendCommand(any(), any(), any(), anyBoolean())).thenReturn(true);
        statuses = new DeviceStatusService();
        SensorTelemetryService telemetry = mock(SensorTelemetryService.class);
        when(telemetry.findLastCo(any())).thenReturn(Optional.empty());

        overview = mock(CoOverviewService.class);

        DeviceController controller = new DeviceController();
        ReflectionTestUtils.setField(controller, "mqttSubscriber", mqtt);
        ReflectionTestUtils.setField(controller, "deviceStatusService", statuses);
        ReflectionTestUtils.setField(controller, "sensorTelemetryService", telemetry);
        ReflectionTestUtils.setField(controller, "alarmEventService", mock(AlarmEventService.class));
        ReflectionTestUtils.setField(controller, "coOverviewService", overview);
        ReflectionTestUtils.setField(controller, "coProperties", new CoProperties(35, 100));
        mvc = MockMvcBuilders.standaloneSetup(controller).build();
    }

    @Test
    void limitsAreSentRetained() throws Exception {
        mvc.perform(put("/device/radiona1/prag").contentType(MediaType.APPLICATION_JSON)
                .content("{\"warnPpm\":20,\"alarmPpm\":200}")).andExpect(status().isAccepted());

        verify(mqtt).sendCommand("radiona1", "prag", "20/200", true);
    }

    @ParameterizedTest
    @ValueSource(strings = {
            "{\"warnPpm\":100,\"alarmPpm\":35}", "{\"warnPpm\":50,\"alarmPpm\":50}",
            "{\"warnPpm\":19,\"alarmPpm\":100}", "{\"warnPpm\":35,\"alarmPpm\":201}", "{\"warnPpm\":35}"})
    void badLimitsAreRejected(String body) throws Exception {
        mvc.perform(put("/device/radiona1/prag").contentType(MediaType.APPLICATION_JSON).content(body))
                .andExpect(status().isBadRequest());

        verifyNoInteractions(mqtt);
    }

    @Test
    void muteIsNeverRetained() throws Exception {
        statuses.update("radiona1", true, "0.1.0", "10.0.0.5", "radno", 35, 100);

        mvc.perform(post("/device/radiona1/utisaj")).andExpect(status().isAccepted());

        verify(mqtt).sendCommand("radiona1", "utisaj", "1", false);
    }

    @Test
    void muteIsRejectedWhenDeviceIsOffline() throws Exception {
        mvc.perform(post("/device/radiona1/utisaj")).andExpect(status().isConflict());
        statuses.update("radiona1", false, null, null, null, null, null);
        mvc.perform(post("/device/radiona1/utisaj")).andExpect(status().isConflict());

        verifyNoInteractions(mqtt);
    }

    @Test
    void modeIsStillSentRetained() throws Exception {
        mvc.perform(put("/device/radiona1/rezim").contentType(MediaType.APPLICATION_JSON)
                .content("{\"mode\":\"cuvanje\"}")).andExpect(status().isAccepted());

        verify(mqtt).sendCommand("radiona1", "rezim", "cuvanje", true);
    }

    @Test
    void stateUsesLimitsReportedByDevice() throws Exception {
        mvc.perform(get("/device/radiona1/stanje"))
                .andExpect(jsonPath("$.warnPpm").value(35)).andExpect(jsonPath("$.alarmPpm").value(100));

        statuses.update("radiona1", true, "0.1.0", "10.0.0.5", "radno", 40, 90);

        mvc.perform(get("/device/radiona1/stanje"))
                .andExpect(jsonPath("$.warnPpm").value(40)).andExpect(jsonPath("$.alarmPpm").value(90));
    }

    @Test
    void dailyOverviewUsesAlarmLimitOfDevice() throws Exception {
        mvc.perform(get("/device/radiona1/co/dnevno")).andExpect(status().isOk());
        verify(overview).daily("radiona1", 7, 100);

        statuses.update("radiona1", true, "0.1.0", "10.0.0.5", "radno", 40, 90);

        mvc.perform(get("/device/radiona1/co/dnevno?days=3")).andExpect(status().isOk());
        verify(overview).daily("radiona1", 3, 90);
    }

    @ParameterizedTest
    @ValueSource(ints = {0, -1, 32})
    void badNumberOfDaysIsRejected(int days) throws Exception {
        mvc.perform(get("/device/radiona1/co/dnevno?days=" + days)).andExpect(status().isBadRequest());

        verifyNoInteractions(overview);
    }
}
