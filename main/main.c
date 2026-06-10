/**
 * @file main.c
 * @brief Aplicación de prueba OTA para ESP32-S3 con soporte de rollback.
 *
 * Al iniciar lee la configuración escrita por la factory app en NVS:
 *   - node_cfg (NVS estándar): id_nodo, tipo, gateway, fecha instalación, URLs.
 *   - mfg_data (partición NVS de manufactura): serial, SKU, hw_rev.
 *   - Info del chip y partición activa.
 *
 * @version 1.0.3
 */

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_mac.h"
#include "nvs_flash.h"
#include "nvs.h"

#define APP_VERSION   "1.0.3"
#define MFG_PARTITION "mfg_data"

static const char *TAG = "OTA_TEST";

static const char *chip_model_name(esp_chip_model_t model)
{
    switch (model) {
        case CHIP_ESP32:   return "ESP32";
        case CHIP_ESP32S2: return "ESP32-S2";
        case CHIP_ESP32S3: return "ESP32-S3";
        case CHIP_ESP32C3: return "ESP32-C3";
        case CHIP_ESP32C2: return "ESP32-C2";
        case CHIP_ESP32C6: return "ESP32-C6";
        case CHIP_ESP32H2: return "ESP32-H2";
        default:           return "Unknown";
    }
}

static void print_banner(void)
{
    ESP_LOGI(TAG, "========================================");
    ESP_LOGI(TAG, "  OTA TEST APP  v%s", APP_VERSION);
    ESP_LOGI(TAG, "  Build: %s %s", __DATE__, __TIME__);
    ESP_LOGI(TAG, "========================================");
}

/* Lee la configuración de identidad guardada por la factory app en NVS. */
static void print_node_cfg(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open("node_cfg", NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "--- node_cfg: namespace vacío (factory no ejecutada aún)");
        return;
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open node_cfg: %s", esp_err_to_name(err));
        return;
    }

    char id_nodo[32]    = "-";
    char id_gateway[32] = "-";
    char fecha_inst[9]  = "-";
    char url_mant[128]  = "-";
    char url_ota[128]   = "-";
    uint8_t id_tipo     = 0;
    size_t len;

    len = sizeof(id_nodo);    nvs_get_str(h, "id_nodo",    id_nodo,    &len);
    len = sizeof(id_gateway); nvs_get_str(h, "id_gateway", id_gateway, &len);
    len = sizeof(fecha_inst); nvs_get_str(h, "fecha_inst", fecha_inst, &len);
    len = sizeof(url_mant);   nvs_get_str(h, "url_mant",   url_mant,   &len);
    len = sizeof(url_ota);    nvs_get_str(h, "url_ota",    url_ota,    &len);
    nvs_get_u8(h, "id_tipo", &id_tipo);
    nvs_close(h);

    const char *tipo_str;
    switch (id_tipo) {
        case 1:  tipo_str = "gateway";  break;
        case 2:  tipo_str = "sensor";   break;
        case 3:  tipo_str = "actuador"; break;
        default: tipo_str = "-";        break;
    }

    /* Convierte DDMMAAAA → DD/MM/AAAA para lectura humana. */
    char fecha_fmt[11] = "-";
    if (strlen(fecha_inst) == 8) {
        snprintf(fecha_fmt, sizeof(fecha_fmt), "%.2s/%.2s/%.4s",
                 fecha_inst, fecha_inst + 2, fecha_inst + 4);
    }

    ESP_LOGI(TAG, "--- Config Nodo -------------------------");
    ESP_LOGI(TAG, "  ID Nodo   : %s", id_nodo);
    ESP_LOGI(TAG, "  Tipo      : %s", tipo_str);
    ESP_LOGI(TAG, "  Gateway   : %s", id_gateway);
    ESP_LOGI(TAG, "  Instalado : %s", fecha_fmt);
    ESP_LOGI(TAG, "  URL mant  : %s", url_mant);
    ESP_LOGI(TAG, "  URL OTA   : %s", url_ota);
}

/* Lee datos de manufactura (serial, SKU, hw_rev) de la partición mfg_data. */
static void print_mfg_data(void)
{
    esp_err_t err = nvs_flash_init_partition(MFG_PARTITION);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "mfg_data no disponible (%s)", esp_err_to_name(err));
        return;
    }

    nvs_handle_t h;
    err = nvs_open_from_partition(MFG_PARTITION, "id", NVS_READONLY, &h);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "mfg_data/id no encontrado: %s", esp_err_to_name(err));
        return;
    }

    char serial[32] = "-";
    char sku[32]    = "-";
    uint8_t hw_rev  = 0xFF;
    size_t len;

    len = sizeof(serial); nvs_get_str(h, "serial", serial, &len);
    len = sizeof(sku);    nvs_get_str(h, "sku",    sku,    &len);
    nvs_get_u8(h, "hw_rev", &hw_rev);
    nvs_close(h);

    ESP_LOGI(TAG, "--- Manufactura (mfg_data) --------------");
    ESP_LOGI(TAG, "  Serial    : %s", serial);
    ESP_LOGI(TAG, "  SKU       : %s", sku);
    ESP_LOGI(TAG, "  HW Rev    : %s%u", hw_rev == 0xFF ? "- " : "", hw_rev == 0xFF ? 0 : hw_rev);
}

static void print_chip_info(void)
{
    esp_chip_info_t chip;
    esp_chip_info(&chip);

    uint32_t flash_size = 0;
    esp_flash_get_size(NULL, &flash_size);

    char mac[20] = "-";
    uint8_t m[6];
    if (esp_read_mac(m, ESP_MAC_WIFI_STA) == ESP_OK) {
        snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
                 m[0], m[1], m[2], m[3], m[4], m[5]);
    }

    ESP_LOGI(TAG, "--- Chip --------------------------------");
    ESP_LOGI(TAG, "  Modelo    : %s", chip_model_name(chip.model));
    ESP_LOGI(TAG, "  Cores     : %d", chip.cores);
    ESP_LOGI(TAG, "  Flash     : %lu MB", flash_size / (1024 * 1024));
    ESP_LOGI(TAG, "  Revision  : %d", chip.revision);
    ESP_LOGI(TAG, "  MAC WiFi  : %s", mac);
}

static void print_partition_info(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *boot    = esp_ota_get_boot_partition();
    bool is_factory = (running &&
                       running->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY);

    ESP_LOGI(TAG, "--- Particion ---------------------------");
    if (running) {
        ESP_LOGI(TAG, "  Activa    : %-10s (0x%08lx, %lu KB)",
                 running->label, running->address, running->size / 1024);
        ESP_LOGI(TAG, "  Tipo      : %s", is_factory ? "FACTORY" : "OTA SLOT");
    }
    if (boot) {
        ESP_LOGI(TAG, "  Boot      : %s", boot->label);
    }
    ESP_LOGI(TAG, "=========================================");
}

static void validate_ota_partition(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    if (!running) {
        ESP_LOGE(TAG, "No se pudo obtener la particion activa");
        return;
    }

    if (running->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY) {
        ESP_LOGW(TAG, "FACTORY activa — rollback no aplica");
        return;
    }

    esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "OTA marcada valida — rollback cancelado");
    } else {
        ESP_LOGE(TAG, "Error marcando OTA valida: %s", esp_err_to_name(err));
    }
}

void app_main(void)
{
    /* NVS init canónico — obligatorio antes de cualquier nvs_open. */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    print_banner();
    print_node_cfg();
    print_mfg_data();
    print_chip_info();
    print_partition_info();
    validate_ota_partition();

    ESP_LOGI(TAG, "App corriendo. Loop cada 5s...");

    uint32_t count = 0;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(5000));
        ESP_LOGI(TAG, "Tick #%lu — OTA test app activa", ++count);
    }
}
