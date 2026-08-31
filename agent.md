# Project Environment and Research Guide

## Scope and repository boundary

This file governs the complete `CAN/` workspace. The Git repository root is the
parent `MPLABXProjects/` directory, so limit Git operations to `CAN/` unless the
user explicitly includes sibling projects.

Maintain only two Markdown files in this workspace: `README.md` and `agent.md`.
All project-authored prose, comments, filenames, and policy rules must be in
English. An imported source workbook may retain original-language cell values
when preserving the source verbatim is necessary for auditability.

## Workspace purpose

The tracked project is an educational vehicle-state and CAN-frame visualization
for the PIC32CM3204GV00048. It is not a physical CAN node. The program presents
illustrative values over UART and OLED; it does not serialize, transmit,
acknowledge, receive, or error-handle physical CAN frames.

The top-level `paper/` path is reserved for a separate private research
workspace and is ignored by Git. No `paper/` directory or research artifact was
present in the 2026-07-14 audit. Do not reconstruct historical inventories from
memory or describe absent drafts, figures, workbooks, or measurements as
current. If files are supplied later, inventory them before making claims and
do not upload or publish them without explicit user approval.

## Tracked versus private/generated content

Track and review:

- `README.md` and `agent.md`;
- `.gitignore`;
- `.cursor/rules/*.mdc`;
- hand-written firmware under `src/`;
- host-side control tooling under `tools/`;
- MCC-generated source/configuration needed to reproduce the firmware;
- MPLAB X project metadata required for a command-line build.

Do not track:

- `/paper/` private manuscripts, workbooks, figures, scripts, or research data;
- MPLAB `build/`, `dist/`, and `debug/` outputs;
- `nbproject/private/` workstation state and MCC autosaves;
- compiler objects, dependency files, ELF/HEX/MAP artifacts;
- Python caches and virtual environments;
- LaTeX auxiliary files;
- OS/editor metadata, temporary files, local environment files, dependency
  caches, or `node_modules/`.

The project-local `.gitignore` encodes these categories. Do not force-add an
ignored paper or generated artifact unless the user explicitly requests a
reviewed publication/release workflow.

## Cursor rule inventory

The complete tracked Cursor policy set is:

| Rule | Applies to | Purpose |
|---|---|---|
| `.cursor/rules/karpathy_rule.mdc` | Entire workspace | Minimal changes, evidence discipline, verification, and safe handoff |
| `.cursor/rules/latex-inst.mdc` | `paper/**/*.tex` | Research integrity, authorship, evidence, citations, scientific prose, and LaTeX checks |
| `.cursor/rules/microchip-can-paper-workflow.mdc` | `paper/**/*` | Private paper layout, firmware/hardware truth, figures, scripts, and submission readiness |
| `.cursor/rules/swt-citation-policy.mdc` | SWT workbook, paper TeX, and SWT summaries | Workbook preservation, relevance-only citation selection, and retraction checks |

When rules conflict, apply this order:

1. User instructions and current official venue/institutional requirements.
2. Law, ethics, consent, privacy, and data-use restrictions.
3. Research integrity and evidence truth.
4. Repository-specific workflow conventions.
5. Style preferences.

No rule authorizes fabricated claims, citation manipulation, detector evasion,
or upload of the ignored paper workspace.

## Research-integrity baseline

- Never fabricate citations, results, measurements, uncertainty, hashes,
  captures, author metadata, affiliations, approvals, funding, conflicts, or
  publication status.
- Cite only sources that directly support the nearby claim and whose metadata
  and current status have been verified.
- Distinguish analytic, simulated, hardware-in-the-loop, and measured evidence.
- Treat current or foundational literature according to relevance; do not use
  arbitrary publication-year or citation-count quotas.
- Do not alter prose, figure style, helper names, or bibliography order to evade
  AI, plagiarism, common-authorship, or citation-integrity checks.
- Follow and disclose AI assistance according to the target venue's current
  policy before submission.
- Treat ignored local sibling manuscripts as private drafts, not independent
  peer-reviewed evidence.

## Private paper workspace

Current layout:

```text
paper/
  _etc/
    scopus-sci-wearable-device-related-Y26Q2.xlsx
  can_fd_throughput_and_arbitration_evaluation/
  real_time_vehicle_telemetry_display/
  software_can_protocol_simulator_on_pic32cm/
```

Each manuscript folder currently contains:

- `main.tex`;
- `figures/*.png`;
- `scripts/*.py` and `scripts/*.json`;
- `swt-citation-summary.txt`.

Do not recreate nested Markdown README, manifest, review, or pin-map files. If
new research metadata is needed, use TXT, TSV, CSV, JSON, script comments, or a
LaTeX table so the two-Markdown-file constraint remains true.

All research paths now begin with `paper/`. The legacy nested paper location
beneath the MPLAB project must not appear in manuscript claims, scripts, or
data-availability statements.

Because `/paper/` is ignored, a manuscript must not claim those private files
are in a public repository. Public release requires a separate destination,
explicit approval, and review for privacy, rights, licenses, secrets, author
metadata, and evidence completeness.

## SWT workbook baseline

The private workbook was inspected read-only on 2026-07-05 with the bundled
spreadsheet tooling. Verified facts:

- sheets: `SWT` and `retraction`;
- 32 candidate DOI values;
- 10 retracted DOI values;
- policy rules 4--7 in `SWT!A35:A38`;
- no authoritative rule 3 stored in the workbook.

The workbook states a maximum of three same-journal citations per article. It
does not require exactly three. Use zero to three only when each citation is
substantively relevant. Never reorder the bibliography to manipulate citation
indices.

All nine SWT DOI occurrences across the three current drafts were present on
the candidate sheet and absent from the retraction sheet at the time of the
audit. That check does not establish topical relevance. Review each citation
against the claim before submission, especially because several cited titles
appear only weakly related to CAN engineering.

Use the live `retraction` sheet as the local exclusion source and verify current
publication status from an authoritative external source when a citation task
or submission review requires it.

## Paper verification workflow

Before editing research content:

1. Read all four `.cursor/rules/*.mdc` files completely.
2. Read the target manuscript and relevant sibling manuscripts.
3. Inspect firmware/configuration for every hardware or software claim.
4. Inspect scripts and machine-readable inputs for every generated figure or
   quantitative result.
5. Inspect the workbook read-only when SWT citations are involved.
6. Confirm the target venue and its current template and policies.

Before handoff:

```sh
# No obsolete research paths.
rg -n 'CAN_lab[.]X/paper|CAN\\_lab[.]X/paper' paper

# Research scripts and data parse.
python3 -m py_compile paper/*/scripts/*.py
for f in paper/*/scripts/*.json; do python3 -m json.tool "$f" >/dev/null; done

# Review figure references and draft blockers.
rg -n '\\includegraphics' paper/*/main.tex
rg -n '<[^>]+>|placeholder|TODO|TBD' paper/*/main.tex

# Confirm private-paper ignore behavior.
git check-ignore -v paper paper/*/main.tex paper/_etc/*.xlsx
```

Remove generated `__pycache__/` directories after Python syntax checks.

The current host does not provide the external `Definitions/mdpi.cls` template
or a local LaTeX engine. Static checks are possible, but a full manuscript build
requires the target template/toolchain. Do not claim PDF compilation was tested
until that dependency is supplied.

## Firmware environment

- Host platform: macOS
- IDE: MPLAB X 6.25
- Compiler: XC32 5.00
- Device: PIC32CM3204GV00048, Cortex-M0+
- MCC Melody: 5.6.3
- MCC core: 5.8.3
- Harmony CSP: 3.25.0
- System clock: 8 MHz OSC8M
- Configuration: `default`
- Verified local device pack: PIC32CM-GV_DFP 1.2.26
- Verified local CMSIS pack: ARM CMSIS 6.2.0

`CAN_lab.X/nbproject/Makefile-local-default.mk` contains machine-specific paths
and may be regenerated by MPLAB X on another workstation.

## Source ownership

Hand-maintained:

- `src/main.c`
- `src/OLED128x64.c`
- `src/OLED128x64.h`
- `src/OLED_FONTS.c`

Generated or vendor-managed:

- `src/config/default/`
- `src/packs/`
- `CAN_lab.X/CAN_lab_default/`
- `CAN_lab.X/nbproject/`
- `CAN_lab.X/.generated_files/flags/default/`

Prefer hardware changes through MCC and review the complete generated diff.
Do not format or refactor vendor snapshots. Do not independently delete tracked
generated flag prerequisites.

## Firmware architecture and invariants

`src/main.c` defines `OLED_STANDALONE` and textually includes
`OLED128x64.c`, which includes the font data. Do not add the OLED `.c` files as
separate build sources without first restructuring the driver.

- SERCOM0: UART on PA08/PA09 at 115200 baud.
- SERCOM2: SSD1306 I2C on PA12/PA13 at 100 kHz.
- ADC AIN1: potentiometer on PA03.
- SERCOM1: unused external-controller SPI route on PA16/PA17/PA19.
- PA18: chip select named `CAN_CS`, idle high.
- SW1 PB10 and SW2 PA15: active-low with pull-ups. SW1 is not used to drive
  vehicle state; it is edge-triggered and always injects one simulated CAN
  error into Node 0 (ENGINE_RPM) of the fault-confinement simulation (see
  below) - it cannot reach Node 1/2, only the remote `E1`/`E2` commands can.
  SW2 is the brake input and overrides the throttle.
- VR1 (ADC AIN1, PA03) is the throttle input to a real longitudinal
  force-balance vehicle model (`VEHICLE PHYSICS` block near the top of
  `main.c`): propulsion force, quadratic aerodynamic drag, rolling
  resistance, and (while braking) a braking force are summed into a net
  force each cycle, `a = F_net / MASS_KG`, integrated into `speed_mmps`. Top
  speed is not a parameter - it is wherever `F_drive == F_drag + F_roll` for
  the current throttle, an emergent result. Constants are a representative
  mid-size sedan (1500 kg, Cd*A 0.66 m^2, rolling resistance coefficient
  0.015), chosen because the request was to "pick an average real car", not
  sourced from a specific vehicle.
- Propulsion force is NOT simply `throttle% * a_constant`. A v3.0-era version
  did that (`MAX_ENGINE_FORCE_MN`, calibrated only at top speed) and it made
  launch acceleration about 60x weaker than intended, confirmed on hardware
  as "3-4 seconds per +1 km/h" at full throttle - a real drivetrain uses
  gearing to turn constant-ish engine power into a large force at low speed,
  and a flat force sized for cruising at 180 km/h has none of that. The fix
  (v3.2) drives from constant power instead: `F = ENGINE_POWER_MN_MMPS /
  speed_mmps`, capped by `MAX_LAUNCH_FORCE_MN` (~0.5g) at low speed so the
  force does not run toward infinity as `speed_mmps -> 0`.
- `ENGINE_POWER_MN_MMPS` is `TOP_SPEED_FORCE_MN * TOP_SPEED_MMPS *
  ENGINE_POWER_SCALE` (v3.4). The bare calibration (`ENGINE_POWER_SCALE=1`)
  implies only ~81 hp and pulls noticeably weakly above ~90 km/h (confirmed
  on hardware: ~0.13g at 90 km/h, ~0.08g at 120), which is why the scale
  factor exists - `ENGINE_POWER_SCALE=2` (~162 hp) was tuned in for a
  Mercedes-sedan feel. Raising engine power without changing drag/rolling
  resistance raises the emergent top speed too (roughly with the cube root
  of the power ratio, since power needed grows close to v^3 once drag
  dominates); it is no longer tuned to land on exactly 180 km/h. **Watch the
  `uint8_t speed` ceiling (255)** if this is tuned up further - the display
  and CAN payload variable will wrap, not saturate, above that.
  `MAX_LAUNCH_FORCE_MN` is untouched by `ENGINE_POWER_SCALE`; retune it
  separately for the launch feel, and `TOP_SPEED_FORCE_MN`/`TOP_SPEED_MMPS`
  only if the underlying drag/rolling-resistance calibration point changes.
  Do not reintroduce a flat per-throttle force without re-deriving it from a
  power figure, or the original under-powered-launch bug comes back.
- Before concluding a slow-acceleration report is a print-volume/loop-timing
  issue, check whether the underlying force model itself is under-powered at
  low speed first - the v3.1 fix (trimming `show_fault_state()`'s printed
  volume) was a reasonable hypothesis given no timer measures the real loop
  period, but it produced no measurable improvement, which is what pointed
  back to the force model being the actual cause.
- **Historical (v3.3-v3.11), kept because it is the reason the current design
  is what it is.** `PHYSICS_DT_MS` was a constant standing in for the real
  loop period, which no timer on the board measured. It was distinct from
  `UPDATE_INTERVAL` (only the explicit end-of-loop delay) because the real
  period also included the UART/OLED redraw; conflating the two was confirmed
  on hardware as a ~4x discrepancy in felt acceleration. `REMOTE_TIMEOUT_CYCLES`
  depended on the same unmeasured period and was guessed three times - 24
  (lapsed within seconds), 200 (still lapsed), then 3000 with the
  accepted/rejected counters added to tell "the loop is slower than assumed"
  apart from "the lines are being rejected".
  The lesson, and the reason v4.0 enabled SysTick: **every one of those was a
  proxy for a clock nobody had, and each had to be re-guessed whenever the
  loop's workload changed.** Both are gone - the physics integrates measured
  elapsed time and the timeout is `REMOTE_TIMEOUT_MS`. If a future change
  needs something to happen at a real-world rate, accumulate `dt_ms`; do not
  add another cycle-count constant.
  `remote_accepted_count`/`remote_rejected_count` remain useful and are still
  shown on UART as "Remote lines:": with the timing half of the old ambiguity
  removed, a lapse alongside a low rejected count now means the host genuinely
  went quiet, while a climbing rejected count still points at UART
  reception/parsing.
- `speed` (`uint8_t`, km/h) is a derived display/CAN-payload value,
  recomputed every cycle from `speed_mmps` (the authoritative `int32_t`
  state, millimetres/second). Do not mutate `speed` directly in the manual
  drive path; mutate `speed_mmps` and let the existing conversion line
  (`speed = speed_mmps * 36 / 10000`) update `speed`. The auto-demo branch
  (compiled out by default) is the one exception: it still sets `speed`
  directly and then re-derives `speed_mmps` from it afterward, to stay
  consistent if `AUTO_DEMO_ENABLED` is ever turned back on.
- Releasing the throttle does not target zero at low speed; a small constant
  `IDLE_CREEP_FORCE_MN` (an automatic transmission's torque-converter creep)
  is applied below `IDLE_CREEP_THRESHOLD_MMPS`. **Above that threshold the
  creep force must not apply** - a v3.4 fix. A real torque converter does not
  push forward at driving speed, and applying the creep force at all speeds
  (the v3.0-v3.3 behaviour) was confirmed on hardware to cancel roughly half
  the coast-down deceleration a car should have when lifting off at highway
  speed. Above the threshold, lifting off applies `ENGINE_BRAKING_FORCE_MN`
  on top of drag/rolling resistance (v3.7), standing in for drivetrain
  friction on overrun.
- **v3.9 bug: `IDLE_CREEP_FORCE_MN` must keep a real margin over
  `ROLLING_RESIST_MN`, not just barely exceed it.** `f_roll_mn` is a step
  function - `(speed_mmps > 0) ? ROLLING_RESIST_MN : 0` - so it jumps to its
  full value the very first cycle the car leaves a dead stop, not gradually.
  The original calibration (223780 vs. 220725) was tuned for a hypothetical
  drag equilibrium at ~10 km/h, leaving only ~3055 mN of surplus to move a
  1500 kg car once moving: ~2 mm/s², over 20 minutes to reach
  `IDLE_CREEP_THRESHOLD_MMPS` - indistinguishable from permanently stuck at
  0 in any real test. This reproduced identically from a cold boot and after
  releasing the brake, since both are just "leaving `speed_mmps == 0`" - it
  was never a brake- or remote-specific bug, despite three earlier fix
  attempts (`BRAKE_DEADZONE`, remote diagnostics, code re-reads) aimed at
  those. Fixed by giving `IDLE_CREEP_FORCE_MN` a real ~0.1g surplus over
  `ROLLING_RESIST_MN`; the resulting drag-only equilibrium is far above
  `IDLE_CREEP_THRESHOLD_MMPS`, but that threshold's switch to
  `ENGINE_BRAKING_FORCE_MN` bounds the creep speed before that matters, not
  drag settling. If creep constants are retuned again, always check the
  *surplus* over `ROLLING_RESIST_MN` at low speed, not just the equilibrium
  math at cruise.
- The physics is fixed-point integer arithmetic throughout, not float. This
  MCU has no FPU; pulling in soft-float on a device with 32 KB flash (see the
  build-size note in `README.md`) was judged not worth it for math this
  simple. The one place needing a 64-bit intermediate is the quadratic drag
  term (`speed_mmps` squared can reach ~2.5e9, over `int32_t` range).
- The raw ADC percentage is inverted in `read_pot()`. On this board VR1 reads
  full scale when turned fully left; without the inversion the vehicle pins
  at 180 km/h with no input. Re-verify this orientation on hardware before
  changing it.
- The MCC ADC configuration uses reference INTVCC1, which is VDDANA/2 or
  about 1.65 V, with gain 1x. VR1 swings the full 0 to 3.3 V, so that pairing
  saturates the upper half of the knob travel at full scale.
  `adc_input_gain_init()` in `main.c` overrides the gain to DIV2 before
  `ADC_Enable()` to restore a linear response. This is a runtime override of a
  generated setting; the durable fix is to set the ADC gain to DIV2 in MCC and
  regenerate. Keep the two in sync, and note that `ADC_ChannelSelect()`
  preserves the gain field because it only rewrites MUXPOS and MUXNEG.
- Speed subtraction must be guarded. `speed` is `uint8_t`, so an unguarded
  `speed -= N` underflows to roughly 250 near zero.
- SW1 is sampled through `sw1_sample()` from two places: every
  `SW1_SAMPLE_MS` inside `delay_ms_sampling_sw1()`, and every 128th character
  inside `uart_putc()`. A cycle is dominated by the UART screen redraw and the
  OLED I2C write, so sampling only in the wait drops most presses. Callers must
  keep several milliseconds between calls, because that spacing is the only
  debounce; the board's RC network on `MCU_SW1` is about 22 us and does not
  debounce a mechanical switch. The OLED write path is still unsampled, so a
  press falling entirely inside it can be missed. The durable fix is an EIC
  interrupt on PB10, which supports EXTINT10, configured through MCC.
- CAN fault confinement simulation is per node, not one shared counter: an
  array `nodes[CAN_NODE_COUNT]` (`can_node_state_t`, one entry per CAN
  message - `CAN_NODE_ENGINE_RPM`/`_VEHICLE_SPEED`/`_THROTTLE_BRAKE`) each
  holds its own Transmit Error Counter (TEC), bus-off recovery counter, and
  suspend-transmission slot flag. `update_can_fault_state(node)` and
  `can_tx_allowed(node)` take an explicit node index; `can_is_bus_off()` and
  `can_is_error_passive()` take a raw `tec` value rather than reading a
  global, so they can be called with any node's (or a caller-held copy of a)
  TEC without needing the whole struct. This is deliberate: real fault
  confinement isolates a fault to the node that has it, and one shared
  counter could not show that a Bus Off node leaves the other two
  transmitting normally. SW1 always targets `CAN_NODE_ENGINE_RPM`; there is
  no node-select mode on the physical button, by design (see the DS4-driven
  `E1`/`E2` remote commands below).
- Each node's TEC gets +8 per press/E-command collected since the last
  `update_can_fault_state(node)` call, capped at 255; cycles with no error
  decay it by 1, floored at 0. State is derived as TEC < 128 Error Active,
  128-254 Error Passive, >= 255 Bus Off, shown per node on UART and as a
  compact one-line summary (`0:016A 1:132P 2:255O`) on OLED. This is a
  software model of the fault-confinement state machine only; it does not
  read or inject real CAN bus errors and is unrelated to the unused
  SERCOM1/PA18 CAN controller route. It also runs entirely within one MCU,
  so it cannot demonstrate arbitration or ACK, which need more than one
  physical node contending for a real bus (see README "Current limitations").
- `can_tx_allowed(node)` must be called exactly once per cycle **for that
  node** because the Error Passive branch toggles that node's slot flag to
  model suspend transmission. In `main.c` this is naturally satisfied: each
  node's message only comes up in the three-way round-robin once every three
  cycles, so a given node is never checked twice in the same cycle. Bus Off
  emits nothing and freezes that node's TEC, since decay represents
  successful transmissions; `BUS_OFF_RECOVERY_CYCLES` then resets it to 0.
  Cycle counts stand in for bit times, and the protocol's real recovery
  condition is 128 occurrences of 11 consecutive recessive bits. Do not
  describe these timings as protocol-accurate.
- `OLED_Put6x8Str()` only paints the cells it draws and cannot clear a region,
  so anything written at a variable length must be padded to a fixed width or
  the tail of the previous, longer string stays on screen. The per-node OLED
  summary line sidesteps this by construction rather than by padding: every
  node's block is always exactly 6 characters (digit, colon, 3-digit TEC,
  one-letter state), so the whole line is a fixed 20 characters regardless of
  the values.
- PA00, PA01, PA10, PA11 LEDs: active-low.
- PB09, PA04, PA05 RGB channels: active-high.
- PA14 buzzer: disabled when `BUZZER_ENABLED` is zero.
- The self-driving demonstration cycle is compiled out when
  `AUTO_DEMO_ENABLED` is zero, which is the default. When enabled it runs
  only while `manual` is false, that is, until the knob passes the deadzone
  or the brake is pressed. `manual` never resets until the next reset.
- PB11: leave available and unconfigured.
- MCC muxes PA09 to SERCOM0 PAD1 but generates `PINCFG[9] = 0x1`, which leaves
  `INEN` clear, so the pin's input buffer is off and the UART receiver sees
  nothing. Compare the I2C pins, which get `0x7`. `uart_rx_pin_init()` in
  `main.c` sets `INEN` after `SYS_Initialize()`. This is a runtime override of
  a generated setting, like the ADC gain; the durable fix is to mark PA09 as an
  input in the MCC pin manager and regenerate. Keep the two in sync.
- Remote control: SERCOM0 already has `RXEN` set by MCC, so the existing UART
  link accepts commands with no hardware or MCC change. `uart_poll_rx()` must
  stay cheap and be polled from `uart_putc()`, the inter-cycle wait, and
  `i2c_wait_with_timeout()` in the OLED driver, because the receive buffer
  holds only a couple of characters. Missing the OLED call site was observed on
  hardware to truncate `T80` into `T8`. Any new blocking section must poll too.
  Remote input lapses after `REMOTE_TIMEOUT_MS` (2000 ms of real silence,
  measured with SysTick since v4.0 - the host resends at 20 Hz, so that is
  40 missed messages) and control returns to the knob and buttons, which is
  what prevents an unplugged host from leaving the throttle latched.
  Commands carry absolute values so a dropped line self-corrects. See the
  historical entry above for the three loop-count values this replaced, and
  `remote_accepted_count`/`remote_rejected_count` (UART "Remote lines:") for
  the diagnostic path if it lapses again.
- `E`'s node digit is validated the same way T/B's three digits are: `E`,
  `E1`, `E2` are accepted and nothing else, so a line garbled by a dropped
  character lands on no node (rejected) rather than silently landing on the
  wrong one. `tools/ds4_control.py` maps three DS4 face buttons (Cross,
  Circle, Square) to `E`/`E1`/`E2`, edge-detected on the host side the same
  way SW1 is edge-detected on the board, so holding a button does not flood
  a node with errors.
- **The `$V` telemetry line is a positional wire format shared with
  `tools/ds4_control.py`.** `show_telemetry()` emits it every loop cycle;
  `_apply_telemetry()` parses it positionally. Adding, removing or reordering
  a field breaks the host silently (a short line is dropped whole, so the
  dashboard just stops updating) - change both together, and keep the field
  list in `show_telemetry()`'s comment accurate.
- **Three different rates, deliberately (v4.0).** Physics and telemetry run
  every loop cycle; the fault-confinement state machine and CAN transmission
  run once per `CAN_BUS_CYCLE_MS` of wall clock; the OLED and the
  human-readable UART screen run every N cycles. Before this they were all
  one thing - one loop pass - so the two slowest jobs set the rate for
  everything including the physics, capping the whole system at two or three
  updates a second. If you add work to the loop, put it on the rate it
  actually needs.
- **The physics timestep is measured, never assumed.** `millis_elapsed()`
  reads SysTick (a Cortex-M0+ core peripheral - no MCC configuration, three
  register writes in `systick_init()`), and `update()` integrates over that.
  This replaced `PHYSICS_DT_MS`, a hand-set constant that had to be
  re-estimated every time the loop's workload changed and was wrong more than
  once. **Do not reintroduce a fixed dt, and do not tune vehicle feel by
  changing a timing value** - `TIME_SCALE_NUM/DEN` exists for deliberate
  simulation-speed changes and is separate from real time on purpose.
  Likewise `REMOTE_TIMEOUT_MS` is real milliseconds; it was a loop-count
  proxy that had to be guessed three times (24, 200, 3000) before this.
  Anything that must happen at a real-world rate should accumulate `dt_ms`,
  not count cycles - the loop period is no longer stable or predictable.
- **The OLED tracks what is on the panel and sends only changed characters**
  (`oled_str()`/`oled_big_str()`, shadow in `oled_shadow`). A full redraw is
  ~110 characters at nine 100 kHz I2C transactions each - order 300 ms, which
  was the single most expensive thing in the loop. Anything that writes to
  the panel outside these wrappers (`OLED_CLS()`, the splash screen) must
  call `oled_shadow_reset()` afterwards, or the next frame will skip cells
  the shadow wrongly believes are already correct.
- **The host tooling parses the board's own UART text - so `show_status()` and
  `show_fault_state()`'s output format is a contract, not just cosmetics.**
  `ds4_control.py` regex-matches those lines (`Engine RPM:`, `Speed:`,
  `Throttle:`, `Brake: ENGAGED|Released (N%)`, `Input source:`,
  `Remote lines:`, `SW1(err trig): ... SW2(brake): ...`, the per-node table
  rows, `CAN FRAME TRANSMITTED:`'s labelled fields, and
  `NO FRAME - <node> IS BUS OFF|SUSPEND TRANSMISSION`) to drive both its
  terminal panel and the browser visualizer. Renaming a label or changing a
  field's shape silently blanks the corresponding readout rather than
  erroring, so update the matching regex in `ds4_control.py` in the same
  change. Everything the host displays is read back from the board rather
  than assumed from what was sent, which is deliberate: it is what makes a
  dropped command or a lapsed remote session visible instead of hidden.
- The visualizer is served from inside `ds4_control.py`'s own process
  (`dashboard_server.py`, standard library `http.server` + Server-Sent
  Events, no new dependency). This is not a stylistic choice: Windows will
  not let a second process open the same COM port, so a standalone dashboard
  tool could not read the board while the controller is running.

**Keep `src/*.c` and `src/*.h` pure ASCII.** MPLAB X takes its file encoding
from the project, which on this machine is `x-windows-950` (the system
codepage). A UTF-8 character in a source file - a quoted Chinese phrase in a
changelog comment was the one that caused this - is an illegal byte sequence
in that codepage, so MPLAB refuses to open the file without a warning, and
saving it from the IDE would write the bytes back mangled and could corrupt
the surrounding code. XC32 itself does not care, since comments are skipped;
the hazard is entirely the editor round-trip. Quote user requests in English
in comments rather than reproducing the original text. Markdown files are not
part of the build and may use UTF-8 freely.

The application is polling and blocking; software delays assume an 8 MHz CPU.

## Firmware build and verification

Run from `CAN/`:

```sh
make -C CAN_lab.X clean
make -C CAN_lab.X
make -C CAN_lab.X clean TYPE_IMAGE=DEBUG_RUN
make -C CAN_lab.X TYPE_IMAGE=DEBUG_RUN
```

Before firmware handoff, build production and debug, review warnings, state
whether hardware was tested, and clean generated artifacts unless binaries were
requested. Compilation does not validate UART, OLED, ADC, buttons, LEDs, or CAN
electrical behavior.

## Maintaining guidance

- Keep `.gitignore`, `.cursor/rules/`, `README.md`, and `agent.md` aligned with
  actual paths and behavior.
- Update all affected rules when the paper root, workbook schema, evidence
  policy, hardware baseline, or target template changes.
- Preserve the two-Markdown-file limit.
- Report known draft blockers rather than silently normalizing them.
