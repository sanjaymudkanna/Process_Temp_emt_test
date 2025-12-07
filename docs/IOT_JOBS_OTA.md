# AWS IoT Jobs - OTA Update Examples

## Job Document Schema

AWS IoT Jobs are used to deploy firmware OTA updates to devices.

### OTA Job Document

```json
{
  "operation": "firmware_update",
  "firmwareUrl": "https://s3.amazonaws.com/oven-iot-ota-bucket/firmware/v1.2.1/oven_firmware_signed.bin",
  "version": "v1.2.1",
  "size": 1048576,
  "checksum": {
    "algorithm": "SHA256",
    "value": "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
  },
  "verify": true,
  "rollback_on_failure": true
}
```

## Create OTA Job via CLI

```bash
aws iot create-job \
  --job-id ota-v1.2.1-20251207 \
  --targets "arn:aws:iot:us-east-1:123456789012:thing/oven-01" \
  --document file://job-document.json \
  --description "Firmware update to v1.2.1" \
  --target-selection SNAPSHOT \
  --job-executions-rollout-config '{
    "maximumPerMinute": 10,
    "exponentialRate": {
      "baseRatePerMinute": 5,
      "incrementFactor": 2.0,
      "rateIncreaseCriteria": {
        "numberOfNotifiedThings": 10,
        "numberOfSucceededThings": 5
      }
    }
  }' \
  --abort-config '{
    "criteriaList": [
      {
        "failureType": "FAILED",
        "action": "CANCEL",
        "thresholdPercentage": 10.0,
        "minNumberOfExecutedThings": 10
      }
    ]
  }' \
  --timeout-config '{
    "inProgressTimeoutInMinutes": 60
  }'
```

## Create OTA Job via Lambda

```python
import boto3
import json

iot = boto3.client('iot')

job_document = {
    "operation": "firmware_update",
    "firmwareUrl": "https://s3.amazonaws.com/.../oven_firmware_signed.bin",
    "version": "v1.2.1",
    "verify": True
}

response = iot.create_job(
    jobId='ota-v1.2.1-20251207',
    targets=[
        'arn:aws:iot:us-east-1:123456789012:thinggroup/production-ovens'
    ],
    document=json.dumps(job_document),
    description='Firmware update to v1.2.1',
    targetSelection='CONTINUOUS',  # For thing groups
    jobExecutionsRolloutConfig={
        'maximumPerMinute': 10
    }
)

print(f"Job created: {response['jobArn']}")
```

## Device-Side Job Handling

### Subscribe to Job Notifications

Device subscribes to:
```
$aws/things/oven-01/jobs/notify-next
$aws/things/oven-01/jobs/$next/get/accepted
```

### Query for Pending Jobs

```c
// Publish to query next job
char topic[128];
snprintf(topic, sizeof(topic), "$aws/things/%s/jobs/$next/get", device_id);
esp_mqtt_client_publish(client, topic, "{}", 2, 1, 0);
```

### Update Job Status

#### IN_PROGRESS

```json
{
  "status": "IN_PROGRESS",
  "statusDetails": {
    "downloadProgress": "50%",
    "step": "downloading"
  }
}
```

Publish to:
```
$aws/things/oven-01/jobs/{jobId}/update
```

#### SUCCEEDED

```json
{
  "status": "SUCCEEDED",
  "statusDetails": {
    "firmwareVersion": "v1.2.1",
    "installedAt": "2025-12-07T12:00:00Z"
  }
}
```

#### FAILED

```json
{
  "status": "FAILED",
  "statusDetails": {
    "error": "Download failed",
    "errorCode": "DOWNLOAD_ERROR"
  }
}
```

## Firmware Signing

### Sign Firmware Binary

```bash
# Generate signing key (do this once, store securely)
espsecure.py generate_signing_key --version 2 secure_boot_signing_key.pem

# Sign firmware
espsecure.py sign_data \
  --keyfile secure_boot_signing_key.pem \
  --version 2 \
  oven_firmware.bin \
  oven_firmware_signed.bin
```

### Verify Signature on Device

```c
// Device verifies signature before flashing
esp_err_t err = esp_ota_verify_chip_id(update_partition);
if (err != ESP_OK) {
    ESP_LOGE(TAG, "Image verification failed");
    esp_https_ota_abort(ota_handle);
    return err;
}
```

## Staged Rollout Strategy

### Phase 1: Canary (5 devices)
```bash
aws iot create-job \
  --job-id ota-v1.2.1-canary \
  --targets "arn:aws:iot:us-east-1:123456789012:thinggroup/canary-ovens" \
  --document file://job-document.json
```

### Phase 2: Gradual Rollout (10% per hour)
```bash
aws iot create-job \
  --job-id ota-v1.2.1-production \
  --targets "arn:aws:iot:us-east-1:123456789012:thinggroup/production-ovens" \
  --document file://job-document.json \
  --job-executions-rollout-config '{
    "exponentialRate": {
      "baseRatePerMinute": 10,
      "incrementFactor": 1.5,
      "rateIncreaseCriteria": {
        "numberOfSucceededThings": 50
      }
    }
  }'
```

## Rollback Procedure

If OTA fails, ESP32 automatically rolls back to previous partition.

```c
// Mark current partition as invalid (triggers rollback)
esp_ota_mark_app_invalid_rollback_and_reboot();
```
