#include "policy_runtime.h"
#include "metrics.h"
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Exemplo de app sem DVFS: uma task que lê, processa e transmite periodicamente.
void read_sensor(void){ /* ... */ }
void preprocess(void){ /* ... */ }
void http_post(const char* payload){ /* ... TX real aqui ... */ }

void worker_task(void *arg){
  // @dfs:tick
  while (true) {
    policy_pm_init();
    metrics_init();
    policy_tick();
    read_sensor();
    preprocess();

    // @dfs:event tx_burst
    policy_signal_radio_burst();
    policy_lock_perf_for(2000);
    http_post("payload");   // ponto de TX (qualquer nome funciona)

    vTaskDelay(pdMS_TO_TICKS(200));
    policy_tick();
  }
}

void app_main(void){
  xTaskCreate(worker_task, "worker", 4096, NULL, 5, NULL);
}
