#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "policy.h"

void policy_pm_init(void);
void policy_tick(void);

void policy_signal_radio_burst(void);
void policy_signal_compute_burst(void);
void policy_lock_perf_for(uint32_t ms);
void policy_critical_begin(void);
void policy_critical_end(void);
policy_state_t policy_current_state(void);
