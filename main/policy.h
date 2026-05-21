#pragma once
#include <stdbool.h>
#include <stdint.h>

#define POLICY_MAX_MHZ 240
#define POLICY_MIN_MHZ 80

typedef enum {
  POLICY_PERFORMANCE = 0,
  POLICY_BALANCED    = 1,
  POLICY_ECO         = 2
} policy_state_t;

typedef struct {
  int mhz;
  bool modem_sleep_on;
  bool allow_sleep;
} policy_state_cfg_t;

typedef struct {
  int LAT_TARGET;            // ms
  float CPU_HI;              // 0..1
  float CPU_LO;              // 0..1
  int IDLE_ECO_MS;           // ms
  int IDLE_DEEP_MS;          // ms
  int DEEP_WAKE_MS;          // ms
  int MIN_DWELL_MS;          // ms
  int ACTION_COOLDOWN_MS;    // ms
} policy_consts_t;

#include "policy_generated.h"
