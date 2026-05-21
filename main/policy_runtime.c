#include "policy_runtime.h"
#include "metrics.h"
#include "wifi_ps.h"
#include "esp_pm.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "esp_timer.h"

static const char *TAG = "policy";
static esp_pm_lock_handle_t s_lock_max = NULL;

static policy_state_t s_state = POLICY_BALANCED;
static int64_t s_last_switch_ms = 0;
static int64_t s_perf_lock_until_ms = 0;
static int64_t s_cooldown_until_ms = 0;
static uint32_t s_critical_depth = 0;

static inline int64_t now_ms(void){
  return esp_timer_get_time() / 1000;
}

void policy_pm_init(void){
  esp_pm_config_esp32_t cfg = {
    .max_freq_mhz = POLICY_MAX_MHZ,
    .min_freq_mhz = POLICY_MIN_MHZ,
    .light_sleep_enable = true
  };
  ESP_ERROR_CHECK(esp_pm_configure(&cfg));
  ESP_ERROR_CHECK(esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "perf", &s_lock_max));
  wifi_ps_set_min_modem(g_policy_states[POLICY_BALANCED].modem_sleep_on);
}

static void apply_state(policy_state_t st){
  const policy_state_cfg_t *c = &g_policy_states[st];

  if (st == POLICY_PERFORMANCE || s_critical_depth > 0 || now_ms() < s_perf_lock_until_ms) {
    if (s_lock_max) esp_pm_lock_acquire(s_lock_max);
  } else {
    if (s_lock_max) esp_pm_lock_release(s_lock_max);
  }

  wifi_ps_set_min_modem(c->modem_sleep_on);
  ESP_LOGI(TAG, "applied state=%d mhz=%d wifi_ps=%d sleep=%d", st, c->mhz,
           c->modem_sleep_on, c->allow_sleep);
}

static void enter_deep_if_needed(const metrics_t *m){
  const policy_state_cfg_t *c = &g_policy_states[s_state];
  if (!c->allow_sleep || s_critical_depth > 0) return;

  if (m->idle_for_ms >= g_policy_consts.IDLE_DEEP_MS &&
      m->radio_idle_for_ms >= g_policy_consts.IDLE_DEEP_MS) {
    ESP_LOGI(TAG, "Entering deep sleep");
    esp_sleep_enable_timer_wakeup((uint64_t) g_policy_consts.DEEP_WAKE_MS * 1000ULL);
    esp_deep_sleep_start();
  }
}

void policy_signal_radio_burst(void){
  metrics_note_radio_burst();
}

void policy_signal_compute_burst(void){
  policy_lock_perf_for(1500);
}

void policy_lock_perf_for(uint32_t ms){
  int64_t n = now_ms();
  s_perf_lock_until_ms = n + ms;
  s_cooldown_until_ms = n + g_policy_consts.ACTION_COOLDOWN_MS + ms;
  apply_state(POLICY_PERFORMANCE);
}

void policy_critical_begin(void){
  s_critical_depth++;
  policy_lock_perf_for(60000);
}

void policy_critical_end(void){
  if (s_critical_depth > 0) s_critical_depth--;
  if (s_critical_depth == 0) {
    s_perf_lock_until_ms = now_ms();
    s_cooldown_until_ms = now_ms() + g_policy_consts.ACTION_COOLDOWN_MS;
  }
}

static void set_state(policy_state_t ns){
  if (ns == s_state) return;
  int64_t n = now_ms();
  if ((n - s_last_switch_ms) < g_policy_consts.MIN_DWELL_MS) return;
  if (s_critical_depth > 0 && ns != POLICY_PERFORMANCE) return;

  ESP_LOGI(TAG, "state %d -> %d", s_state, ns);
  s_state = ns;
  s_last_switch_ms = n;
  apply_state(ns);
}

void policy_tick(void){
  metrics_t m; metrics_read(&m);
  int64_t n = now_ms();
  bool perf_locked = (n < s_perf_lock_until_ms) || s_critical_depth > 0;
  bool in_cooldown = (n < s_cooldown_until_ms);

  if (m.radio_event_tx_burst) {
    set_state(POLICY_PERFORMANCE);
    policy_lock_perf_for(2000);
    metrics_clear_radio_event();
    return;
  }

  if (perf_locked) {
    set_state(POLICY_PERFORMANCE);
    return;
  }

  if (!in_cooldown &&
      (m.latency_ms > g_policy_consts.LAT_TARGET || m.cpu_util >= g_policy_consts.CPU_HI || m.queue_depth > 0)) {
    set_state(POLICY_PERFORMANCE);
    return;
  }

  if (!in_cooldown &&
      m.cpu_util < g_policy_consts.CPU_LO &&
      m.queue_depth == 0 &&
      m.idle_for_ms >= g_policy_consts.IDLE_ECO_MS) {
    set_state(POLICY_ECO);
    enter_deep_if_needed(&m);
    return;
  }

  if (!in_cooldown && s_state != POLICY_BALANCED) {
    set_state(POLICY_BALANCED);
  }
}

policy_state_t policy_current_state(void){ return s_state; }
