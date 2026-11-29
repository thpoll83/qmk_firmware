# SPDX-License-Identifier: GPL-2.0-only
"""Both halves' displays after HID cmd 23 (camera, 2026-11-29).

From the schematic: the keycap displays and the status display share one reset
line, GP9 (HW_RST_PIN), with no pull-up. The master resets into BOOTSEL, where GP9
falls back to the pad pull-down, so its displays should go dark. The slave keeps
running and shows "BOOT-LOADER!".

Lights off, so only the displays emit. Per half every 100 ms: the status display's
95th percentile luma (half_levels), and over the whole half, straightened at 1 px/mm,
the mean luma and the share of pixels above BRIGHT (keycap legends). Then both
halves are reset through RUN, so the rig gets back to the firmware.

Reports only; passes when it got through.
"""
import threading
import time

from station.console_log import TAP

NAME = "probe: displays on both halves after cmd 23 (camera)"
NEEDS_CONSOLE = True

POLY, CMD_BOOTLOADER = 0x50, 0x17
SET, CH, EFFECT = 0x07, 3, 2
RECORD_S = 14.0
T_CMD = 4.0
BRIGHT = 40
SIDES = ("left", "right")


def probe(raw, log):
    from station import camera
    from station.flash import FlashController
    s = camera.snapshot_settings(camera.SETTINGS)
    if not s.quads:
        log("  no outlines saved in Adjust view; stopping")
        return False
    boards = {sd: camera.load_board(sd) for sd in SIDES}
    r = raw.send(bytes([SET, CH, EFFECT, 0]))
    log(f"  lights off -> {r[:5].hex() if r else None}")
    time.sleep(1.0)

    marks = []
    t_ready = {}

    def script():
        dt = t_ready["t"] + T_CMD - time.monotonic()
        if dt > 0:
            time.sleep(dt)
        raw.send(bytes([POLY, CMD_BOOTLOADER]), attempts=1)
        marks.append((time.monotonic() - t_ready["t"]) * 1000)

    mark = TAP.mark()
    bg = camera.BackgroundRecording(s, seconds=RECORD_S)
    bg.start()
    if not bg.wait_ready(15):
        log("  camera never delivered a frame")
        return False
    t_ready["t"] = time.monotonic()
    th = threading.Thread(target=script, daemon=True)
    th.start()
    try:
        rec = bg.result(timeout=RECORD_S + 60)
    except Exception as exc:
        log(f"  recording failed: {exc}")
        rec = None
    th.join(30)
    log(f"  cmd 23 sent at {marks[0] / 1000:.2f} s" if marks else "  cmd 23 not sent")

    if rec is not None:
        ts = rec.timestamps_ms
        nxt = 0.0
        for t, luma in zip(ts, rec.lumas):
            t -= ts[0]
            if t < nxt:
                continue
            nxt += 100.0
            parts = []
            for sd in SIDES:
                _led, status = camera.half_levels(luma, rec.width, rec.height, s, sd, boards[sd])
                _w, _h, img = camera.rectify(luma, rec.width, rec.height, s, sd, boards[sd], 1.0)
                mean = sum(img) / len(img) if img else 0.0
                lit = sum(v > BRIGHT for v in img) / len(img) if img else 0.0
                parts.append(f"{sd} status p95 {status:3d} keys mean {mean:5.1f} lit {lit:6.2%}")
            log(f"  [{t / 1000:5.2f} s] " + " | ".join(parts))
    for line in TAP.since(mark):
        if "ootloader" in line or "BOOTLOADER" in line:
            log(f"    console: {line}")

    fc = FlashController()
    for sd in SIDES:
        try:
            fc.reset(sd, log)
        except Exception as exc:
            log(f"  reset {sd} failed: {exc}")
    time.sleep(5)
    return True
