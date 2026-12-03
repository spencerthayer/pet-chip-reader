#pragma once

/* A build targets one SDK. Worker enum values are not a runtime capability probe. */
#ifdef PET_FIRMWARE_UNLEASHED
#define PET_FIRMWARE_CARRIER_HZ 134200u
#define PET_FIRMWARE_STRATEGY_NAME "Firmware 134.2k"
#define PET_FIRMWARE_DIAGNOSTIC_NAME "Firmware 134200"
#define PET_BUILD_SDK "Unleashed unlshd-095 API 88.26"
#define PET_FIRMWARE_SCAN_HELP "Unleashed Animals (134.2kHz)"
#else
#define PET_FIRMWARE_CARRIER_HZ 125000u
#define PET_FIRMWARE_STRATEGY_NAME "Firmware 125k"
#define PET_FIRMWARE_DIAGNOSTIC_NAME "Firmware 125000"
#define PET_BUILD_SDK "Momentum mntm-012 API 87.1"
#define PET_FIRMWARE_SCAN_HELP "Momentum ASK (125kHz)"
#endif
