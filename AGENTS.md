# AGENTS.md

V OS work-alike in C for the **ClockworkPi PicoCalc** upgraded with a **Pimoroni Pico Plus 2 W** (RP2350B, 16 MB Flash, 8 MB QMI PSRAM, CYW43439 Wi-Fi/BT), plus an SDL2 desktop simulator.

## Build commands (WSL2 `Ubuntu-22.04`)

- **Host unit tests:** `./build_tests.sh` -> `./build-tests/vos_tests`
- **Simulator:** `./build_sim.sh` -> `./build-sim/vos_sim`
- **PicoCalc RP2350 `.uf2`:** `./build_picocalc.sh` -> `build-picocalc/vos_picocalc.uf2`

## Agent skills

### Issue tracker

Issues and specs are tracked in GitHub Issues for `neusse/vos-clone` via the `gh` CLI. See `docs/agents/issue-tracker.md`.

### Triage labels

Uses the five default canonical triage labels (`needs-triage`, `needs-info`, `ready-for-agent`, `ready-for-human`, `wontfix`). See `docs/agents/triage-labels.md`.

### Domain docs

Single-context repo (`GLOSSARY.md` and `docs/adr/` at the repo root, created lazily). See `docs/agents/domain.md`.
