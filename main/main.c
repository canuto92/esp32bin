#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_chip_info.h"
#include "esp_flash.h"

#define APP_VERSION "1.0.0"

static const char *TAG = "OTA_TEST";

static void print_banner(void)
{
    ESP_LOGI(TAG, "========================================");
    ESP_LOGI(TAG, "  OTA TEST APP  v%s", APP_VERSION);
    ESP_LOGI(TAG, "  Build: %s %s", __DATE__, __TIME__);
    ESP_LOGI(TAG, "========================================");
}

static void print_partition_info(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running) {
        ESP_LOGI(TAG, "Corriendo desde: %s (offset 0x%08lx, size %lu KB)",
                 running->label, running->address, running->size / 1024);
    }

    const esp_partition_t *boot = esp_ota_get_boot_partition();
    if (boot) {
        ESP_LOGI(TAG, "Boot partition: %s", boot->label);
    }
}

static void validate_ota_partition(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (!running) {
        ESP_LOGE(TAG, "No se pudo obtener la particion activa");
        return;
    }

    if (running->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY) {
        ESP_LOGW(TAG, "Corriendo desde FACTORY — no se llama mark_valid");
        return;
    }

    esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "OTA marcada como valida — rollback cancelado");
    } else {
        ESP_LOGE(TAG, "Error marcando OTA valida: %s", esp_err_to_name(err));
    }
}

static void print_chip_info(void)
{
    esp_chip_info_t chip;
    esp_chip_info(&chip);

    uint32_t flash_size = 0;
    esp_flash_get_size(NULL, &flash_size);

    ESP_LOGI(TAG, "Chip: cores=%d, flash=%lu MB, revision=%d",
             chip.cores, flash_size / (1024 * 1024), chip.revision);
}

void app_main(void)
{
    print_banner();
    print_chip_info();
    print_partition_info();
    validate_ota_partition();

    ESP_LOGI(TAG, "App corriendo. Loop cada 10s...");

    uint32_t count = 0;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(10000));
        ESP_LOGI(TAG, "Tick #%lu — OTA test app activa", ++count);
    }
}
