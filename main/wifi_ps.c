#include "wifi_ps.h"
#include "esp_wifi.h"
#include "esp_log.h"

static const char *TAG = "wifi_ps";

void wifi_ps_set_min_modem(bool on){
  esp_err_t err = esp_wifi_set_ps(on ? WIFI_PS_MIN_MODEM : WIFI_PS_NONE);
  if (err != ESP_OK) ESP_LOGW(TAG, "esp_wifi_set_ps: %d", err);
}
