package com.example.homesec.service;

import com.example.homesec.persistence.SensorType;
import org.springframework.jdbc.core.JdbcTemplate;
import org.springframework.stereotype.Service;

import java.time.LocalDate;
import java.time.OffsetDateTime;
import java.time.ZoneId;
import java.util.List;

/**
 * Merenja CO grupisana u jednake vremenske intervale (TimescaleDB time_bucket), da grafikon
 * za 7 dana ne bi ucitavao preko 100.000 pojedinacnih merenja, i zbir po danima.
 */
@Service
public class CoOverviewService {

    /** Dan pocinje u ponoc po lokalnom vremenu, iako kontejner i baza rade u UTC-u. */
    static final ZoneId ZONE = ZoneId.of("Europe/Belgrade");

    private static final int TARGET_POINTS = 360;
    private static final int SAMPLE_PERIOD_S = 5;

    public record Bucket(OffsetDateTime time, double avg, double max) {
    }

    public record Overview(int bucketSeconds, List<Bucket> points) {
    }

    /** aboveSeconds: koliko dugo je CO bio na pragu alarma ili iznad njega. */
    public record Day(LocalDate date, double avg, double max, long aboveSeconds) {
    }

    public record DailyOverview(int alarmPpm, List<Day> days) {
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

    /** Poslednjih "days" dana, racunajuci i danasnji; dan bez merenja se ne pojavljuje. */
    public DailyOverview daily(String deviceId, int days, int alarmPpm) {
        OffsetDateTime from = LocalDate.now(ZONE).minusDays(days - 1L).atStartOfDay(ZONE).toOffsetDateTime();

        // Uredjaj meri na 5 s, pa svako merenje iznad praga vredi 5 s.
        List<Day> rows = jdbcTemplate.query("""
                        SELECT (created AT TIME ZONE ?)::date AS day,
                               avg(co_ppm) AS avg_ppm, max(co_ppm) AS max_ppm,
                               count(*) FILTER (WHERE co_ppm >= ?) * ? AS above_s
                        FROM sensor_telemetry
                        WHERE device_id = ? AND sensor_type = ? AND created >= ?
                        GROUP BY day
                        ORDER BY day DESC
                        """,
                (rs, i) -> new Day(rs.getObject("day", LocalDate.class),
                        rs.getDouble("avg_ppm"), rs.getDouble("max_ppm"), rs.getLong("above_s")),
                ZONE.getId(), alarmPpm, SAMPLE_PERIOD_S, deviceId, SensorType.MQ7.ordinal(), from);

        return new DailyOverview(alarmPpm, rows);
    }

    static int bucketSeconds(int minutes) {
        return Math.max(SAMPLE_PERIOD_S * 2, minutes * 60 / TARGET_POINTS);
    }
}
