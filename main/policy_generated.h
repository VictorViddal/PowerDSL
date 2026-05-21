#pragma once
// Generated from policies/energy_policy.dsl. Do not edit manually.

static const policy_consts_t g_policy_consts = {
  .LAT_TARGET = 120,
  .CPU_HI = 0.75f,
  .CPU_LO = 0.35f,
  .IDLE_ECO_MS = 5000,
  .IDLE_DEEP_MS = 30000,
  .DEEP_WAKE_MS = 5000,
  .MIN_DWELL_MS = 1500,
  .ACTION_COOLDOWN_MS = 800
};

static const policy_state_cfg_t g_policy_states[] = {
  [POLICY_PERFORMANCE] = { .mhz = 240, .modem_sleep_on = false, .allow_sleep = false },
  [POLICY_BALANCED]    = { .mhz = 160, .modem_sleep_on = true,  .allow_sleep = false },
  [POLICY_ECO]         = { .mhz = 80,  .modem_sleep_on = true,  .allow_sleep = true  }
};
