# Rollback snapshots

Plain file copies taken before a change that is expected to need a way back.
Not a version-control system - this repository is not a git repo, and these
exist so a known-good firmware can be restored without one.

## How to roll back

Copy the files from a snapshot directory back over the originals:

| Snapshot file | Restores to |
|---|---|
| `main.c` | `src/main.c` |
| `ds4_control.py` | `tools/ds4_control.py` |
| `dashboard_server.py` | `tools/dashboard_server.py` |
| `dashboard.html` | `tools/dashboard.html` |
| `car3d.js` | `tools/car3d.js` |

Then rebuild in MPLAB X and reflash. The snapshots are self-contained: the
firmware and the host tools in one directory were working together, so
restore the whole directory rather than mixing one file from a snapshot with
newer versions of the others - `ds4_control.py` parses the exact text
`main.c` prints, so those two have to match.

## Snapshots

### `v3.11-before-fast-telemetry/`

Firmware v3.11, taken 2026-08-29. The last version before the loop was
restructured for a faster update rate (compact machine-readable telemetry
line every cycle, human-readable screen less often, SysTick-measured physics
timestep).

Known-good state at the time of the snapshot:

- Vehicle physics: force-balance model, confirmed on hardware as feeling
  right after the v3.9 idle-creep fix, the v3.10 1.5x overall speed-up and
  the v3.11 doubled engine braking.
- Per-node CAN fault confinement working, SW1 and DS4 error injection both
  confirmed.
- Host tooling: terminal status panel and browser visualizer, both fed from
  one COM port.
- Known limitation, and the reason for the change that follows it: the main
  loop takes roughly 500 ms per cycle, most of it spent printing a full
  screen of human-readable UART text, so the visualizer updates visibly
  slowly. `PHYSICS_DT_MS` is an estimate of that loop period, not a
  measurement.
