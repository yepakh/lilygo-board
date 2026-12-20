#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef int esp_err_t;
enum { ESP_OK = 0, ESP_FAIL = -1, FACTORY_INDEX = -1, TEST_APP_INDEX = -2, INVALID_INDEX = -99 };
enum { RTC_SW_SYS_RESET = 1, RTC_SW_CPU_RESET, DEEPSLEEP_RESET };
typedef struct { uint32_t offset, size; } esp_partition_pos_t;
typedef struct { esp_partition_pos_t factory, test; } bootloader_state_t;
typedef struct { int unused; } esp_image_metadata_t;
struct _reent { int unused; };
extern struct _reent test_reent;
#define _GLOBAL_REENT (&test_reent)

esp_err_t bootloader_init(void);
void __attribute__((noreturn)) bootloader_reset(void);
bool bootloader_utility_load_partition_table(bootloader_state_t*);
int bootloader_common_get_reset_reason(int);
int bootloader_utility_get_selected_boot_partition(const bootloader_state_t*);
void __attribute__((noreturn)) bootloader_utility_load_boot_image(const bootloader_state_t*, int);
esp_err_t bootloader_flash_read(size_t, void*, size_t, bool);
esp_err_t bootloader_flash_write(size_t, void*, size_t, bool);
esp_err_t bootloader_flash_erase_sector(size_t);
bool esp_flash_encryption_enabled(void);
esp_err_t bootloader_load_image(const esp_partition_pos_t*, esp_image_metadata_t*);
