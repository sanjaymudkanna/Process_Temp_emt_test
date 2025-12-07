-- Amazon Timestream Sample Queries
-- Conveyorized Oven IoT Solution

-- Query 1: Compute % of items meeting bake spec over shift (8 hours)
-- Ideal spec: Main zone 170-190°C, dwell time 18-22 minutes

WITH shift_data AS (
    SELECT 
        device_id,
        zone,
        AVG(measure_value::double) as avg_temp,
        time
    FROM "oven_iot_telemetry_db"."telemetry_raw"
    WHERE measure_name = 'avg_metal_temp_c'
      AND zone = 'main'
      AND time BETWEEN ago(8h) AND now()
    GROUP BY device_id, zone, time
),
bake_spec_check AS (
    SELECT 
        device_id,
        CASE 
            WHEN avg_temp BETWEEN 170 AND 190 THEN 1
            ELSE 0
        END as meets_spec
    FROM shift_data
)
SELECT 
    device_id,
    COUNT(*) as total_samples,
    SUM(meets_spec) as spec_compliant_samples,
    (SUM(meets_spec) * 100.0 / COUNT(*)) as compliance_percentage
FROM bake_spec_check
GROUP BY device_id
ORDER BY compliance_percentage DESC;

-- Query 2: Time-series aggregates per zone (15-minute bins)
SELECT 
    BIN(time, 15m) as time_bin,
    device_id,
    zone,
    measure_name,
    AVG(measure_value::double) as avg_value,
    MIN(measure_value::double) as min_value,
    MAX(measure_value::double) as max_value,
    STDDEV(measure_value::double) as stddev_value
FROM "oven_iot_telemetry_db"."telemetry_raw"
WHERE measure_name IN ('avg_metal_temp_c', 'ir_surface_c')
  AND time BETWEEN ago(24h) AND now()
GROUP BY BIN(time, 15m), device_id, zone, measure_name
ORDER BY time_bin DESC, device_id, zone;

-- Query 3: Sliding window anomaly detection (moving average deviation)
WITH moving_avg AS (
    SELECT 
        device_id,
        time,
        measure_value::double as temp,
        AVG(measure_value::double) OVER (
            PARTITION BY device_id 
            ORDER BY time 
            ROWS BETWEEN 10 PRECEDING AND CURRENT ROW
        ) as moving_avg_temp,
        STDDEV(measure_value::double) OVER (
            PARTITION BY device_id 
            ORDER BY time 
            ROWS BETWEEN 10 PRECEDING AND CURRENT ROW
        ) as moving_stddev_temp
    FROM "oven_iot_telemetry_db"."telemetry_raw"
    WHERE measure_name = 'avg_metal_temp_c'
      AND zone = 'main'
      AND time BETWEEN ago(1h) AND now()
)
SELECT 
    device_id,
    time,
    temp,
    moving_avg_temp,
    moving_stddev_temp,
    CASE 
        WHEN ABS(temp - moving_avg_temp) > (2 * moving_stddev_temp) THEN 'ANOMALY'
        ELSE 'NORMAL'
    END as status
FROM moving_avg
WHERE ABS(temp - moving_avg_temp) > (2 * moving_stddev_temp)
ORDER BY time DESC;

-- Query 4: Baking completeness trend (daily)
SELECT 
    BIN(time, 1d) as date,
    device_id,
    AVG(measure_value::double) as avg_completeness,
    COUNT(CASE WHEN measure_value::double < 0.9 THEN 1 END) as underbaked_count,
    COUNT(CASE WHEN measure_value::double BETWEEN 0.9 AND 1.1 THEN 1 END) as optimal_count,
    COUNT(CASE WHEN measure_value::double > 1.1 THEN 1 END) as overbaked_count
FROM "oven_iot_telemetry_db"."telemetry_raw"
WHERE measure_name = 'baking_completeness'
  AND time BETWEEN ago(7d) AND now()
GROUP BY BIN(time, 1d), device_id
ORDER BY date DESC;

-- Query 5: Gas consumption analysis
SELECT 
    BIN(time, 1h) as hour,
    device_id,
    AVG(measure_value::double) as avg_gas_flow_lpm,
    SUM(measure_value::double) * 60 / 60 as total_gas_consumed_liters
FROM "oven_iot_telemetry_db"."telemetry_raw"
WHERE measure_name = 'gas_flow_lpm'
  AND time BETWEEN ago(24h) AND now()
GROUP BY BIN(time, 1h), device_id
ORDER BY hour DESC;

-- Retention and Tiering Guidance:
-- Memory store: 24 hours (fast queries for recent data)
-- Magnetic store: 365 days (cost-effective long-term storage)
-- 
-- Partition key strategy: device_id
-- Sort key: time
-- 
-- For 10k devices at 5-second intervals:
--   - ~2M records/min
--   - Memory store cost: ~$0.036/GB-hour * 24h * ~50GB = ~$43/day
--   - Magnetic store cost: ~$0.03/GB-month * ~1.5TB = ~$45/month
--
-- Optimize with:
--   - Pre-aggregation in Lambda before write
--   - Scheduled queries for common analytics
--   - S3 export for historical analysis
