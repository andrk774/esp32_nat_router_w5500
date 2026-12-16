typedef struct {char version[32];} esp_app_desc_t;
static esp_app_desc_t desc={"2.5.0-rc1"};
static inline const esp_app_desc_t *esp_app_get_description(void){return &desc;}
