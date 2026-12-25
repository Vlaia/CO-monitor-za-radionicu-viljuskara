package com.example.homesec.service;

import com.example.homesec.persistence.SensorType;
import org.springframework.jdbc.core.JdbcTemplate;
import org.springframework.stereotype.Service;

import java.time.OffsetDateTime;
import java.util.List;

/**
 * Merenja CO grupisana u jednake vremenske intervale (TimescaleDB time_bucket), da grafikon
 * za 7 dana ne bi ucitavao preko 100.000 pojedinacnih merenja.
 */
@Service
public class CoOverviewService {

    private static final int TARGET_POINTS = 360;
    private static final int SAMPLE_PERIOD_S = 5;

    public record Bucket(OffsetDateTime time, double avg, double max) {
    }

    public record Overview(int bucketSeconds, List<Bucket> points) {
    }

    private final JdbcTemplate jdbcTemplate;

    public CoOverviewService(JdbcTemplate jdbcTemplate) {
        this.jdbcTemplate = jdbcTemplate;
    }

    public Overview overview(String deviceId, int minutes) {
        int bucket = bucketSeconds(minutes);

        List<Bucket> points = jdbcTemplate.query("""
                        SELECT time_bucket(make_interval(secs => ?), created) AS bucket,
                               avg(co_ppm) AS avg_ppm, max(co_ppm) AS max_ppm
                        FROM sensor_telemetry
                        WHERE device_id = ? AND sensor_type = ?
                          AND created > now() - make_interval(mins => ?)
                        GROUP BY bucket
                        ORDER BY bucket
                        """,
                (rs, i) -> new Bucket(rs.getObject("bucket", OffsetDateTime.class),
                        rs.getDouble("avg_ppm"), rs.getDouble("max_ppm")),
                bucket, deviceId, SensorType.MQ7.ordinal(), minutes);

        return new Overview(bucket, points);
    }

    static int bucketSeconds(int minutes) {
        return Math.max(SAMPLE_PERIOD_S * 2, minutes * 60 / TARGET_POINTS);
    }
}
