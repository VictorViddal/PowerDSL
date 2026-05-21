policy energy_policy {
  state performance {
    cpu_mhz = 240;
    wifi_power_save = false;
  }

  state balanced {
    cpu_mhz = 160;
    wifi_power_save = true;
  }

  state eco {
    cpu_mhz = 80;
    wifi_power_save = true;
    allow_sleep = true;
  }

  const latency_target_ms = 120;
  const cpu_hi = 0.75;
  const cpu_lo = 0.35;
  const idle_eco_ms = 5000;
  const idle_deep_ms = 30000;
  const deep_wake_ms = 5000;
  const min_dwell_ms = 1500;
  const action_cooldown_ms = 800;

  when cpu_usage > cpu_hi then set_state(performance);
  when idle_time > idle_eco_ms then set_state(eco);
  when tx_burst then lock_performance(2000);
  when compute_burst then lock_performance(1500);
  when critical_begin then critical_begin();
  when critical_end then critical_end();
}
