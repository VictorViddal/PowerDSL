#include "policy_runtime.h"
#include "metrics.h"
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "freertos/semphr.h"

static SemaphoreHandle_t fs_mutex;

static void log_local(const char* line){
    policy_critical_begin(); /* DFS critical begin */
    // escreve em flash (simulado)
    for (volatile int i=0;i<50000;++i) {}
    policy_critical_end(); /* DFS critical end */
    (void)line;
}
static void push_logs(void){
    // @dfs:event tx_burst
    // envia buffer acumulado
policy_signal_radio_burst();
policy_lock_perf_for(2000);
}

// @dfs:tick
static void logger_task(void* arg){
    while (true){
      policy_pm_init();
      metrics_init();
      policy_tick();
        log_local("x=1");
        vTaskDelay(pdMS_TO_TICKS(200));
        policy_tick();
    }
}

// @dfs:tick
static void net_task(void* arg){
    while (true){
      policy_pm_init();
      metrics_init();
      policy_tick();
        vTaskDelay(pdMS_TO_TICKS(5000));
        policy_tick();
        push_logs();
    }
}

void app_main(void){
    fs_mutex = xSemaphoreCreateMutex();
    xTaskCreate(logger_task, "logger", 4096, NULL, 5, NULL);
    xTaskCreate(net_task, "net", 4096, NULL, 6, NULL);
}
