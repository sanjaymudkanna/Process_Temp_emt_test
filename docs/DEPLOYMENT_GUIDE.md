# Deployment Guide

## Prerequisites

### Tools Required
- **AWS CLI** v2.x with configured credentials
- **Terraform** 1.5+
- **Docker** & Docker Compose
- **ESP-IDF** v5.1+ (for firmware development)
- **Python** 3.11+
- **Git**

### AWS Account Setup
1. Create AWS account with admin access
2. Configure AWS CLI:
   ```bash
   aws configure
   # Enter: Access Key ID, Secret Access Key, Region (us-east-1), Output format (json)
   ```

3. Request IoT Core quota increases for production (if deploying >1000 devices):
   - Concurrent client connections
   - Message rate per second
   - Rules per account

## Step-by-Step Deployment

### 1. Clone Repository

```bash
git clone https://github.com/your-org/oven-iot-aws.git
cd oven-iot-aws
```

### 2. Deploy Cloud Infrastructure

```bash
cd cloud/infrastructure

# Initialize Terraform
terraform init

# Review planned changes
terraform plan \
  -var="aws_region=us-east-1" \
  -var="environment=production" \
  -var="alert_email=ops@yourcompany.com"

# Deploy
terraform apply -auto-approve

# Save outputs
terraform output > outputs.txt
cat outputs.txt
```

Expected outputs:
- `iot_endpoint`: Your AWS IoT Core endpoint
- `timestream_database`: Timestream DB name
- `kinesis_stream_arn`: Stream ARN
- `sns_topic_arn`: Alerts topic ARN

### 3. Package and Deploy Lambda Functions

```bash
cd ../lambdas/telemetry_processor

# Install dependencies
pip install -r requirements.txt -t package/

# Create deployment package
cd package
zip -r ../deployment.zip .
cd ..
zip -g deployment.zip handler.py

# Deploy
aws lambda update-function-code \
  --function-name oven-iot-telemetry-processor \
  --zip-file fileb://deployment.zip \
  --region us-east-1
```

Repeat for `command_handler` Lambda.

### 4. Provision First Device

```bash
cd ../../iot-core-setup

# Make provisioning script executable
chmod +x provision_device.sh

# Provision device
./provision_device.sh oven-001

# Certificates created in certs/ directory:
# - oven-001.cert.pem
# - oven-001.private.key
# - AmazonRootCA1.pem
```

### 5. Build and Flash Firmware

```bash
cd ../../firmware/esp32s3

# Copy secrets template
cp secrets.env.example secrets.env

# Edit secrets.env with your values:
# - WiFi SSID/password
# - AWS IoT endpoint (from terraform output)
nano secrets.env

# Configure build
idf.py menuconfig
# Set:
# - Component config → ESP32S3-specific → CPU frequency → 240 MHz
# - Component config → FreeRTOS → Tick rate → 1000 Hz

# Build firmware
idf.py build

# Flash to ESP32-S3
idf.py -p /dev/ttyUSB0 flash

# Monitor logs
idf.py -p /dev/ttyUSB0 monitor
```

### 6. Deploy Simulator (Optional)

```bash
cd ../../simulator

# Copy device certificates to simulator
cp ../cloud/iot-core-setup/certs/* ./certs/

# Build Docker image
docker build -t oven-simulator .

# Run simulator
docker run -d \
  -e AWS_IOT_ENDPOINT=xxxxx.iot.us-east-1.amazonaws.com \
  -v $(pwd)/certs:/app/certs:ro \
  -p 8000:8000 \
  oven-simulator \
  --devices 100 \
  --interval 5 \
  --anomaly-rate 0.01

# Check Prometheus metrics
curl http://localhost:8000/metrics
```

### 7. Verify Data Flow

#### Check Kinesis Stream
```bash
aws kinesis describe-stream \
  --stream-name oven-iot-telemetry \
  --region us-east-1
```

#### Check Lambda Invocations
```bash
aws cloudwatch get-metric-statistics \
  --namespace AWS/Lambda \
  --metric-name Invocations \
  --dimensions Name=FunctionName,Value=oven-iot-telemetry-processor \
  --start-time $(date -u -d '1 hour ago' +%Y-%m-%dT%H:%M:%S) \
  --end-time $(date -u +%Y-%m-%dT%H:%M:%S) \
  --period 300 \
  --statistics Sum \
  --region us-east-1
```

#### Query Timestream
```bash
aws timestream-query query \
  --query-string "SELECT * FROM oven_iot_telemetry_db.telemetry_raw WHERE time > ago(10m) LIMIT 10" \
  --region us-east-1
```

### 8. Setup Monitoring Dashboard

```bash
cd ../../ops/monitoring

# Deploy CloudWatch dashboard
aws cloudformation deploy \
  --template-file cloudwatch-dashboard.yaml \
  --stack-name oven-iot-monitoring \
  --region us-east-1
```

Access dashboard:
https://console.aws.amazon.com/cloudwatch/home?region=us-east-1#dashboards:name=OvenIoT-Production

### 9. Configure Alerts

Subscribe to SNS topic for alerts:
```bash
aws sns subscribe \
  --topic-arn arn:aws:sns:us-east-1:ACCOUNT_ID:oven-iot-alerts \
  --protocol email \
  --notification-endpoint ops@yourcompany.com \
  --region us-east-1

# Confirm subscription in email
```

### 10. Perform OTA Update

```bash
# Build new firmware version
cd firmware/esp32s3
# Update firmware_version in main.c to "v1.2.1"
idf.py build

# Sign firmware
espsecure.py sign_data \
  --keyfile ~/secure_boot_key.pem \
  --version 2 \
  build/oven_firmware.bin \
  build/oven_firmware_signed.bin

# Upload to S3
aws s3 cp build/oven_firmware_signed.bin \
  s3://oven-iot-ota-bucket/firmware/v1.2.1/oven_firmware.bin

# Create pre-signed URL (valid 24 hours)
FIRMWARE_URL=$(aws s3 presign \
  s3://oven-iot-ota-bucket/firmware/v1.2.1/oven_firmware.bin \
  --expires-in 86400)

# Create IoT Job
aws iot create-job \
  --job-id ota-v1.2.1 \
  --targets arn:aws:iot:us-east-1:ACCOUNT_ID:thing/oven-001 \
  --document "{
    \"operation\": \"firmware_update\",
    \"firmwareUrl\": \"$FIRMWARE_URL\",
    \"version\": \"v1.2.1\"
  }" \
  --target-selection SNAPSHOT \
  --region us-east-1
```

## Production Checklist

- [ ] Enable AWS CloudTrail for audit logging
- [ ] Configure VPC endpoints for IoT Core (private connectivity)
- [ ] Enable AWS IoT Device Defender for security monitoring
- [ ] Setup AWS Secrets Manager for certificate rotation
- [ ] Configure AWS Backup for DynamoDB/Timestream
- [ ] Enable Multi-AZ deployment for Lambda
- [ ] Setup CI/CD pipeline (GitHub Actions)
- [ ] Configure log retention policies
- [ ] Enable X-Ray tracing for Lambda
- [ ] Setup AWS Config rules for compliance
- [ ] Create runbooks for incident response
- [ ] Configure auto-scaling for Kinesis (ON_DEMAND mode)
- [ ] Enable encryption at rest for all data stores
- [ ] Setup disaster recovery plan

## Scaling Considerations

### For 10,000 Devices:

1. **Kinesis Stream**:
   ```bash
   aws kinesis update-shard-count \
     --stream-name oven-iot-telemetry \
     --target-shard-count 20 \
     --scaling-type UNIFORM_SCALING \
     --region us-east-1
   ```

2. **Lambda Concurrency**:
   ```bash
   aws lambda put-function-concurrency \
     --function-name oven-iot-telemetry-processor \
     --reserved-concurrent-executions 500 \
     --region us-east-1
   ```

3. **Timestream**: Enable auto-scaling in table settings

4. **IoT Core**: Request quota increases via AWS Support

## Troubleshooting

### Device Not Connecting
1. Check WiFi credentials in secrets.env
2. Verify IoT endpoint URL
3. Confirm certificates are correctly provisioned
4. Check security group/firewall rules (port 8883)

### Lambda Errors
1. Check CloudWatch Logs:
   ```bash
   aws logs tail /aws/lambda/oven-iot-telemetry-processor --follow
   ```
2. Verify IAM permissions
3. Check DLQ for failed messages

### No Data in Timestream
1. Verify Kinesis stream is receiving data
2. Check Lambda is being invoked
3. Review Lambda logs for errors
4. Verify Timestream permissions

## Cost Estimation (10k devices @ 5sec intervals)

- **IoT Core**: ~$8/month (connectivity) + $8/month (messaging)
- **Kinesis**: ~$200/month (20 shards)
- **Lambda**: ~$150/month (100M invocations)
- **Timestream**: ~$50/month (memory) + $45/month (magnetic)
- **CloudWatch**: ~$30/month (logs + metrics)
- **S3**: ~$5/month (OTA firmware storage)

**Total**: ~$496/month

Reduce costs by:
- Increasing telemetry interval
- Using DynamoDB instead of Timestream for non-time-series data
- Enabling S3 Intelligent-Tiering
- Using Savings Plans for Lambda
