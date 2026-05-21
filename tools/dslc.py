#!/usr/bin/env python3
"""
PowerDSL compiler/instrumenter.

Pipeline implemented here:
  policy.dsl -> lexical/syntax validation -> semantic validation -> policy_generated.h
  C/FreeRTOS template + anchors/heuristics -> instrumented C source
"""
from __future__ import annotations

import dataclasses
import pathlib
import re
import sys
from typing import Dict, List, Tuple

ROOT = pathlib.Path(__file__).resolve().parents[1]
DEFAULT_POLICY = ROOT / "policies" / "energy_policy.dsl"
GENERATED_HEADER = ROOT / "main" / "policy_generated.h"

VALID_STATES = {"performance": "POLICY_PERFORMANCE", "balanced": "POLICY_BALANCED", "eco": "POLICY_ECO"}
VALID_METRICS = {"cpu_usage", "idle_time", "latency", "queue_size", "radio_idle_time"}
VALID_EVENTS = {"tx_burst", "compute_burst", "critical_begin", "critical_end"}
VALID_ACTIONS = {"set_state", "lock_performance", "critical_begin", "critical_end"}

TX_PATTERNS = ("mqtt_", "publish", "http_post", "esp_http_client_perform", "send", "transmit")
COMPUTE_PATTERNS = ("fft", "dsp_", "inference", "neural", "matmul", "aes_", "lz4")

@dataclasses.dataclass
class StateDef:
    name: str
    cpu_mhz: int = 160
    wifi_power_save: bool = True
    allow_sleep: bool = False

@dataclasses.dataclass
class Rule:
    condition: str
    action: str
    line: int

@dataclasses.dataclass
class Policy:
    name: str
    consts: Dict[str, float]
    states: Dict[str, StateDef]
    rules: List[Rule]

class DSLError(Exception):
    pass

def strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    text = re.sub(r"//.*", "", text)
    return text

def parse_bool(value: str) -> bool:
    if value.lower() == "true":
        return True
    if value.lower() == "false":
        return False
    raise DSLError(f"expected boolean value, got {value!r}")

def find_matching_brace(text: str, start: int) -> int:
    depth = 0
    for i in range(start, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return i
    raise DSLError("missing closing '}' for policy block")

def line_of(text: str, index: int) -> int:
    return text[:index].count("\n") + 1

def parse_policy(path: pathlib.Path) -> Policy:
    raw = path.read_text(encoding="utf-8")
    text = strip_comments(raw)
    m = re.search(r"\bpolicy\s+([A-Za-z_][A-Za-z0-9_]*)\s*\{", text)
    if not m:
        raise DSLError("syntax error: expected 'policy <identifier> { ... }'")

    name = m.group(1)
    start = m.end() - 1
    end = find_matching_brace(text, start)
    body = text[start + 1:end]

    states: Dict[str, StateDef] = {}
    consts: Dict[str, float] = {}
    rules: List[Rule] = []

    # Parse and remove state blocks first.
    state_block_re = re.compile(r"\bstate\s+([A-Za-z_][A-Za-z0-9_]*)\s*\{(.*?)\}", re.S)
    for sm in state_block_re.finditer(body):
        sname = sm.group(1)
        if sname not in VALID_STATES:
            raise DSLError(f"semantic error: unknown state '{sname}'")
        block = sm.group(2)
        st = StateDef(name=sname)
        for stmt in [x.strip() for x in block.split(";") if x.strip()]:
            if "=" not in stmt:
                raise DSLError(f"syntax error in state '{sname}': expected assignment ending with ';'")
            key, value = [x.strip() for x in stmt.split("=", 1)]
            if key == "cpu_mhz":
                st.cpu_mhz = int(float(value))
            elif key == "wifi_power_save":
                st.wifi_power_save = parse_bool(value)
            elif key == "allow_sleep":
                st.allow_sleep = parse_bool(value)
            else:
                raise DSLError(f"semantic error: unknown state property '{key}'")
        states[sname] = st

    body_wo_states = state_block_re.sub("", body)

    # Parse consts and rules statement by statement.
    offset = start + 1
    for stmt_match in re.finditer(r"([^;]+);", body_wo_states):
        stmt = stmt_match.group(1).strip()
        if not stmt:
            continue
        ln = line_of(raw, offset + stmt_match.start())
        if stmt.startswith("const "):
            cm = re.match(r"const\s+([A-Za-z_][A-Za-z0-9_]*)\s*=\s*([0-9]+(?:\.[0-9]+)?)$", stmt)
            if not cm:
                raise DSLError(f"syntax error line {ln}: malformed const declaration")
            consts[cm.group(1)] = float(cm.group(2))
        elif stmt.startswith("when "):
            rm = re.match(r"when\s+(.+?)\s+then\s+([A-Za-z_][A-Za-z0-9_]*\s*\(.*\))$", stmt)
            if not rm:
                raise DSLError(f"syntax error line {ln}: malformed rule, expected 'when <condition> then <action>();'")
            rules.append(Rule(rm.group(1).strip(), rm.group(2).strip(), ln))
        else:
            raise DSLError(f"syntax error line {ln}: unexpected statement '{stmt}'")

    # Syntax sanity: check for text not consumed by const/rule regex (besides whitespace).
    leftovers = re.sub(r"([^;]+);", "", body_wo_states).strip()
    if leftovers:
        raise DSLError(f"syntax error: statement without ';' or unsupported construct near {leftovers[:40]!r}")

    policy = Policy(name=name, consts=consts, states=states, rules=rules)
    validate_semantics(policy)
    return policy

def condition_symbols(condition: str) -> List[str]:
    return re.findall(r"\b[A-Za-z_][A-Za-z0-9_]*\b", condition)

def validate_semantics(policy: Policy) -> None:
    for required in ("performance", "balanced", "eco"):
        if required not in policy.states:
            raise DSLError(f"semantic error: missing required state '{required}'")

    for rule in policy.rules:
        symbols = condition_symbols(rule.condition)
        if not symbols:
            raise DSLError(f"semantic error line {rule.line}: empty condition")

        for sym in symbols:
            if sym in {"and", "or", "not", "true", "false"}:
                continue
            if sym not in VALID_METRICS and sym not in VALID_EVENTS and sym not in policy.consts:
                raise DSLError(f"semantic error line {rule.line}: unknown metric/event/const '{sym}'")

        am = re.match(r"([A-Za-z_][A-Za-z0-9_]*)\s*\((.*)\)$", rule.action)
        if not am:
            raise DSLError(f"semantic error line {rule.line}: malformed action '{rule.action}'")
        action, args = am.group(1), am.group(2).strip()
        if action not in VALID_ACTIONS:
            raise DSLError(f"semantic error line {rule.line}: unsupported action '{action}'")
        if action == "set_state":
            if args not in VALID_STATES:
                raise DSLError(f"semantic error line {rule.line}: unknown target state '{args}'")
        if action == "lock_performance":
            if not re.fullmatch(r"[0-9]+", args):
                raise DSLError(f"semantic error line {rule.line}: lock_performance requires milliseconds as integer")

def int_const(policy: Policy, name: str, default: int) -> int:
    return int(policy.consts.get(name, default))

def float_const(policy: Policy, name: str, default: float) -> float:
    return float(policy.consts.get(name, default))

def generate_policy_header(policy: Policy, out: pathlib.Path = GENERATED_HEADER) -> None:
    st = policy.states
    content = f'''#pragma once
// Generated from policies/energy_policy.dsl. Do not edit manually.

static const policy_consts_t g_policy_consts = {{
  .LAT_TARGET = {int_const(policy, "latency_target_ms", 120)},
  .CPU_HI = {float_const(policy, "cpu_hi", 0.75):.6g}f,
  .CPU_LO = {float_const(policy, "cpu_lo", 0.35):.6g}f,
  .IDLE_ECO_MS = {int_const(policy, "idle_eco_ms", 5000)},
  .IDLE_DEEP_MS = {int_const(policy, "idle_deep_ms", 30000)},
  .DEEP_WAKE_MS = {int_const(policy, "deep_wake_ms", 5000)},
  .MIN_DWELL_MS = {int_const(policy, "min_dwell_ms", 1500)},
  .ACTION_COOLDOWN_MS = {int_const(policy, "action_cooldown_ms", 800)}
}};

static const policy_state_cfg_t g_policy_states[] = {{
  [POLICY_PERFORMANCE] = {{ .mhz = {st['performance'].cpu_mhz}, .modem_sleep_on = {str(st['performance'].wifi_power_save).lower()}, .allow_sleep = {str(st['performance'].allow_sleep).lower()} }},
  [POLICY_BALANCED]    = {{ .mhz = {st['balanced'].cpu_mhz}, .modem_sleep_on = {str(st['balanced'].wifi_power_save).lower()},  .allow_sleep = {str(st['balanced'].allow_sleep).lower()} }},
  [POLICY_ECO]         = {{ .mhz = {st['eco'].cpu_mhz},  .modem_sleep_on = {str(st['eco'].wifi_power_save).lower()},  .allow_sleep = {str(st['eco'].allow_sleep).lower()}  }}
}};
'''
    out.write_text(content, encoding="utf-8")

def add_includes(src: str) -> str:
    includes = ['"policy_runtime.h"', '"metrics.h"']
    for inc in reversed(includes):
        line = f"#include {inc}"
        if line not in src:
            src = line + "\n" + src
    return src

def is_probably_function_definition(line: str) -> bool:
    s = line.strip()
    return ("{" in s) and ")" in s and not s.startswith(("if", "while", "for", "switch"))

def line_has_call(line: str, patterns: Tuple[str, ...]) -> bool:
    s = line.strip()
    if not s or s.startswith(("//", "#")) or is_probably_function_definition(s):
        return False
    return any(re.search(rf"\b{re.escape(p)}[A-Za-z0-9_]*\s*\(", s) if p.endswith("_") else re.search(rf"\b[A-Za-z0-9_]*{re.escape(p)}[A-Za-z0-9_]*\s*\(", s) for p in patterns)

def instrument_c(src: str) -> str:
    src = add_includes(src)
    out: List[str] = []
    pending_event: str | None = None
    pending_tick = False

    for line in src.splitlines():
        stripped = line.strip()
        explicit_event_inserted = False
        indent = re.match(r"\s*", line).group(0)

        if re.match(r"//\s*@(?:dvfs|dfs):tick", stripped):
            out.append(line.replace("@dvfs:", "@dfs:"))
            pending_tick = True
            continue

        ev = re.match(r"//\s*@(?:dvfs|dfs):event\s+(\w+)", stripped)
        if ev:
            out.append(line.replace("@dvfs:", "@dfs:"))
            pending_event = ev.group(1)
            continue

        crit = re.match(r"//\s*@(?:dvfs|dfs):critical\s+(begin|end)", stripped)
        if crit:
            if crit.group(1) == "begin":
                out.append(indent + "policy_critical_begin(); /* DFS critical begin */")
            else:
                out.append(indent + "policy_critical_end(); /* DFS critical end */")
            continue

        # Insert tick right after task loop opening.
        out.append(line)
        if pending_tick and re.search(r"\b(while\s*\(\s*true\s*\)|for\s*\(\s*;\s*;\s*\))\s*\{", line):
            out.append(indent + "  policy_pm_init();")
            out.append(indent + "  metrics_init();")
            out.append(indent + "  policy_tick();")
            pending_tick = False
            continue

        # Explicit event anchor applies before the next executable line.
        if pending_event and stripped and not stripped.startswith("//"):
            insertion_index = len(out) - 1
            if pending_event == "tx_burst":
                snippets = ["policy_signal_radio_burst();", "policy_lock_perf_for(2000);"]
            elif pending_event == "compute_burst":
                snippets = ["policy_signal_compute_burst();"]
            else:
                snippets = []
            for snip in reversed(snippets):
                out.insert(insertion_index, indent + snip)
            pending_event = None
            explicit_event_inserted = True

        # Automatic heuristic instrumentation.
        if (not explicit_event_inserted) and line_has_call(line, TX_PATTERNS) and "policy_signal_radio_burst" not in line:
            # Insert before the call line. Since line already appended, move insertion before it.
            call_line = out.pop()
            out.append(indent + "/* DFS auto event: tx_burst */")
            out.append(indent + "policy_signal_radio_burst();")
            out.append(indent + "policy_lock_perf_for(2000);")
            out.append(call_line)
        elif (not explicit_event_inserted) and line_has_call(line, COMPUTE_PATTERNS) and "policy_signal_compute_burst" not in line:
            call_line = out.pop()
            out.append(indent + "/* DFS auto event: compute_burst */")
            out.append(indent + "policy_signal_compute_burst();")
            out.append(call_line)

        if "vTaskDelay" in line and "policy_tick" not in line:
            out.append(indent + "policy_tick();")

    return "\n".join(out) + "\n"

def main() -> None:
    if len(sys.argv) == 4:
        policy_path = pathlib.Path(sys.argv[1])
        input_path = pathlib.Path(sys.argv[2])
        output_path = pathlib.Path(sys.argv[3])
    elif len(sys.argv) == 3:
        policy_path = DEFAULT_POLICY
        input_path = pathlib.Path(sys.argv[1])
        output_path = pathlib.Path(sys.argv[2])
    else:
        print("usage: dslc.py [policy.dsl] <input.c.in> <output.c>")
        sys.exit(1)

    try:
        policy = parse_policy(policy_path)
        generate_policy_header(policy)
        src = input_path.read_text(encoding="utf-8")
        output_path.write_text(instrument_c(src), encoding="utf-8")
        print(f"Policy parsed: {policy.name}")
        print(f"Generated policy header: {GENERATED_HEADER}")
        print(f"Generated instrumented source: {output_path}")
    except DSLError as exc:
        print(f"PowerDSL error: {exc}", file=sys.stderr)
        sys.exit(2)

if __name__ == "__main__":
    main()
