#include "esp_event.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "router.h"
#include "rules.h"

#if !CONFIG_IDF_TARGET_ESP32C3
#error RouterBox Mini requires ESP32-C3
#endif

enum { RETRY = 1, ONLINE };

static void on_wan_event(void *task, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT) {
        router_link_down();
        xTaskNotify(task, RETRY, eSetValueWithOverwrite);
    } else {
        xTaskNotify(task, ONLINE, eSetValueWithOverwrite);
    }
}

void app_main(void)
{
    if (!router_prepare(true)) {
        return;
    }
    esp_netif_t *wan = esp_netif_create_default_wifi_sta();
    TaskHandle_t task = xTaskGetCurrentTaskHandle();
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, on_wan_event, task));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wan_event, task));
    router_start(wan, IP_EVENT_STA_GOT_IP, IP_EVENT_STA_LOST_IP);

    // Back off in the application task so the Wi-Fi event loop stays responsive.
    unsigned backoff = 0;
    for (;;) {
        if (esp_wifi_connect() == ESP_OK) {
            uint32_t event;
            while (xTaskNotifyWait(0, UINT32_MAX, &event, portMAX_DELAY) == pdTRUE &&
                   event == ONLINE) {
                backoff = 0;
            }
        }
        backoff = retry_seconds(backoff);
        vTaskDelay(pdMS_TO_TICKS(1000u * backoff));
    }
}
