#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef enum {FuriHalBusTIM1, FuriHalBusTIM2} FuriHalBus;
typedef void (*FuriHalRfidReadCaptureCallback)(bool, uint32_t, void*);
extern uint32_t SystemCoreClock;
bool furi_hal_bus_is_enabled(FuriHalBus bus);
void furi_hal_rfid_tim_read_start(float hz, float duty);
void furi_hal_rfid_tim_read_stop(void);
void furi_hal_rfid_pins_reset(void);
void furi_hal_rfid_tim_read_capture_start(FuriHalRfidReadCaptureCallback callback, void* context);
void furi_hal_rfid_tim_read_capture_stop(void);
void furi_hal_power_insomnia_enter(void);
void furi_hal_power_insomnia_exit(void);
