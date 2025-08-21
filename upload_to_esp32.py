#!/usr/bin/env python3
"""
ESP-32 SPIFFS File Uploader
Uploads the ATM web interface HTML file to ESP-32's SPIFFS filesystem
"""

import os
import sys
import subprocess
import argparse

def check_esptool():
    """Check if esptool is available"""
    try:
        subprocess.run(['esptool', '--version'], capture_output=True, check=True)
        return True
    except (subprocess.CalledProcessError, FileNotFoundError):
        return False

def check_esp32fs():
    """Check if esp32fs tool is available"""
    try:
        subprocess.run(['esp32fs'], capture_output=True, check=True)
        return True
    except (subprocess.CalledProcessError, FileNotFoundError):
        return False

def install_esp32fs():
    """Install esp32fs tool if not available"""
    print("Installing esp32fs tool...")
    try:
        subprocess.run(['pip', 'install', 'esp32fs'], check=True)
        print("esp32fs installed successfully!")
        return True
    except subprocess.CalledProcessError:
        print("Failed to install esp32fs. Please install manually:")
        print("pip install esp32fs")
        return False

def create_data_folder():
    """Create data folder structure for ESP-32"""
    if not os.path.exists('data'):
        os.makedirs('data')
    
    # Copy HTML file to data folder
    if os.path.exists('index.html'):
        import shutil
        shutil.copy('index.html', 'data/index.html')
        print("✓ Copied index.html to data folder")
    else:
        print("✗ index.html not found in current directory")
        return False
    
    return True

def upload_to_esp32(port, baud=115200):
    """Upload data folder to ESP-32"""
    print(f"Uploading to ESP-32 on port {port}...")
    
    try:
        cmd = ['esp32fs', '-p', port, '-b', str(baud), 'data']
        subprocess.run(cmd, check=True)
        print("✓ Upload successful!")
        return True
    except subprocess.CalledProcessError as e:
        print(f"✗ Upload failed: {e}")
        return False

def main():
    parser = argparse.ArgumentParser(description='Upload ATM web interface to ESP-32')
    parser.add_argument('port', help='Serial port (e.g., COM3 on Windows, /dev/ttyUSB0 on Linux)')
    parser.add_argument('--baud', type=int, default=115200, help='Baud rate (default: 115200)')
    
    args = parser.parse_args()
    
    print("ESP-32 ATM Web Interface Uploader")
    print("=" * 40)
    
    # Check prerequisites
    if not check_esptool():
        print("✗ esptool not found. Please install it first:")
        print("pip install esptool")
        return 1
    
    if not check_esp32fs():
        print("esp32fs tool not found.")
        if not install_esp32fs():
            return 1
    
    # Create data folder
    if not create_data_folder():
        return 1
    
    # Upload to ESP-32
    if upload_to_esp32(args.port, args.baud):
        print("\n🎉 Upload completed successfully!")
        print(f"Your ATM web interface is now available at: http://{args.port}")
        print("\nNext steps:")
        print("1. Upload the Arduino sketch (esp32_atm.ino) to your ESP-32")
        print("2. Update WiFi credentials in the sketch")
        print("3. Connect your GSM module for OTP functionality")
        print("4. Power on your ESP-32")
        return 0
    else:
        print("\n❌ Upload failed. Please check your connections and try again.")
        return 1

if __name__ == "__main__":
    sys.exit(main())
