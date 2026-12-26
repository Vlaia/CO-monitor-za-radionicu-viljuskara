package com.example.homesec.mqtt.model;

import com.fasterxml.jackson.annotation.JsonIgnoreProperties;

/** radiona/&lt;id&gt;/status (retained): {"online":true,"fw":"0.1.0","ip":"192.168.1.50","mode":"radno","warn":35,"alarm":100} */
@JsonIgnoreProperties(ignoreUnknown = true)
public record StatusMessage(Boolean online, String fw, String ip, String mode, Integer warn, Integer alarm) {
}
