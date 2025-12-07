#!/usr/bin/env python3
"""
IoT Simulator for Conveyorized Baking Oven
Simulates N devices publishing telemetry to AWS IoT Core via MQTT over TLS
"""

import argparse
import json
import random
import time
import signal
import sys
from datetime import datetime, timezone
from threading import Thread, Event
from typing import List, Dict
import ssl
import paho.mqtt.client as mqtt
from prometheus_client import start_http_server, Counter, Gauge, Histogram

# Prometheus metrics
telemetry_published = Counter('oven_telemetry_published_total', 'Total telemetry messages published', ['device_id'])
connection_errors = Counter('oven_connection_errors_total', 'Connection errors', ['device_id'])
current_temp_gauge = Gauge('oven_current_temp_celsius', 'Current temperature', ['device_id', 'zone'])
publish_duration = Histogram('oven_publish_duration_seconds', 'Time to publish message')

# Global shutdown event
shutdown_event = Event()

class OvenDevice:
    """Simulates a single conveyorized oven device"""
    
    def __init__(self, device_id: str, iot_endpoint: str, cert_path: str, 
                 key_path: str, ca_path: str, interval: int = 5,
                 anomaly_rate: float = 0.01, speed_profile: str = 'constant'):
        self.device_id = device_id
        self.iot_endpoint = iot_endpoint
        self.cert_path = cert_path
        self.key_path = key_path
        self.ca_path = ca_path
        self.interval = interval
        self.anomaly_rate = anomaly_rate
        self.speed_profile = speed_profile
        
        self.seq = 0
        self.mqtt_client = None
        self.connected = False
        
        # Operational state
        self.conveyor_speed = 60.0  # cm/min
        self.preheat_temp = 110.0
        self.main_temp = 180.0
        self.cooling_temp = 75.0
        self.gas_flow = 12.4
        self.burner_on = True
        self.flame_ok = True
        
    def on_connect(self, client, userdata, flags, rc):
        """MQTT connect callback"""
        if rc == 0:
            self.connected = True
            print(f"[{self.device_id}] Connected to AWS IoT Core")
        else:
            print(f"[{self.device_id}] Connection failed with code {rc}")
            connection_errors.labels(device_id=self.device_id).inc()
    
    def on_disconnect(self, client, userdata, rc):
        """MQTT disconnect callback"""
        self.connected = False
        print(f"[{self.device_id}] Disconnected (rc={rc})")
    
    def on_publish(self, client, userdata, mid):
        """MQTT publish callback"""
        print(f"[{self.device_id}] Message {mid} published")
    
    def connect(self):
        """Establish MQTT connection to AWS IoT Core"""
        self.mqtt_client = mqtt.Client(client_id=self.device_id)
        self.mqtt_client.on_connect = self.on_connect
        self.mqtt_client.on_disconnect = self.on_disconnect
        self.mqtt_client.on_publish = self.on_publish
        
        # Configure TLS
        self.mqtt_client.tls_set(
            ca_certs=self.ca_path,
            certfile=self.cert_path,
            keyfile=self.key_path,
            cert_reqs=ssl.CERT_REQUIRED,
            tls_version=ssl.PROTOCOL_TLSv1_2,
            ciphers=None
        )
        
        try:
            self.mqtt_client.connect(self.iot_endpoint, 8883, 60)
            self.mqtt_client.loop_start()
        except Exception as e:
            print(f"[{self.device_id}] Connection error: {e}")
            connection_errors.labels(device_id=self.device_id).inc()
    
    def disconnect(self):
        """Disconnect from AWS IoT Core"""
        if self.mqtt_client:
            self.mqtt_client.loop_stop()
            self.mqtt_client.disconnect()
    
    def update_state(self):
        """Update device operational state based on profile"""
        
        # Update conveyor speed based on profile
        if self.speed_profile == 'constant':
            self.conveyor_speed = 60.0 + random.uniform(-2, 2)
        elif self.speed_profile == 'variable':
            self.conveyor_speed = 60.0 + 20 * (0.5 - random.random())
        elif self.speed_profile == 'burst':
            if random.random() < 0.1:
                self.conveyor_speed = random.uniform(80, 120)
            else:
                self.conveyor_speed = 60.0
        
        # Temperature variations
        self.preheat_temp = 110.0 + random.uniform(-5, 5)
        self.main_temp = 180.0 + random.uniform(-5, 5)
        self.cooling_temp = 75.0 + random.uniform(-5, 5)
        
        # Gas flow varies with burner
        self.gas_flow = 12.4 + random.uniform(-1, 1) if self.burner_on else 0.0
        
        # Simulate anomalies
        if random.random() < self.anomaly_rate:
            anomaly_type = random.choice(['overheat', 'flame_loss', 'conveyor_stall', 'gas_leak'])
            
            if anomaly_type == 'overheat':
                self.main_temp = random.uniform(220, 250)
            elif anomaly_type == 'flame_loss':
                self.flame_ok = False
                self.burner_on = False
            elif anomaly_type == 'conveyor_stall':
                self.conveyor_speed = random.uniform(0, 10)
            elif anomaly_type == 'gas_leak':
                pass  # Would set gas_leak_ppm high
    
    def generate_telemetry(self) -> Dict:
        """Generate telemetry JSON"""
        
        self.seq += 1
        
        telemetry = {
            "device_id": self.device_id,
            "timestamp": datetime.now(timezone.utc).isoformat(),
            "seq": self.seq,
            "firmware": "v1.2.0",
            "conveyor_speed_cm_per_min": round(self.conveyor_speed, 1),
            "zones": {
                "preheat": {
                    "start_pos_cm": 0,
                    "end_pos_cm": 300,
                    "avg_metal_temp_c": round(self.preheat_temp, 1),
                    "ir_surface_c": round(self.preheat_temp + 5, 1)
                },
                "main": {
                    "start_pos_cm": 300,
                    "end_pos_cm": 1500,
                    "avg_metal_temp_c": round(self.main_temp, 1),
                    "ir_surface_c": round(self.main_temp + 5, 1)
                },
                "cooling": {
                    "start_pos_cm": 1500,
                    "end_pos_cm": 1800,
                    "avg_metal_temp_c": round(self.cooling_temp, 1),
                    "ir_surface_c": round(self.cooling_temp - 5, 1)
                }
            },
            "gas_flow_lpm": round(self.gas_flow, 1),
            "burner_status": "on" if self.burner_on else "off",
            "flame_ok": self.flame_ok,
            "alarms": [],
            "schema_version": "1.0"
        }
        
        # Add alarms
        if self.main_temp > 220:
            telemetry["alarms"].append("MAIN_OVERHEAT")
        if not self.flame_ok:
            telemetry["alarms"].append("FLAME_LOSS")
        if self.conveyor_speed < 10:
            telemetry["alarms"].append("CONVEYOR_STALL")
        
        return telemetry
    
    def publish_telemetry(self):
        """Publish telemetry to AWS IoT Core"""
        
        if not self.connected:
            print(f"[{self.device_id}] Not connected, skipping publish")
            return
        
        telemetry = self.generate_telemetry()
        topic = f"dt/oven/{self.device_id}/telemetry"
        payload = json.dumps(telemetry)
        
        start_time = time.time()
        result = self.mqtt_client.publish(topic, payload, qos=1)
        duration = time.time() - start_time
        
        if result.rc == mqtt.MQTT_ERR_SUCCESS:
            telemetry_published.labels(device_id=self.device_id).inc()
            publish_duration.observe(duration)
            
            # Update Prometheus gauges
            current_temp_gauge.labels(device_id=self.device_id, zone='preheat').set(self.preheat_temp)
            current_temp_gauge.labels(device_id=self.device_id, zone='main').set(self.main_temp)
            current_temp_gauge.labels(device_id=self.device_id, zone='cooling').set(self.cooling_temp)
        else:
            print(f"[{self.device_id}] Publish failed: {result.rc}")
    
    def run(self):
        """Main device loop"""
        
        self.connect()
        
        # Wait for connection
        timeout = 10
        while not self.connected and timeout > 0:
            time.sleep(0.5)
            timeout -= 0.5
        
        if not self.connected:
            print(f"[{self.device_id}] Failed to connect, exiting")
            return
        
        while not shutdown_event.is_set():
            self.update_state()
            self.publish_telemetry()
            time.sleep(self.interval)
        
        self.disconnect()
        print(f"[{self.device_id}] Shutdown complete")

def signal_handler(sig, frame):
    """Handle shutdown signal"""
    print("\nShutdown signal received, stopping devices...")
    shutdown_event.set()

def main():
    parser = argparse.ArgumentParser(description='IoT Simulator for Conveyorized Ovens')
    parser.add_argument('--devices', type=int, default=10, help='Number of devices to simulate')
    parser.add_argument('--interval', type=int, default=5, help='Telemetry interval in seconds')
    parser.add_argument('--iot-endpoint', required=True, help='AWS IoT endpoint')
    parser.add_argument('--cert-dir', default='./certs', help='Directory containing device certificates')
    parser.add_argument('--ca-cert', default='./certs/AmazonRootCA1.pem', help='CA certificate path')
    parser.add_argument('--anomaly-rate', type=float, default=0.01, help='Anomaly rate (0.0-1.0)')
    parser.add_argument('--speed-profile', choices=['constant', 'variable', 'burst'], 
                        default='constant', help='Conveyor speed profile')
    parser.add_argument('--metrics-port', type=int, default=8000, help='Prometheus metrics port')
    
    args = parser.parse_args()
    
    # Start Prometheus metrics server
    start_http_server(args.metrics_port)
    print(f"Prometheus metrics available at http://localhost:{args.metrics_port}/metrics")
    
    # Setup signal handler
    signal.signal(signal.SIGINT, signal_handler)
    signal.signal(signal.SIGTERM, signal_handler)
    
    # Create and start device threads
    devices = []
    threads = []
    
    for i in range(args.devices):
        device_id = f"oven-{i+1:03d}"
        cert_path = f"{args.cert_dir}/{device_id}.cert.pem"
        key_path = f"{args.cert_dir}/{device_id}.private.key"
        
        device = OvenDevice(
            device_id=device_id,
            iot_endpoint=args.iot_endpoint,
            cert_path=cert_path,
            key_path=key_path,
            ca_path=args.ca_cert,
            interval=args.interval,
            anomaly_rate=args.anomaly_rate,
            speed_profile=args.speed_profile
        )
        
        devices.append(device)
        
        thread = Thread(target=device.run, daemon=True)
        thread.start()
        threads.append(thread)
        
        # Stagger device starts
        time.sleep(0.1)
    
    print(f"\nStarted {args.devices} oven devices")
    print(f"Publishing telemetry every {args.interval} seconds")
    print(f"Anomaly rate: {args.anomaly_rate * 100}%")
    print(f"Speed profile: {args.speed_profile}")
    print("\nPress Ctrl+C to stop\n")
    
    # Wait for threads
    for thread in threads:
        thread.join()
    
    print("All devices stopped")

if __name__ == '__main__':
    main()
