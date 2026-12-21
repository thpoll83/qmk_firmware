/* Cirque Pinnacle gesture decision, PURE (community module polymod_cirque_gestures).
 *
 * No quantum.h, timer, I2C or report_mouse_t: samples and a millisecond clock go in,
 * cursor deltas / wheel / buttons come out, so the arithmetic is testable off the
 * sensor (as base/fw_up_verdict.c and base/macro_decode.c).
 *
 * Geometry and thresholds are #ifndef so a test or a keyboard can override them. The
 * defaults are measured on the PolyKybd split72 pad (35 mm, mounted skewed). Another
 * keyboard re-fits the POLY_GEST_PX_* / POLY_GEST_PY_* affine terms for its mounting.
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>

/* ---- geometry: sensor frame -> pad frame ------------------------------------
 * Least-squares affine fit to the four corners measured on the real pad: right-top
 * (1380,1340), right-bottom (280,1080), left-bottom (650,190), left-top (1660,400).
 * Q12 fixed point. The pad is skewed 13-20 degrees as well as rotated, so a plain
 * axis swap made the right-click zone unreachable. Re-fit if the pad is remounted. */
#ifndef POLY_GEST_Q
#    define POLY_GEST_Q 4096
#endif
#ifndef POLY_GEST_SPAN
#    define POLY_GEST_SPAN 896
#endif
#define POLY_GEST_CENTRE (POLY_GEST_SPAN / 2)
#ifndef POLY_GEST_PX_A
#    define POLY_GEST_PX_A (-830)
#    define POLY_GEST_PX_B 3715
#    define POLY_GEST_PX_C (-136858)
#    define POLY_GEST_PY_A (-3217)
#    define POLY_GEST_PY_B (-1140)
#    define POLY_GEST_PY_C 5885600
#endif

/* Raw window for the MOTION frame only: a plain 90-degree rotation with the skew left
 * IN, so a stroke along the pad's angle moves the cursor straight up. Zones use the
 * pad's true rectangle, motion uses the hand's direction. */
#ifndef POLY_GEST_XLO
#    define POLY_GEST_XLO 280
#    define POLY_GEST_XHI 1660
#    define POLY_GEST_YLO 190
#    define POLY_GEST_YHI 1340
#endif

/* ---- thresholds -------------------------------------------------------------
 * Measured z at 4X gain: hover 0, light touch ~30, normal 38-42, hard 45. A TAP is an
 * impact and peaks higher than a sustained press (~44-47 on a light tap). */
#ifndef POLY_GEST_Z_TOUCH
#    define POLY_GEST_Z_TOUCH 16 /* start tracking */
#endif
#ifndef POLY_GEST_Z_RELEASE
#    define POLY_GEST_Z_RELEASE 10 /* ...and end it (hysteresis, so resting cannot chatter) */
#endif
#ifndef POLY_GEST_Z_TAP
#    define POLY_GEST_Z_TAP 24 /* a click needs a real press; incidental contact is 0 */
#endif
/* The pad is on the SLAVE half, polled from a split transaction rather than the 1 ms
 * pointing task, so the term must cover the sampling, not just the finger: at 100 ms
 * per sample a normal tap measures 400 ms (swept off-hardware). */
#ifndef POLY_GEST_TAP_MS
#    define POLY_GEST_TAP_MS 500
#endif
/* Measured on a SMOOTHED position: off-hardware, the raw position rejected a
 * motionless tap at +-40 raw units of landing scatter. A two-sample average halves it
 * and leaves a real drag (hundreds of units) intact. */
#ifndef POLY_GEST_TAP_SLOP
#    define POLY_GEST_TAP_SLOP 150
#endif
#ifndef POLY_GEST_CLICK_MS
#    define POLY_GEST_CLICK_MS 50 /* the slave path zeroes the report each call */
#endif
/* The right-click corner is TOP-right (1 to 2 o'clock, the far edge the thumb already
 * travels to), not bottom-right (against the key wells).
 *
 * A square region in the corner, so raising the percentage extends it toward the
 * centre. At 26 the inner point sits at radius 304 of the 634 a corner reaches. */
#ifndef POLY_GEST_CORNER_PCT
#    define POLY_GEST_CORNER_PCT 26
#endif
/* How far out a dial must START, of 448 on-axis (633 into a corner).
 *
 * Close to the hard limit: the touchdown annulus is 43 units wide on an axis and 228
 * toward a corner; past ~440 the axes become unreachable. A much smaller ring (220)
 * started dials wherever a finger landed off-centre, so the pad scrolled when it
 * should point.
 *
 * The one number to move if dialling is hard to start OR starts by accident. */
#ifndef POLY_GEST_RING_R
#    define POLY_GEST_RING_R 405
#endif

/* A DEDICATED dial-start wedge at the top left (10-11 o'clock), mirroring the
 * right-click sector across the vertical axis. Unlike the ring it reaches INWARD from
 * POLY_GEST_DIAL_WEDGE_R, so it stays a large target however far out the ring goes,
 * where a thumb rests.
 *
 * Angles are integer slope ratios, the same 29..61 degrees as the right-click sector,
 * mirrored: tan(29) and tan(61) are 554 and 1804 per 1000.
 *
 * ⚠️ The inner radius is the ACCIDENTAL-SCROLL setting: the wedge, not the ring, fires
 * by accident. The diagonal reaches 633, so at 200 the wedge owned its outer two
 * thirds and a resting finger scrolled. 320 is 51% of 633: the outer half, still 313
 * units deep. The tests derive their sample radii from this constant. */
#ifndef POLY_GEST_DIAL_WEDGE_R
#    define POLY_GEST_DIAL_WEDGE_R 320
#endif

#ifndef POLY_GEST_SCROLL_COMMIT
#    define POLY_GEST_SCROLL_COMMIT 1024 /* ~5.6 deg of rotation */
#endif
#ifndef POLY_GEST_SCROLL_STEP
#    define POLY_GEST_SCROLL_STEP 2731 /* ~15 deg per wheel click, 24 per turn */
#endif
/* Radius change, in REAL pad units (integer sqrt), that says drag rather than dial.
 *
 * INWARD it is measured from r_floor, the smaller of the touchdown radius and the
 * arming radius (POLY_GEST_RING_R, or POLY_GEST_DIAL_WEDGE_R for a wedge start), so a
 * dial started far outside the ring (radius ~600, sliding to ~430) is not aborted
 * into a drag. OUTWARD it is measured from the touchdown radius.
 *
 * ⚠️ Not in the squared domain: d(r^2)/dr ~ 660 at the ring, so a squared threshold
 * tripped after 23-29 units of wobble and nearly every dial aborted. */
#ifndef POLY_GEST_SCROLL_DR
#    define POLY_GEST_SCROLL_DR 120
#endif

/* Per-sample cursor delta above which a sample is a glitch. A fast swipe is ~90 units
 * per 10 ms sample, so this rejects only the impossible. */
#ifndef POLY_GEST_JUMP_MAX
#    define POLY_GEST_JUMP_MAX 250
#endif

/* Cursor speed, as a percentage of raw pad travel.
 *
 * pointing_device_set_cpi() (keys_com/board_init.c) does not affect the cursor: CPI
 * only feeds cirque_pinnacle_scale_data(), which this get_report does not call.
 * Motion is normalised to POLY_GEST_SPAN across the pad and scaled by this.
 *
 * The scaling keeps a RESIDUAL (poly_gest_t.res_x): dividing each delta alone would
 * floor 1-unit moves to 0 and a slow drag would not move; with it, slow movement is
 * delayed, never lost. */
#ifndef POLY_GEST_SPEED_PCT
#    define POLY_GEST_SPEED_PCT 65
#endif

/* One-pole low pass on the filtered position, in sixteenths. The median removes lone
 * outliers; this removes the remaining hand tremor. 8/16 costs about one sample of
 * lag. Raise towards 16 for less smoothing, lower for more. */
#ifndef POLY_GEST_SMOOTH_Q4
#    define POLY_GEST_SMOOTH_Q4 8
#endif

/* Pointer acceleration: above POLY_GEST_ACCEL_KNEE motion units per sample, the
 * factor grows with the SQUARE of the excess, (mag - knee)^2 / POLY_GEST_ACCEL_DIV
 * percent on top of POLY_GEST_SPEED_PCT, capped at ACCEL_MAX_PCT.
 *
 * Tremor and slow tracking sit below the knee and are scaled by POLY_GEST_SPEED_PCT
 * alone. The residual carries through the varying factor.
 *
 * Quadratic, not linear: a linear ramp made small moves jump. Flat near the knee,
 * steep near the cap:
 *
 *     motion units/sample   13    20    26    33    43+
 *     quadratic (DIV 20)    67    74    85   101   130  %
 *
 * ⚠️ The cap interacts with the 127-per-report HID clamp in clamp_xy, which also
 * bounds the fast end. The curve reaches 130 at 43 units per sample, so
 * AccelerationIsCapped must cross the pad faster than that. Re-measure that test
 * whenever the knee, the divisor or the cap moves. */
#ifndef POLY_GEST_ACCEL_KNEE
#    define POLY_GEST_ACCEL_KNEE 6
#endif
#ifndef POLY_GEST_ACCEL_DIV
#    define POLY_GEST_ACCEL_DIV 20
#endif
#ifndef POLY_GEST_ACCEL_MAX_PCT
#    define POLY_GEST_ACCEL_MAX_PCT 130
#endif

#define POLY_GEST_BTN_L 0x01
#define POLY_GEST_BTN_R 0x02

typedef enum { POLY_GEST_IDLE = 0, POLY_GEST_MOVE, POLY_GEST_PENDING, POLY_GEST_SCROLL } poly_gest_mode_t;
typedef enum { POLY_GEST_OK = 0, POLY_GEST_REJ_LONG, POLY_GEST_REJ_FAR, POLY_GEST_REJ_LIGHT } poly_gest_verdict_t;

typedef struct {
    bool     valid;
    uint16_t x, y, z;
    uint32_t t_ms;
} poly_gest_sample_t;

typedef struct {
    int16_t dx, dy;
    int8_t  wheel;
    uint8_t buttons;
} poly_gest_out_t;

typedef struct {
    bool     down;
    uint32_t down_ms;
    uint16_t px, py, px0, py0, px_prev, py_prev;
    uint16_t mhist_x[3], mhist_y[3];
    int32_t  fx_q4, fy_q4; /* low-passed position, sixteenths */
    int32_t  res_x, res_y; /* speed-scaling remainder         */
    bool     z_dipped;     /* z fell into the release band; re-anchor on recovery */
    uint8_t  mhist_n;
    uint32_t r0;       /* radius at touchdown, real units */
    uint32_t r_floor;  /* min(r0, arming radius): an inward drag is measured from here */
    uint16_t mx, my;
    uint16_t travel;   /* max displacement while z was solid */
    uint8_t  z_peak;   /* peak z within this touch */
    bool     corner;
    uint32_t r0sq;
    uint16_t ang;
    int32_t  ang_acc, ang_total;

    poly_gest_mode_t    mode;
    poly_gest_verdict_t verdict;
    uint16_t            last_travel, last_ms, taps;

    uint8_t  click_btn;
    uint32_t click_ms;
} poly_gest_t;

void poly_gest_reset(poly_gest_t *g);
void poly_gest_feed(poly_gest_t *g, const poly_gest_sample_t *s, poly_gest_out_t *out);

/* Exposed for the tests and the on-keyboard readout. The two helpers are exposed
 * because breaking either (a median returning the maximum, an integer sqrt off by a
 * factor) changed no gesture outcome the suite asserted (mutation run). */
void     poly_gest_to_pad(uint16_t sx, uint16_t sy, uint16_t *px, uint16_t *py);
uint32_t poly_gest_isqrt(uint32_t v);
uint16_t poly_gest_median3(uint16_t a, uint16_t b, uint16_t c);
