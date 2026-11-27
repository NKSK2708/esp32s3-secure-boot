# ESP32-S3 Secure Boot and OTA Firmware Update

## 1. Project Overview

This project implements a modular Secure Boot V2 and HTTPS-based OTA firmware update framework for the ESP32-S3, intended for integration with the V-AUTEX Vehicle Communication Interface (VCI).

**Development environment:**
- ESP32-S3
- ESP-IDF v5.1.2
- C programming
- FreeRTOS
- macOS

## 2. Implemented Features

- Secure Boot V2 with RSA-3072 signatures.
- Signed bootloader and application images.
- Dual-partition OTA firmware updates.
- Chunk-based firmware writing.
- OTA session management.
- Firmware header validation.
- Firmware security version validation.
- Rollback and anti-rollback configuration.
- HTTPS-based firmware downloading.
- TLS certificate verification.
- Wi-Fi connection management.
- SNTP time synchronization.
- Limited network connection retries.
- OTA failure handling and resource cleanup.
- Controlled firmware activation.

## 3. Software Architecture

| Component | Responsibility |
|---|---|
| secure_boot_manager | Secure boot status monitoring |
| ota_manager | Firmware validation, Flash writing, OTA session management and rollback |
| https_ota_transport | Secure firmware downloading |
| network_manager | Wi-Fi connectivity and time synchronization |
| main | Application-level coordination |

## 4. Firmware Update Workflow

1. Receive an authorized firmware update request.
2. Initialize the network manager.
3. Establish Wi-Fi connectivity.
4. Synchronize system time.
5. Establish an HTTPS connection.
6. Validate the server certificate.
7. Download firmware in chunks.
8. Validate firmware header and security version.
9. Write firmware into the inactive OTA partition.
10. Validate the complete firmware image.
11. Select the new boot partition.
12. Wait for a controlled restart.
13. Verify firmware during boot.
14. Perform application health checks.
15. Confirm the firmware or attempt rollback.

Authorization, controlled restart integration and functional health checks require the final VCI application.

## 5. Flash Partition Layout

| Partition | Offset | Size |
|---|---|---|
| Bootloader region | 0x000000 | 64 KiB |
| Partition table | 0x010000 | 4 KiB |
| NVS | 0x011000 | 24 KiB |
| PHY initialization | 0x017000 | 4 KiB |
| OTA metadata | 0x018000 | 8 KiB |
| OTA Slot 0 | 0x020000 | 896 KiB |
| OTA Slot 1 | 0x100000 | 896 KiB |

Verify these values against the current partition table before deployment.

## 6. Build Instructions

1. Install ESP-IDF v5.1.2.
2. Configure the ESP-IDF environment.
3. Securely provision the development signing key locally.
4. Execute `idf.py build`.
5. Verify the generated signed binaries.

## 7. Reusing the Components

Copy the required components into the destination ESP-IDF project's `components` directory.

Add the corresponding component dependencies to the destination application's CMakeLists.txt.

Configure the destination project with compatible secure boot, OTA partition, rollback, anti-rollback and TLS certificate settings.

Integrate the component APIs into the application according to its functional and security requirements.

## 8. Security Considerations

- Never commit private signing keys.
- Never hardcode production network credentials.
- Do not disable TLS certificate verification.
- Only accept firmware from authorized update sources.
- Do not restart during critical vehicle diagnostic operations.
- Review eFuse provisioning before deploying to physical hardware.

## 9. Validation Status

The project has been developed using an offline ESP-IDF development environment.

Offline validation includes compilation, signature verification, firmware tampering tests, security configuration inspection and partition capacity checks. Final test results must be recorded before release.

## 10. Pending Hardware Validation and Integration

- Physical ESP32-S3 testing.
- Secure Boot V2 eFuse provisioning.
- Runtime secure boot enforcement.
- Actual HTTPS OTA transfers.
- Power interruption testing.
- Runtime rollback and anti-rollback testing.
- OTA request authorization.
- Network recovery and concurrency testing.
- VCI-specific functional health checks.
- Production signing key management.
- V-AUTEX application integration.

## 11. Project Status

Software implementation is prepared for further validation and integration. The project is not yet production-ready.