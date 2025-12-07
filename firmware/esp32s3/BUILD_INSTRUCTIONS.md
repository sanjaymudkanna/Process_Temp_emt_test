# ESP32-S3 Firmware Build Instructions

## Known Issue: Windows Username with Spaces

**Problem:** ESP-IDF (via PlatformIO) does not support Windows usernames with spaces (e.g., "Kumar Mudkanna").

**Error:** `Error: Detected a whitespace character in project paths.`

## Solutions

### Option 1: Create New Windows User (Recommended for Production)

1. Create a new Windows user without spaces:
   - Username: `kumardev` or `oven_dev`
   - Sign in with the new user
   - Clone repository and build

### Option 2: Use ESP-IDF Installer Directly (Bypass PlatformIO)

1. **Download ESP-IDF:**
   - Visit: https://dl.espressif.com/dl/esp-idf/
   - Download: ESP-IDF v5.1 Offline Installer for Windows
   - Install to: `C:\esp\esp-idf` (no spaces in path)

2. **Set up environment:**
   ```powershell
   cd C:\esp\esp-idf
   .\install.bat esp32s3
   .\export.bat
   ```

3. **Build firmware:**
   ```powershell
   cd E:\Projects_file\Conveyorised_oven_Aws\firmware\esp32s3
   idf.py build
   ```

4. **Flash to device:**
   ```powershell
   idf.py -p COM3 flash monitor
   ```

### Option 3: Use Docker (Cross-Platform Solution)

1. **Build using Docker:**
   ```powershell
   cd E:\Projects_file\Conveyorised_oven_Aws\firmware\esp32s3
   
   docker run --rm -v ${PWD}:/project -w /project espressif/idf:v5.1 idf.py build
   ```

2. **Flash (requires device access):**
   ```powershell
   docker run --rm --device=/dev/ttyUSB0 -v ${PWD}:/project -w /project espressif/idf:v5.1 idf.py -p /dev/ttyUSB0 flash monitor
   ```

### Option 4: Modify Windows Registry (Advanced - Use Caution)

**WARNING:** This modifies Windows system settings. Create system restore point first.

Rename your user profile folder:
1. Create new admin account
2. Sign in as the new admin
3. Rename `C:\Users\Kumar Mudkanna` to `C:\Users\KumarMudkanna`
4. Update registry:
   - `HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows NT\CurrentVersion\ProfileList`
   - Find your user SID
   - Update `ProfileImagePath` to new path

## Current Workaround

Until you implement one of the above solutions, the firmware cannot be built with PlatformIO on your current Windows user account.

## Alternative: Use Simulator

While you resolve the build issue, you can still test the cloud infrastructure using the Python simulator:

```powershell
cd E:\Projects_file\Conveyorised_oven_Aws\simulator
pip install -r requirements.txt
python simulator.py --devices 10
```

## Verify Build Success

After building, you should see:
```
Project build complete. To flash, run:
idf.py -p (PORT) flash
```

Firmware binary location:
- ESP-IDF: `build/oven_firmware.bin`
- PlatformIO: `.pio/build/esp32s3/firmware.bin`
