#include "metrics.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"

static int64_t s_last_activity_ms = 0;
static int64_t s_last_radio_ms = 0;
static bool s_evt_tx_burst = false;

static int dummy_latency(void){ return 100; }
static float dummy_cpu_util(void){
  return 0.4f;
}
static int dummy_queue_depth(void){ return 0; }

void metrics_init(void){
  int64_t n = esp_timer_get_time()/1000;
  s_last_activity_ms = n;
  s_last_radio_ms = n;
}

void metrics_read(metrics_t *m){
  int64_t n = esp_timer_get_time()/1000;
  m->latency_ms = dummy_latency();
  m->cpu_util   = dummy_cpu_util();
  m->queue_depth= dummy_queue_depth();
  m->idle_for_ms= (int)(n - s_last_activity_ms);
  m->radio_idle_for_ms = (int)(n - s_last_radio_ms);
  m->radio_event_tx_burst = s_evt_tx_burst;
}

void metrics_note_radio_burst(void){
  s_evt_tx_burst = true;
  s_last_radio_ms = esp_timer_get_time()/1000;
}

void metrics_clear_radio_event(void){
  s_evt_tx_burst = false;
  s_last_activity_ms = esp_timer_get_time()/1000;
}
