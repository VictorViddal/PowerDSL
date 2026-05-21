# PowerDSL / EdgeDFS prototype

This version aligns the prototype with the proposed DSL pipeline:

```text
policy.dsl -> lexical/syntax checks -> semantic validation -> generated policy C header -> C/FreeRTOS instrumentation
```

## Main files

- `policies/energy_policy.dsl`: declarative energy policy.
- `tools/dslc.py`: DSL parser, semantic validator, policy header generator, and C/FreeRTOS instrumenter.
- `main/policy.h`: shared policy types.
- `main/policy_generated.h`: generated policy constants and states.
- `main/policy_runtime.*`: lightweight runtime for DFS, Wi-Fi power-save, sleep, performance locks, and critical sections.

## Usage

Generate an instrumented file using the DSL:

```bash
python3 tools/dslc.py policies/energy_policy.dsl main/app_base.c.in main/app_generated.c
```

Backward-compatible mode is also available:

```bash
python3 tools/dslc.py main/app_base.c.in main/app_generated.c
```

In this case, `policies/energy_policy.dsl` is used automatically when present.
