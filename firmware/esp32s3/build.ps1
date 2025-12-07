# Build script for ESP32-S3 firmware
# Fixes whitespace issue in user profile path

# Get script directory and change to it
$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $ScriptDir

# Set ESP-IDF tools path to avoid whitespace in C:\Users\Kumar Mudkanna
$env:IDF_TOOLS_PATH = "C:\esp-tools"

Write-Host "Building ESP32-S3 firmware..." -ForegroundColor Cyan
Write-Host "Project directory: $ScriptDir" -ForegroundColor Yellow
Write-Host "ESP-IDF tools path: $env:IDF_TOOLS_PATH" -ForegroundColor Yellow

# Build the project
pio run

if ($LASTEXITCODE -eq 0) {
    Write-Host "`nBuild completed successfully!" -ForegroundColor Green
    Write-Host "Firmware binary: .pio\build\esp32s3\firmware.bin" -ForegroundColor Green
} else {
    Write-Host "`nBuild failed. Check errors above." -ForegroundColor Red
}
