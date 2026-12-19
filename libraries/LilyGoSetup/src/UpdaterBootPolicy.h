#pragma once
#include <stdint.h>
#ifndef __cplusplus
#include <stdbool.h>
#endif

// ESP32-S3 RTC slow memory's final word. The updater writes it immediately
// before software reset; the bootloader consumes it before starting any app.
// Compatible apps must leave this word unused.
#define LILYGO_BOOT_TICKET_ADDRESS 0x50001FFCUL
#define LILYGO_BOOT_TICKET_MAGIC 0x4C474254UL

static inline bool lilygoBootInstalledApp(bool deepSleep, bool softwareReset, uint32_t ticket) {
  return deepSleep || (softwareReset && ticket == LILYGO_BOOT_TICKET_MAGIC);
}

