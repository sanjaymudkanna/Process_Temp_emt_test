"""
AWS Lambda - Telemetry Processor
Validates, enriches, and stores oven telemetry data
"""

import json
import os
import boto3
import hashlib
from datetime import datetime
from typing import Dict, List, Any, Optional
from pydantic import BaseModel, Field, validator
from decimal import Decimal

# AWS clients
timestream_write = boto3.client('timestream-write')
sns = boto3.client('sns')

# Environment variables
TIMESTREAM_DB = os.environ['TIMESTREAM_DB']
TIMESTREAM_TABLE = os.environ['TIMESTREAM_TABLE']
SNS_TOPIC_ARN = os.environ['SNS_TOPIC_ARN']

# Idempotency cache (simple in-memory for this example; use DynamoDB in production)
processed_messages = set()

class ZoneData(BaseModel):
    """Zone telemetry data model"""
    start_pos_cm: int
    end_pos_cm: int
    avg_metal_temp_c: float
    ir_surface_c: float

class TelemetryMessage(BaseModel):
    """Pydantic model for telemetry validation"""
    device_id: str
    timestamp: str
    seq: int
    firmware: str
    conveyor_speed_cm_per_min: float = Field(ge=0, le=200)
    zones: Dict[str, ZoneData]
    gas_flow_lpm: float = Field(ge=0)
    burner_status: str
    flame_ok: bool
    alarms: List[str] = []
    schema_version: str
    
    @validator('burner_status')
    def validate_burner_status(cls, v):
        if v not in ['on', 'off']:
            raise ValueError('burner_status must be "on" or "off"')
        return v
    
    @validator('zones')
    def validate_zones(cls, v):
        required_zones = {'preheat', 'main', 'cooling'}
        if not required_zones.issubset(v.keys()):
            raise ValueError(f'Missing required zones: {required_zones - set(v.keys())}')
        return v

def compute_dwell_time(conveyor_speed_cm_per_min: float, zone_length_cm: int) -> float:
    """Compute dwell time for a zone in seconds"""
    if conveyor_speed_cm_per_min < 0.1:
        return 0.0
    dwell_time_min = zone_length_cm / conveyor_speed_cm_per_min
    return dwell_time_min * 60.0

def compute_baking_completeness(zone_temps: List[float], zone_times: List[str], 
                                  zone_name: str = 'main') -> float:
    """
    Compute baking completeness score using temperature-time integration
    Ideal: 180°C for 20 minutes = 3600 °C·min
    """
    if len(zone_temps) < 2 or zone_name != 'main':
        return 0.0
    
    IDEAL_INTEGRAL = 3600.0  # °C·min
    
    # Simple approximation: use average temp and dwell time
    avg_temp = sum(zone_temps) / len(zone_temps)
    
    # Estimate time span (simplified - in production, use actual timestamps)
    time_span_minutes = 5.0  # Assume 5-minute window
    
    integral = avg_temp * time_span_minutes
    completeness = integral / IDEAL_INTEGRAL
    
    return completeness

def is_duplicate(device_id: str, seq: int) -> bool:
    """Check if message already processed (idempotency)"""
    msg_hash = hashlib.md5(f"{device_id}:{seq}".encode()).hexdigest()
    
    if msg_hash in processed_messages:
        return True
    
    processed_messages.add(msg_hash)
    
    # In production, use DynamoDB with TTL for persistent idempotency
    return False

def write_to_timestream(telemetry: TelemetryMessage, enriched_data: Dict[str, Any]):
    """Write telemetry and analytics to Amazon Timestream"""
    
    current_time = str(int(datetime.utcnow().timestamp() * 1000))
    
    records = []
    
    # Common dimensions
    dimensions = [
        {'Name': 'device_id', 'Value': telemetry.device_id},
        {'Name': 'firmware', 'Value': telemetry.firmware},
    ]
    
    # Zone temperatures
    for zone_name, zone_data in telemetry.zones.items():
        records.extend([
            {
                'Dimensions': dimensions + [{'Name': 'zone', 'Value': zone_name}],
                'MeasureName': 'avg_metal_temp_c',
                'MeasureValue': str(zone_data.avg_metal_temp_c),
                'MeasureValueType': 'DOUBLE',
                'Time': current_time
            },
            {
                'Dimensions': dimensions + [{'Name': 'zone', 'Value': zone_name}],
                'MeasureName': 'ir_surface_c',
                'MeasureValue': str(zone_data.ir_surface_c),
                'MeasureValueType': 'DOUBLE',
                'Time': current_time
            },
        ])
    
    # Conveyor and gas metrics
    records.extend([
        {
            'Dimensions': dimensions,
            'MeasureName': 'conveyor_speed_cm_per_min',
            'MeasureValue': str(telemetry.conveyor_speed_cm_per_min),
            'MeasureValueType': 'DOUBLE',
            'Time': current_time
        },
        {
            'Dimensions': dimensions,
            'MeasureName': 'gas_flow_lpm',
            'MeasureValue': str(telemetry.gas_flow_lpm),
            'MeasureValueType': 'DOUBLE',
            'Time': current_time
        },
        {
            'Dimensions': dimensions,
            'MeasureName': 'flame_ok',
            'MeasureValue': '1' if telemetry.flame_ok else '0',
            'MeasureValueType': 'BIGINT',
            'Time': current_time
        },
    ])
    
    # Enriched analytics
    if 'dwell_time_main' in enriched_data:
        records.append({
            'Dimensions': dimensions + [{'Name': 'zone', 'Value': 'main'}],
            'MeasureName': 'dwell_time_seconds',
            'MeasureValue': str(enriched_data['dwell_time_main']),
            'MeasureValueType': 'DOUBLE',
            'Time': current_time
        })
    
    if 'baking_completeness' in enriched_data:
        records.append({
            'Dimensions': dimensions,
            'MeasureName': 'baking_completeness',
            'MeasureValue': str(enriched_data['baking_completeness']),
            'MeasureValueType': 'DOUBLE',
            'Time': current_time
        })
    
    # Write to Timestream
    try:
        response = timestream_write.write_records(
            DatabaseName=TIMESTREAM_DB,
            TableName=TIMESTREAM_TABLE,
            Records=records
        )
        print(f"Wrote {len(records)} records to Timestream")
        return response
    except Exception as e:
        print(f"Error writing to Timestream: {e}")
        raise

def publish_anomaly_alert(telemetry: TelemetryMessage, anomalies: List[str]):
    """Publish anomaly alerts to SNS"""
    
    if not anomalies:
        return
    
    message = {
        'device_id': telemetry.device_id,
        'timestamp': telemetry.timestamp,
        'anomalies': anomalies,
        'firmware': telemetry.firmware,
        'severity': 'CRITICAL' if any('SAFETY' in a or 'FLAME' in a for a in anomalies) else 'WARNING'
    }
    
    subject = f"Oven Alert: {telemetry.device_id} - {', '.join(anomalies[:3])}"
    
    try:
        sns.publish(
            TopicArn=SNS_TOPIC_ARN,
            Subject=subject,
            Message=json.dumps(message, indent=2)
        )
        print(f"Published anomaly alert for {telemetry.device_id}")
    except Exception as e:
        print(f"Error publishing to SNS: {e}")

def lambda_handler(event, context):
    """
    Lambda handler for processing Kinesis stream of telemetry
    """
    print(f"Processing {len(event['Records'])} records")
    
    batch_item_failures = []
    
    for record in event['Records']:
        try:
            # Decode Kinesis record
            payload = json.loads(record['kinesis']['data'])
            
            # Validate with Pydantic
            telemetry = TelemetryMessage(**payload)
            
            # Check idempotency
            if is_duplicate(telemetry.device_id, telemetry.seq):
                print(f"Skipping duplicate: {telemetry.device_id}:{telemetry.seq}")
                continue
            
            # Enrich with analytics
            enriched_data = {}
            
            # Compute dwell times
            main_zone = telemetry.zones['main']
            zone_length = main_zone.end_pos_cm - main_zone.start_pos_cm
            dwell_time = compute_dwell_time(telemetry.conveyor_speed_cm_per_min, zone_length)
            enriched_data['dwell_time_main'] = dwell_time
            
            # Compute baking completeness (simplified - needs historical data)
            zone_temps = [main_zone.avg_metal_temp_c]
            completeness = compute_baking_completeness(zone_temps, [telemetry.timestamp])
            enriched_data['baking_completeness'] = completeness
            
            # Write to Timestream
            write_to_timestream(telemetry, enriched_data)
            
            # Handle anomalies
            if telemetry.alarms:
                publish_anomaly_alert(telemetry, telemetry.alarms)
            
            print(f"Processed telemetry from {telemetry.device_id}, seq={telemetry.seq}")
            
        except Exception as e:
            print(f"Error processing record {record['kinesis']['sequenceNumber']}: {e}")
            batch_item_failures.append({
                'itemIdentifier': record['kinesis']['sequenceNumber']
            })
    
    # Return batch item failures for retry
    return {
        'batchItemFailures': batch_item_failures
    }
