# Conveyorized Baking Oven - AWS IoT Solution

## Architecture Overview

```
┌─────────────────────────────────────────────────────────────────────────┐
│                         Edge Layer (ESP32-S3)                            │
│  ┌──────────────────────────────────────────────────────────────────┐   │
│  │  FreeRTOS Tasks:                                                  │   │
│  │  • task_sensor_read (P5) - 10Hz sampling, ISRs                   │   │
│  │  • task_safety (P6) - Flame/gas monitoring, valve control        │   │
│  │  • task_processing (P4) - Analytics, dwell time, completeness    │   │
│  │  • task_comm (P3) - MQTT publish, Shadow, Jobs                   │   │
│  │  • task_ota (P2) - AWS IoT Jobs OTA updates                      │   │
│  │  • task_ble_admin (P1) - Local configuration                     │   │
│  └──────────────────────────────────────────────────────────────────┘   │
│                                ↓ MQTT/TLS                                │
└─────────────────────────────────────────────────────────────────────────┘
                                 ↓
┌─────────────────────────────────────────────────────────────────────────┐
│                      AWS IoT Core (Ingestion)                            │
│  • Device Authentication (X.509 certificates)                            │
│  • Fleet Provisioning Templates                                          │
│  • Device Shadow (desired/reported state)                                │
│  • IoT Jobs (OTA firmware updates)                                       │
│  • Topic Rules → Kinesis Data Streams                                    │
└─────────────────────────────────────────────────────────────────────────┘
                                 ↓
┌─────────────────────────────────────────────────────────────────────────┐
│                    Processing Layer (Lambda)                             │
│  ┌─────────────────────┐          ┌──────────────────────┐              │
│  │ Telemetry Processor │          │  Command Handler     │              │
│  │ • Pydantic validate │          │ • C2D via Shadow     │              │
│  │ • Idempotency check │          │ • OTA via Jobs       │              │
│  │ • Analytics compute │          │ • Conveyor control   │              │
│  │ • Anomaly detection │          └──────────────────────┘              │
│  └─────────────────────┘                                                 │
│           ↓                                                               │
└─────────────────────────────────────────────────────────────────────────┘
                                 ↓
┌─────────────────────────────────────────────────────────────────────────┐
│                    Storage & Analytics Layer                             │
│  ┌──────────────────────┐       ┌─────────────────────┐                 │
│  │ Amazon Timestream    │       │  Amazon S3          │                 │
│  │ • telemetry_raw      │       │ • Long-term archive │                 │
│  │ • anomalies          │       │ • Data lake         │                 │
│  │ • 24h memory store   │       └─────────────────────┘                 │
│  │ • 365d magnetic      │                                                │
│  └──────────────────────┘                                                │
└─────────────────────────────────────────────────────────────────────────┘
                                 ↓
┌─────────────────────────────────────────────────────────────────────────┐
│                      Monitoring & Alerting                               │
│  ┌──────────────────┐  ┌────────────────┐  ┌──────────────────┐        │
│  │ CloudWatch       │  │ Amazon SNS     │  │ EventBridge      │        │
│  │ • Lambda metrics │  │ • Email/SMS    │  │ • Safety alarms  │        │
│  │ • IoT metrics    │  │ • Webhooks     │  │ • Pattern match  │        │
│  │ • Dashboards     │  └────────────────┘  └──────────────────┘        │
│  └──────────────────┘                                                    │
└─────────────────────────────────────────────────────────────────────────┘
```

## Quickstart - Local Development

### Prerequisites
- Docker & Docker Compose
- Python 3.11+
- ESP-IDF v5.1+ (for firmware development)
- AWS CLI v2
- Terraform 1.5+

### 1. Run Simulator Locally

```bash
cd simulator

# Install dependencies
pip install -r requirements.txt

# Generate test certificates (for local testing)
# In production, use AWS IoT Fleet Provisioning
python generate_test_certs.py --devices 10

# Run simulator
python simulator.py \
  --devices 10 \
  --interval 5 \
  --iot-endpoint xxxxx.iot.us-east-1.amazonaws.com \
  --cert-dir ./certs \
  --anomaly-rate 0.01

# Or use Docker Compose
docker-compose up --scale simulator=1
```

### 2. Deploy to AWS

```bash
cd cloud/infrastructure

# Configure AWS credentials
export AWS_ACCESS_KEY_ID=xxx
export AWS_SECRET_ACCESS_KEY=xxx
export AWS_REGION=us-east-1

# Initialize Terraform
terraform init

# Plan deployment
terraform plan -var="environment=dev" -var="alert_email=ops@example.com"

# Deploy infrastructure
terraform apply -auto-approve

# Get IoT endpoint
terraform output iot_endpoint
```

### 3. Provision a Device

```bash
cd cloud/iot-core-setup

# Create device certificate
./provision_device.sh oven-001

# Output:
# - certs/oven-001.cert.pem
# - certs/oven-001.private.key
# - certs/oven-001.public.key
```

### 4. Flash Firmware to ESP32-S3

```bash
cd firmware/esp32s3

# Configure WiFi and AWS IoT endpoint
idf.py menuconfig

# Build firmware
idf.py build

# Flash to device
idf.py -p /dev/ttyUSB0 flash monitor
```

### 5. Trigger OTA Update

```bash
# Upload new firmware to S3
aws s3 cp build/oven_firmware_signed.bin \
  s3://oven-iot-ota-bucket/firmware/v1.2.1/

# Create IoT Job
aws iot create-job \
  --job-id ota-v1.2.1 \
  --targets arn:aws:iot:us-east-1:ACCOUNT:thing/oven-001 \
  --document '{
    "operation": "firmware_update",
    "firmwareUrl": "https://s3.amazonaws.com/oven-iot-ota-bucket/firmware/v1.2.1/oven_firmware_signed.bin",
    "version": "v1.2.1"
  }'
```

## Key Features

### Firmware (ESP32-S3)
- **FreeRTOS task architecture** with explicit priorities and core affinity
- **Safety interlocks**: Immediate gas valve close on flame loss/gas leak
- **AWS IoT integration**: MQTT/TLS, Device Shadow, IoT Jobs
- **Offline persistence**: LittleFS circular buffer for at-least-once delivery
- **OTA updates**: Signed firmware, rollback on failure
- **Unit tests**: Unity framework for critical calculations

### Cloud (AWS)
- **IoT Core**: Fleet provisioning, device authentication, topic rules
- **Lambda**: Pydantic validation, idempotency, analytics computation
- **Timestream**: Time-series storage with 24h memory + 365d magnetic tiers
- **SNS/EventBridge**: Real-time alerts for safety events
- **CloudWatch**: Comprehensive monitoring and dashboards

### Simulator
- **N-device simulation**: Default 200 devices, scalable to 10k+
- **Realistic profiles**: Constant, variable, burst speed patterns
- **Anomaly injection**: Configurable fault injection
- **Prometheus metrics**: Exportable telemetry metrics
- **Docker support**: Containerized for easy deployment

## Telemetry Schema

See [docs/TELEMETRY_SCHEMA.md](docs/TELEMETRY_SCHEMA.md) for complete schema.

Example:
```json
{
  "device_id": "oven-01",
  "timestamp": "2025-12-07T10:15:30Z",
  "seq": 12345,
  "firmware": "v1.2.0",
  "conveyor_speed_cm_per_min": 60.0,
  "zones": {
    "preheat": {"start_pos_cm": 0, "end_pos_cm": 300, "avg_metal_temp_c": 110.5, "ir_surface_c": 115.2},
    "main": {"start_pos_cm": 300, "end_pos_cm": 1500, "avg_metal_temp_c": 180.3, "ir_surface_c": 185.1},
    "cooling": {"start_pos_cm": 1500, "end_pos_cm": 1800, "avg_metal_temp_c": 75.0, "ir_surface_c": 70.2}
  },
  "gas_flow_lpm": 12.4,
  "burner_status": "on",
  "flame_ok": true,
  "alarms": [],
  "schema_version": "1.0"
}
```

## Safety Procedures

### Emergency Stop Procedure
1. Device automatically closes gas valve on flame loss or gas leak
2. Sets `SAFETY_LOCKOUT` flag in NVS (persists across reboots)
3. Publishes alarm to AWS IoT Core → SNS notification
4. **Manual operator reset required** via BLE admin interface

### Manual Reset Procedure
1. Verify physical safety conditions (no gas leak, flame sensor functional)
2. Connect via BLE to device
3. Issue `safety_clear_lockout()` command
4. System verifies safe conditions before clearing lockout
5. Operator must manually restart burner

## Scaling to 10k Devices

### Adjustments Required:
- **Kinesis**: Increase shard count to 20+ (or use ON_DEMAND mode)
- **Lambda**: Set reserved concurrency to 500+
- **Timestream**: Enable auto-scaling, monitor write throughput
- **IoT Core**: Request quota increase for concurrent connections
- **DynamoDB** (if used): Switch to on-demand billing or provision 5000+ RCU/WCU

## Development Workflow

### Firmware Development
```bash
cd firmware/esp32s3
idf.py menuconfig  # Configure project
idf.py build       # Build firmware
idf.py flash       # Flash to device
idf.py monitor     # View logs
```

### Cloud Development
```bash
cd cloud/infrastructure
terraform plan     # Preview changes
terraform apply    # Deploy changes
```

### Testing
```bash
# Firmware unit tests
cd firmware/esp32s3
idf.py test

# Integration tests
cd tests
pytest test_e2e.py -v
```

## License
MIT

## Contributors
Full-stack IoT engineering team
