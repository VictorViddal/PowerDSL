#include "policy_runtime.h"
#include "metrics.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/stream_buffer.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/timers.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "driver/i2c.h"
#include "esp_http_client.h"
#include "mqtt_client.h"

#define TAG "smart_factory"

static QueueHandle_t     q_sensors;
static QueueHandle_t     q_events;
static StreamBufferHandle_t sb_frames;
static EventGroupHandle_t eg;
static SemaphoreHandle_t i2c_mutex;
static SemaphoreHandle_t log_mutex;

#define EVT_NET_READY   (1<<0)
#define EVT_CONFIG_OK   (1<<1)
#define EVT_DATA_RDY    (1<<2)

typedef struct { float t,h; uint32_t ts; } sensor_t;
typedef struct { uint32_t code; uint32_t ts; } event_t;

static void hw_read_env(sensor_t* s){
    vTaskDelay(pdMS_TO_TICKS(2));
    policy_tick();
    s->t = 27.5f; s->h = 0.62f; s->ts = xTaskGetTickCount();
}
static void vision_grab_frame(uint8_t* buf, size_t cap, size_t* outn){
    for (volatile int i=0;i<5000;++i) {}
    *outn = cap/2;
}
static void vision_extract_feats(const uint8_t* frame, size_t n, float* out, size_t m){
    // @dfs:event compute_burst
    policy_signal_compute_burst();
    for (volatile int i=0;i<200000;++i) {}
    (void)frame; (void)n; (void)out; (void)m;
}
static void spiffs_write_line(const char* line){
    policy_critical_begin(); /* DFS critical begin */
    for (volatile int i=0;i<30000;++i) {}
    policy_critical_end(); /* DFS critical end */
    (void)line;
}
static void mqtt_publish_json(const char* topic, const char* json){
    // @dfs:event tx_burst
    policy_signal_radio_burst();
    policy_lock_perf_for(2000);
    (void)topic; (void)json;
}
static void http_post_metrics(const char* url, const char* json){
    // @dfs:event tx_burst
    policy_signal_radio_burst();
    policy_lock_perf_for(2000);
    (void)url; (void)json;
}

static void IRAM_ATTR alarm_isr(void){
    BaseType_t hpw = pdFALSE;
    event_t e = { .code = 42, .ts = xTaskGetTickCountFromISR() };
    xQueueSendFromISR(q_events, &e, &hpw);
    if (hpw) portYIELD_FROM_ISR();
}

static void sensor_task(void* arg){
    sensor_t s;
    while (true){
        xSemaphoreTake(i2c_mutex, portMAX_DELAY);
        hw_read_env(&s);
        xSemaphoreGive(i2c_mutex);
        xQueueSend(q_sensors, &s, 0);
        xEventGroupSetBits(eg, EVT_DATA_RDY);
        vTaskDelay(pdMS_TO_TICKS(100));
        policy_tick();
    }
}

static void vision_task(void* arg){
    uint8_t frame[2048];
    float feats[16];
    size_t n = 0;
    while (true){
        vision_grab_frame(frame, sizeof(frame), &n);
        xStreamBufferSend(sb_frames, frame, n, portMAX_DELAY);
        size_t got = xStreamBufferReceive(sb_frames, frame, sizeof(frame), pdMS_TO_TICKS(10));
        if (got > 0){
            vision_extract_feats(frame, got, feats, 16);
        }
        vTaskDelay(pdMS_TO_TICKS(40));
        policy_tick();
    }
}

static void logger_task(void* arg){
    char line[96];
    sensor_t s;
    while (true){
        if (xQueueReceive(q_sensors, &s, portMAX_DELAY)){
            snprintf(line, sizeof(line), "ts=%u T=%.2f H=%.2f", (unsigned)s.ts, s.t, s.h);
            xSemaphoreTake(log_mutex, portMAX_DELAY);
            spiffs_write_line(line);
            xSemaphoreGive(log_mutex);
        }
        vTaskDelay(pdMS_TO_TICKS(5));
        policy_tick();
    }
}

static void uplink_task(void* arg){
    (void)arg;
    xEventGroupWaitBits(eg, EVT_NET_READY|EVT_CONFIG_OK, pdTRUE, pdTRUE, portMAX_DELAY);
    while (true){
        vTaskDelay(pdMS_TO_TICKS(2000));
        policy_tick();
        mqtt_publish_json("factory/metrics", "{\"ok\":true}");
        http_post_metrics("https://api.example/metrics", "{\"batch\":1}");
    }
}

static void supervisor_task(void* arg){
    (void)arg;
    event_t e;
    uint32_t err_count = 0;
    while (true){
        if (xQueueReceive(q_events, &e, pdMS_TO_TICKS(1000))){
            err_count++;
            if (err_count > 3){
                mqtt_publish_json("factory/alerts", "{\"code\":42}");
                err_count = 0;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(200));
        policy_tick();
    }
}

static void periodic_timer_cb(TimerHandle_t t){
    (void)t;
    xEventGroupSetBits(eg, EVT_DATA_RDY);
}

void app_main(void){
    q_sensors = xQueueCreate(64, sizeof(sensor_t));
    q_events  = xQueueCreate(32, sizeof(event_t));
    sb_frames = xStreamBufferCreate(4096, 256);
    eg        = xEventGroupCreate();
    i2c_mutex = xSemaphoreCreateMutex();
    log_mutex = xSemaphoreCreateMutex();

    gpio_config_t io = { .pin_bit_mask = 1ULL<<GPIO_NUM_0, .mode = GPIO_MODE_INPUT, .intr_type = GPIO_INTR_NEGEDGE };
    gpio_config(&io);
    gpio_install_isr_service(0);
    gpio_isr_handler_add(GPIO_NUM_0, alarm_isr, NULL);

    TimerHandle_t tim = xTimerCreate("hb", pdMS_TO_TICKS(5000), pdTRUE, NULL, periodic_timer_cb);
    xTimerStart(tim, 0);

    xEventGroupSetBits(eg, EVT_NET_READY|EVT_CONFIG_OK);

    xTaskCreate(sensor_task,    "sensor", 4096, NULL, 6, NULL);
    xTaskCreate(vision_task,    "vision", 6144, NULL, 7, NULL);
    xTaskCreate(logger_task,    "logger", 4096, NULL, 5, NULL);
    xTaskCreate(uplink_task,    "uplink", 4096, NULL, 5, NULL);
    xTaskCreate(supervisor_task,"superv", 4096, NULL, 4, NULL);
}
