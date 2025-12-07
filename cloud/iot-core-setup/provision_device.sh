#!/bin/bash
# Device Provisioning Script for AWS IoT Core

set -e

if [ $# -lt 1 ]; then
    echo "Usage: $0 <device-id>"
    echo "Example: $0 oven-001"
    exit 1
fi

DEVICE_ID=$1
CERT_DIR="certs"
REGION="${AWS_REGION:-us-east-1}"

echo "Provisioning device: $DEVICE_ID"
echo "Region: $REGION"

# Create certs directory
mkdir -p $CERT_DIR

# Generate key pair and certificate signing request
openssl genrsa -out "$CERT_DIR/$DEVICE_ID.private.key" 2048
openssl rsa -in "$CERT_DIR/$DEVICE_ID.private.key" -pubout -out "$CERT_DIR/$DEVICE_ID.public.key"
openssl req -new -key "$CERT_DIR/$DEVICE_ID.private.key" \
    -out "$CERT_DIR/$DEVICE_ID.csr" \
    -subj "/C=US/ST=State/L=City/O=Organization/CN=$DEVICE_ID"

# Create certificate with AWS IoT
CERT_RESPONSE=$(aws iot create-certificate-from-csr \
    --certificate-signing-request file://$CERT_DIR/$DEVICE_ID.csr \
    --set-as-active \
    --region $REGION)

CERT_ARN=$(echo $CERT_RESPONSE | jq -r '.certificateArn')
CERT_ID=$(echo $CERT_RESPONSE | jq -r '.certificateId')
CERT_PEM=$(echo $CERT_RESPONSE | jq -r '.certificatePem')

echo "$CERT_PEM" > "$CERT_DIR/$DEVICE_ID.cert.pem"

echo "Certificate created: $CERT_ARN"

# Create IoT Thing
aws iot create-thing \
    --thing-name $DEVICE_ID \
    --thing-type-name oven-iot-oven-device \
    --attribute-payload '{"attributes": {"model":"ConveyorOven","location":"Factory1"}}' \
    --region $REGION

echo "Thing created: $DEVICE_ID"

# Attach policy to certificate
aws iot attach-policy \
    --policy-name oven-iot-device-policy \
    --target $CERT_ARN \
    --region $REGION

echo "Policy attached"

# Attach certificate to thing
aws iot attach-thing-principal \
    --thing-name $DEVICE_ID \
    --principal $CERT_ARN \
    --region $REGION

echo "Certificate attached to thing"

# Add to thing group
aws iot add-thing-to-thing-group \
    --thing-name $DEVICE_ID \
    --thing-group-name oven-iot-production \
    --region $REGION

echo "Added to production thing group"

# Download AWS root CA
if [ ! -f "$CERT_DIR/AmazonRootCA1.pem" ]; then
    curl -o "$CERT_DIR/AmazonRootCA1.pem" \
        https://www.amazontrust.com/repository/AmazonRootCA1.pem
fi

echo ""
echo "Device provisioned successfully!"
echo "Certificate files:"
echo "  - $CERT_DIR/$DEVICE_ID.cert.pem"
echo "  - $CERT_DIR/$DEVICE_ID.private.key"
echo "  - $CERT_DIR/$DEVICE_ID.public.key"
echo "  - $CERT_DIR/AmazonRootCA1.pem"
echo ""
echo "Certificate ID: $CERT_ID"
echo "Certificate ARN: $CERT_ARN"
