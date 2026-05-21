#pragma once
#include <stdint.h>
#include <stdbool.h>

typedef struct {
  int latency_ms;
  float cpu_util;       // 0..1 (aprox. via idle time)
  int queue_depth;
  int idle_for_ms;
  int radio_idle_for_ms;
  bool radio_event_tx_burst;
} metrics_t;

void metrics_init(void);
void metrics_read(metrics_t *m);
void metrics_note_radio_burst(void);
void metrics_clear_radio_event(void);
