#include "rb30_resources.h"
#include <stdatomic.h>
#include "esp_heap_caps.h"
#include "esp_spi_flash_counters.h"
#include "freertos/FreeRTOS.h"
#include "rb27.h"

static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
static rb30_load_t load;
static rb30_flash_t flash;
static atomic_bool light;

bool rb30_light(void) { return atomic_load(&light); }

void rb30_resources_tick(void)
{
    const unsigned caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
    const size_t available=heap_caps_get_free_size(caps);
    const size_t largest=heap_caps_get_largest_free_block(caps);
#if CONFIG_SPI_FLASH_ENABLE_COUNTERS
    const esp_flash_counters_t *c=esp_flash_get_counters();
#endif
    portENTER_CRITICAL(&lock);
#if CONFIG_SPI_FLASH_ENABLE_COUNTERS
    rb30_record_flash(&flash,c->write.count,c->write.bytes,c->erase.count,c->erase.bytes);
#endif
    const bool next=rb30_pressure(&load,available,largest);
    portEXIT_CRITICAL(&lock);
    if (atomic_exchange(&light,next)!=next)
        rb27_record_notice(next?"Low RAM: reduced dashboard":"RAM recovered: full dashboard");
}

void rb30_resources_status(cJSON *root)
{
    portENTER_CRITICAL(&lock);
    rb30_flash_t f=flash;
    unsigned count=load.transitions;
    portEXIT_CRITICAL(&lock);
    cJSON_AddBoolToObject(root,"lightMode",rb30_light());
    cJSON_AddNumberToObject(root,"lightCount",count);
#if CONFIG_SPI_FLASH_ENABLE_COUNTERS
    cJSON *stats=cJSON_AddObjectToObject(root,"flashOps");
    if (stats) {
        cJSON_AddNumberToObject(stats,"writes",f.writes);
        cJSON_AddNumberToObject(stats,"bytes",f.bytes);
        cJSON_AddNumberToObject(stats,"erases",f.erases);
        cJSON_AddNumberToObject(stats,"erased",f.erased);
    }
#else
    (void)f;
#endif
}
