# Device Shadow Examples

## Device Shadow Structure

AWS IoT Device Shadow is used for bidirectional state synchronization between the cloud and edge devices.

## Desired State (Cloud → Device)

Used to configure device parameters from the cloud.

### Example: Update Telemetry Interval

```json
{
  "state": {
    "desired": {
      "telemetryInterval": 10000,
      "conveyorSpeedLimit": 80.0,
      "ota_window": {
        "start_hour": 2,
        "end_hour": 4
      },
      "target_temps": {
        "preheat": 110.0,
        "main": 180.0,
        "cooling": 75.0
      }
    }
  }
}
```

### Publish to:
```
$aws/things/oven-01/shadow/update
```

## Reported State (Device → Cloud)

Device reports its current operational state.

### Example: Device Status Report

```json
{
  "state": {
    "reported": {
      "telemetryInterval": 5000,
      "conveyorSpeedLimit": 100.0,
      "firmware": "v1.2.0",
      "safetyLockout": false,
      "connected": true,
      "uptime_seconds": 86400,
      "free_heap_bytes": 245760,
      "last_telemetry_seq": 12345
    }
  }
}
```

## Delta (Difference Detection)

Shadow service automatically computes delta between desired and reported.

### Subscribe to:
```
$aws/things/oven-01/shadow/update/delta
```

### Example Delta Message:

```json
{
  "state": {
    "telemetryInterval": 10000,
    "conveyorSpeedLimit": 80.0
  },
  "metadata": {
    "telemetryInterval": {
      "timestamp": 1701950430
    },
    "conveyorSpeedLimit": {
      "timestamp": 1701950430
    }
  },
  "version": 15,
  "timestamp": 1701950430
}
```

## Full Shadow Document Example

```json
{
  "state": {
    "desired": {
      "telemetryInterval": 5000,
      "conveyorSpeedLimit": 100.0,
      "ota_window": {
        "start_hour": 2,
        "end_hour": 4
      }
    },
    "reported": {
      "telemetryInterval": 5000,
      "conveyorSpeedLimit": 100.0,
      "firmware": "v1.2.0",
      "safetyLockout": false,
      "connected": true,
      "uptime_seconds": 86400
    }
  },
  "metadata": {
    "desired": {
      "telemetryInterval": {
        "timestamp": 1701950000
      },
      "conveyorSpeedLimit": {
        "timestamp": 1701950000
      }
    },
    "reported": {
      "firmware": {
        "timestamp": 1701936000
      },
      "safetyLockout": {
        "timestamp": 1701949900
      }
    }
  },
  "version": 15,
  "timestamp": 1701950430
}
```

## Usage Examples

### Get Current Shadow (Device)

```c
// Subscribe to shadow response
esp_mqtt_client_subscribe(client, "$aws/things/oven-01/shadow/get/accepted", 1);

// Request shadow
esp_mqtt_client_publish(client, "$aws/things/oven-01/shadow/get", "{}", 2, 1, 0);
```

### Update Shadow from Cloud (Lambda/CLI)

```python
import boto3

iot_data = boto3.client('iot-data')

payload = {
    'state': {
        'desired': {
            'telemetryInterval': 10000
        }
    }
}

response = iot_data.update_thing_shadow(
    thingName='oven-01',
    payload=json.dumps(payload)
)
```

### CLI Example

```bash
aws iot-data update-thing-shadow \
  --thing-name oven-01 \
  --payload '{"state":{"desired":{"telemetryInterval":10000}}}' \
  /tmp/shadow-output.json
```
