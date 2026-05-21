#include "policy_runtime.h"
#include "metrics.h"

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"
#include "driver/gpio.h"

// Pipeline: sensor_task -> compute_task -> tx_task
// Recursos
static QueueHandle_t q_raw, q_feats;
static EventGroupHandle_t evg;
#define EVT_NET_READY (1<<0)
#define EVT_DATA_RDY  (1<<1)

typedef struct { float s1, s2; uint32_t ts; } sample_t;
typedef struct { float f1, f2, f3; uint32_t ts; } feats_t;

// Mock I/O
static void read_hw(sample_t* s){ s->s1 = 1.0f; s->s2 = 2.0f; s->ts = xTaskGetTickCount(); }
static void feats(const sample_t* in, feats_t* out){ out->f1=in->s1*0.5f; out->f2=in->s2*0.25f; out->f3=in->s1+in->s2; out->ts=in->ts; }
static void mqtt_publish(const char* topic, const void* data, size_t len){ (void)topic;(void)data;(void)len; /* TX real aqui */ }

// @dfs:tick (sensor roda a cada 50ms)
static void sensor_task(void* arg){
    while (true) {
      policy_pm_init();
      metrics_init();
      policy_tick();
        sample_t s;
        read_hw(&s);
        xQueueSend(q_raw, &s, 0);
        xEventGroupSetBits(evg, EVT_DATA_RDY);
        vTaskDelay(pdMS_TO_TICKS(50));
        policy_tick();
    }
}

// @dfs:tick (compute roda quando houver dado)
static void compute_task(void* arg){
    sample_t s;
    feats_t f;
    while (true) {
      policy_pm_init();
      metrics_init();
      policy_tick();
        if (xQueueReceive(q_raw, &s, portMAX_DELAY)){
            // @dfs:event compute_burst
            policy_signal_compute_burst();
            feats(&s, &f);
            xQueueSend(q_feats, &f, 0);
        }
    }
}

// @dfs:tick (tx roda a cada 200ms OU quando rede ficar pronta)
static void tx_task(void* arg){
    feats_t f;
    while (true) {
      policy_pm_init();
      metrics_init();
      policy_tick();
        EventBits_t bits = xEventGroupWaitBits(evg, EVT_NET_READY|EVT_DATA_RDY, pdTRUE, pdFALSE, pdMS_TO_TICKS(200));
        if (bits & EVT_DATA_RDY){
            while (xQueueReceive(q_feats, &f, 0)){
                char payload[96];
                snprintf(payload, sizeof(payload), "{\"f1\":%.3f,\"f2\":%.3f,\"f3\":%.3f,\"ts\":%u}", f.f1,f.f2,f.f3,(unsigned)f.ts);
                // @dfs:event tx_burst
                policy_signal_radio_burst();
                policy_lock_perf_for(2000);
                mqtt_publish("topic/data", payload, strlen(payload));
            }
        }
        vTaskDelay(pdMS_TO_TICKS(10));
        policy_tick();
    }
}

// Simula ISR de rede que libera EVT_NET_READY
static void net_isr(void){
    BaseType_t hpw = pdFALSE;
    xEventGroupSetBitsFromISR(evg, EVT_NET_READY, &hpw);
    if (hpw) portYIELD_FROM_ISR();
}

void app_main(void){
    q_raw = xQueueCreate(32, sizeof(sample_t));
    q_feats = xQueueCreate(32, sizeof(feats_t));
    evg = xEventGroupCreate();
    xTaskCreate(sensor_task, "sensor", 4096, NULL, 5, NULL);
    xTaskCreate(compute_task, "compute", 4096, NULL, 6, NULL);
    xTaskCreate(tx_task, "tx", 4096, NULL, 7, NULL);
    // simular rede pronta após init...
}
