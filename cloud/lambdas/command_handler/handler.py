"""
AWS Lambda - Command Handler
Sends C2D commands via AWS IoT Jobs and Device Shadow updates
"""

import json
import boto3
import os
from typing import Dict, Any
from pydantic import BaseModel

iot_client = boto3.client('iot')
iot_data_client = boto3.client('iot-data')

class ConveyorCommand(BaseModel):
    """Conveyor control command"""
    action: str  # 'start', 'stop', 'set_speed'
    speed_cm_per_min: float = None

class OTACommand(BaseModel):
    """OTA update command"""
    firmware_url: str
    version: str
    target_devices: list

def update_device_shadow(device_id: str, desired_state: Dict[str, Any]):
    """Update Device Shadow desired state"""
    
    shadow_update = {
        'state': {
            'desired': desired_state
        }
    }
    
    response = iot_data_client.update_thing_shadow(
        thingName=device_id,
        payload=json.dumps(shadow_update).encode('utf-8')
    )
    
    return json.loads(response['payload'].read())

def create_ota_job(job_id: str, targets: list, firmware_url: str, version: str):
    """Create AWS IoT Job for OTA update"""
    
    job_document = {
        'operation': 'firmware_update',
        'firmwareUrl': firmware_url,
        'version': version,
        'verify': True
    }
    
    response = iot_client.create_job(
        jobId=job_id,
        targets=[f'arn:aws:iot:{os.environ["AWS_REGION"]}:{os.environ["AWS_ACCOUNT_ID"]}:thing/{t}' for t in targets],
        document=json.dumps(job_document),
        description=f'Firmware update to version {version}',
        targetSelection='SNAPSHOT',
        jobExecutionsRolloutConfig={
            'maximumPerMinute': 10,  # Staged rollout
            'exponentialRate': {
                'baseRatePerMinute': 5,
                'incrementFactor': 2.0,
                'rateIncreaseCriteria': {
                    'numberOfNotifiedThings': 10,
                    'numberOfSucceededThings': 5
                }
            }
        },
        abortConfig={
            'criteriaList': [
                {
                    'failureType': 'FAILED',
                    'action': 'CANCEL',
                    'thresholdPercentage': 10.0,
                    'minNumberOfExecutedThings': 10
                }
            ]
        },
        timeoutConfig={
            'inProgressTimeoutInMinutes': 60
        }
    )
    
    return response

def lambda_handler(event, context):
    """
    Lambda handler for C2D commands
    """
    
    command_type = event.get('command_type')
    device_id = event.get('device_id')
    
    if command_type == 'conveyor_control':
        cmd = ConveyorCommand(**event['payload'])
        
        desired_state = {}
        if cmd.action == 'set_speed':
            desired_state['conveyorSpeedLimit'] = cmd.speed_cm_per_min
        
        response = update_device_shadow(device_id, desired_state)
        return {
            'statusCode': 200,
            'body': json.dumps({'message': 'Shadow updated', 'response': response})
        }
    
    elif command_type == 'ota_update':
        cmd = OTACommand(**event['payload'])
        
        job_id = f"ota-{cmd.version}-{context.request_id[:8]}"
        response = create_ota_job(job_id, cmd.target_devices, cmd.firmware_url, cmd.version)
        
        return {
            'statusCode': 200,
            'body': json.dumps({'message': 'OTA job created', 'jobId': job_id, 'jobArn': response['jobArn']})
        }
    
    elif command_type == 'update_config':
        desired_state = event['payload']
        response = update_device_shadow(device_id, desired_state)
        
        return {
            'statusCode': 200,
            'body': json.dumps({'message': 'Config updated', 'response': response})
        }
    
    else:
        return {
            'statusCode': 400,
            'body': json.dumps({'error': 'Unknown command type'})
        }
