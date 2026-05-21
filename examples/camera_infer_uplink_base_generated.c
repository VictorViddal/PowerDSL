#include "policy_runtime.h"
#include "metrics.h"
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"

// mock camera/infer/tx
static StreamBufferHandle_t sb_frames;
static SemaphoreHandle_t i2c_mutex;

static size_t camera_read(uint8_t* buf, size_t cap){
    policy_critical_begin(); /* DFS critical begin */
    // simula leitura I2C/CSI: região que não deve dormir
    for (volatile int i=0;i<10000;++i) {}
    policy_critical_end(); /* DFS critical end */
    (void)buf; return cap/2;
}
static void extract_feats(const uint8_t* frame, size_t n, float* out, size_t m){
    // @dfs:event compute_burst
    policy_signal_compute_burst();
    for (volatile int i=0;i<100000;++i) {}
    (void)frame; (void)n; (void)out; (void)m;
}
static void net_publish(const char* topic, const char* payload){
    // @dfs:event tx_burst
    policy_signal_radio_burst();
    policy_lock_perf_for(2000);
    (void)topic; (void)payload;
}

// @dfs:tick
static void camera_task(void* arg){
    uint8_t frame[1024];
    while (true){
      policy_pm_init();
      metrics_init();
      policy_tick();
        xSemaphoreTake(i2c_mutex, portMAX_DELAY);
        size_t n = camera_read(frame, sizeof(frame));
        xSemaphoreGive(i2c_mutex);
        xStreamBufferSend(sb_frames, frame, n, portMAX_DELAY);
        vTaskDelay(pdMS_TO_TICKS(40));
        policy_tick();
    }
}

// @dfs:tick
static void inference_task(void* arg){
    uint8_t frame[1024];
    float feats[16];
    while (true){
      policy_pm_init();
      metrics_init();
      policy_tick();
        size_t n = xStreamBufferReceive(sb_frames, frame, sizeof(frame), portMAX_DELAY);
        if (n > 0){
            extract_feats(frame, n, feats, 16);
        }
    }
}

static void uplink_task(void* arg){
    while (true){
        // batching fictício a cada 1s
        vTaskDelay(pdMS_TO_TICKS(1000));
        policy_tick();
        net_publish("vision/feats", "{...}");
    }
}

void app_main(void){
    i2c_mutex = xSemaphoreCreateMutex();
    sb_frames = xStreamBufferCreate(2048, 256);
    xTaskCreate(camera_task, "cam", 4096, NULL, 6, NULL);
    xTaskCreate(inference_task, "infer", 4096, NULL, 7, NULL);
    xTaskCreate(uplink_task, "uplink", 4096, NULL, 5, NULL);
}
