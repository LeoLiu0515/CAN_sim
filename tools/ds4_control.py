#!/usr/bin/env python3
"""Drive the CAN simulation from a DualShock 4 over the board's USB serial link.

The board exposes a line protocol on SERCOM0 at 115200 baud (see the REMOTE
CONTROL section of src/main.c). Each of the three CAN messages (ENGINE_RPM,
VEHICLE_SPEED, THROTTLE_BRAKE) has its own independent fault-confinement
state, so error injection targets one of them by number:

    T<0-100>  throttle percent
    B<0-100>  brake strength, 0 = released
    E         trigger one simulated CAN error on Node 0 (ENGINE_RPM)
    E1 / E2   trigger one simulated CAN error on Node 1 / Node 2
    L         release remote control back to the knob and buttons

Default mapping:

    R2 trigger  throttle
    L2 trigger  brake
    Right stick orbit the 3D camera in the browser dashboard
    Cross       error on Node 0 (ENGINE_RPM)     - same node the board's SW1 hits
    Circle      error on Node 1 (VEHICLE_SPEED)
    Square      error on Node 2 (THROTTLE_BRAKE)

The board's own UART output (CAN frames, the per-node fault-confinement
table, "NO FRAME - ... BUS OFF") is parsed here and shown two ways, both
fed from the same COM port this script already holds open - Windows will
not let a second program open it to do either separately:

  * a fixed status panel in this terminal, refreshed in place
  * a browser visualizer at http://127.0.0.1:8000/ (gauges, an animated
    car, live per-node CAN state) - see dashboard_server.py/dashboard.html,
    disable with --no-dashboard

Requires: pip install pygame pyserial

Axis and button numbering differs between drivers, DS4 revisions, and USB
versus Bluetooth. Run with --probe first and use the printed indices with
--throttle-axis / --brake-axis / --error-button-0/1/2 if the defaults are
wrong.
"""

import argparse
import os
import re
import sys
import threading
import time
import webbrowser

import dashboard_server

# Known trick to turn on ANSI/VT100 escape processing on Windows 10+ cmd.exe
# (a no-op write through the console API). Needed for the in-place dashboard
# below - without it, the cursor-movement escapes print as literal garbage
# instead of moving the cursor.
os.system("")

try:
    import pygame
except ImportError:
    sys.exit("pygame is not installed. Run: pip install pygame pyserial")

try:
    import serial
    import serial.tools.list_ports
except ImportError:
    sys.exit("pyserial is not installed. Run: pip install pygame pyserial")


BAUD = 115200
SEND_HZ = 20
# Microchip MCP2221A, the USB-serial bridge on the APP-MASTERS25-1 board.
MCP2221_VID = 0x04D8
MCP2221_PIDS = (0x00DD, 0x00DE)


def find_port(explicit=None):
    """Return the serial port to use, preferring the board's own bridge."""
    ports = list(serial.tools.list_ports.comports())
    if explicit:
        return explicit
    for p in ports:
        if p.vid == MCP2221_VID and p.pid in MCP2221_PIDS:
            return p.device
    if not ports:
        sys.exit("No serial ports found. Is the board plugged in?")
    print("Could not identify the MCP2221A bridge automatically. Ports seen:")
    for p in ports:
        print(f"  {p.device}  {p.description}")
    sys.exit("Re-run with --port <name>.")


def open_pad():
    pygame.init()
    pygame.joystick.init()
    if pygame.joystick.get_count() == 0:
        sys.exit("No controller detected. Plug the DualShock 4 in over USB.")
    pad = pygame.joystick.Joystick(0)
    pad.init()
    return pad


def trigger_to_percent(raw):
    """DS4 triggers rest at -1.0 and read +1.0 fully pressed."""
    pct = int(round((raw + 1.0) * 50.0))
    return max(0, min(100, pct))


def probe(pad):
    print(f"Controller: {pad.get_name()}")
    print(f"  axes={pad.get_numaxes()} buttons={pad.get_numbuttons()} hats={pad.get_numhats()}")
    print("Move the sticks and triggers, press buttons. Ctrl+C to stop.\n")
    while True:
        pygame.event.pump()
        axes = " ".join(f"{i}:{pad.get_axis(i):+.2f}" for i in range(pad.get_numaxes()))
        pressed = [str(i) for i in range(pad.get_numbuttons()) if pad.get_button(i)]
        print(f"\raxes {axes}  buttons {','.join(pressed) or '-':<12}", end="", flush=True)
        time.sleep(0.05)



# Static boilerplate the board prints alongside the fault-confinement table
# and the "suspend transmission" / "bus off" notices (src/main.c
# show_fault_state()/show_tx_blocked()). Same words every time - not part of
# the fixed dashboard, dropped entirely rather than given a line of their own.
_BOILERPLATE_LINES = {
    "(Bus Off state: TEC frozen, decay comes from successful tx.",
    "Recovery here is cycle-based, a teaching stand-in for the real",
    "protocol's 128 x 11 consecutive recessive bits.)",
    "A bus off node takes no part in bus activity. It cannot",
    "transmit, and its TEC no longer decays, because decay comes",
    "from successful transmissions. The other two nodes are",
    "unaffected and keep transmitting on schedule.",
    "An Error Passive node must wait the suspend transmission",
    "period after each frame before starting another one.",
}

# One row of src/main.c show_fault_state()'s table, e.g.:
#   "0     ENGINE_RPM       016  ERROR ACTIVE   YES"
#   "2     THROTTLE_BRAKE   255  BUS OFF        NO, recovery in 12 cycles"
_NODE_ROW_RE = re.compile(
    r"^(\d)\s+(\S+)\s+(\d+)\s+(ERROR ACTIVE|ERROR PASSIVE|BUS OFF)\s+(.*)$")
# "NO FRAME - ENGINE_RPM (0x0C0) IS BUS OFF" / "... SUSPEND TRANSMISSION"
_NO_FRAME_RE = re.compile(r"^NO FRAME - (.+?) (IS BUS OFF|SUSPEND TRANSMISSION)$")

# src/main.c show_status()'s labeled lines - the same numbers the OLED shows
# (RPM, Speed, Throttle, brake engaged/level), read back from the board
# itself rather than assumed from what this script sent, so a dropped/
# rejected line or a remote-control timeout shows up here too.
_RPM_RE = re.compile(r"^Engine RPM:\s*(\d+)")
_SPEED_RE = re.compile(r"^Speed:\s*(\d+)\s*km/h")
_BOARD_THROTTLE_RE = re.compile(r"^Throttle:\s*(\d+)\s*%")
_BOARD_BRAKE_RE = re.compile(r"^Brake:\s*(ENGAGED|Released)\s*\((\d+)%\)")
_INPUT_SRC_RE = re.compile(r"^Input source:\s*(\S+)")
_REMOTE_LINES_RE = re.compile(r"^Remote lines:\s*(\d+) ok / (\d+) rejected")
_SWITCHES_RE = re.compile(r"^SW1\(err trig\):\s*(\S+)\s+SW2\(brake\):\s*(\S+)")
# THROTTLE_DEADZONE from src/main.c - mirrors oled_update_display()'s own
# "accelerating" condition ((throttle > THROTTLE_DEADZONE) && !brake) so the
# ACC indicator here matches the board's OLED exactly. Keep it in step with
# the firmware: the same value is also hard-coded in dashboard.html's apply().
_THROTTLE_DEADZONE = 0

_PANEL_LABELS = ["ENGINE_RPM", "VEHICLE_SPEED", "THROTTLE_BRAKE"]
_PANEL_LINES = 6   # board readback + 3 node rows + last CAN activity
# Single source of truth for both outputs: the terminal panel below formats
# from it, and dashboard_server.py serialises it to the browser. Kept as
# structured values rather than pre-formatted strings so the web dashboard
# can style a state (colour a Bus Off card red, size a TEC bar) instead of
# re-parsing text this script already parsed once.
_panel = {
    "throttle": 0,          # last value this script sent
    "brake": 0,
    "cam_x": 0.0,           # right stick deflection (-1..1), for orbiting the 3D camera
    "cam_y": 0.0,
    "b_rpm": 0,             # values read back from the board
    "b_speed": 0,
    "b_throttle": 0,
    "b_brake_engaged": False,
    "b_brake_level": 0,
    "input_source": "--",
    "remote_ok": 0,
    "remote_rejected": 0,
    "sw1": False,
    "sw2": False,
    "nodes": [{"tec": 0, "state": "--", "tx": "--"} for _ in range(3)],
    "activity": {},
    "seq": 0,               # bumped per bus event, so the page can flash on new ones
    "loop_ms": 0,           # board's own measured cycle time, smoothed
}
_panel_lock = threading.Lock()
_panel_started = False
# The board sends a telemetry line every loop cycle (tens per second since
# firmware v4.0). Repainting the terminal panel that often is both wasteful
# and visibly flickery, and no one can read it at that rate - so the panel is
# capped here. The browser dashboard is fed from the full-rate data instead.
_PANEL_REDRAW_HZ = 12
_last_redraw = 0.0


def snapshot():
    """A JSON-safe copy of the current state, for dashboard_server.py.
    Called from the HTTP server's threads, hence the lock and the copies."""
    with _panel_lock:
        snap = dict(_panel)
        snap["nodes"] = [dict(n) for n in _panel["nodes"]]
        snap["activity"] = dict(_panel["activity"])
        return snap


def _redraw_panel():
    """Repaint the dashboard in place: move the cursor back up to the first
    panel row and rewrite every line, clearing to end-of-line first so a
    shorter new value cannot leave a tail of the previous one behind. Labels
    never move and nothing above the panel is touched - this is what avoids
    the whole-terminal scroll/flicker of printing a fresh line per event."""
    global _panel_started, _last_redraw
    now = time.monotonic()
    if now - _last_redraw < 1.0 / _PANEL_REDRAW_HZ:
        return              # see _PANEL_REDRAW_HZ - the data is still current
    _last_redraw = now
    with _panel_lock:
        acc_on = _panel["b_throttle"] > _THROTTLE_DEADZONE and not _panel["b_brake_engaged"]
        brake_str = (f"ENGAGED ({_panel['b_brake_level']}%)" if _panel["b_brake_engaged"]
                     else f"Released ({_panel['b_brake_level']}%)")
        node_lines = [
            f"Node {i} {_PANEL_LABELS[i]:<15} TEC={n['tec']:>3}  "
            f"{n['state']:<14} TX={n['tx']}"
            for i, n in enumerate(_panel["nodes"])
        ]
        a = _panel["activity"]
        if a.get("kind") == "frame":
            act = (f"TX  {a.get('msg','?'):<14} 0x{a.get('id','?')}  "
                   f"data=[{a.get('data','?')}]  crc={a.get('crc','?')}")
        elif a.get("kind") == "blocked":
            act = f"NO FRAME - {a.get('node','?')} {a.get('reason','?')}"
        else:
            act = "(no CAN activity yet)"
        lm = _panel["loop_ms"]
        rate = f"{1000.0 / lm:5.1f} Hz ({lm:4.1f} ms)" if lm else "  --"
        lines = [
            f"Sent    Throttle: {_panel['throttle']:3d}%   Brake: {_panel['brake']:3d}%"
            f"   Board loop: {rate}",
            f"Board   RPM: {_panel['b_rpm']:<6} Speed: {_panel['b_speed']:<4}km/h "
            f"Throttle: {_panel['b_throttle']:3d}%   ACC:[{'*' if acc_on else ' '}]  "
            f"BRK:[{'*' if _panel['b_brake_engaged'] else ' '}] {brake_str}",
        ] + node_lines + [
            f"Last CAN activity: {act}",
        ]
        out = []
        if not _panel_started:
            out.append("\n" * _PANEL_LINES)   # reserve the space once
            _panel_started = True
        else:
            out.append(f"\033[{_PANEL_LINES}A")   # cursor back to row 1
        for ln in lines:
            out.append("\033[K" + ln + "\n")
        sys.stdout.write("".join(out))
        sys.stdout.flush()


def _apply_telemetry(fields):
    """Fold one "$V,..." telemetry line into the shared panel state.

    The board emits this every loop cycle (~20 ms) precisely so the host does
    not have to wait for its human-readable screen, which is ~2 kB of text
    and only printed every twelfth cycle. Parsing this rather than the text
    is what makes the dashboard keep up with the controller.

    Field order is fixed and positional - see the TELEMETRY block in
    src/main.c. A malformed or truncated line is dropped whole rather than
    partly applied, so a dropped character cannot smear one field's value
    into another's.
    """
    if len(fields) < 19:
        return False
    try:
        (rpm, speed, thr, brk, blvl, tec0, tec1, tec2, rem,
         sw1, sw2, ok, rej, node, tx) = (int(f) for f in fields[:15])
        can_id, dlc, data_hex, crc = fields[15], int(fields[16]), fields[17], fields[18]
        # Field 19 (loop time) was added after the format's first release, so
        # it is optional here - an older board still parses rather than being
        # rejected outright as a short line.
        dt_ms = int(fields[19]) if len(fields) > 19 else 0
    except ValueError:
        return False

    tecs = (tec0, tec1, tec2)
    with _panel_lock:
        # Smoothed, because the loop period genuinely varies: a cycle that
        # redraws the OLED or reprints the human screen is much longer than
        # one that only sends telemetry. An unsmoothed number would flicker
        # between two unrelated values and read as noise.
        if dt_ms:
            prev = _panel["loop_ms"]
            _panel["loop_ms"] = dt_ms if prev == 0 else prev * 0.9 + dt_ms * 0.1
        _panel["b_rpm"] = rpm
        _panel["b_speed"] = speed
        _panel["b_throttle"] = thr
        _panel["b_brake_engaged"] = bool(brk)
        _panel["b_brake_level"] = blvl
        _panel["input_source"] = "REMOTE" if rem else "LOCAL"
        _panel["sw1"] = bool(sw1)
        _panel["sw2"] = bool(sw2)
        _panel["remote_ok"] = ok
        _panel["remote_rejected"] = rej
        for i in range(3):
            # State is derived from the TEC here rather than sent as text:
            # the thresholds are part of the protocol being taught, and
            # spelling them out three times per line would triple its size.
            t = tecs[i]
            state = ("BUS OFF" if t >= 255 else
                     "ERROR PASSIVE" if t >= 128 else "ERROR ACTIVE")
            tx_txt = ("NO" if t >= 255 else
                      "REDUCED (suspend tx)" if t >= 128 else "YES")
            _panel["nodes"][i] = {"tec": t, "state": state, "tx": tx_txt}

        if tx:
            _panel["activity"] = {
                "kind": "frame",
                "msg": ("ENGINE_RPM", "VEHICLE_SPEED", "THROTTLE_BRAKE")[node % 3],
                "id": can_id,
                "data": " ".join(data_hex[i:i + 2] for i in range(0, 2 * dlc, 2)),
                "crc": crc,
            }
        else:
            _panel["activity"] = {
                "kind": "blocked",
                "node": ("ENGINE_RPM (0x0C0)", "VEHICLE_SPEED (0x0D0)",
                         "THROTTLE_BRAKE (0x0F0)")[node % 3],
                "reason": "IS BUS OFF" if tecs[node % 3] >= 255 else "SUSPEND TRANSMISSION",
            }
        _panel["seq"] += 1
    return True


def uart_reader(link, stop_event):
    """Feed the board's own UART output (CAN frames, fault-state table,
    "NO FRAME - ... BUS OFF") into the fixed dashboard above, instead of
    scrolling a new block per event - see src/main.c's
    show_can()/show_fault_state()/show_tx_blocked() for the original layout
    this is condensing.

    This has to share the port rather than print in a second terminal:
    the port is already held open by this script to send T/B/E, and Windows
    will not let a second program open the same COM port at once. pyserial
    supports reading from one thread while writing from another on the same
    Serial object.
    """
    buf = b""
    frame = {}   # fields collected across a CAN FRAME TRANSMITTED: block
    while not stop_event.is_set():
        try:
            n = link.in_waiting
            if not n:
                time.sleep(0.02)
                continue
            buf += link.read(n)
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                stripped = raw.decode(errors="replace").strip()

                # The fast path: one telemetry line per board loop cycle.
                # Checked first because it is by far the most common line and
                # the only one the dashboard needs in order to stay current.
                if stripped.startswith("$V,"):
                    if _apply_telemetry(stripped[3:].split(",")):
                        _redraw_panel()
                    continue

                if not stripped or set(stripped) <= {"-", "="}:
                    continue  # blank line / decorative separator
                if stripped in _BOILERPLATE_LINES:
                    continue  # same explanation every time, not worth a line
                if stripped == "CAN FRAME TRANSMITTED:":
                    frame = {}
                    continue

                # Collect a transmitted frame's fields, then fold them into
                # the "last CAN activity" row once CRC-15 (always last)
                # arrives, instead of the board's 5 separate print() lines.
                if stripped.startswith("Message:"):
                    frame["msg"] = stripped.split(":", 1)[1].strip()
                    continue
                if stripped.startswith("CAN ID:"):
                    frame["id"] = stripped.split(":", 1)[1].strip()
                    continue
                if stripped.startswith("Data Bytes:"):
                    frame["data"] = stripped.split(":", 1)[1].strip()
                    continue
                if stripped.startswith("CRC-15:"):
                    frame["crc"] = stripped.split(":", 1)[1].strip()
                    frame["kind"] = "frame"
                    with _panel_lock:
                        _panel["activity"] = frame
                        _panel["seq"] += 1
                    frame = {}
                    _redraw_panel()
                    continue

                m = _NO_FRAME_RE.match(stripped)
                if m:
                    with _panel_lock:
                        _panel["activity"] = {"kind": "blocked",
                                              "node": m.group(1),
                                              "reason": m.group(2)}
                        _panel["seq"] += 1
                    _redraw_panel()
                    continue

                # show_status()'s per-cycle board readback - the same values
                # the OLED shows, straight from the board rather than assumed
                # from what was sent, so a dropped line or a remote-control
                # timeout is visible here too.
                m = _RPM_RE.match(stripped)
                if m:
                    with _panel_lock:
                        _panel["b_rpm"] = int(m.group(1))
                    _redraw_panel()
                    continue
                m = _SPEED_RE.match(stripped)
                if m:
                    with _panel_lock:
                        _panel["b_speed"] = int(m.group(1))
                    _redraw_panel()
                    continue
                m = _BOARD_THROTTLE_RE.match(stripped)
                if m:
                    with _panel_lock:
                        _panel["b_throttle"] = int(m.group(1))
                    _redraw_panel()
                    continue
                m = _BOARD_BRAKE_RE.match(stripped)
                if m:
                    with _panel_lock:
                        _panel["b_brake_engaged"] = (m.group(1) == "ENGAGED")
                        _panel["b_brake_level"] = int(m.group(2))
                    _redraw_panel()
                    continue

                m = _INPUT_SRC_RE.match(stripped)
                if m:
                    with _panel_lock:
                        _panel["input_source"] = m.group(1)
                    _redraw_panel()
                    continue
                m = _REMOTE_LINES_RE.match(stripped)
                if m:
                    with _panel_lock:
                        _panel["remote_ok"] = int(m.group(1))
                        _panel["remote_rejected"] = int(m.group(2))
                    continue
                m = _SWITCHES_RE.match(stripped)
                if m:
                    with _panel_lock:
                        _panel["sw1"] = (m.group(1) == "PRESSED")
                        _panel["sw2"] = (m.group(2) == "PRESSED")
                    continue

                m = _NODE_ROW_RE.match(stripped)
                if m:
                    idx, _msg, tec, state, tx = m.groups()
                    with _panel_lock:
                        _panel["nodes"][int(idx)] = {
                            "tec": int(tec), "state": state, "tx": tx}
                    _redraw_panel()
                    continue

                # Anything else (the table's own header line, show_status()
                # output if that ever runs, ...) isn't part of the fixed
                # panel - quietly dropped rather than given a scrolling line,
                # per the "only refresh the values" request this replaced.
        except (OSError, serial.SerialException):
            return  # port closed on the way out, nothing left to read


def run(pad, link, args):
    interval = 1.0 / SEND_HZ
    error_buttons = (args.error_button_0, args.error_button_1, args.error_button_2)
    error_commands = (b"E\n", b"E1\n", b"E2\n")
    error_was_down = [False, False, False]

    print(f"Controller: {pad.get_name()}")
    print("R2 = throttle, L2 = brake, Cross/Circle/Square = error on Node 0/1/2. "
          "Ctrl+C to stop.\n")

    while True:
        pygame.event.pump()

        throttle = trigger_to_percent(pad.get_axis(args.throttle_axis))
        brake = trigger_to_percent(pad.get_axis(args.brake_axis))

        # Right stick orbits the 3D camera. Sent as raw deflection (-1..1),
        # not a position - the page turns it into a rotation RATE each
        # frame, same feel as a flight-stick camera, so holding it over
        # keeps turning rather than snapping to an angle.
        cam_x = pad.get_axis(args.cam_x_axis)
        cam_y = pad.get_axis(args.cam_y_axis)
        if abs(cam_x) < args.cam_deadzone: cam_x = 0.0
        if abs(cam_y) < args.cam_deadzone: cam_y = 0.0

        # Resent every tick rather than only on change. The board's receive
        # buffer is tiny and a busy cycle can still drop a character, and it
        # rejects any line that is not exactly three digits. Resending means a
        # rejected line is replaced 50 ms later instead of sticking, and it
        # doubles as the keepalive that stops REMOTE_TIMEOUT_CYCLES expiring.
        # Zero padding is required by the board's parser.
        link.write(f"T{throttle:03d}\nB{brake:03d}\n".encode())

        # One press = one error, same edge-detection as the board's own SW1,
        # so holding a button does not flood a node with errors.
        for i in range(3):
            is_down = bool(pad.get_button(error_buttons[i]))
            if is_down and not error_was_down[i]:
                link.write(error_commands[i])
            error_was_down[i] = is_down

        with _panel_lock:
            _panel["throttle"] = throttle
            _panel["brake"] = brake
            _panel["cam_x"] = round(cam_x, 3)
            _panel["cam_y"] = round(cam_y, 3)
        _redraw_panel()
        time.sleep(interval)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="serial port, e.g. COM5 (auto-detected by default)")
    ap.add_argument("--probe", action="store_true",
                    help="print live axis and button indices, then exit")
    ap.add_argument("--throttle-axis", type=int, default=5, help="R2 axis index (default 5)")
    ap.add_argument("--brake-axis", type=int, default=4, help="L2 axis index (default 4)")
    ap.add_argument("--cam-x-axis", type=int, default=2, help="right stick X, orbits the 3D camera (default 2)")
    ap.add_argument("--cam-y-axis", type=int, default=3, help="right stick Y, orbits the 3D camera (default 3)")
    ap.add_argument("--cam-deadzone", type=float, default=0.15,
                    help="right stick deadzone, 0-1 (default 0.15)")
    ap.add_argument("--error-button-0", type=int, default=0,
                    help="Cross button index, errors Node 0 / ENGINE_RPM (default 0)")
    ap.add_argument("--error-button-1", type=int, default=1,
                    help="Circle button index, errors Node 1 / VEHICLE_SPEED (default 1)")
    ap.add_argument("--error-button-2", type=int, default=2,
                    help="Square button index, errors Node 2 / THROTTLE_BRAKE (default 2)")
    ap.add_argument("--no-dashboard", action="store_true",
                    help="do not serve the browser visualizer")
    ap.add_argument("--dashboard-port", type=int, default=8000,
                    help="port for the browser visualizer (default 8000)")
    ap.add_argument("--no-browser", action="store_true",
                    help="serve the visualizer but do not open a browser window")
    args = ap.parse_args()

    pad = open_pad()

    if args.probe:
        try:
            probe(pad)
        except KeyboardInterrupt:
            print()
        return

    for axis in (args.throttle_axis, args.brake_axis, args.cam_x_axis, args.cam_y_axis):
        if axis >= pad.get_numaxes():
            sys.exit(f"Axis {axis} does not exist on this controller "
                     f"({pad.get_numaxes()} axes). Run with --probe.")
    for button in (args.error_button_0, args.error_button_1, args.error_button_2):
        if button >= pad.get_numbuttons():
            sys.exit(f"Button {button} does not exist on this controller "
                     f"({pad.get_numbuttons()} buttons). Run with --probe.")

    port = find_port(args.port)
    print(f"Serial port: {port}")

    # Served from this process on purpose: it already owns the COM port, and
    # Windows will not let a second process open the same one to feed a
    # separate dashboard.
    if not args.no_dashboard:
        bound = dashboard_server.start(snapshot, port=args.dashboard_port)
        if bound:
            url = f"http://127.0.0.1:{bound}/"
            print(f"Visualizer:  {url}")
            if not args.no_browser:
                webbrowser.open(url)
        else:
            print("Visualizer:  could not bind a port, continuing without it")

    with serial.Serial(port, BAUD, timeout=0) as link:
        # Print the board's own UART output (CAN frames, fault-state table,
        # "NO FRAME - ... BUS OFF") in this same window - see uart_reader()'s
        # docstring for why this has to share the port instead of a second
        # terminal.
        stop_reader = threading.Event()
        reader = threading.Thread(target=uart_reader, args=(link, stop_reader), daemon=True)
        reader.start()
        try:
            run(pad, link, args)
        except KeyboardInterrupt:
            print()
        finally:
            stop_reader.set()
            # Hand control back so the knob and buttons work again.
            link.write(b"L\n")
            link.flush()
            print("Released remote control.")


if __name__ == "__main__":
    main()
