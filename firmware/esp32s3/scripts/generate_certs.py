#!/usr/bin/env python3
"""
Certificate embedding script for ESP32-S3 firmware build.
Converts PEM certificates to C header files for embedding in firmware.
"""

import os
import sys

def convert_pem_to_c_array(pem_file, var_name):
    """Convert PEM file to C byte array"""
    if not os.path.exists(pem_file):
        print(f"Warning: {pem_file} not found, creating placeholder")
        # Create placeholder certificate
        cert_data = b"-----BEGIN CERTIFICATE-----\nPLACEHOLDER\n-----END CERTIFICATE-----\n"
    else:
        with open(pem_file, 'rb') as f:
            cert_data = f.read()
    
    # Generate C array
    c_array = f"const unsigned char {var_name}[] = {{\n"
    
    for i, byte in enumerate(cert_data):
        if i % 12 == 0:
            c_array += "    "
        c_array += f"0x{byte:02x}, "
        if (i + 1) % 12 == 0:
            c_array += "\n"
    
    c_array += "\n};\n"
    c_array += f"const unsigned int {var_name}_len = {len(cert_data)};\n"
    
    return c_array

def generate_certs_header():
    """Generate certs.h file with embedded certificates"""
    
    # Define certificate paths
    script_dir = os.path.dirname(os.path.abspath(__file__))
    project_dir = os.path.dirname(script_dir)
    certs_dir = os.path.join(project_dir, "main", "certs")
    
    # Create certs directory if it doesn't exist
    os.makedirs(certs_dir, exist_ok=True)
    
    # Certificate files
    cert_files = {
        "device_cert": os.path.join(certs_dir, "device.cert.pem"),
        "device_key": os.path.join(certs_dir, "device.private.key"),
        "root_ca": os.path.join(certs_dir, "AmazonRootCA1.pem")
    }
    
    # Generate header file
    header_content = """/* Auto-generated certificate header file */
#ifndef CERTS_H
#define CERTS_H

#ifdef __cplusplus
extern "C" {
#endif

"""
    
    # Add each certificate
    for var_name, pem_file in cert_files.items():
        header_content += f"/* {os.path.basename(pem_file)} */\n"
        header_content += convert_pem_to_c_array(pem_file, var_name)
        header_content += "\n"
    
    header_content += """
#ifdef __cplusplus
}
#endif

#endif /* CERTS_H */
"""
    
    # Write header file
    header_path = os.path.join(project_dir, "main", "certs", "certs.h")
    with open(header_path, 'w') as f:
        f.write(header_content)
    
    print(f"Generated: {header_path}")
    
    # Create placeholder certificates if they don't exist
    create_placeholder_certs(certs_dir)

def create_placeholder_certs(certs_dir):
    """Create placeholder certificate files for local builds"""
    
    placeholder_cert = """-----BEGIN CERTIFICATE-----
MIICxjCCAa4CCQD1234567890ABMANBgkqhkiG9w0BAQsFADAlMQswCQYDVQQGEwJV
UzEWMBQGA1UEAwwNUExBQ0VIT0xERVIwHhcNMjUwMTAxMDAwMDAwWhcNMjYwMTAx
MDAwMDAwWjAlMQswCQYDVQQGEwJVUzEWMBQGA1UEAwwNUExBQ0VIT0xERVIwggEi
MA0GCSqGSIb3DQEBAQUAA4IBDwAwggEKAoIBAQDZK0123456789012345678901234
5678901234567890123456789012345678901234567890123456789012345678901234
5678901234567890123456789012345678901234567890123456789012345678901234
5678901234567890123456789012345678901234567890123456789012345678901234
567890PLACEHOLDER1234567890123456789012345678901234567890IwIDAQABMA0GC
SqGSIb3DQEBCwUAA4IBAQAPLACEHODLER1234567890123456789012345678901234
5678901234567890123456789012345678901234567890123456789012345678901234
5678901234567890123456789012345678901234567890=
-----END CERTIFICATE-----
"""
    
    placeholder_key = """-----BEGIN RSA PRIVATE KEY-----
MIIEpAIBAAKCAQEA2StPLACEHOLDER1234567890123456789012345678901234567
8901234567890123456789012345678901234567890123456789012345678901234567
8901234567890123456789012345678901234567890123456789012345678901234567
8901234567890123456789012345678901234567890123456789012345678901234567
890PLACEHOLDER1234567890123456789012345678901234567890AgMBAAECggEAPlAC
EHOLDERPRIVATEKEY1234567890123456789012345678901234567890123456789012
-----END RSA PRIVATE KEY-----
"""
    
    amazon_root_ca = """-----BEGIN CERTIFICATE-----
MIIDQTCCAimgAwIBAgITBmyfz5m/jAo54vB4ikPmljZbyjANBgkqhkiG9w0BAQsF
ADA5MQswCQYDVQQGEwJVUzEPMA0GA1UEChMGQW1hem9uMRkwFwYDVQQDExBBbWF6
b24gUm9vdCBDQSAxMB4XDTE1MDUyNjAwMDAwMFoXDTM4MDExNzAwMDAwMFowOTEL
MAkGA1UEBhMCVVMxDzANBgNVBAoTBkFtYXpvbjEZMBcGA1UEAxMQQW1hem9uIFJv
b3QgQ0EgMTCCASIwDQYJKoZIhvcNAQEBBQADggEPADCCAQoCggEBALJ4gHHKeNXj
ca9HgFB0fW7Y14h29Jlo91ghYPl0hAEvrAIthtOgQ3pOsqTQNroBvo3bSMgHFzZM
9O6II8c+6zf1tRn4SWiw3te5djgdYZ6k/oI2peVKVuRF4fn9tBb6dNqcmzU5L/qw
IFAGbHrQgLKm+a/sRxmPUDgH3KKHOVj4utWp+UhnMJbulHheb4mjUcAwhmahRWa6
VOujw5H5SNz/0egwLX0tdHA114gk957EWW67c4cX8jJGKLhD+rcdqsq08p8kDi1L
93FcXmn/6pUCyziKrlA4b9v7LWIbxcceVOF34GfID5yHI9Y/QCB/IIDEgEw+OyQm
jgSubJrIqg0CAwEAAaNCMEAwDwYDVR0TAQH/BAUwAwEB/zAOBgNVHQ8BAf8EBAMC
AYYwHQYDVR0OBBYEFIQYzIU07LwMlJQuCFmcx7IQTgoIMA0GCSqGSIb3DQEBCwUA
A4IBAQCY8jdaQZChGsV2USggNiMOruYou6r4lK5IpDB/G/wkjUu0yKGX9rbxenDI
U5PMCCjjmCXPI6T53iHTfIUJrU6adTrCC2qJeHZERxhlbI1Bjjt/msv0tadQ1wUs
N+gDS63pYaACbvXy8MWy7Vu33PqUXHeeE6V/Uq2V8viTO96LXFvKWlJbYK8U90vv
o/ufQJVtMVT8QtPHRh8jrdkPSHCa2XV4cdFyQzR1bldZwgJcJmApzyMZFo6IQ6XU
5MsI+yMRQ+hDKXJioaldXgjUkK642M4UwtBV8ob2xJNDd2ZhwLnoQdeXeGADbkpy
rqXRfboQnoZsG4q5WTP468SQvvG5
-----END CERTIFICATE-----
"""
    
    cert_files = {
        "device.cert.pem": placeholder_cert,
        "device.private.key": placeholder_key,
        "AmazonRootCA1.pem": amazon_root_ca
    }
    
    for filename, content in cert_files.items():
        filepath = os.path.join(certs_dir, filename)
        if not os.path.exists(filepath):
            with open(filepath, 'w') as f:
                f.write(content)
            print(f"Created placeholder: {filepath}")

if __name__ == "__main__":
    print("Generating certificate header file...")
    try:
        generate_certs_header()
        print("Certificate generation completed successfully!")
        sys.exit(0)
    except Exception as e:
        print(f"Error generating certificates: {e}")
        sys.exit(1)
