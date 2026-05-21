#include "policy_runtime.h"
#include "metrics.h"

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "freertos/semphr.h"
#include "esp_http_client.h"
#include "mqtt_client.h"

static SemaphoreHandle_t ota_mutex;

static void download_metrics(void){
    // @dfs:event tx_burst
    policy_signal_radio_burst();
    policy_lock_perf_for(2000);
    esp_http_client_handle_t c = NULL; /* http client perform */
    // ...
}

static void publish_heartbeat(void){
    // @dfs:event tx_burst
    // qualquer lib: mqtt_client_publish(...)
policy_signal_radio_burst();
policy_lock_perf_for(2000);
}

static void heavy_local_inference(void){
    policy_critical_begin(); /* DFS critical begin */
    // @dfs:event compute_burst
    // simulate compute-heavy
    policy_signal_compute_burst();
    for (volatile int i=0; i<1000000; ++i) {}
    policy_critical_end(); /* DFS critical end */
}

static void periodic_timer_cb(TimerHandle_t t){
    /* DFS auto event: tx_burst */
    policy_signal_radio_burst();
    policy_lock_perf_for(2000);
    publish_heartbeat();
}

static void svc_task(void* arg){
    TimerHandle_t tim = xTimerCreate("hb", pdMS_TO_TICKS(5000), pdTRUE, NULL, periodic_timer_cb);
    xTimerStart(tim, 0);
    while (true){
        download_metrics();
        /* DFS auto event: compute_burst */
        policy_signal_compute_burst();
        heavy_local_inference();
        vTaskDelay(pdMS_TO_TICKS(1000));
        policy_tick();
    }
}

static void ota_task(void* arg){
    while (true){
        if (xSemaphoreTake(ota_mutex, pdMS_TO_TICKS(10000))){
            policy_critical_begin(); /* DFS critical begin */
            // sessão OTA (não pode dormir nem baixar clock)
            // ... escreve flash ...
            policy_critical_end(); /* DFS critical end */
            xSemaphoreGive(ota_mutex);
        }
        vTaskDelay(pdMS_TO_TICKS(10000));
        policy_tick();
    }
}

void app_main(void){
    ota_mutex = xSemaphoreCreateMutex();
    xTaskCreate(svc_task, "svc", 6144, NULL, 5, NULL);
    xTaskCreate(ota_task, "ota", 8192, NULL, 7, NULL);
}
