#include "policy_runtime.h"
#include "metrics.h"
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"

static EventGroupHandle_t eg;
#define EVT_ADV_WINDOW (1<<0)

static void sense(void){ /* leitura leve */ }
static void ble_adv_once(void){ /* adv curto */ }  // @dvfs:event tx_burst

// @dfs:tick
static void sense_task(void* arg){
    while (true){
      policy_pm_init();
      metrics_init();
      policy_tick();
        sense();
        vTaskDelay(pdMS_TO_TICKS(100));
        policy_tick();
    }
}

// @dfs:tick
static void adv_task(void* arg){
    while (true){
      policy_pm_init();
      metrics_init();
      policy_tick();
        // janela de advertising a cada 2s
        vTaskDelay(pdMS_TO_TICKS(2000));
        policy_tick();
        ble_adv_once();
        ble_adv_once();
        ble_adv_once();
    }
}

void app_main(void){
    eg = xEventGroupCreate();
    xTaskCreate(sense_task, "sense", 4096, NULL, 4, NULL);
    xTaskCreate(adv_task, "adv", 4096, NULL, 5, NULL);
}
