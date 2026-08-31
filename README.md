# CAN Bus Educational Demo

<!--
  TODO: replace this with a real screenshot or GIF before sharing the repo
  link anywhere - this is the first thing anyone sees.

  What to capture: tools/dashboard.html running against the real board (run
  tools/run_ds4.bat, it opens the dashboard in a browser automatically) -
  the 3D car, the gauges, and the per-node CAN fault-confinement panel all
  visible at once. A GIF showing the car accelerating/braking with the
  brake light and gauges reacting live is more convincing than a static
  shot, but a static screenshot is fine as a placeholder.

  How to add it once captured:
    1. Save the file as docs/dashboard.gif (or .png) in this repo.
    2. Replace the line below with:
       ![Live dashboard](docs/dashboard.gif)
-->
**[screenshot/GIF of the 3D dashboard goes here]**

This repository contains a compact embedded-systems demonstration for teaching
CAN concepts with a PIC32CM3204GV00048 on the APP-MASTERS25-1 board.

The current firmware is a visualization and data-encoding exercise. It does not
transmit or receive physical CAN frames because the MCU has no integrated CAN
controller and no external CAN-controller driver is implemented.

## CAN in brief

Controller Area Network (CAN) is a multi-master, message-oriented bus commonly
used by electronic control units in vehicles. Nodes exchange prioritized frames
identified by numeric IDs. Lower identifier values win arbitration when nodes
begin transmitting simultaneously.

Classical CAN provides framing, arbitration, acknowledgement, error detection,
and fault confinement. It does not define the meaning of payload bytes. Signal
definitions and higher-level protocols such as OBD-II, ISO-TP, UDS, J1939, or
CANopen provide that additional meaning.

## What the firmware demonstrates

The application reads a throttle potentiometer and two buttons, updates a small
vehicle model, and rotates through three illustrative messages:

| ID | Name | Payload |
|---|---|---|
| `0x0C0` | Engine RPM | Two-byte, big-endian RPM value |
| `0x0D0` | Vehicle speed | One byte in km/h |
| `0x0F0` | Throttle and brake | Throttle percentage and brake state |

Each update is shown on a 128x64 SSD1306 OLED and printed over UART. The code
also applies the Classical CAN CRC-15 polynomial `0x4599` to the identifier,
DLC, and payload as a teaching exercise. This simplified input sequence is not
the CRC of a complete serialized CAN frame.

The firmware also runs a simplified CAN fault-confinement simulation (per the
Error Active / Error Passive / Bus Off model) - **independently for each of
the three messages above**, not one counter shared by the whole simulation.
Real fault confinement isolates a fault to the node that has it; a Bus Off
ECU does not take the rest of the network down with it, so each message is
modelled as its own node with its own Transmit Error Counter (TEC): +8 per
simulated error (capped at 255), -1 per cycle with no error (floored at 0).
The derived state (`TEC < 128` Error Active, `128 <= TEC < 255` Error
Passive, `TEC >= 255` Bus Off) and TEC value are shown per node on UART, and
as a compact one-line summary on the OLED.

SW1 always injects an error into Node 0 (ENGINE_RPM) only. The other two
nodes are reached over the remote control protocol (`E1` / `E2`, see below)
rather than growing the single board button into a node-select mode.

The state also governs whether that node's frame is emitted at all, so the
transition is observable as behaviour rather than as a label:

| State | Effect in this model |
|---|---|
| Error Active | Emits a frame every cycle; error flag described as active (dominant) |
| Error Passive | Emits on alternate cycles, standing in for the suspend transmission period; error flag described as passive (recessive) |
| Bus Off | Emits nothing and the TEC is frozen, since decay comes from successful transmissions. After `BUS_OFF_RECOVERY_CYCLES` the TEC resets to 0 and the node rejoins as Error Active |

Putting one node into Bus Off leaves the other two transmitting on schedule -
that is the visible proof that the fault stays confined to the node that has
it, rather than taking the whole simulation down.

Timings are counted in main-loop cycles rather than bit times so that students
can watch the transitions; the protocol's recovery condition is 128 occurrences
of 11 consecutive recessive bits. This remains a pure software/UI model of the
fault-confinement state machine; it does not read real bus errors, and the
"emitted" frames are still only printed and displayed, never serialized onto a
physical bus.

The current display strings `CAN BUS MONITOR` and `CAN FRAME TRANSMITTED` are
legacy teaching labels. In this PIC32CM project they mean that the executable
model generated and displayed a frame representation; they are not evidence of
CANH/CANL activity, arbitration, acknowledgement, or delivery to another node.

The message IDs and payload layouts belong only to this demo; they are not
universal automotive assignments.

## Hardware configuration

| Function | Peripheral or pin | Configuration |
|---|---|---|
| MCU clock | OSC8M | 8 MHz |
| UART console | SERCOM0, PA08 TX / PA09 RX | 115200 baud, 8-N-1 |
| OLED | SERCOM2, PA12 SDA / PA13 SCL | I2C at 100 kHz, address `0x3C` |
| Potentiometer (VR1) | PA03 / ADC AIN1 | 12-bit input mapped to 0-100%, gain DIV2 so the full 0-3.3 V travel fits the VDDANA/2 reference, inverted in `read_pot()` because the knob reads full scale when turned fully left; throttle position, feeding a real force-balance vehicle model (see below) |
| SW1 | PB10 | Active-low with pull-up; edge-triggered CAN error simulation on Node 0 / ENGINE_RPM only (+8 TEC per press) |
| Brake button | PA15 / SW2 | Active-low with pull-up; a braking force in the same physics model, overrides the throttle |
| Discrete LEDs | PA00, PA01, PA10, PA11 | Active-low |
| RGB LED | PB09, PA04, PA05 | Common-cathode, active-high |
| Buzzer | PA14 | Disabled by default in `main.c` |
| Future CAN controller | SERCOM1, PA16/PA17/PA19; CS PA18 | SPI at 500 kHz, currently unused |

PB11 should remain unconfigured because the board notes associate it with
unwanted WS2812B behavior.

## Toolchain

The project was generated and verified with:

- MPLAB X IDE 6.25
- XC32 compiler 5.00
- MCC Melody 5.6.3 with MCC core 5.8.3
- Harmony CSP 3.25.0
- Target device PIC32CM3204GV00048, ARM Cortex-M0+

The MCC generation record references PIC32CM-GV_DFP 1.0.7 and CMSIS 5.9.0.
The last verified local command-line build used PIC32CM-GV_DFP 1.2.26 and ARM
CMSIS 6.2.0.

## Build

From the repository directory:

```sh
make -C CAN_lab.X clean
make -C CAN_lab.X
```

The production image is generated at:

```text
CAN_lab.X/dist/default/production/CAN_lab.X.production.hex
```

To build or clean the debug image:

```sh
make -C CAN_lab.X TYPE_IMAGE=DEBUG_RUN
make -C CAN_lab.X clean TYPE_IMAGE=DEBUG_RUN
```

A clean Production and Debug build completed without compiler warnings on
2026-07-14. `xc32-size` reported:

| Image | text | data | bss |
|---|---:|---:|---:|
| Production | 23,124 bytes | 242 bytes | 1,300 bytes |
| Debug | 23,128 bytes | 242 bytes | 1,300 bytes |

**Stale as of v3.0** - this predates the fault-confinement engine, remote
control, and the per-node/physics rewrite, all added since. Flash is 32 KB
total (`PIC32CM3204GV00048.ld`), so re-run `xc32-size` after the next build
and update this table; the vehicle physics was deliberately written in
fixed-point integer arithmetic rather than float specifically to avoid
pulling in soft-float on a device already well over half full.

These build results prove binary construction only; they do not turn this
PIC32CM executable model into a physical CAN node.

## Operation

1. Connect a serial terminal to the board at 115200 baud.
2. Program the generated HEX file.
3. Observe the LED, RGB, ADC, and OLED startup sequence.
4. Turn the VR1 potentiometer right to increase throttle. This is a real
   force-balance vehicle model (representative mid-size sedan constants:
   1500 kg, Cd*A 0.66 m^2, rolling resistance 0.015), not a target speed with
   a cap - the top speed at any throttle position is wherever propulsion
   force balances aerodynamic drag and rolling resistance, an emergent
   result (currently ~227 km/h at 100% throttle, not tuned to hit exactly
   180). Propulsion is modelled as constant engine power (~162 hp, tuned up
   from a bare 81 hp calibration for a Mercedes-sedan feel; force tapers as
   speed rises, like a gearbox effectively does) capped by a low-speed
   traction limit, not a flat force - an earlier version used a flat force
   calibrated only at top speed, which made launch acceleration
   unrealistically weak. Releasing the throttle settles near the idle creep
   speed only near a stop (an automatic transmission's torque-converter
   creep); at any real driving speed it applies no forward push at all, so
   drag and rolling resistance alone decelerate the car, same as lifting off
   in a real one.
5. Hold SW2 to brake - a braking force in the same model, and the only way
   to reach a standstill.
6. Press SW1 to simulate a CAN error on Node 0 (ENGINE_RPM); watch that
   node's TEC rise and its state move Error Active -> Error Passive -> Bus
   Off on UART/OLED, then decay back down once presses stop. The other two
   nodes (VEHICLE_SPEED, THROTTLE_BRAKE) keep transmitting on schedule the
   whole time - only reachable via `E1`/`E2` over remote control (below).
7. Observe the rotating message values on UART and OLED.

The automatic demonstration cycle (idle, accelerate, cruise, brake, repeat)
is compiled out by default. Set `AUTO_DEMO_ENABLED` to 1 in `main.c` to run it
whenever no control has been touched since power-on.

## Remote control over UART

The board has one knob and two buttons, which is limiting. SERCOM0 already has
receive enabled and PA09 is wired to the MCP2221A bridge, so the same USB
serial link that carries the display also accepts commands, with no hardware
or MCC change. One command per line, terminated by CR or LF:

| Command | Effect |
|---|---|
| `T000`-`T100` | Throttle percent, standing in for the VR1 knob |
| `B000`-`B100` | Brake strength; unlike SW2 this is analogue, `B000` releases |
| `E` | Trigger one simulated CAN error on Node 0 (ENGINE_RPM), same as an SW1 press |
| `E1` / `E2` | Trigger one simulated CAN error on Node 1 (VEHICLE_SPEED) / Node 2 (THROTTLE_BRAKE) - the two nodes SW1 cannot reach |
| `L` | Release remote control back to the knob and buttons |

Values are always three digits, zero padded, and a line that does not match
exactly is rejected. The receive buffer holds only a couple of characters and
a busy cycle can drop one; an exact width turns that into a rejected line
rather than a plausible wrong value, which is what made `T080` act on `80`
during bring-up. Because values are absolute, the host is expected to resend
continuously so a rejected line is simply replaced.

Remote control lapses after `REMOTE_TIMEOUT_CYCLES` without a command so an
unplugged host cannot leave the throttle latched. The UART status block shows
whether the active input source is `LOCAL` or `REMOTE`.

`tools/ds4_control.py` drives this from a DualShock 4 (R2 throttle, L2 brake,
Cross/Circle/Square for an error on Node 0/1/2) and needs
`pip install pygame pyserial`. Axis and button numbering varies between
drivers and connection types, so run `--probe` first if the controls do not
respond as expected:

```sh
python tools/ds4_control.py --probe
python tools/ds4_control.py
```

On Windows, `tools/run_ds4.bat` does the same thing and can be double-clicked.
It runs from the repository root wherever it is launched from, passes any
arguments through, and keeps the window open so an error stays readable.

## Browser visualizer

`ds4_control.py` also parses everything the board prints back and presents it
two ways at once: a fixed status panel in its own terminal, refreshed in place,
and a browser dashboard it opens automatically at `http://127.0.0.1:8000/`
showing speed and RPM dials, an animated car whose wheels turn with road speed
and whose brake light lifts with the brake, throttle and brake bars, the three
CAN nodes with live TEC bars and fault state, and the last frame on the bus
(or why nothing went out).

The board helps here: as well as its human-readable screen it emits a compact
`$V,...` telemetry line every loop cycle, tens of times a second, which is what
the dashboard actually reads. The full text screen is around 2 kB and takes
roughly 200 ms to send at 115200 baud, so printing it at that rate is what used
to cap the whole system at two or three updates a second.

Both views are fed from the one COM port that script already holds open, which
is the reason they live in that process rather than in a separate tool: Windows
will not let a second program open the same port. `tools/dashboard_server.py`
serves `tools/dashboard.html` over the standard library's `http.server` and
streams state to it with Server-Sent Events, so the visualizer adds no
dependency beyond the `pygame`/`pyserial` the controller already needs.

| Flag | Effect |
|---|---|
| `--no-dashboard` | Terminal panel only, no web server |
| `--no-browser` | Serve the visualizer but do not open a browser window |
| `--dashboard-port N` | Serve on port N instead of 8000 (falls forward if taken) |

## Associated courseware

The sibling [`../slides/`](../slides/) directory is the canonical teaching
release. It contains exactly three top-level course PDFs:

1. `smart_vehicle_can_theory.pdf` -- the 20-session CAN and smart-vehicle theory deck;
2. `smart_vehicle_can_theory_script.pdf` -- the page-matched instructor script; and
3. `smart_vehicle_can_labs.pdf` -- the combined PIC32CM/PIC32CK laboratory deck.

The laboratory uses this project only for Session 1, where students learn the
application state, message contract, deterministic vectors, and selected CAN
algorithms without claiming a physical bus. Session 2 uses the separate
PIC32CK project and its integrated CAN1 controller. The board schematic under
`../slides/sources/` is reference evidence, not a fourth course deck.

## Repository layout

| Path | Purpose |
|---|---|
| `src/main.c` | Application, vehicle model, message encoding, and UI |
| `tools/ds4_control.py` | Host-side DualShock 4 driver for the UART remote control; also parses the board's output for both views below |
| `tools/run_ds4.bat` | Windows launcher for the above; double-click to start |
| `tools/dashboard_server.py` | Standard-library HTTP + Server-Sent Events server for the browser visualizer |
| `tools/dashboard.html` | The visualizer itself: dials, animated car, live per-node CAN state |
| `src/OLED128x64.*` | SSD1306 OLED driver |
| `src/OLED_FONTS.c` | OLED font data |
| `src/config/default/` | MCC-generated startup and peripheral code |
| `src/packs/` | Generated device and CMSIS header snapshots |
| `CAN_lab.X/CAN_lab_default/` | MCC component configuration |
| `CAN_lab.X/nbproject/` | MPLAB X project metadata and makefiles |
| `.cursor/rules/` | Tracked execution, research-integrity, manuscript, and citation policies |
| `.gitignore` | Private/generated-file exclusions |
| `paper/` | Private local research workspace; ignored by Git |
| `agent.md` | Environment and maintenance guidance |

`src/main.c` intentionally includes the OLED implementation directly, so the
OLED `.c` files must not also be added as separate MPLAB build sources.

## Private research workspace

The top-level `paper/` path is reserved and intentionally excluded by
`.gitignore`, but no `paper/` directory, manuscript, workbook, figure, or
measurement capture was present in the 2026-07-14 audit. Do not describe
historical private artifacts as current repository contents and do not create,
force-add, upload, or publish research material without explicit authorization
and an evidence/privacy review.

The tracked `.cursor/rules/` files define research integrity, evidence classes,
paper layout, and workbook/retraction handling for future local research work.
If a research workspace is supplied later, all current paths begin with
`paper/`; the former nested paper location inside the MPLAB project is obsolete.
See `agent.md` before editing any manuscript or policy rule.

## Current limitations and next step

The demo does not implement CAN serialization, bus arbitration, ACK handling,
bit stuffing, error frames, receive processing, or physical-layer signaling.
Fault confinement (Error Active / Error Passive / Bus Off) is modelled as
three independent software nodes on the same MCU - enough to show that a
fault stays confined to the node that has it, but not a substitute for
arbitration or ACK, which fundamentally require more than one node contending
for the same physical bus. SERCOM1 and PA18 provide a possible route to an
external CAN controller. A real CAN lab should add that controller, verify
its connection to the transceiver, and use at least two physical nodes so
students can observe arbitration and ACK behavior.
