/*******************************************************************************
 * 1. TEC per feature 2. Fix polling problem 3. make throttle more realistic
 * CAN Protocol Educational Simulation - Production Version
 *
 * Firmware Version: v4.2 (2026-08-29)
 *   - Requested: throttle and brake deadzones off. THROTTLE_DEADZONE and
 *     BRAKE_DEADZONE are both 0, so the pedals act on the first percent of
 *     travel. The comparisons stay ">", so 0 still reads as released.
 *     Matched the same threshold in the two host-side ACC indicators
 *     (ds4_control.py, dashboard.html) so they do not disagree with the
 *     board about when it is accelerating.
 *     If "release the brake, car stays stopped" ever reappears, this is the
 *     first thing to undo: with no deadzone a control that rests at 1-2%
 *     rather than 0 holds the brake on permanently, which suppresses both
 *     throttle and idle creep. That is what these were guarding against -
 *     not the v3.7 bug they were originally added for, whose real cause
 *     v3.9 found in the idle creep force margin.
 *
 * v4.1 (2026-08-29)
 *   - Faster still, and now measurable rather than estimated. Added the
 *     measured cycle time as the last telemetry field, shown live on the
 *     dashboard and the terminal panel as "Board loop: NN Hz" - every past
 *     attempt to reason about this board's timing was guesswork that turned
 *     out wrong, so the real number is now visible while it runs.
 *   - Real bug found while lowering UPDATE_INTERVAL: delay_ms_sampling_sw1()
 *     stepped its loop by SW1_SAMPLE_MS, rounding any wait UP to a whole
 *     multiple of 20 ms. Harmless at the old UPDATE_INTERVAL of 120, but it
 *     would have silently capped the loop at 50 Hz and made the change below
 *     look like it had done nothing. Now steps 1 ms and samples SW1 on the
 *     20 ms boundaries, so the cadence is unchanged but the wait is honest.
 *   - UPDATE_INTERVAL 15 -> 4, HUMAN_SCREEN_EVERY 12 -> 40, OLED_EVERY 4 -> 6.
 *     Safe to do purely because the physics integrates measured time (v4.0):
 *     none of this changes how the car behaves.
 *
 * v4.0 (2026-08-29)
 *   - Requested: the host visualizer visibly stepped a few times a second
 *     and felt disconnected from the controller. Root cause was that the
 *     loop did everything at one rate, set by its two slowest jobs: a full
 *     OLED redraw (~110 characters at nine 100 kHz I2C transactions each,
 *     order 300 ms) and a full screen of UART text (~2 kB, ~200 ms at
 *     115200). Split into three rates:
 *       * every cycle: physics + a compact "$V,..." telemetry line (~60
 *         bytes) for the host - see the TELEMETRY block.
 *       * every CAN_BUS_CYCLE_MS (500 ms): one simulated bus cycle - fault
 *         counters age and one node transmits, exactly as before.
 *       * every N cycles: the human-readable OLED and UART screens.
 *     The OLED additionally keeps a shadow of what is on the panel and
 *     sends only changed characters, so a steady frame is nearly free.
 *   - Enabled SysTick (a Cortex-M0+ core peripheral, so no MCC change) and
 *     made the physics integrate over MEASURED elapsed time. This is what
 *     makes the above safe: the vehicle now behaves identically in real
 *     seconds no matter how fast the loop runs, so display work can be
 *     added or removed without retuning anything.
 *     Removed PHYSICS_DT_MS, which had to be re-guessed every time the
 *     loop's workload changed and was wrong more than once; the deliberate
 *     1.5x simulation speed it also carried is now TIME_SCALE_NUM/DEN.
 *     REMOTE_TIMEOUT_CYCLES likewise became REMOTE_TIMEOUT_MS (2000) - real
 *     milliseconds instead of a loop-count proxy that was guessed three
 *     times (24, 200, 3000).
 *   - Fault-confinement timings stay in bus cycles, but a bus cycle is now
 *     a fixed 500 ms of wall clock rather than one loop pass, so TEC decay
 *     and Bus Off recovery keep the same real-world pace they were tuned to
 *     instead of running ~10x faster with the quicker loop.
 *
 * v3.11 (2026-08-28)
 *   - v3.10 felt right except lift-off coast-down (release throttle, not
 *     brake) wanted ~2x more deceleration. Doubled ENGINE_BRAKING_FORCE_MN
 *     (294300 -> 588600 mN, ~0.02g -> ~0.04g) rather than touching
 *     drag/rolling resistance (already calibrated to real aero/tire figures)
 *     or PHYSICS_DT_MS (would speed up every branch, not just this one).
 *     Still just another force term in the same F=ma model, and ~0.04g is
 *     comfortably inside a real engine's ~0.05-0.15g overrun braking range -
 *     a bigger, not fake, number.
 *
 * v3.10
 *   - Requested: everything should feel a bit faster overall (~1.5x).
 *     raised PHYSICS_DT_MS 500 -> 750 (1.5x). Every force-based motion goes
 *     through the single `speed_mmps += a_mmps2 * PHYSICS_DT_MS / 1000` line,
 *     so this scales throttle response, braking, drag-based coast-down, and
 *     idle creep all by the same 1.5x uniformly - deliberately not
 *     hand-tuning individual force constants against each other again so
 *     soon after the v3.9 creep-margin bug came from exactly that kind of
 *     mismatch.
 *
 * v3.9
 *   - Found the actual "stuck at 0" bug, by the numbers rather than another
 *     guess: IDLE_CREEP_FORCE_MN (223780) was calibrated to almost exactly
 *     cancel ROLLING_RESIST_MN (220725) once moving, since f_roll_mn is a
 *     step function that snaps to full value the instant speed_mmps leaves
 *     0. That left only ~3055 mN of net surplus to move a 1500 kg car -
 *     ~2 mm/s^2, ~20+ minutes to reach IDLE_CREEP_THRESHOLD_MMPS. This
 *     reproduces identically from a cold boot (confirmed: "used to reach 14,
 *     now 0 on boot") and after releasing the brake, because both are just
 *     "leaving speed_mmps==0" - it was never a brake- or remote-specific
 *     bug. Raised IDLE_CREEP_FORCE_MN to 1720725 (~0.1g of real surplus over
 *     ROLLING_RESIST_MN) so the climb to the 14.4 km/h threshold takes a few
 *     seconds again, same as the "14" behavior seen before. brake_level's
 *     v3.8 promotion to a global stays - useful UART visibility regardless.
 *
 * v3.8
 *   - The v3.7 brake deadzone fix did not solve the "stuck at 0" report:
 *     user confirmed L2 genuinely reads 0% when not pressed, and the car is
 *     fine until the brake is pressed once - only after that does it stop
 *     recovering. Re-reviewed s2/brake/brake_level/the coast branch; all are
 *     recomputed fresh from current inputs every cycle with no persisted
 *     state that a single brake press could leave behind, so no firmware bug
 *     was found by inspection this round. Promoted brake_level from a local
 *     in update() to a global and put it on UART ("Brake: ... (NN%)") so the
 *     actual received percentage - not just the ENGAGED/Released boolean -
 *     is visible immediately after a press-release cycle, to tell apart "the
 *     board still thinks brake_level is non-zero" from "brake_level is
 *     genuinely 0 but the car still fails to recover" the next time this
 *     happens, since those need very different fixes and this doesn't.
 *
 * v3.7
 *   - Real bug: braking had no deadzone (`brake_level > 0U`), unlike
 *     throttle's 5%. An L2 trigger that does not read exactly 0% at rest
 *     (varies by controller/driver) held the brake branch active forever,
 *     confirmed on hardware as "release the brake, never returns to
 *     cruise" - s2 stuck true blocks the accelerating/idle-creep branch
 *     entirely. Added BRAKE_DEADZONE (5%, matching THROTTLE_DEADZONE).
 *   - Feel tweak: added ENGINE_BRAKING_FORCE_MN (~0.02g), a constant
 *     deceleration on top of drag+rolling resistance while coasting above
 *     IDLE_CREEP_THRESHOLD_MMPS, standing in for engine/drivetrain friction
 *     on overrun - requested because lift-off coast-down felt too gentle
 *     with drag+roll alone.
 *
 * v3.6
 *   - v3.5's REMOTE_TIMEOUT_CYCLES=200 still lapsed occasionally on hardware,
 *     confirmed by the user re-watching "Input source:". Rather than guess a
 *     fourth number: widened remote_idle_cycles to uint16_t and raised the
 *     timeout to 3000 (well past any plausible loop-period estimate), and
 *     added remote_accepted_count/remote_rejected_count, shown on UART, to
 *     tell apart "the real loop period is still longer than estimated" from
 *     "most incoming lines are being rejected by remote_apply()'s
 *     validation, so remote_idle_cycles is rarely reset at all" - the two
 *     remaining explanations, which need different fixes and could not be
 *     told apart without this data.
 *
 * v3.5
 *   - REMOTE_TIMEOUT_CYCLES was lapsing every few seconds even with the DS4
 *     script sending continuously, confirmed on hardware as periodic
 *     single-frame reverts to LOCAL control (throttle briefly showing the
 *     idle physical VR1 knob's position). The v3.3 recalibration (100 -> 24
 *     cycles) trusted a real-loop-period estimate that was itself likely
 *     wrong. Rather than guess another specific number, raised to 200 - a
 *     value continuous remote traffic cannot lapse across the whole range of
 *     loop-period estimates seen so far, since a real disconnect is silent
 *     for many seconds regardless and erring long costs nothing there.
 *
 * v3.4
 *   - Two feel fixes reported on hardware after v3.3:
 *     1. Above ~90 km/h the pull was noticeably weaker than a real sedan
 *        (confirmed: ~0.13g at 90, ~0.08g at 120). The engine's implied
 *        power was only ~81 hp; added ENGINE_POWER_SCALE (2x) for a
 *        Mercedes-sedan feel, accepting a higher emergent top speed
 *        (~227 km/h) as the side effect of more power at the same drag.
 *     2. Releasing the throttle only decelerated at ~-0.6 km/h/s even at
 *        highway speed. IDLE_CREEP_FORCE_MN was being applied at ALL
 *        speeds, not just near a stop, so it was cancelling roughly half of
 *        the drag+rolling-resistance deceleration a coasting car should
 *        have. Gated it to below IDLE_CREEP_THRESHOLD_MMPS; above that,
 *        lifting off now applies no forward push at all, matching how a
 *        torque converter actually behaves (it does not push at speed).
 *
 * v3.3
 *   - Split the physics dt from UPDATE_INTERVAL into its own constant,
 *     PHYSICS_DT_MS. UPDATE_INTERVAL is only the explicit end-of-loop delay;
 *     the real loop period also includes the UART/OLED redraw time, which no
 *     on-board timer measures. Using UPDATE_INTERVAL (120 ms) as the physics
 *     dt made the v3.2 engine model feel ~4x weaker than its constants
 *     intend: on-hardware feedback at full throttle was two +2 km/h updates
 *     per second, implying a ~500 ms real loop period. PHYSICS_DT_MS is set
 *     to that estimate. REMOTE_TIMEOUT_CYCLES recalibrated to match (100 -> 24
 *     cycles, keeping the ~12 s real timeout the comment always described).
 *
 * v3.2
 *   - The v3.0 engine model was a flat force calibrated only at 180 km/h top
 *     speed, so launch acceleration was ~60x weaker than intended (~0.08g) -
 *     confirmed on hardware as "3-4 seconds per +1 km/h" at full throttle,
 *     and NOT fixed by the v3.1 print-volume trim, which ruled out loop
 *     timing as the cause. Replaced with a constant-power engine (F = P/v,
 *     P derived from the same top-speed calibration) capped by a low-speed
 *     traction limit (~0.5g) below ~30 km/h, tapering toward the same
 *     180 km/h top speed above that - large low-speed force without
 *     modelling actual gears. See ENGINE_POWER_MN_MMPS/MAX_LAUNCH_FORCE_MN.
 *
 * v3.1
 *   - show_fault_state() collapsed from a full ~8-line block per node
 *     (introduced in v3.0) to one compact table row per node. UPDATE_INTERVAL
 *     is used as a fixed assumption for the physics dt with no timer
 *     measuring the real loop period, so the added printing in v3.0 made the
 *     vehicle visibly accelerate far slower in real seconds than the physics
 *     itself specifies (observed: full throttle taking ~3 s per 1 km/h,
 *     versus ~0.3 s expected from the constants). This does not fix the
 *     underlying assumption, only removes the specific regression that made
 *     the gap much worse.
 *
 * v3.0
 *   - CAN fault confinement is now per-node instead of one shared TEC: each
 *     of the three messages (ENGINE_RPM, VEHICLE_SPEED, THROTTLE_BRAKE) has
 *     its own TEC/state, so one node reaching Bus Off no longer silences the
 *     other two. SW1 always targets Node 0 (ENGINE_RPM); the UART/remote `E`
 *     command takes an optional node digit (E, E1, E2).
 *   - Throttle and braking are now a real force-balance simulation instead
 *     of a target-speed-with-cap model: propulsion force vs. quadratic
 *     aerodynamic drag and rolling resistance, integrated every cycle, using
 *     representative mid-size-sedan constants. Top speed is an emergent
 *     result of that balance, not a parameter. See PLAN reference:
 *     C:\Users\User\.claude\plans\toby-feature-plan-1-enchanted-pancake.md
 *
 * v2.4
 *   - SW1 is now also sampled during the OLED I2C write. That call site got
 *     uart_poll_rx() in v2.2 for the same reason but sw1_sample() was missed,
 *     leaving a blind spot where a press could still be dropped.
 *
 * v2.3
 *   - Command values are now a fixed three digits and any line that does not
 *     match exactly is rejected. Polling could still drop a character on a
 *     busy cycle, and a lenient parser turned that into a plausible wrong
 *     value rather than an error. The host resends continuously, so a
 *     rejected line is replaced rather than acted on.
 *
 * v2.2
 *   - Drain the UART receive buffer during the OLED I2C write too. That write
 *     is the longest stretch of a cycle with no UART traffic, and the two-byte
 *     receive buffer was overflowing, so "T80" was arriving as "T8".
 *   - Remote timeout raised from 25 to 100 cycles; a cycle turned out to be
 *     about 0.12 s, so control was lapsing after roughly three seconds.
 *
 * v2.1
 *   - Enable PINCFG.INEN on PA09. MCC muxed the pin to SERCOM0 PAD1 but left
 *     its input buffer off, so the UART receiver never saw anything and
 *     remote control could not work.
 *
 * v2.0
 *   - Added remote control over the existing UART link, so a host can drive
 *     the simulation with far more inputs than the board's one knob and two
 *     buttons. Braking is analogue when driven remotely. Falls back to the
 *     local controls if the host goes quiet. See tools/ds4_control.py.
 *
 * v1.9
 *   - The OLED now names why no frame went out, so a suspend transmission
 *     wait is not confused with being off the bus.
 *
 * v1.8
 *   - The fault confinement state now gates transmission instead of only
 *     being displayed: Error Passive transmits on alternate cycles (suspend
 *     transmission), Bus Off transmits nothing and freezes the TEC until an
 *     automatic recovery wait completes and the node rejoins as Error Active.
 *
 * v1.7
 *   - Padded the OLED fault state name to a fixed width. A shorter name left
 *     the tail of a longer one on screen, so BUS OFF read as "BUS OFFASSIVE".
 *
 * v1.6
 *   - SW1 is now also sampled from uart_putc() during the screen redraw. The
 *     redraw is most of a cycle and was previously blind, so roughly two out
 *     of three error-trigger presses were dropped.
 *
 * v1.5
 *   - Releasing the throttle now settles at IDLE_CREEP_SPEED instead of
 *     rolling to a stop, and coasting down uses drag proportional to the
 *     excess speed. Only the brake brings the vehicle to a standstill.
 *
 * v1.4
 *   - Acceleration now eases off as the throttle's target speed is
 *     approached instead of pulling at a constant rate and stopping dead.
 *
 * v1.3
 *   - ADC input gain set to DIV2. The MCC reference is VDDANA/2 (1.65 V) with
 *     gain 1x, so the upper half of VR1's 0-3.3 V travel saturated at full
 *     scale and only part of the knob responded. Now linear across the travel.
 *
 * v1.2
 *   - Auto demo mode is now behind AUTO_DEMO_ENABLED and defaults to off, so
 *     the vehicle stays still at power-on until a control is touched.
 *
 * v1.1
 *   - Inverted the VR1 reading: the knob read full throttle when turned fully
 *     left, so the car pinned at 180 km/h with nothing pressed.
 *   - Braking is now 20 km/h per cycle (was 5) and the loop is shorter, so
 *     braking is actually visible instead of taking ~18 s to stop.
 *   - SW1 is now sampled every 20 ms during the wait, so error-trigger
 *     presses are no longer dropped in the gap between screen redraws.
 *   - Fixed uint8_t underflow where "speed -= 5" near zero wrapped to ~250.
 *
 * Hardware: PIC32CM3204GV00048 on APP-MASTERS25-1 board
 * 
 * Peripherals:
 *   - UART: SERCOM0 (PA08=TX, PA09=RX) @ 115200 baud
 *   - OLED: SERCOM2 I2C (PA12=SDA, PA13=SCL) @ 100 kHz, SSD1306 128x64
 *   - ADC:  PA03 (AIN1) for potentiometer (VR1)
 *   - GPIO: LEDs (PA00-PA01, PA10-PA11), RGB1 (PB09, PA04, PA05)
 *   - GPIO: Buttons SW1 (PB10, CAN error trigger), SW2 (PA15, brake), Buzzer (PA14)
 *
 * Controls:
 *   - VR1 (ACC): Throttle knob. Fully left = no propulsion; turning right
 *     linearly increases the propulsion force applied to the vehicle. Top
 *     speed at any position is not set directly, it emerges from where that
 *     force balances aerodynamic drag and rolling resistance. The raw ADC
 *     value is inverted in read_pot() to match this direction.
 *   - SW2 (BRK): Hold to brake (a braking force in the same physics model,
 *     overrides the throttle)
 *   - SW1 (ERR): Press to trigger a simulated CAN error on Node 0
 *     (ENGINE_RPM), edge-triggered. Each of the three CAN messages has its
 *     own independent Transmit Error Counter; see CAN FAULT CONFINEMENT
 *     SIMULATION below. Node 1/2 errors are triggered remotely (E1/E2).
 ******************************************************************************/

#include <stddef.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include "definitions.h"

/*******************************************************************************
 * CONFIGURATION
 ******************************************************************************/
#define CPU_FREQ        8000000UL
#define BUZZER_ENABLED  0           /* Set to 1 to enable buzzer feedback */
#define UPDATE_INTERVAL 4           /* Explicit delay at the end of the main loop (ms) */

/* How often the expensive human-readable output runs, in loop cycles. The
 * compact telemetry line (see TELEMETRY below) goes out every cycle; these
 * two are for people reading the terminal and the panel, and neither needs
 * to keep up with the host dashboard.
 *
 * This is what actually bought the speed-up. Before v4.0 every cycle redrew
 * the whole OLED (~300 ms of 100 kHz I2C) and reprinted a full screen of
 * UART text (~200 ms at 115200), so the loop could not run faster than about
 * twice a second no matter what UPDATE_INTERVAL said. Both are now spread
 * out, and the OLED additionally only sends characters that changed. */
#define HUMAN_SCREEN_EVERY 40       /* full UART text screen every N cycles */
#define OLED_EVERY          6       /* OLED refresh every N cycles */

/* The physics integration step is now MEASURED, not configured: update()
 * takes the real elapsed milliseconds from millis_elapsed() (SysTick). The
 * old PHYSICS_DT_MS constant is gone, and deliberately so.
 *
 * It existed because nothing timed the loop, so the dt had to be estimated
 * from watching the speed climb on hardware - and every time the loop's
 * workload changed, that estimate silently became wrong and the car's whole
 * feel changed with it. It was re-guessed three times (500 as an estimate of
 * the real period, then 750 for a requested 1.5x speed-up). Restructuring
 * the loop for a faster update rate would have invalidated it a fourth time,
 * by roughly 10x, which is what finally made measuring worth doing.
 *
 * With a measured dt the vehicle behaves the same in real seconds no matter
 * how fast the loop runs, so display work can be added or removed freely.
 *
 * TIME_SCALE keeps the deliberate 1.5x "everything a bit faster" feel that
 * was tuned in on hardware in v3.10 - it is a simulation-speed choice, not a
 * timing fudge, so it stays as an explicit multiplier on real time rather
 * than being baked into a fake dt. */
#define TIME_SCALE_NUM  3           /* simulated time runs 3/2 = 1.5x real time */
#define TIME_SCALE_DEN  2

/* Guard rails on the measured dt. A cycle that prints the full human screen
 * legitimately takes a few hundred ms; anything beyond this is a debugger
 * breakpoint or a SysTick wrap, and integrating it would fire the car across
 * the speed range in one step. */
#define DT_MS_MAX       400

/* One CAN-node identity per simulated message. Defined here (rather than
 * beside the fault-confinement state machine further down) because
 * oled_update_display() needs CAN_NODE_COUNT and this is the first place
 * in the file that runs. */
#define CAN_NODE_ENGINE_RPM     0   /* 0x0C0, also SW1's fixed target */
#define CAN_NODE_VEHICLE_SPEED  1   /* 0x0D0 */
#define CAN_NODE_THROTTLE_BRAKE 2   /* 0x0F0 */
#define CAN_NODE_COUNT          3
/* Deadzones, in percent: a reading at or below this counts as "not pressed".
 *
 * Both are 0 as of v4.2 - requested, so the pedals respond to the very first
 * percent of travel. The comparisons below stay ">" rather than ">=", so 0
 * still means released and nothing is active at rest.
 *
 * What these were guarding against: a control that does not read exactly 0
 * when released. An analogue trigger or a noisy pot reading 1-2% at rest
 * would, with no deadzone, hold the brake on forever - which parks the car
 * at a standstill permanently, because braking suppresses both the throttle
 * and the idle creep. If that ever reappears after this change, raise
 * BRAKE_DEADZONE first rather than looking anywhere else. (It is worth
 * knowing that v3.7 added these on the theory that they explained exactly
 * that symptom, and they did not - v3.9 found the real cause in the idle
 * creep force margin. They are a real guard, just not that bug's cause.) */
#define THROTTLE_DEADZONE 0         /* VR1 %, at/below this = no propulsion */
#define BRAKE_DEADZONE    0         /* Brake %, at/below this = not braking */
#define AUTO_DEMO_ENABLED 0         /* 1 = drive itself until a control is touched */
#define SW1_SAMPLE_MS   20          /* SW1 poll period during the wait (also debounce) */

/*******************************************************************************
 * VEHICLE PHYSICS - longitudinal force balance (a real "average sedan"
 * model, not a target-speed-with-cap heuristic). All forces are integer
 * millinewtons (mN) and speed is millimetres/second (mm/s) internally, kept
 * as fixed-point integer math rather than float: this MCU (Cortex-M0+) has
 * no FPU, and pulling in soft-float on a device with only 32 KB flash
 * (already ~71% used per the last recorded build, before several features
 * since) is a real cost this file has avoided everywhere else.
 *
 * Every cycle: F_net = F_drive - F_brake - F_drag - F_roll,
 *              a = F_net / MASS_KG              (mN / kg = mm/s^2, exactly)
 *              v += a * PHYSICS_DT_MS / 1000    (PHYSICS_DT_MS, not
 *              UPDATE_INTERVAL - see PHYSICS_DT_MS's own comment for why)
 * Top speed is not set directly - it is wherever F_drive == F_drag + F_roll
 * for the current throttle position, an emergent result of the balance.
 *
 * F_drive is NOT a flat force. A real drivetrain uses gearing to turn a
 * roughly constant engine POWER into a large force at low speed and a small
 * one at high speed (that's what a gearbox is for). Without modelling actual
 * gears, the same effect is had by driving from constant power directly
 * (F = P / v) and capping the result at a traction/torque limit for low
 * speed, where P/v would otherwise run away toward infinity as v -> 0. A
 * flat force calibrated only at top speed (an earlier version of this file)
 * under-delivers low-speed acceleration by roughly 60x versus this, which is
 * why the vehicle felt frozen at launch before this fix.
 *
 * Representative mid-size sedan constants (Toby: "pick an average real car"):
 *   mass 1500 kg, Cd*A 0.66 m^2 (Cd=0.30, A=2.2 m^2), air density 1.2 kg/m^3,
 *   rolling resistance coefficient 0.015, max braking ~0.8g, ~81 hp engine.
 ******************************************************************************/
#define MASS_KG 1500

/* F_drag(v) = 0.5 * rho * Cd*A * v^2 = 0.396 * v_mps^2 [N] = 396 * v_mps^2 [mN].
 * In terms of v_mmps (v_mps = v_mmps/1000): F_drag_mN = 396 * v_mmps^2 / 1e6.
 * The square can reach ~2.5e9 at 50 m/s, over int32_t range, so the multiply
 * is done in a 64-bit intermediate (see update()). */
#define DRAG_K_MN_PER_MPS2 396

/* F_roll = Crr * m * g = 0.015 * 1500 * 9.81 = 220.725 N, applied whenever
 * the vehicle is moving. */
#define ROLLING_RESIST_MN 220725

/* Calibration target only, not applied as a runtime cap: 180 km/h. */
#define TOP_SPEED_MMPS 50000

/* Force needed to balance drag+rolling resistance at TOP_SPEED_MMPS at 100%
 * throttle: F = 396*50^2 + 220725 = 990000 + 220725 mN. Used only to derive
 * ENGINE_POWER_MN_MMPS below, not applied directly as F_drive any more. */
#define TOP_SPEED_FORCE_MN 1210725

/* Engine power scale relative to TOP_SPEED_FORCE_MN's own bare calibration
 * (which alone implies only ~81 hp - a modest economy-car figure that pulls
 * noticeably weakly above ~90 km/h, confirmed on hardware). Toby asked for a
 * Mercedes-sedan feel, so this is scaled up; the side effect of more power
 * without changing drag/rolling resistance is a higher emergent top speed
 * (power needed for a given speed grows close to the cube of speed once drag
 * dominates, so 2x power gives roughly 2^(1/3) =~ 1.26x top speed, ~227 km/h
 * here) - accepted as reasonable for a quicker sedan, not tuned to hit
 * exactly 180 km/h any more. Raise this further for a sportier feel still. */
#define ENGINE_POWER_SCALE 2

/* Constant-power engine: P = F*v at top speed = 1210725 mN * 50000 mm/s =
 * 60,536,250,000 (mN*mm/s, which is uW*1e3; dividing by a speed in mm/s
 * below yields mN directly - see the derivation comment in update()), times
 * ENGINE_POWER_SCALE above. int64_t: 1210725*50000 overflows int32_t
 * (~1.2e9 vs ~2.1e9 max is close, but headroom is thin and this is safer
 * done explicitly widened). */
#define ENGINE_POWER_MN_MMPS \
    ((int64_t)TOP_SPEED_FORCE_MN * TOP_SPEED_MMPS * ENGINE_POWER_SCALE)

/* Torque/traction limit at low speed, independent of the power curve, so
 * F = P/v does not run toward infinity as v -> 0. ~0.5g for 1500 kg:
 * 0.5 * 9.81 * 1500 = 7357.5 N, rounded. Below the ~30 km/h crossover speed
 * (where P/v drops to this value) the car accelerates at a constant ~0.5g;
 * above it, force tapers as P/v toward the TOP_SPEED_FORCE_MN calibration
 * point at TOP_SPEED_MMPS. */
#define MAX_LAUNCH_FORCE_MN 7350000

/* ~0.8g for a 1500 kg car: 0.8 * 9.81 * 1500 = 11772 N. Real brakes are not
 * power-limited like the engine, so this stays a flat force. */
#define MAX_BRAKE_FORCE_MN 11772000

/* Small constant force standing in for an automatic transmission's torque-
 * converter idle creep, applied only below IDLE_CREEP_THRESHOLD_MMPS.
 *
 * BUG (found v3.9): the old value (223780) was calibrated to sit almost
 * exactly on top of ROLLING_RESIST_MN (220725) so the two would settle into
 * a ~10 km/h drag equilibrium. But f_roll_mn is a step function - it is 0
 * only at the exact instant speed_mmps==0, and snaps to its full value the
 * very next cycle the car is moving at all. That left only ~3055 mN of net
 * surplus (223780-220725) to accelerate a 1500 kg car once it left a dead
 * stop: ~2 mm/s^2, i.e. ~20+ minutes to climb to IDLE_CREEP_THRESHOLD_MMPS.
 * Indistinguishable from "stuck at 0" in any real test - this is what was
 * reported both from a cold boot and after releasing the brake (both are
 * just "leaving speed_mmps==0"), not a brake- or remote-specific bug.
 *
 * Fixed by giving a real surplus over ROLLING_RESIST_MN once moving (~0.1g:
 * 1,500,000 mN / 1500 kg), so the car climbs to the threshold in a few
 * seconds. The resulting drag-only equilibrium would be far above the
 * threshold, but IDLE_CREEP_THRESHOLD_MMPS switches the car to
 * ENGINE_BRAKING_FORCE_MN before that matters - creep speed is bounded by
 * that switch, not by this force settling against drag, same as the
 * ~14 km/h behavior seen when this worked before. */
#define IDLE_CREEP_FORCE_MN 1720725

/* A real torque converter only pushes forward near a stop; at any real
 * driving speed, lifting off the throttle gets no forward push at all, and
 * drag/rolling resistance alone decelerate the car. Applying the creep force
 * at all speeds (an earlier version did) was confirmed on hardware to nearly
 * halve the coast-down deceleration at 90 km/h, since the creep force was
 * partially cancelling drag+roll instead of being absent. 14.4 km/h - this is
 * what actually bounds the creep speed (see IDLE_CREEP_FORCE_MN's v3.9 note):
 * the car is switched off the creep force and onto ENGINE_BRAKING_FORCE_MN
 * right at this line, not left to settle into its own drag equilibrium. */
#define IDLE_CREEP_THRESHOLD_MMPS 4000

/* Extra constant deceleration force applied on top of drag+rolling
 * resistance while coasting above IDLE_CREEP_THRESHOLD_MMPS, standing in for
 * internal engine/drivetrain friction on overrun (a real engine is not a
 * free-spinning wheel when off-throttle). Still just another force term in
 * the same F=ma integration as everything else here - not a special-cased
 * speed hack - so it stays physically motivated: real engine braking on a
 * gasoline car is commonly ~0.05-0.15g depending on gear. v3.7 started at
 * ~0.02g (294300 mN), confirmed too gentle; v3.11 doubled it to ~0.04g
 * (588600 mN), still comfortably inside that real-world range, to make
 * lift-off coast-down noticeably steeper without touching drag/rolling
 * resistance (both already calibrated to real aero/tire figures) or any
 * other branch (acceleration, braking, creep are untouched by this). */
#define ENGINE_BRAKING_FORCE_MN 588600

/* Defensive cap only - the physics naturally settles at/under this given the
 * constants above; this just bounds a parameter mistake from running away. */
#define SPEED_MMPS_SAFETY_CAP 60000

/*******************************************************************************
 * LED MACROS (Active-Low)
 ******************************************************************************/
#define LED1_ON()   LED1_Clear()
#define LED1_OFF()  LED1_Set()
#define LED2_ON()   LED2_Clear()
#define LED2_OFF()  LED2_Set()
#define LED3_ON()   LED3_Clear()
#define LED3_OFF()  LED3_Set()
#define LED4_ON()   LED4_Clear()
#define LED4_OFF()  LED4_Set()

#define BUZZER_ON()  Buzzer_Set()
#define BUZZER_OFF() Buzzer_Clear()

/*******************************************************************************
 * TIMING FUNCTIONS
 ******************************************************************************/
static void delay_us(uint32_t us) {
    volatile uint32_t count = us * (CPU_FREQ / 1000000 / 4);
    while(count--);
}

static void delay_ms(uint32_t ms) {
    for(uint32_t i = 0; i < ms; i++) delay_us(1000);
}

/*******************************************************************************
 * SYSTICK ELAPSED-TIME MEASUREMENT
 *
 * Until v4.0 nothing on this board measured how long a main-loop cycle
 * actually took. The physics integration step was a hand-set constant
 * (PHYSICS_DT_MS) estimated from watching the speed climb on hardware, and
 * the remote-control timeout counted loop iterations rather than time. Both
 * had to be re-guessed every time the loop's workload changed, and both were
 * wrong more than once - see the version history above.
 *
 * SysTick is a Cortex-M0+ core peripheral, always present and independent of
 * MCC's peripheral configuration, so this needs no generated-code change: it
 * is three register writes. It runs free as a 24-bit down-counter with no
 * interrupt, and elapsed time is the difference between two reads. Polling
 * rather than interrupting keeps it out of the way of the existing busy-wait
 * delays and needs no handler in the startup file.
 *
 * The counter wraps every 2^24 / 8 MHz = 2.1 s. millis_elapsed() is called
 * once per loop cycle, far inside that, so a wrap is always a single
 * subtraction away - but a cycle that somehow ran longer than 2.1 s would
 * silently alias, which is why the caller clamps the result.
 ******************************************************************************/
#define SYSTICK_MASK   0x00FFFFFFUL
#define TICKS_PER_MS   (CPU_FREQ / 1000UL)

static void systick_init(void) {
    SysTick->LOAD = SYSTICK_MASK;
    SysTick->VAL  = 0;
    /* CLKSOURCE = processor clock, TICKINT = 0 (no interrupt), ENABLE = 1 */
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;
}

/* Milliseconds since the previous call. The counter counts DOWN, so elapsed
 * ticks are (previous - current), masked to 24 bits to fold a wrap. */
static uint32_t millis_elapsed(void) {
    static uint32_t prev = 0;
    uint32_t now = SysTick->VAL & SYSTICK_MASK;
    uint32_t ticks = (prev - now) & SYSTICK_MASK;
    prev = now;
    return ticks / TICKS_PER_MS;
}

/*******************************************************************************
 * FORWARD DECLARATIONS
 ******************************************************************************/
static void print(const char* s);
static void println(const char* s);
static void sw1_sample(void);
static bool can_is_bus_off(uint8_t tec_val);
static bool can_is_error_passive(uint8_t tec_val);
static void uart_poll_rx(void);

/*******************************************************************************
 * OLED DISPLAY
 ******************************************************************************/
#include "OLED128x64.h"
#define OLED_STANDALONE 1
#include "OLED128x64.c"

static char oled_buf[24];

static void int_to_str(int32_t val, char* buf, int width) {
    int len = 0, neg = 0;
    char temp[12];
    
    if(val < 0) { neg = 1; val = -val; }
    if(val == 0) { temp[len++] = '0'; }
    else { while(val > 0) { temp[len++] = '0' + (val % 10); val /= 10; } }
    
    int pad = width - len - neg;
    int i = 0;
    while(pad-- > 0) buf[i++] = ' ';
    if(neg) buf[i++] = '-';
    while(len > 0) buf[i++] = temp[--len];
    buf[i] = '\0';
}

static void hex_to_str(uint16_t val, char* buf, int digits) {
    const char hex[] = "0123456789ABCDEF";
    for(int i = digits - 1; i >= 0; i--) {
        buf[digits - 1 - i] = hex[(val >> (i * 4)) & 0xF];
    }
    buf[digits] = '\0';
}

/*******************************************************************************
 * OLED CHANGE-ONLY REDRAW
 *
 * Writing the whole screen was by far the most expensive thing the main loop
 * did. Every character costs nine I2C transactions (three to set the cursor,
 * six of pixel data) and the bus runs at 100 kHz, so a full redraw of ~110
 * characters is on the order of 300 ms - most of the loop period, and the
 * main reason the host dashboard only updated two or three times a second.
 *
 * Almost none of that screen actually changes: the title, the separator and
 * the "RPM:"/"SPD:"/"ACC:" labels are constant, and the numbers usually move
 * by a digit or two. These wrappers keep a shadow copy of what is currently
 * on the panel and send only the cells that differ, which drops a steady
 * frame to a handful of characters.
 *
 * The shadow must be invalidated whenever something writes to the panel
 * behind its back (OLED_CLS(), the splash screen), otherwise it would
 * suppress redraws of cells it wrongly believes are still correct - hence
 * oled_shadow_reset().
 ******************************************************************************/
#define OLED_COLS 22            /* 128 px / 6 px per cell, plus a terminator */
#define OLED_ROWS 8

static char oled_shadow[OLED_ROWS][OLED_COLS];
/* The 8x16 RPM field spans two rows at its own pitch, so it cannot share the
 * 6x8 grid above and keeps its own small shadow. */
static char oled_big_shadow[8];

static void oled_shadow_reset(void) {
    for(uint8_t r = 0; r < OLED_ROWS; r++)
        for(uint8_t c = 0; c < OLED_COLS; c++) oled_shadow[r][c] = '\0';
    oled_big_shadow[0] = '\0';
}

/* 6x8 text at a cell-aligned x. Only characters that differ from what is
 * already on the panel are sent. */
static void oled_str(uint8_t x, uint8_t y, const char* s) {
    if(y >= OLED_ROWS) return;
    uint8_t col = x / 6;
    for(uint8_t i = 0; s[i] != '\0' && (col + i) < (OLED_COLS - 1); i++) {
        if(oled_shadow[y][col + i] == s[i]) continue;
        char one[2] = { s[i], '\0' };
        OLED_Put6x8Str((uint8_t)(x + i * 6), y, (const uint8_t*)one);
        oled_shadow[y][col + i] = s[i];
    }
}

/* 8x16 text. Compared as a whole string rather than per character: it is one
 * short field, and a partial compare buys nothing at this size. */
static void oled_big_str(uint8_t x, uint8_t y, const char* s) {
    if(strncmp(oled_big_shadow, s, sizeof(oled_big_shadow) - 1) == 0) return;
    OLED_Put8x16Str(x, y, (const uint8_t*)s);
    strncpy(oled_big_shadow, s, sizeof(oled_big_shadow) - 1);
    oled_big_shadow[sizeof(oled_big_shadow) - 1] = '\0';
}

static void oled_update_display(uint16_t rpm_val, uint8_t speed_val, uint8_t thr_val,
                                bool acc_on, bool brk_on,
                                uint16_t can_id, uint8_t dlc, uint8_t* data, uint16_t crc_val,
                                const uint8_t node_tecs[CAN_NODE_COUNT], uint8_t current_node,
                                bool tx_allowed) {
    /* Every write below goes through oled_str()/oled_big_str(), which send
     * only the characters that actually differ from what is already on the
     * panel - see the CHANGE-ONLY REDRAW block above for why that matters so
     * much here. The constant labels therefore cost nothing after the first
     * frame, and a steady screen costs only the digits that moved. */

    /* Line 0-1: Title */
    oled_str(16, 0, "CAN BUS MONITOR");
    oled_str(0, 1, "---------------------");

    /* Line 2-3: RPM (large font) */
    oled_str(0, 2, "RPM:");
    int_to_str(rpm_val, oled_buf, 5);
    oled_big_str(30, 2, oled_buf);

    /* Line 4: Speed + Throttle */
    oled_str(0, 4, "SPD:");
    int_to_str(speed_val, oled_buf, 3);
    oled_str(24, 4, oled_buf);
    oled_str(48, 4, "km/h");
    oled_str(78, 4, "T:");
    int_to_str(thr_val, oled_buf, 3);
    strcat(oled_buf, "%");
    oled_str(90, 4, oled_buf);

    /* Line 5: Button status */
    oled_str(0, 5, "ACC:");
    oled_str(24, 5, acc_on ? "[*]" : "[ ]");
    oled_str(54, 5, "BRK:");
    oled_str(78, 5, brk_on ? "[*]" : "[ ]");

    /* Line 6: CAN frame data, or why nothing went out this cycle. Both
     * strings are padded to the full line so no part of a previous frame
     * survives, and they name the reason so the two causes are told apart. */
    if(!tx_allowed) {
        oled_str(0, 6, can_is_bus_off(node_tecs[current_node])
            ? "BUS OFF: NO FRAME    "
            : "PASSIVE: TX DELAYED  ");
    } else {
        hex_to_str(can_id, oled_buf, 3);
        oled_str(0, 6, oled_buf);
        oled_str(18, 6, ":");
        for(int i = 0; i < 2; i++) {
            if(i < dlc) hex_to_str(data[i], oled_buf, 2);
            else        { oled_buf[0] = ' '; oled_buf[1] = ' '; oled_buf[2] = '\0'; }
            oled_str((uint8_t)(24 + i * 12), 6, oled_buf);
        }
        oled_str(54, 6, "CRC:");
        hex_to_str(crc_val, oled_buf, 4);
        oled_str(78, 6, oled_buf);
    }

    /* Line 7: per-node fault confinement summary, one 6-char block per node
     * ("0:016A"), e.g. "0:016A 1:132P 2:255O" - 20 characters total, always
     * exactly that length regardless of the values (TEC is always rendered
     * 3 wide, the state is always exactly one letter), so unlike a variable-
     * length string this can never leave a residual character behind. */
    {
        int pos = 0;
        for(uint8_t i = 0; i < CAN_NODE_COUNT; i++) {
            oled_buf[pos++] = (char)('0' + i);
            oled_buf[pos++] = ':';
            int_to_str(node_tecs[i], &oled_buf[pos], 3);
            pos += 3;
            oled_buf[pos++] = can_is_bus_off(node_tecs[i]) ? 'O'
                : (can_is_error_passive(node_tecs[i]) ? 'P' : 'A');
            if(i < CAN_NODE_COUNT - 1) oled_buf[pos++] = ' ';
        }
        oled_buf[pos] = '\0';
        oled_str(0, 7, oled_buf);
    }
}

static void oled_init_display(void) {
    delay_ms(100);
    OLED_Init();
    OLED_CLS();
    delay_ms(10);
    
    /* Splash screen */
    OLED_Put8x16Str(8, 1, (const uint8_t*)"NCUExMICROCHIP");
    OLED_Put8x16Str(8, 3, (const uint8_t*)"CAN Simulation");
    OLED_Put6x8Str(22, 6, (const uint8_t*)"PIC32CM3204GV");
    delay_ms(1500);
    OLED_CLS();
    /* The splash wrote straight to the panel and OLED_CLS() blanked it, both
     * behind the change-tracking shadow's back. Without this the first real
     * frame would skip any cell whose character happens to match what the
     * shadow still believes is there, leaving gaps on screen. */
    oled_shadow_reset();
}

/*******************************************************************************
 * UART FUNCTIONS
 ******************************************************************************/

/* MCC muxes PA09 to SERCOM0 PAD1 correctly, but leaves PINCFG.INEN clear, so
 * the pin's input buffer stays off and the receiver never sees a start bit.
 * The I2C pins beside it are given INEN because the application reads them;
 * the UART pins were generated as if only transmission mattered. Enable it
 * here rather than editing generated code. Must run after SYS_Initialize(),
 * which is what writes PINCFG. The durable fix is to mark PA09 as an input in
 * the MCC pin manager and regenerate. */
static void uart_rx_pin_init(void) {
    PORT_REGS->GROUP[0].PORT_PINCFG[9] |= PORT_PINCFG_INEN_Msk;
}

static void uart_putc(char c) {
    uint32_t timeout = 50000;
    while(!(SERCOM0_REGS->USART_INT.SERCOM_INTFLAG & SERCOM_USART_INT_INTFLAG_DRE_Msk)) {
        if(--timeout == 0) return;
    }
    SERCOM0_REGS->USART_INT.SERCOM_DATA = c;

    /* The receive buffer holds only a couple of characters, so it is drained
     * on every character sent, roughly every 87 us at 115200 baud. */
    uart_poll_rx();

    /* Redrawing the screen occupies most of a cycle, far longer than a button
     * press. Sample SW1 here too, otherwise presses landing during the redraw
     * are never seen. One character is ~87 us at 115200 baud, so every 128th
     * call is roughly an 11 ms sample period, which also spaces out bounce. */
    static uint8_t poll_div = 0;
    if(++poll_div >= 128U) {
        poll_div = 0;
        sw1_sample();
    }
}

static void print(const char* s) {
    while(*s) { if(*s == '\n') uart_putc('\r'); uart_putc(*s++); }
}

static void println(const char* s) { print(s); print("\n"); }

static void print_int(int32_t v) {
    char buf[12]; int i = 0;
    if(v < 0) { uart_putc('-'); v = -v; }
    if(v == 0) { uart_putc('0'); return; }
    while(v > 0) { buf[i++] = '0' + (v % 10); v /= 10; }
    while(i > 0) uart_putc(buf[--i]);
}

static void print_hex(uint16_t v, int digits) {
    const char hex[] = "0123456789ABCDEF";
    print("0x");
    for(int i = (digits-1)*4; i >= 0; i -= 4) uart_putc(hex[(v >> i) & 0xF]);
}

static void print_pad(int32_t v, int width) {
    int len = 0; int32_t temp = v;
    if(temp == 0) len = 1;
    else { if(temp < 0) { len++; temp = -temp; } while(temp > 0) { len++; temp /= 10; } }
    print_int(v);
    for(int i = len; i < width; i++) uart_putc(' ');
}

static void clear(void) { print("\033[2J\033[H"); }

/*******************************************************************************
 * RGB1 LED (Common Cathode: HIGH = ON)
 ******************************************************************************/
#define RGB_RED_PIN   (1U << 9U)   /* PB09 */
#define RGB_GREEN_PIN (1U << 4U)   /* PA04 */
#define RGB_BLUE_PIN  (1U << 5U)   /* PA05 */

#define RGB_RED_ON()    PORT_REGS->GROUP[1].PORT_OUTSET = RGB_RED_PIN
#define RGB_RED_OFF()   PORT_REGS->GROUP[1].PORT_OUTCLR = RGB_RED_PIN
#define RGB_GREEN_ON()  PORT_REGS->GROUP[0].PORT_OUTSET = RGB_GREEN_PIN
#define RGB_GREEN_OFF() PORT_REGS->GROUP[0].PORT_OUTCLR = RGB_GREEN_PIN
#define RGB_BLUE_ON()   PORT_REGS->GROUP[0].PORT_OUTSET = RGB_BLUE_PIN
#define RGB_BLUE_OFF()  PORT_REGS->GROUP[0].PORT_OUTCLR = RGB_BLUE_PIN

static void rgb_init(void) {
    PORT_REGS->GROUP[1].PORT_DIRSET = RGB_RED_PIN;
    PORT_REGS->GROUP[0].PORT_DIRSET = RGB_GREEN_PIN | RGB_BLUE_PIN;
    RGB_RED_OFF(); RGB_GREEN_OFF(); RGB_BLUE_OFF();
}

static void rgb_off(void)    { RGB_RED_OFF(); RGB_GREEN_OFF(); RGB_BLUE_OFF(); }
static void rgb_red(void)    { RGB_RED_ON();  RGB_GREEN_OFF(); RGB_BLUE_OFF(); }
static void rgb_green(void)  { RGB_RED_OFF(); RGB_GREEN_ON();  RGB_BLUE_OFF(); }
static void rgb_blue(void)   { RGB_RED_OFF(); RGB_GREEN_OFF(); RGB_BLUE_ON();  }
static void rgb_yellow(void) { RGB_RED_ON();  RGB_GREEN_ON();  RGB_BLUE_OFF(); }
static void rgb_cyan(void)   { RGB_RED_OFF(); RGB_GREEN_ON();  RGB_BLUE_ON();  }
static void rgb_white(void)  { RGB_RED_ON();  RGB_GREEN_ON();  RGB_BLUE_ON();  }

/*******************************************************************************
 * BUZZER & ADC
 ******************************************************************************/
#if BUZZER_ENABLED
static void beep(uint16_t freq, uint16_t ms) {
    uint32_t half = 500000/freq, cycles = (uint32_t)freq*ms/1000;
    for(uint32_t i = 0; i < cycles; i++) {
        BUZZER_ON(); delay_us(half); BUZZER_OFF(); delay_us(half);
    }
}
#endif

/* MCC configures the ADC reference as INTVCC1 (VDDANA/2 = 1.65 V) with gain
 * 1x, but VR1 swings the full 0-3.3 V. Every voltage above 1.65 V therefore
 * converts to full scale, so roughly half the knob travel reads 100% and the
 * knob only appears to respond near one end. DIV2 halves the input instead,
 * mapping the whole travel onto the reference so the response is linear.
 * ADC_ChannelSelect() only rewrites MUXPOS/MUXNEG, so this gain setting
 * survives every later channel select. */
static void adc_input_gain_init(void) {
    uint32_t inputctrl = ADC_REGS->ADC_INPUTCTRL;
    inputctrl &= ~ADC_INPUTCTRL_GAIN_Msk;
    inputctrl |= ADC_INPUTCTRL_GAIN_DIV2;
    ADC_REGS->ADC_INPUTCTRL = inputctrl;
    while((ADC_REGS->ADC_STATUS & ADC_STATUS_SYNCBUSY_Msk) != 0U) {
        /* Wait for synchronization */
    }
}

static uint8_t read_pot(void) {
    ADC_ChannelSelect(ADC_POSINPUT_PIN1, ADC_NEGINPUT_GND);
    /* ADC runs free-running, so drop any result finished before the channel
     * select above, otherwise the first read back can be a stale sample. */
    ADC_REGS->ADC_INTFLAG = ADC_INTFLAG_RESRDY_Msk;
    ADC_ConversionStart();
    while(!ADC_ConversionStatusGet());

    uint32_t pct = (uint32_t)ADC_ConversionResultGet() * 100U / 4095U;
    if(pct > 100U) pct = 100U;
    /* VR1 on this board reads full scale when turned fully left, so invert
     * the raw percentage to give "turn right = more throttle". */
    return (uint8_t)(100U - pct);
}

/*******************************************************************************
 * BUTTONS - SW1=PB10 (CAN error trigger), SW2=PA15 (brake)
 ******************************************************************************/
static void btn_init(void) {
    /* SW1 on PB10 - simulated CAN error trigger */
    PORT_REGS->GROUP[1].PORT_DIRCLR = (1U << 10U);
    PORT_REGS->GROUP[1].PORT_PINCFG[10] = PORT_PINCFG_INEN_Msk | PORT_PINCFG_PULLEN_Msk;
    PORT_REGS->GROUP[1].PORT_OUTSET = (1U << 10U);
    /* SW2 on PA15 */
    PORT_REGS->GROUP[0].PORT_DIRCLR = (1U << 15U);
    PORT_REGS->GROUP[0].PORT_PINCFG[15] = PORT_PINCFG_INEN_Msk | PORT_PINCFG_PULLEN_Msk;
    PORT_REGS->GROUP[0].PORT_OUTSET = (1U << 15U);
}

static bool sw1(void) { return ((PORT_REGS->GROUP[1].PORT_IN >> 10U) & 1U) == 0; }
static bool sw2(void) { return ((PORT_REGS->GROUP[0].PORT_IN >> 15U) & 1U) == 0; }

/*******************************************************************************
 * CAN FAULT CONFINEMENT SIMULATION (S06: Error Active -> Error Passive -> Bus
 * Off), driven by a software Transmit Error Counter - one independently per
 * CAN message, not one shared TEC. Real fault confinement isolates a fault to
 * the node that has it; a Bus Off ECU does not take the rest of the network
 * down with it. Modelling that needs at least one independent state machine
 * per node, so each of the three messages below is treated as its own node.
 *
 * SW1 is edge-triggered and always targets Node 0 (ENGINE_RPM): each press
 * adds one simulated error to that node only. The other two nodes are only
 * reachable remotely (E1/E2, see REMOTE CONTROL OVER UART below) - with a
 * DS4 in hand there are buttons to spare, so the single board button stays a
 * simple, predictable fallback rather than growing a node-select mode of its
 * own. Cycles without an error let a node's counter decay back toward Error
 * Active. No real CAN fault injection.
 *
 * The state is not only displayed, it gates that node's transmission the way
 * the protocol does:
 *   Error Active  - transmits every cycle, signals errors with an active
 *                   (dominant) error flag.
 *   Error Passive - still transmits, but must wait the suspend transmission
 *                   period after each frame, so it gets fewer slots. Its
 *                   error flag is passive (recessive) and cannot disturb
 *                   other nodes. Modelled here as every other cycle.
 *   Bus Off       - takes no part in bus activity and transmits nothing. The
 *                   TEC no longer decays, because decay in the protocol comes
 *                   from successful transmissions. Recovery is automatic and
 *                   affects only that node - the other two keep transmitting
 *                   on schedule the whole time, which is the visible proof
 *                   that a fault stays confined to the node that has it.
 *
 * Timings are expressed in bus cycles rather than bit times, so the
 * behaviour is observable by eye. That is a teaching abstraction, not a
 * bit-accurate model of the protocol.
 *
 * A "bus cycle" used to be one pass of the main loop. v4.0 decoupled the
 * two: the main loop now runs roughly ten times faster, so counting loop
 * passes would have made the TEC decay ten times faster in real seconds and
 * shortened Bus Off recovery from about ten seconds to one, changing a
 * carefully paced teaching demonstration for no reason. The bus cycle is now
 * a fixed wall-clock period instead, measured with SysTick, which keeps
 * every number below meaning exactly what it meant before.
 ******************************************************************************/
#define CAN_BUS_CYCLE_MS   500   /* one simulated bus cycle - was one loop pass */
#define TEC_ERROR_INCREMENT 8    /* TEC added per simulated error (SW1/E press) */
#define TEC_DECAY_PER_CYCLE  1   /* TEC removed per cycle with no error */
#define TEC_MAX              255
#define TEC_PASSIVE_THRESHOLD 128 /* TEC >= this: ERROR PASSIVE */
#define TEC_BUSOFF_THRESHOLD  255 /* TEC >= this: BUS OFF */
/* Stands in for the protocol's 128 occurrences of 11 consecutive recessive
 * bits, which at real bit rates would pass far too quickly to observe. */
#define BUS_OFF_RECOVERY_CYCLES 20

static const char* const CAN_NODE_LABELS[CAN_NODE_COUNT] = {
    "ENGINE_RPM (0x0C0)",
    "VEHICLE_SPEED (0x0D0)",
    "THROTTLE_BRAKE (0x0F0)"
};

/* Short form for the fixed-width per-node table in show_fault_state();
 * CAN_NODE_LABELS above is too long to keep that table's columns aligned. */
static const char* const CAN_NODE_SHORT_LABELS[CAN_NODE_COUNT] = {
    "ENGINE_RPM",
    "VEHICLE_SPEED",
    "THROTTLE_BRAKE"
};

typedef struct {
    uint8_t tec;
    uint8_t bus_off_recovery;
    bool    passive_slot;      /* alternates for suspend transmission */
    uint8_t pending_errors;    /* presses/E-commands not yet folded into tec */
} can_node_state_t;

static can_node_state_t nodes[CAN_NODE_COUNT];   /* zero-initialized: all Error Active */

/* Counts one press per falling edge of SW1, always into Node 0. Called from
 * both the inter-cycle wait and from uart_putc() during the screen redraw,
 * so that a press is seen no matter where in the cycle it happens. Callers
 * must space their calls out by several milliseconds; that spacing is what
 * debounces the switch. */
static void sw1_sample(void) {
    static bool prev = false;
    bool cur = sw1();
    if(cur && !prev && nodes[CAN_NODE_ENGINE_RPM].pending_errors < 255) {
        nodes[CAN_NODE_ENGINE_RPM].pending_errors++;
    }
    prev = cur;
}

/* Waits ms milliseconds, sampling SW1 and draining the UART receive buffer
 * while it does.
 *
 * The step used to be SW1_SAMPLE_MS, which rounded the wait UP to a whole
 * multiple of it: any request shorter than 20 ms still waited 20 ms. That
 * was invisible while UPDATE_INTERVAL was 120, and would have silently
 * capped the loop at 50 Hz the moment it was lowered below 20. Stepping by
 * 1 ms and sampling SW1 on the SW1_SAMPLE_MS boundaries keeps the polling
 * cadence identical while making the wait itself accurate. */
static void delay_ms_sampling_sw1(uint32_t ms) {
    for(uint32_t elapsed = 0; elapsed < ms; elapsed++) {
        if((elapsed % SW1_SAMPLE_MS) == 0) sw1_sample();
        /* Nothing is being transmitted during this wait, so uart_putc() is
         * not draining the receive buffer; do it here between milliseconds. */
        uart_poll_rx();
        delay_us(1000);
    }
}

static const char* can_fault_state_str(uint8_t tec_val) {
    if(tec_val >= TEC_BUSOFF_THRESHOLD)        return "BUS OFF";
    else if(tec_val >= TEC_PASSIVE_THRESHOLD)  return "ERROR PASSIVE";
    else                                        return "ERROR ACTIVE";
}

static bool can_is_bus_off(uint8_t tec_val) { return tec_val >= TEC_BUSOFF_THRESHOLD; }
static bool can_is_error_passive(uint8_t tec_val) {
    return (tec_val >= TEC_PASSIVE_THRESHOLD) && (tec_val < TEC_BUSOFF_THRESHOLD);
}

/* Advances one node's TEC once per main-loop cycle: +8 per press/E-command
 * collected since the last call (capped at 255), otherwise -1 (floored at
 * 0). While that node is bus off its counter is frozen and its own recovery
 * wait runs instead - the other nodes are untouched either way. */
static void update_can_fault_state(uint8_t node) {
    can_node_state_t* n = &nodes[node];

    if(can_is_bus_off(n->tec)) {
        /* Off the bus: nothing is transmitted, so nothing can decay the TEC,
         * and further error triggers are meaningless until recovery. */
        n->pending_errors = 0;
        n->bus_off_recovery++;
        if(n->bus_off_recovery >= BUS_OFF_RECOVERY_CYCLES) {
            n->bus_off_recovery = 0;
            n->tec = 0;                      /* rejoin the bus as Error Active */
        }
        return;
    }

    if(n->pending_errors > 0) {
        uint16_t next = (uint16_t)n->tec + (uint16_t)TEC_ERROR_INCREMENT * n->pending_errors;
        n->tec = (next > TEC_MAX) ? TEC_MAX : (uint8_t)next;
        n->pending_errors = 0;
        if(can_is_bus_off(n->tec)) n->bus_off_recovery = 0;   /* start the recovery wait */
    } else if(n->tec > 0) {
        n->tec -= TEC_DECAY_PER_CYCLE;
    }
}

/* Whether this node may put a frame on the bus this cycle. Call exactly once
 * per cycle for a given node: the Error Passive case alternates to model the
 * suspend transmission period that follows every frame from a passive node.
 * In this file that's naturally satisfied because each node's message only
 * comes up for transmission once every three cycles (the round-robin), so
 * this is called at most once per node per cycle regardless. */
static bool can_tx_allowed(uint8_t node) {
    can_node_state_t* n = &nodes[node];
    if(can_is_bus_off(n->tec)) return false;
    if(can_is_error_passive(n->tec)) {
        n->passive_slot = !n->passive_slot;
        return n->passive_slot;
    }
    return true;
}

/*******************************************************************************
 * REMOTE CONTROL OVER UART
 *
 * One knob and two buttons runs out quickly. SERCOM0 already has RXEN set and
 * PA09 is wired to the MCP2221A bridge, so a host can drive the simulation
 * over the same USB serial link that carries the display, with no hardware or
 * MCC change. tools/ds4_control.py drives it from a DualShock 4.
 *
 * Line protocol, one command per line, terminated by CR or LF. Values are
 * always three digits, zero padded:
 *   T000-T100  throttle percent             (stands in for the VR1 knob)
 *   B000-B100  brake strength, 000 released (stands in for SW2, but analogue)
 *   E          trigger one simulated CAN error on Node 0, same as an SW1 press
 *   E1 / E2    trigger one simulated CAN error on Node 1 / Node 2 - the two
 *              nodes SW1 cannot reach, since it is fixed to Node 0
 *   L          release remote control, hand back to the knob and buttons
 *
 * Values are absolute rather than incremental, so a dropped or rejected line
 * is corrected by the next one instead of leaving a lasting offset. The host
 * is expected to resend continuously rather than only on change. Control
 * lapses after REMOTE_TIMEOUT_MS without a command, so the board returns
 * to its own controls if the host disconnects mid-session.
 ******************************************************************************/
/* A real timeout in milliseconds, now that SysTick measures elapsed time.
 *
 * This used to count main-loop passes, and the count had to be guessed from
 * an assumed loop period: v3.3 used 24, which lapsed every few seconds on
 * hardware even though the host resends every 50 ms; v3.5 raised it to 200,
 * which still lapsed; v3.6 went to 3000 and added the accepted/rejected
 * counters to tell "the loop is slower than assumed" apart from "the lines
 * are being rejected". Every one of those was a proxy for a clock nobody
 * had. Two seconds of real silence is unambiguous - the host resends at
 * 20 Hz, so this is 40 missed messages - and it no longer changes meaning
 * when the loop speeds up or slows down. */
#define REMOTE_TIMEOUT_MS  2000
#define REMOTE_LINE_MAX       8

static bool     remote_active = false;
static uint8_t  remote_throttle = 0;
static uint8_t  remote_brake = 0;
static uint32_t remote_idle_ms = 0;
static uint16_t remote_accepted_count = 0;  /* valid T/B/E/L lines seen, saturates */
static uint16_t remote_rejected_count = 0;  /* lines that failed validation, saturates */

/* Applies one completed command line, rejecting anything that is not exactly
 * "T###", "B###", "E", "E1", "E2" or "L".
 *
 * The fixed three digits on T/B are deliberate. The receive buffer holds
 * only a couple of characters and a busy cycle can still drop one, and a
 * lenient parser turns that into a plausible wrong value rather than an
 * error: "T080" losing a character became "T80" and read as 80 percent when
 * 80 was meant to be 080. Requiring an exact width makes a dropped character
 * fail the length check instead, so the line is discarded and the host's
 * next resend corrects it. Values are absolute, so discarding is always
 * safe. The same reasoning applies to E's node digit: it must be exactly
 * "E", "E1" or "E2", nothing else, so a garbled line is dropped rather than
 * silently landing on the wrong node. */
static void remote_apply(const char* line) {
    char cmd = line[0];
    bool accepted = false;

    if(cmd == 'L' || cmd == 'l') {
        if(line[1] == '\0') {                    /* must be the whole line */
            remote_active = false;
            remote_throttle = 0;
            remote_brake = 0;
            accepted = true;
        }
    } else if(cmd == 'E' || cmd == 'e') {
        uint8_t node = CAN_NODE_ENGINE_RPM;      /* bare "E" matches SW1's fixed target */
        bool node_ok = true;
        if(line[1] != '\0') {
            if(line[1] < '0' || line[1] > '2' || line[2] != '\0') node_ok = false;
            else node = (uint8_t)(line[1] - '0');
        }
        if(node_ok) {
            if(nodes[node].pending_errors < 255) nodes[node].pending_errors++;
            remote_active = true;
            remote_idle_ms = 0;
            accepted = true;
        }
    } else if(cmd == 'T' || cmd == 't' || cmd == 'B' || cmd == 'b') {
        uint16_t value = 0;
        bool digits_ok = true;
        for(uint8_t i = 1; i <= 3 && digits_ok; i++) {
            if(line[i] < '0' || line[i] > '9') digits_ok = false;   /* wrong digit count */
            else value = value * 10U + (uint16_t)(line[i] - '0');
        }
        if(digits_ok && line[4] == '\0' && value <= 100U) {
            if(cmd == 'T' || cmd == 't') remote_throttle = (uint8_t)value;
            else                         remote_brake = (uint8_t)value;
            remote_active = true;
            remote_idle_ms = 0;
            accepted = true;
        }
    }

    /* Diagnostic (v3.6): if remote control still lapses, these counters
     * distinguish "most lines are being rejected, so the idle timer rarely
     * resets" from a genuine gap in the host's output. The loop-period half
     * of the original ambiguity is gone in v4.0 - REMOTE_TIMEOUT_MS is real
     * milliseconds now - so a lapse with a low rejected count means the host
     * really did go quiet. Saturate rather than wrap so a long session still
     * reads sensibly, at the cost of losing precision after 65535. */
    if(accepted) {
        if(remote_accepted_count < 65535U) remote_accepted_count++;
    } else {
        if(remote_rejected_count < 65535U) remote_rejected_count++;
    }
}

/* Drains the receive buffer. Called from uart_putc() and from the inter-cycle
 * wait rather than once per cycle, because the hardware holds only a couple of
 * characters and a cycle is dominated by the screen redraw. */
static void uart_poll_rx(void) {
    static char line[REMOTE_LINE_MAX];
    static uint8_t len = 0;

    /* Overflow and framing errors latch, so clear them or reception never
     * restarts after the host reconnects or sends at the wrong rate. */
    uint16_t status = SERCOM0_REGS->USART_INT.SERCOM_STATUS;
    if((status & (SERCOM_USART_INT_STATUS_BUFOVF_Msk |
                  SERCOM_USART_INT_STATUS_FERR_Msk |
                  SERCOM_USART_INT_STATUS_PERR_Msk)) != 0U) {
        SERCOM0_REGS->USART_INT.SERCOM_STATUS = status;
        len = 0;                    /* anything mid-line is now suspect */
    }

    while((SERCOM0_REGS->USART_INT.SERCOM_INTFLAG &
           SERCOM_USART_INT_INTFLAG_RXC_Msk) != 0U) {
        char c = (char)SERCOM0_REGS->USART_INT.SERCOM_DATA;

        if(c == '\n' || c == '\r') {
            if(len > 0U) {
                line[len] = '\0';
                remote_apply(line);
                len = 0;
            }
        } else if(len < (REMOTE_LINE_MAX - 1U)) {
            line[len++] = c;
        } else {
            len = 0;                /* overlong line, resynchronise */
        }
    }
}

/*******************************************************************************
 * VEHICLE SIMULATION STATE
 ******************************************************************************/
static uint16_t rpm = 850;
static uint8_t speed = 0, throttle = 0;
/* The actual brake command in effect this cycle (0-100%), whichever source
 * fed it (SW2 or remote). Exposed as a global, not local to update(), so it
 * can be shown on UART - this is what let a "confirmed 0%" report from the
 * DS4 --probe raw axis value be checked against what the board actually
 * received, since those can disagree if the PC-side raw-to-percent mapping
 * assumes the wrong trigger range for a given controller/driver. */
static uint8_t brake_level = 0;
static bool brake = false, manual = false;

/* Authoritative physics state (mm/s). "speed" (km/h, uint8_t) above is a
 * derived display/CAN-payload value recomputed from this every cycle, so
 * everything already reading "speed" needs no change. */
static int32_t speed_mmps = 0;

/* CAN CRC-15 calculation */
static uint16_t crc15(uint16_t id, uint8_t dlc, uint8_t* data) {
    uint16_t crc = 0;
    for(int i = 10; i >= 0; i--) {
        uint8_t n = ((id >> i) & 1) ^ ((crc >> 14) & 1);
        crc = (crc << 1) & 0x7FFF;
        if(n) crc ^= 0x4599;
    }
    for(int i = 3; i >= 0; i--) {
        uint8_t n = ((dlc >> i) & 1) ^ ((crc >> 14) & 1);
        crc = (crc << 1) & 0x7FFF;
        if(n) crc ^= 0x4599;
    }
    for(int b = 0; b < dlc; b++) {
        for(int i = 7; i >= 0; i--) {
            uint8_t n = ((data[b] >> i) & 1) ^ ((crc >> 14) & 1);
            crc = (crc << 1) & 0x7FFF;
            if(n) crc ^= 0x4599;
        }
    }
    return crc;
}

/* Update vehicle state based on inputs */
static void update(uint32_t dt_ms) {
    /* Remote control lapses if the host goes quiet, so an unplugged cable
     * cannot leave the throttle stuck at its last commanded value. */
    if(remote_active) {
        remote_idle_ms += dt_ms;
        if(remote_idle_ms >= REMOTE_TIMEOUT_MS) {
            remote_active = false;
            remote_throttle = 0;
            remote_brake = 0;
        }
    }

    if(remote_active) {
        throttle = remote_throttle;
        brake_level = remote_brake;          /* analogue, unlike SW2 */
    } else {
        throttle = read_pot();
        brake_level = sw2() ? 100U : 0U;
    }

    /* Both deadzones are 0 as of v4.2, so these are effectively "> 0" - the
     * pedals act on the first percent of travel. See THROTTLE_DEADZONE's own
     * comment for what a non-zero value would be guarding against.
     *
     * Note that braking wins over throttle: s2 suppresses the accelerating
     * branch outright, and with no deadzone even 1% of brake now does that. */
    bool s2 = (brake_level > BRAKE_DEADZONE);
    bool accelerating = !s2 && (throttle > THROTTLE_DEADZONE);

    if(accelerating || s2) manual = true;

#if AUTO_DEMO_ENABLED
    if(!manual) {
        /* Auto demo mode: drives itself until a control is touched. Keeps
         * speed_mmps in sync with the demo's own speed so the physics block
         * below picks up smoothly, not from a stale value, the moment a
         * control is first touched and manual becomes true. */
        static uint8_t phase = 0;
        static uint16_t tick = 0;
        brake = false; LED4_OFF();
        tick++;
        switch(phase) {
            case 0: rpm = 850; speed = 0; if(tick > 5) { phase = 1; tick = 0; } break;
            case 1: rpm = 1000 + speed * 20; if(speed < 80) speed += 3; if(speed >= 80) { phase = 2; tick = 0; } break;
            case 2: rpm = 2200; speed = 80; if(tick > 8) { phase = 3; tick = 0; } break;
            case 3: brake = true; if(rpm > 800) rpm -= 150; if(speed > 5) speed -= 5; else { speed = 0; brake = false; phase = 0; tick = 0; } break;
        }
        speed_mmps = (int32_t)speed * 10000 / 36;
    } else
#endif
    {
    brake = s2;
    if(s2) LED4_ON(); else LED4_OFF();

    /* Longitudinal force balance (see VEHICLE PHYSICS block above for the
     * derivation of every constant here). Propulsion, braking, drag and
     * rolling resistance are summed into one net force each cycle; the
     * vehicle's speed is whatever that net force integrates to, not a
     * target it is steered toward. Top speed and creep speed are both
     * emergent equilibria of this same balance, not separate rules. */
    int32_t f_drive_mn;
    int32_t f_brake_mn = 0;

    if(s2) {
        f_drive_mn = 0;
        f_brake_mn = (int32_t)((int64_t)MAX_BRAKE_FORCE_MN * brake_level / 100);
    } else if(accelerating) {
        /* Constant-power engine, capped by a low-speed traction limit (see
         * ENGINE_POWER_MN_MMPS/MAX_LAUNCH_FORCE_MN derivation above): this is
         * what makes acceleration strong from a stop and taper toward the
         * top-speed calibration point, instead of being stuck at a flat force
         * sized only for cruising at 180 km/h. */
        int32_t full_throttle_force_mn;
        if(speed_mmps <= 0) {
            full_throttle_force_mn = MAX_LAUNCH_FORCE_MN;
        } else {
            int64_t power_limited_mn = ENGINE_POWER_MN_MMPS / speed_mmps;
            full_throttle_force_mn = (power_limited_mn < MAX_LAUNCH_FORCE_MN)
                ? (int32_t)power_limited_mn : MAX_LAUNCH_FORCE_MN;
        }
        f_drive_mn = (int32_t)((int64_t)full_throttle_force_mn * throttle / 100);
    } else {
        /* Throttle at/below the deadzone and not braking. A torque converter
         * only pushes forward near a stop, so idle creep only applies below
         * IDLE_CREEP_THRESHOLD_MMPS. Above it there is no forward push, and
         * a negative f_drive_mn here adds ENGINE_BRAKING_FORCE_MN on top of
         * drag/rolling resistance (both subtracted the same way below). */
        f_drive_mn = (speed_mmps < IDLE_CREEP_THRESHOLD_MMPS)
            ? IDLE_CREEP_FORCE_MN : -ENGINE_BRAKING_FORCE_MN;
    }

    /* Quadratic drag needs a 64-bit intermediate: speed_mmps can reach
     * ~50,000 (50 m/s), and squared that is ~2.5e9, over int32_t range. */
    int64_t v = speed_mmps;
    int32_t f_drag_mn = (int32_t)((DRAG_K_MN_PER_MPS2 * v * v) / 1000000);
    int32_t f_roll_mn = (speed_mmps > 0) ? ROLLING_RESIST_MN : 0;

    int32_t f_net_mn = f_drive_mn - f_brake_mn - f_drag_mn - f_roll_mn;
    int32_t a_mmps2 = f_net_mn / MASS_KG;   /* mN / kg = mm/s^2, exactly */

    /* Real elapsed time, scaled by the deliberate 1.5x simulation speed. The
     * loop's period varies a lot now - a cycle that redraws the OLED or
     * reprints the human screen is far longer than one that only sends the
     * telemetry line - and using the measured value is exactly what keeps
     * that from changing how the car behaves. */
    uint32_t sim_dt_ms = (dt_ms * TIME_SCALE_NUM) / TIME_SCALE_DEN;
    speed_mmps += (int32_t)(((int64_t)a_mmps2 * sim_dt_ms) / 1000);
    if(speed_mmps < 0) speed_mmps = 0;
    if(speed_mmps > SPEED_MMPS_SAFETY_CAP) speed_mmps = SPEED_MMPS_SAFETY_CAP;

    speed = (uint8_t)(speed_mmps * 36 / 10000);   /* mm/s -> km/h */
    rpm = 850 + (uint16_t)speed * 20;
    }

    /* RGB LED color based on speed/brake */
    if(brake)         rgb_red();
    else if(speed>70) rgb_yellow();
    else if(speed>50) rgb_green();
    else if(speed>30) rgb_cyan();
    else if(speed>10) rgb_blue();
    else              rgb_white();
}

/*******************************************************************************
 * TERMINAL DISPLAY
 ******************************************************************************/
static void show_title(void) {
    println("");
    println("============================================================");
    println("           CAN BUS PROTOCOL - EDUCATIONAL SIMULATION");
    println("============================================================");
    println("");
}

static void show_controls(void) {
    println("CONTROLS:");
    println("  [VR1] Turn = ACCELERATE (left=none, right=max rate)");
    println("  [SW2] Hold = BRAKE (overrides acceleration)");
    println("  [SW1] Press = Trigger CAN error on Node 0 / ENGINE_RPM (+8 TEC)");
    println("  [UART] T/B<0-100>, E/E1/E2 error on Node 0/1/2, L release");
    println("");
}

/*******************************************************************************
 * TELEMETRY
 *
 * One compact line per loop cycle for a host program to parse. It exists
 * because the human-readable screen below is far too expensive to print at
 * the rate a host dashboard wants: a full screen is around 2 kB, which is
 * ~200 ms at 115200 baud, so printing it every cycle capped the whole system
 * at two or three updates a second and made the visualizer feel laggy.
 *
 * This line is ~60 bytes, about 5 ms, so it can go out every cycle while the
 * human screen drops to once every HUMAN_SCREEN_EVERY cycles.
 *
 * Format - fixed field order, comma separated, "$V" prefix so a host can
 * pick it out of the human-readable text it is interleaved with:
 *
 *   $V,rpm,speed,thr,brk,blvl,tec0,tec1,tec2,rem,sw1,sw2,ok,rej,node,tx,id,dlc,data,crc,dt
 *
 *   rpm   engine rpm            tec0-2 per-node transmit error counters
 *   speed km/h                  rem    1 = remote control active
 *   thr   throttle %            sw1,sw2 board buttons, 1 = pressed
 *   brk   1 = braking           ok,rej  remote lines accepted / rejected
 *   blvl  brake strength %      node   node whose turn it is (0-2)
 *                               tx     1 = it was allowed to transmit
 *   id    CAN id, hex           data   payload bytes, hex, may be empty
 *   dlc   payload length        crc    CRC-15, hex
 *   dt    milliseconds this loop cycle actually took (SysTick)
 *
 * dt is there so the loop rate is a measurement on the dashboard rather than
 * an estimate in a comment. Every previous attempt to reason about this
 * board's timing was guesswork that turned out wrong; this makes the real
 * number visible while the thing is running.
 *
 * Adding or reordering a field is a breaking change for tools/ds4_control.py,
 * which parses this positionally - update both together. New fields go on
 * the END, so existing positions keep their meaning.
 ******************************************************************************/
static void show_telemetry(uint16_t can_id, uint8_t dlc, uint8_t* data,
                           uint16_t crc_val, uint8_t current_node, bool tx_allowed,
                           uint32_t dt_ms) {
    print("$V,");
    print_int(rpm);                 uart_putc(',');
    print_int(speed);               uart_putc(',');
    print_int(throttle);            uart_putc(',');
    print_int(brake ? 1 : 0);       uart_putc(',');
    print_int(brake_level);         uart_putc(',');
    for(uint8_t n = 0; n < CAN_NODE_COUNT; n++) { print_int(nodes[n].tec); uart_putc(','); }
    print_int(remote_active ? 1 : 0);   uart_putc(',');
    print_int(sw1() ? 1 : 0);           uart_putc(',');
    print_int(sw2() ? 1 : 0);           uart_putc(',');
    print_int(remote_accepted_count);   uart_putc(',');
    print_int(remote_rejected_count);   uart_putc(',');
    print_int(current_node);            uart_putc(',');
    print_int(tx_allowed ? 1 : 0);      uart_putc(',');
    print_hex(can_id, 3);               uart_putc(',');
    print_int(dlc);                     uart_putc(',');
    for(uint8_t i = 0; i < dlc; i++) print_hex(data[i], 2);
    uart_putc(',');
    print_hex(crc_val, 4);              uart_putc(',');
    print_int((int32_t)dt_ms);
    println("");
}

static void show_status(void) {
    println("------------------------------------------------------------");
    println("VEHICLE STATUS:");
    println("");
    print("  Engine RPM:     "); print_pad(rpm, 6); println("");
    print("  Speed:          "); print_pad(speed, 3); println(" km/h");
    print("  Throttle:       "); print_pad(throttle, 3); println(" %");
    print("  Brake:          "); print(brake ? "ENGAGED  (" : "Released (");
    print_int(brake_level); println("%)");
#if AUTO_DEMO_ENABLED
    print("  Mode:           "); println(manual ? "MANUAL" : "AUTO DEMO");
#else
    print("  Mode:           "); println("MANUAL");
#endif
    println("");
    print("  Input source:   ");
    println(remote_active ? "REMOTE (UART host)" : "LOCAL (knob + buttons)");
    print("  Remote lines:   "); print_int(remote_accepted_count); print(" ok / ");
    print_int(remote_rejected_count); println(" rejected (diagnostic, see agent.md)");
    print("  SW1(err trig): "); print(sw1() ? "PRESSED  " : "---      ");
    print("  SW2(brake): "); println(sw2() ? "PRESSED" : "---");
    println("");
}

/* Prints s, then pads with spaces to width so subsequent table columns line
 * up. Mirrors print_pad()'s number-padding for strings. */
static void print_str_pad(const char* s, int width) {
    int len = 0;
    print(s);
    while(s[len] != '\0') len++;
    for(int i = len; i < width; i++) uart_putc(' ');
}

/* One compact line per node instead of a full ~8-line block per node: with
 * three nodes, repeating the old single-node block three times over roughly
 * tripled the UART text this prints every cycle. This mattered because the
 * physics dt (PHYSICS_DT_MS) is a fixed estimate of the real loop period,
 * not something measured live - no SysTick/TC peripheral is configured to
 * measure it - so a slower real loop (more printing) drifts the vehicle's
 * real-seconds behaviour away from what that estimate assumes.
 * Keeping this section's footprint close to a single line per node avoids
 * quietly inflating that gap again. */
static void show_fault_state(void) {
    println("------------------------------------------------------------");
    println("CAN FAULT CONFINEMENT (per node):");
    println("");
    print("  Node  "); print_str_pad("Message", 17); print_str_pad("TEC", 5);
    print_str_pad("State", 15); println("Transmitting");
    for(uint8_t n = 0; n < CAN_NODE_COUNT; n++) {
        uint8_t node_tec = nodes[n].tec;
        char num[2] = { (char)('0' + n), '\0' };
        print("  "); print_str_pad(num, 6);
        print_str_pad(CAN_NODE_SHORT_LABELS[n], 17);
        print_pad(node_tec, 5);
        print_str_pad(can_fault_state_str(node_tec), 15);
        if(can_is_bus_off(node_tec)) {
            print("NO, recovery in "); print_int(BUS_OFF_RECOVERY_CYCLES - nodes[n].bus_off_recovery);
            println(" cycles");
        } else if(can_is_error_passive(node_tec)) {
            println("REDUCED (suspend tx)");
        } else {
            println("YES");
        }
    }
    println("");
    println("(Bus Off state: TEC frozen, decay comes from successful tx.");
    println(" Recovery here is cycle-based, a teaching stand-in for the real");
    println(" protocol's 128 x 11 consecutive recessive bits.)");
    println("");
}

/* Printed in place of a frame on cycles where the fault state blocks the
 * transmission, so the state change is visible as an effect, not just a label */
static void show_tx_blocked(uint8_t node, bool is_bus_off) {
    println("------------------------------------------------------------");
    if(is_bus_off) {
        print("NO FRAME - "); print(CAN_NODE_LABELS[node]); println(" IS BUS OFF");
        println("");
        println("  A bus off node takes no part in bus activity. It cannot");
        println("  transmit, and its TEC no longer decays, because decay comes");
        println("  from successful transmissions. The other two nodes are");
        println("  unaffected and keep transmitting on schedule.");
    } else {
        print("NO FRAME - "); print(CAN_NODE_LABELS[node]); println(" SUSPEND TRANSMISSION");
        println("");
        println("  An Error Passive node must wait the suspend transmission");
        println("  period after each frame before starting another one.");
    }
    println("");
}

static void show_can(uint16_t id, const char* name, uint8_t dlc, uint8_t* data) {
    LED1_ON();
#if BUZZER_ENABLED
    beep(3000, 5);
#endif
    
    println("------------------------------------------------------------");
    println("CAN FRAME TRANSMITTED:");
    println("");
    print("  Message:        "); println(name);
    print("  CAN ID:         "); print_hex(id, 3); println("");
    print("  Data Length:    "); print_int(dlc); println(" bytes");
    print("  Data Bytes:     ");
    for(int i = 0; i < dlc; i++) { print_hex(data[i], 2); print(" "); }
    println("");
    print("  CRC-15:         "); print_hex(crc15(id, dlc, data), 4); println("");
    println("");

    delay_ms(10);
    LED1_OFF();
}

/*******************************************************************************
 * MAIN
 ******************************************************************************/
int main(void) {
    SYS_Initialize(NULL);
    btn_init();
    uart_rx_pin_init();      /* must run after SYS_Initialize() */
    adc_input_gain_init();   /* must run before ADC_Enable() */
    ADC_Enable();
    rgb_init();
    systick_init();          /* the physics timestep is measured, not assumed */
    
    /* Startup sequence */
    clear();
    println("");
    println("========================================");
    println("        SYSTEM INITIALIZATION");
    println("========================================");
    println("");
    
    /* Hardware test */
    print("  LEDs:    ");
    LED1_ON(); delay_ms(100); LED1_OFF();
    LED2_ON(); delay_ms(100); LED2_OFF();
    LED3_ON(); delay_ms(100); LED3_OFF();
    LED4_ON(); delay_ms(100); LED4_OFF();
    println("OK");
    
    print("  RGB:     ");
    rgb_red(); delay_ms(200);
    rgb_green(); delay_ms(200);
    rgb_blue(); delay_ms(200);
    rgb_off();
    println("OK");
    
#if BUZZER_ENABLED
    print("  Buzzer:  "); beep(1000, 100); println("OK");
#else
    println("  Buzzer:  Disabled");
#endif
    
    print("  ADC:     "); print_int(read_pot()); println("%");
    
    print("  OLED:    ");
    oled_init_display();
    println("OK");
    
    println("");
    println("System ready. Starting simulation...");
    
#if BUZZER_ENABLED
    beep(1000, 100); delay_ms(50);
    beep(1500, 100); delay_ms(50);
    beep(2000, 150);
#endif
    delay_ms(1000);
    
    /* Main loop variables. These persist across cycles because a CAN frame
     * is now produced once per simulated bus cycle rather than once per
     * loop pass, so the telemetry line and the displays keep reporting the
     * most recent frame - and whether it was allowed out - on the many
     * cycles in between. */
    uint8_t msg = 0;
    uint8_t data[8] = {0};
    uint16_t current_can_id = 0x0C0;
    uint8_t current_dlc = 2;
    uint16_t current_crc = 0;
    bool tx_allowed = true;
    
    /* Three different things happen at three different rates now, which is
     * what makes the host dashboard responsive without changing how the
     * simulation behaves:
     *
     *   every cycle (~20 ms)   physics, using the real measured elapsed time,
     *                          plus the compact $V telemetry line
     *   every CAN_BUS_CYCLE_MS one simulated bus cycle: fault counters age,
     *                          and one node gets its turn to transmit
     *   every N cycles         the human-readable OLED and UART screens
     *
     * Before v4.0 all three were the same thing - one pass of the loop - so
     * the slowest of them (the OLED redraw and the full text screen) set the
     * rate for everything, including the physics. */
    uint32_t bus_accum_ms = 0;
    uint32_t cycle = 0;

    millis_elapsed();               /* discard the interval since boot */

    while(1) {
        uint32_t dt_ms = millis_elapsed();
        if(dt_ms > DT_MS_MAX) dt_ms = DT_MS_MAX;   /* debugger stop, or a wrap */

        update(dt_ms);

        /* One simulated bus cycle per CAN_BUS_CYCLE_MS of real time, however
         * many main-loop passes that takes. while() rather than if() so a
         * long cycle (a full screen redraw) still advances the bus by the
         * right amount instead of losing time. */
        bus_accum_ms += dt_ms;
        bool bus_ticked = false;
        while(bus_accum_ms >= CAN_BUS_CYCLE_MS) {
            bus_accum_ms -= CAN_BUS_CYCLE_MS;
            bus_ticked = true;
            for(uint8_t n = 0; n < CAN_NODE_COUNT; n++) update_can_fault_state(n);
        }

        /* msg doubles as the node index: message 0 is Node 0 (ENGINE_RPM),
         * and so on, so each node's fault state gates its own message. The
         * fault state decides whether a frame goes out at all for that node;
         * can_tx_allowed() must be called exactly once per bus cycle because
         * it advances that node's suspend-transmission slot - hence only
         * inside this branch, not once per main-loop pass. */
        uint8_t current_node = msg;
        if(bus_ticked) {
            tx_allowed = can_tx_allowed(current_node);

            switch(msg) {
                case 0: /* Engine RPM */
                    data[0] = (rpm >> 8) & 0xFF;
                    data[1] = rpm & 0xFF;
                    current_can_id = 0x0C0;
                    current_dlc = 2;
                    break;
                case 1: /* Vehicle Speed */
                    data[0] = speed;
                    current_can_id = 0x0D0;
                    current_dlc = 1;
                    break;
                case 2: /* Throttle/Brake */
                    data[0] = throttle;
                    data[1] = brake ? 1 : 0;
                    current_can_id = 0x0F0;
                    current_dlc = 2;
                    break;
            }
            current_crc = crc15(current_can_id, current_dlc, data);
        }

        /* Machine-readable, every cycle - this is what the host dashboard
         * actually reads, and it is cheap enough to send at full loop rate. */
        show_telemetry(current_can_id, current_dlc, data, current_crc,
                       current_node, tx_allowed, dt_ms);

        /* Human-readable UART screen, far less often: it is ~2 kB of text,
         * about 200 ms at 115200 baud. */
        if((cycle % HUMAN_SCREEN_EVERY) == 0) {
            clear();
            show_title();
            show_controls();
            show_status();
            show_fault_state();

            if(!tx_allowed) {
                show_tx_blocked(current_node, can_is_bus_off(nodes[current_node].tec));
            } else {
                switch(current_node) {
                    case 0:
                        show_can(0x0C0, "ENGINE_RPM", 2, data);
                        print("  Formula:        RPM = (Data[0] << 8) | Data[1]\n");
                        print("  Calculation:    RPM = (");
                        print_int(data[0]); print(" x 256) + ");
                        print_int(data[1]); print(" = ");
                        print_int(rpm); println("");
                        println("");
                        break;
                    case 1:
                        show_can(0x0D0, "VEHICLE_SPEED", 1, data);
                        print("  Formula:        Speed = Data[0]\n");
                        print("  Calculation:    Speed = ");
                        print_int(speed); println(" km/h");
                        println("");
                        break;
                    case 2:
                        show_can(0x0F0, "THROTTLE_BRAKE", 2, data);
                        println("  Formula:        Throttle = Data[0], Brake = Data[1]");
                        print("  Calculation:    Throttle = ");
                        print_int(throttle); print("%, Brake = ");
                        println(brake ? "ON (1)" : "OFF (0)");
                        println("");
                        break;
                }
            }
            println("============================================================");
        }

        /* OLED, also less often. It only sends the characters that changed
         * (see oled_str()), so a steady screen is now cheap - but a frame
         * where several numbers move at once still costs real time. */
        if((cycle % OLED_EVERY) == 0) {
            uint8_t node_tecs[CAN_NODE_COUNT];
            for(uint8_t n = 0; n < CAN_NODE_COUNT; n++) node_tecs[n] = nodes[n].tec;

            oled_update_display(rpm, speed, throttle,
                               (throttle > THROTTLE_DEADZONE) && !brake, brake,
                               current_can_id, current_dlc, data, current_crc,
                               node_tecs, current_node, tx_allowed);
        }

        /* Only advance the rotation on bus cycles that actually sent something */
        if(bus_ticked && tx_allowed) msg = (msg + 1) % 3;
        cycle++;
        delay_ms_sampling_sw1(UPDATE_INTERVAL);
    }
    
    return 0;
}
