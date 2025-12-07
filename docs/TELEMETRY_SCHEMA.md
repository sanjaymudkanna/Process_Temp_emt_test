# Telemetry Schema Documentation

## Schema Version 1.0

### Message Structure

```json
{
  "device_id": "string",
  "timestamp": "ISO8601 string",
  "seq": "integer (monotonic)",
  "firmware": "string (semver)",
  "conveyor_speed_cm_per_min": "float",
  "zones": {
    "preheat": {
      "start_pos_cm": "integer",
      "end_pos_cm": "integer",
      "avg_metal_temp_c": "float",
      "ir_surface_c": "float"
    },
    "main": {
      "start_pos_cm": "integer",
      "end_pos_cm": "integer",
      "avg_metal_temp_c": "float",
      "ir_surface_c": "float"
    },
    "cooling": {
      "start_pos_cm": "integer",
      "end_pos_cm": "integer",
      "avg_metal_temp_c": "float",
      "ir_surface_c": "float"
    }
  },
  "gas_flow_lpm": "float",
  "burner_status": "string (on|off)",
  "flame_ok": "boolean",
  "alarms": ["array of strings"],
  "schema_version": "string"
}
```

### Field Descriptions

| Field | Type | Range | Description |
|-------|------|-------|-------------|
| `device_id` | string | - | Unique device identifier |
| `timestamp` | ISO8601 | - | UTC timestamp of measurement |
| `seq` | integer | 0-∞ | Monotonic sequence number for idempotency |
| `firmware` | string | semver | Firmware version (e.g., "v1.2.0") |
| `conveyor_speed_cm_per_min` | float | 0-200 | Conveyor belt speed in cm/min |
| `zones.*.start_pos_cm` | integer | 0-1800 | Zone start position |
| `zones.*.end_pos_cm` | integer | 0-1800 | Zone end position |
| `zones.*.avg_metal_temp_c` | float | -50-300 | Average metal temperature in °C |
| `zones.*.ir_surface_c` | float | -50-300 | IR surface temperature in °C |
| `gas_flow_lpm` | float | 0-50 | Gas flow rate in liters/min |
| `burner_status` | enum | on, off | Burner operational status |
| `flame_ok` | boolean | true, false | Flame sensor status |
| `alarms` | array | - | List of active alarm codes |
| `schema_version` | string | - | Schema version for compatibility |

### Alarm Codes

| Code | Severity | Description |
|------|----------|-------------|
| `MAIN_OVERHEAT` | WARNING | Main zone temperature > 220°C |
| `PREHEAT_OVERHEAT` | WARNING | Preheat zone temperature > 150°C |
| `MAIN_UNDERHEAT` | WARNING | Main zone temperature < 100°C with burner on |
| `CONVEYOR_OVERSPEED` | WARNING | Conveyor speed exceeds configured limit |
| `CONVEYOR_STALL` | CRITICAL | Conveyor speed < 10 cm/min with burner on |
| `GAS_LEAK_DETECTED` | CRITICAL | Gas leak sensor > 1000 PPM |
| `FLAME_LOSS` | CRITICAL | Flame sensor indicates loss with burner on |
| `SAFETY_LOCKOUT_FLAME_LOSS` | EMERGENCY | Safety interlock triggered |

### Publishing

- **Topic**: `dt/oven/{device_id}/telemetry`
- **QoS**: 1 (at-least-once delivery)
- **Frequency**: Configurable via Device Shadow (default 5 seconds)

### Example Messages

#### Normal Operation
```json
{
  "device_id": "oven-01",
  "timestamp": "2025-12-07T10:15:30Z",
  "seq": 12345,
  "firmware": "v1.2.0",
  "conveyor_speed_cm_per_min": 60.0,
  "zones": {
    "preheat": {
      "start_pos_cm": 0,
      "end_pos_cm": 300,
      "avg_metal_temp_c": 110.5,
      "ir_surface_c": 115.2
    },
    "main": {
      "start_pos_cm": 300,
      "end_pos_cm": 1500,
      "avg_metal_temp_c": 180.3,
      "ir_surface_c": 185.1
    },
    "cooling": {
      "start_pos_cm": 1500,
      "end_pos_cm": 1800,
      "avg_metal_temp_c": 75.0,
      "ir_surface_c": 70.2
    }
  },
  "gas_flow_lpm": 12.4,
  "burner_status": "on",
  "flame_ok": true,
  "alarms": [],
  "schema_version": "1.0"
}
```

#### With Alarms
```json
{
  "device_id": "oven-02",
  "timestamp": "2025-12-07T10:20:15Z",
  "seq": 12346,
  "firmware": "v1.2.0",
  "conveyor_speed_cm_per_min": 8.5,
  "zones": {
    "preheat": {"start_pos_cm": 0, "end_pos_cm": 300, "avg_metal_temp_c": 112.0, "ir_surface_c": 116.5},
    "main": {"start_pos_cm": 300, "end_pos_cm": 1500, "avg_metal_temp_c": 225.0, "ir_surface_c": 230.0},
    "cooling": {"start_pos_cm": 1500, "end_pos_cm": 1800, "avg_metal_temp_c": 78.0, "ir_surface_c": 73.0}
  },
  "gas_flow_lpm": 13.1,
  "burner_status": "on",
  "flame_ok": true,
  "alarms": ["MAIN_OVERHEAT", "CONVEYOR_STALL"],
  "schema_version": "1.0"
}
```
