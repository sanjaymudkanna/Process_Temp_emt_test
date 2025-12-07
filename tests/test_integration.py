#!/usr/bin/env python3
"""
Integration tests for Oven IoT solution
"""

import pytest
import json
import time
import boto3
from datetime import datetime

# AWS clients
timestream_query = boto3.client('timestream-query')
iot_data = boto3.client('iot-data')

TIMESTREAM_DB = "oven_iot_telemetry_db"
TIMESTREAM_TABLE = "telemetry_raw"
TEST_DEVICE_ID = "oven-test-001"

@pytest.fixture
def sample_telemetry():
    """Sample telemetry message"""
    return {
        "device_id": TEST_DEVICE_ID,
        "timestamp": datetime.utcnow().isoformat() + "Z",
        "seq": 1,
        "firmware": "v1.2.0",
        "conveyor_speed_cm_per_min": 60.0,
        "zones": {
            "preheat": {"start_pos_cm": 0, "end_pos_cm": 300, "avg_metal_temp_c": 110.5, "ir_surface_c": 115.2},
            "main": {"start_pos_cm": 300, "end_pos_cm": 1500, "avg_metal_temp_c": 180.3, "ir_surface_c": 185.1},
            "cooling": {"start_pos_cm": 1500, "end_pos_cm": 1800, "avg_metal_temp_c": 75.0, "ir_surface_c": 70.2}
        },
        "gas_flow_lpm": 12.4,
        "burner_status": "on",
        "flame_ok": True,
        "alarms": [],
        "schema_version": "1.0"
    }

def test_telemetry_validation(sample_telemetry):
    """Test telemetry schema validation"""
    from cloud.lambdas.telemetry_processor.handler import TelemetryMessage
    
    # Should validate successfully
    msg = TelemetryMessage(**sample_telemetry)
    assert msg.device_id == TEST_DEVICE_ID
    assert msg.conveyor_speed_cm_per_min == 60.0

def test_dwell_time_calculation():
    """Test dwell time calculation"""
    from cloud.lambdas.telemetry_processor.handler import compute_dwell_time
    
    # 1200 cm zone at 60 cm/min = 20 minutes = 1200 seconds
    dwell = compute_dwell_time(60.0, 1200.0)
    assert abs(dwell - 1200.0) < 0.1

def test_shadow_update():
    """Test Device Shadow update"""
    desired_state = {
        "state": {
            "desired": {
                "telemetryInterval": 10000
            }
        }
    }
    
    response = iot_data.update_thing_shadow(
        thingName=TEST_DEVICE_ID,
        payload=json.dumps(desired_state)
    )
    
    assert response['ResponseMetadata']['HTTPStatusCode'] == 200

@pytest.mark.slow
def test_e2e_telemetry_flow(sample_telemetry):
    """End-to-end test: publish telemetry → Lambda → Timestream"""
    
    # Publish to IoT topic
    topic = f"dt/oven/{TEST_DEVICE_ID}/telemetry"
    iot_data.publish(
        topic=topic,
        qos=1,
        payload=json.dumps(sample_telemetry)
    )
    
    # Wait for processing
    time.sleep(10)
    
    # Query Timestream to verify data was written
    query = f"""
    SELECT device_id, measure_name, measure_value::double as value
    FROM "{TIMESTREAM_DB}"."{TIMESTREAM_TABLE}"
    WHERE device_id = '{TEST_DEVICE_ID}'
    AND time > ago(1m)
    LIMIT 10
    """
    
    response = timestream_query.query(QueryString=query)
    
    assert len(response['Rows']) > 0
    print(f"Found {len(response['Rows'])} records in Timestream")

if __name__ == '__main__':
    pytest.main([__file__, '-v'])
