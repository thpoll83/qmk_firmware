# SPDX-License-Identifier: GPL-2.0-only
"""Probe: how long 10 candidate pictures take to reach the number row.

Question: a Japanese or Chinese input method in the keyboard would ask the host for
candidates and show them on the keys 1 to 0. How long is it from the first report the
host sends until the keycaps are drawn?

The probe writes the image reports and one mapping report (cmd 33 with the show flag),
then sends GET_ID in a loop. The main loop answers no HID while it draws, so a round trip
of GAP_MS or more is a part of the redraw. ``ready`` is the first answer (all reports
processed), ``drawn`` the end of the last long gap within WATCH_S.

It measures the master half only. The rig has no keycap displays, but the firmware
sends the same data to them.

Sets: ``single`` = 10 kanji, 24 px, PRC (cmd 41), one report each. ``word`` = 10 words of
two characters, PRC where it fits one report, else a region image (cmds 18/19).
``warm`` = the images are in the pool already, only the mapping report is sent.
``clear`` = the legends come back (cmd 11).

Run it with::

    tier: debug   probe: candidate_latency
"""
import statistics
import time

NAME = "probe: candidate pictures on the number row"
MIN_PROTOCOL = 25

REPEATS = 20
GAP_MS = 15.0
ASK_MS = 400         # longer than a redraw of one half
WATCH_S = 0.6
SLOT0 = 500
KEY_1 = 26          # display position of KC_1: 0x1E - KC_A
SHOW, RESET = 0x20, 0x40
RESET_BITS = 0x40 | 0x80

SINGLE = [
    [
        "502936520c2a5af0ed2c260f67b67e8a9a37c6b321320aa549ea5346c77e89d8d52ec5a1b781ab890209d06f3921c5b1f8c614dd052882",
        "502937520caa56c0ed12a87ad1260528742049735006fdaeb5f28fd2de0e7bcc803e7c3c1277abd7b52da735a3a82823646988aa",
        "502938520c2c5ac0c43e7bc9c6daa537861b2c580407863bede3cec7e3c5db377f4d1e095e72b548d12923ae7d04c37fbfc3559a",
        "502939520caa5b10d82e7508889ac4a91a25337a1c98a90b44cdd36fd33d16ec230f44e7314bcf7d34aa622ce3b075f93b2cec1602b1ded8e7",
        "50293a524bac5ad0e9e0a63c82e76cb30d6b535a30724cfb8b318dec75f1c2f4ea5bd7325f252b202ae78b4651e7d4c76305284f04",
        "50293b520caa5a80df15f70d11599bfbaf85512b9538896cc363b8fab16e7a54368d43756e28239dbe6084faa12765d5",
        "50293c520caa5580d7c591c08a247033a2e70f77d29585f2397c37c4532c3bf8",
        "50293d528ca84d40f7d4d144934ff621a49e4f1ab5c547a6036d8808",
        "50293e520bac5ad0caf22f9a35da62014c2ed05f45cde06c617e44af539aedf604cb0d77ff981a1e993d266431e438b8ed35734d98",
        "50293f520baa5a80d46a876a919330b021bfc641add39f8d62d7e7154e701a6aef117008d3a50c5e391e0d2336bce30a",
    ],
    [
        "502940520caa56e0cafefc8e4ca7b0512149cb39c21488daed2b66898b5f23de6ea6a359f5419e7b04eb15c4ad7ded80affc0d554cfb",
        "502941520baa5700f4aab6ccdab592cdc6d2ba3ff3787db29a7487ce4b7049170aca36aa95bb71552a06e082e432eeb01abcba785a064e9b",
        "502942528c285970e9f0bd01259497606caf634ac841ac5eb5b676b390c98f",
        "502943520cac5160dadf109dcfd3f6ad60d83e3aa514dbb55a41f7f9fd6e",
        "502944520c2a5a80e95ca95894932acd5f452c7acf1993d9ee7f78d4de56d48d38d78c0f5c7ae085462e1f582c54c9dd",
        "502945524caa5690ed187d9b561f382b90eb5a5f1040c9686d1b2424c7f1e78b3ee1524108865d11caf29b63bfa91c20ff",
        "502946524caa5b00f4e131daf81c3b7235d3f21111a1a4469919ea2da4121fb34bc44d5518d18ba0fa465f193746df26f0534c293b84dc7d",
        "502947524caa51c0ff1340d7e87b69729371bfc4edb7f5cb119101b17af771b76cd55a06",
        "502948520cac56a0ff129bf5137a3091712891e83b8d56d70cbbc7ae51d0aab298173d8bd654307ea50282102b0d32cf169c",
        "502949524caa5640ce29905312a3e33edee053ff053f782a84881e030a824cdc4cddca73ee29fdc026d1aa4b",
    ],
]
WORD = [
    [
        "50294a52082caa509b0477c3ada86dbfc00a2f6703fc31a0bf889cce240927b70e5d5410c343a07d0f5c7e6812",
        "50294b5206acb61093da20dfa5052f9500779e966101e4d96f9fc6936b7a088dc313316ef68ddca06e",
        "50124c25800d3b004000000000618600300801c61800c070030cc00300c00633000c018018180030ffffffffcff800300003030318c0000c1c0c730000307860",
        "5013c0fff001e3878001c00fde1f000c002d6c6800e001b63300030006c04c3fffff3301a0003000cc038000c006300c00030018c078000c000303b00030000c",
        "50131c6007c00031c0e00e0000ce01c00000002000",
        "50294d52072cb2f0d75246b2fda59babc9f08af2c7930bf07c04f724042d6dfcb34ac678a1cca0d3a6a20be3315611b5d460cfdfa66cc5",
        "50124e25780e3c1fffc000600000c00001800003000006003ffffe3ffffec030180060037cfe6001800c030183fffc300c060c18301f3fc03060c000c000ffff",
        "501300060003060c07ffe00c18301861803060c0618600ffff01fff8000600061860001800186181fffffc7ffe30018001861880060000180200180000601800",
        "5013600000ffe0000000",
        "50124f257c0d3a000600000000003007fc7fff8180302307fc0c0181183c67ff0c08c1e303007fc7ff181803023078c0c0181183c60600ff8ffe37ffe60000ff",
        "501380303000078c018187fc3c600c0c3061e37ffc61830f1803030ff878c6181860c3c618c0c3061ff066061830f1823030ff86000181860c30000c0c000180",
        "501303e060007c000e030001c0",
        "50295052462abb60d4bb17dfff4075f0105ecd5064962fd34fc5544fe1d412402670e034b5515ba0023016c83861b7c9b5759d63c0782dbddd171e9881b2",
        "502951524728b340f7c6cb0c57124788788fa2bc98da70ef787eb5c6476f0991b7cc4727437c1e708d3a27ce4e7fc40a8c6a42608f04ffe8d3fda367",
        "501252157b0d3b0600000000001c0033fe3ff7ff7f8c08c0c4118030230338c600ff8ffc631803023030d8600c08c0c261803fe3ff7ff7fec0000c0c18c30000",
        "50133030630cfffcc0c18c30c1837ff630c3fe0c0c18c30c1831b4630c3060c6f18c30ff83336630c3060cccb0c30c1e3632c30cffe0d8c30c320183c31830c0",
        "5013000c3cc0c30000f0e0030c000380",
        "50295351c6acb760d812ea0cc740f042e11e91ab0c22645f0f4255d38c9bb23d5c59490a58196601345d00778fa4202227bbebefcf3f5532bd7c3db48d14",
    ],
    [
        "501264257d0b3a2030600070006060c000600067fff1fffff061830300006003fe060000d800c00c0001b8018001fff0307ffc0000c030c608000300098c1000",
        "50130c0013ffe000300040300000c0008060000180011fff1fffffc60180000600080300000c0011fffc001800600f0000300080360000600300c70000c00607",
        "501307800f801c3c03801e0000",
        "50126525780d38000360000000006e000000000cc038000ffffe060081803000c01837f60018098600cc030180dfd98060181b1b200c0003633c0180006c6700",
        "501330000dfce0060001b1bcc0c000701ed818000c010f03000718c0e06000531c0c0c006361c201800ccc106030033980360300c6300640306003ff8003f000",
        "5012e025780d3c0c0100003000180300006000300603fffff7fe1e00018000c02c00fffc0180cc0106081fe30c020c10204c0e07ffe040b00c003000ff5fe000",
        "50136001020600ffff82040c00018307f8180003060180301fffffc30fff000c18061ffe001830ffc1803fffe018030000600030060000c000600c00018000c0",
        "501318001f00018030003c0000",
        "5012e1257d0d3c7ff300003000cc0400006001981803fffff3303fe0018007fe4000fffc0c0d80010608181a00020c10303d8007ffe07fe180003000c6018000",
        "501360018c0180ffff83180380018307ff020003060000001fffffc00000000c180ffff0001830188c603fffe03118c000600062318000c000c4630001800188",
        "5013c6001f001fffffc03c0000",
        "5012e2257c0d3c00400000000001c000400600018000e00c07ffffc0e0300c000180e0c018000300018c30000620061c0fffc0e0181c000000e0601c00000071",
        "5013fff80000001b801800000020000fffff804000003180018fff0043000218060186000c300c030c0018601804180060c030183010c180603060618300c1c0",
        "5013c0c607ff9f01819c0c033801fe08180600",
        "5012e325800d3c007000000000006000400603fffff0e00c060c1060e0300c1820c0e0c01bfffd80018c00608020061c00c100e0181c0fffc0e0601c10008071",
        "5013fff82001001b80187ffe002000008004004000010008018fff03fff00218060400200c300c0800401860181fff8060c030031800c180600e30318300c038",
        "5013606607ff81e0c09c0c033f00ff081806180000000000",
        "5012e4157b0b3a030100000000060200fffffffffff804630018080038c7c0321003c181c00e000e0300800c000fffff3ffffe184d1660000c3edf6cc000186f",
        "50133799800030ce67307ffe01bedf60000003cdf2c000000703019fffff0d369b0063001b6df600c6003399cc018c006733d8061800db6db0083011e2f16060",
        "501360638180c380c0c6030f9c00ff0c060e00",
        "5012e5257c0d3aff87fc08000604306060003fe1ff060001810c1830000c0860c3ff7fffc3fe19830f0000318c187860618c60c3c3860cc3061e0470601830f1",
        "5013ffe33ffd87804018060c3c0200c03061e7ffe601830f01a0301e18780d8180d8c3c0c70c06e61e1c1c60633ff7c073060d87980018704c3c0000cf0061e0",
        "5013001e20030f0000c0000000",
        "5012e625780d3a000360080000001b8060000000cc0600003ffff8300001803003ff7f8dfd8019830c600cc18c18637f660c60c31b1b20c30618d8cf001830c6",
        "5013c6703ffd8637f380060c31b1bcc030619c07b601830cc010f01e187c630380d8c3531c0c06e618d87080633fccc106060d86e600d8704c3630064f006180",
        "5013ffe020030c",
        "5012e725800d3c000000000400203000200c0040c00040180081fc008030010618010660020c30020cc13f30c004199e09fff87f33ec11c030107e18219a6021",
        "5013ec304376c04f9860a6c5809330c18f0f0106619e1ece020cc334318c0499860803000e337c13fffc3866f2200e01c0cc0c40360301981880cc0403003103",
        "50130e000600621c07000c00dce007000fff300000000000",
    ],
]


def probe(raw, log):
    from station import hil_tests as H
    from station.fw_update import _FwLink
    from station.hid import _frame

    link = _FwLink(raw._vid, raw._pid)
    if not link.open(timeout_s=10.0):
        log(f"  cannot open the raw HID interface: {link.last_error}")
        return False
    get_id = bytes([H.POLY_CHANNEL, H.CMD_GET_ID])

    def mapping(first_slot):
        pairs = [(KEY_1 + i, first_slot + i) for i in range(10)]
        n = (H.OVERLAY_MAP_W_BYTES * 8 // 10) // 2
        pairs += [pairs[-1]] * (n - len(pairs))
        return (bytes([H.POLY_CHANNEL, H.CMD_SEND_OVERLAY_MAPPING_W, 10 | SHOW])
                + H._pack_mapping_values([v for p in pairs for v in p], H.OVERLAY_MAP_W_BYTES, 10))

    def ask():
        """One round trip. The master can lose a reply after an image burst
        (HIL_SUITE_NOTES, GET_ID stress), so ask again after ASK_MS and count it."""
        t = time.perf_counter()
        while True:
            reply, _ = link.xfer_cmd(get_id, ASK_MS)
            now = time.perf_counter()
            if reply is not None:
                return now, (now - t) * 1000.0
            lost[0] += 1
            if not link.is_open() or now - t > 6.0:
                raise RuntimeError("GET_ID was not answered")

    lost = [0]

    def run(reports):
        """(ready ms, drawn ms, long gaps) after writing `reports` back to back."""
        link.drain()
        before = lost[0]
        t0 = time.perf_counter()
        for r in reports:
            link._dev.write(_frame(r))
        written = (time.perf_counter() - t0) * 1000.0
        now, rtt = ask()
        ready = (now - t0) * 1000.0
        gaps = []
        while now - t0 < WATCH_S:
            now, rtt = ask()
            if rtt >= GAP_MS:
                gaps.append(((now - t0) * 1000.0, rtt))
        return written, ready, (gaps[-1][0] if gaps else None), gaps, lost[0] - before

    def flags(bits, on=True):
        reply, _ = link.xfer_cmd(bytes([H.POLY_CHANNEL, H.CMD_OVERLAY_FLAGS_ON if on
                                        else H.CMD_OVERLAY_FLAGS_OFF, bits]), 2000)
        return bool(reply) and reply[2] == ord(".")

    clear = bytes([H.POLY_CHANNEL, H.CMD_SEND_OVERLAY_MAPPING_W, 10 | RESET | SHOW]) \
        + H._pack_mapping_values([809, SLOT0 + 99] * 24, H.OVERLAY_MAP_W_BYTES, 10)

    def show(name, rows):
        for r in rows:
            if r[4]:
                log(f"[probe] {name:7s} round with {r[4]} lost replies, left out: ready {r[1]:.0f} ms, gaps "
                    + ", ".join(f"{e:.0f}/{d:.0f}" for e, d in r[3]))
        rows = [r for r in rows if not r[4]]
        for label, col in (("written", 0), ("ready", 1), ("drawn", 2)):
            v = sorted(r[col] for r in rows if r[col] is not None)
            if not v:
                log(f"[probe] {name:7s} {label:8s} never seen")
                continue
            log(f"[probe] {name:7s} {label:8s} median {statistics.median(v):6.1f} ms  min {v[0]:6.1f}  "
                f"p90 {v[int(0.9 * (len(v) - 1))]:6.1f}  max {v[-1]:6.1f}  (n={len(v)} of {len(rows)})")
        log(f"[probe] {name:7s} gaps of the first 3 runs (end ms, length ms): "
            + "; ".join(", ".join(f"{e:.0f}/{d:.0f}" for e, d in r[3]) or "none" for r in rows[:3]))

    def crash_records():
        for half in (0, 1):
            reply, _ = link.xfer_cmd(bytes([H.POLY_CHANNEL, H.CMD_CRASH_RECORD, half]), 2000)
            log(f"[probe] crash record of half {half}: {reply.hex() if reply else reply!r}")

    def recover():
        """Wait up to 20 s for an answer, then read both crash records."""
        t = time.perf_counter()
        while time.perf_counter() - t < 20.0:
            if not link.is_open() and not link.open(timeout_s=1.0):
                continue
            reply, _ = link.xfer_cmd(get_id, 1000)
            if reply:
                log(f"[probe] answers again {time.perf_counter() - t:.1f} s later: {reply[:32]!r}")
                crash_records()
                return True
        log("[probe] no answer within 20 s")
        return False

    def step(reports):
        """The same reports one at a time: which one stops the keyboard?"""
        for i, r in enumerate(reports):
            link._dev.write(_frame(r))
            t = time.perf_counter()
            reply, _ = link.xfer_cmd(get_id, 3000)
            ms = (time.perf_counter() - t) * 1000.0
            if reply is None or ms > 50:
                log(f"[probe] report {i} (cmd {r[1]}): {ms:.0f} ms, answered: {reply is not None}")
                if reply is None:
                    recover()
                    return
        log(f"[probe] all {len(reports)} reports answered one at a time")

    ok = False
    rows = {k: [] for k in ("single", "warm", "word", "clear")}
    try:
        # Awake, and past the first render after the wake.
        link.xfer_cmd(bytes([H.POLY_CHANNEL, H.CMD_IDLE_STATE, 0]), 2000)
        time.sleep(1.5)
        base = sorted(ask()[1] for _ in range(100))
        log(f"[probe] GET_ID alone: median {base[50]:.1f} ms  p95 {base[94]:.1f}  max {base[-1]:.1f}")
        run([clear])     # pool mode, as the host uses it: every image goes to both halves
        for _ in range(3):
            quiet = run([])
            log(f"[probe] control, nothing sent: long gaps {[(round(e), round(d)) for e, d in quiet[3]]}")
        for n in range(REPEATS):
            if n % 5 == 0:   # the default idle timeout is 60 s
                link.xfer_cmd(bytes([H.POLY_CHANNEL, H.CMD_IDLE_STATE, 0]), 2000)
                time.sleep(1.0)
            s = n % 2
            sets = {"single": [bytes.fromhex(x) for x in SINGLE[s]] + [mapping(SLOT0 + 10 * s)],
                    "clear": [clear],
                    "warm": [mapping(SLOT0 + 10 * s)]}
            for name in ("single", "clear", "warm"):
                rows[name].append(run(sets[name]))
        for name in ("single", "warm", "clear"):
            show(name, rows[name])
        # One image at a time: what a report costs the keyboard, without a redraw.
        one = []
        for x in SINGLE[0] + SINGLE[1]:
            t = time.perf_counter()
            link._dev.write(_frame(bytes.fromhex(x)))
            ask()
            one.append((time.perf_counter() - t) * 1000.0)
            time.sleep(0.05)
        log(f"[probe] one kanji report + GET_ID: median {statistics.median(one):.1f} ms  max {max(one):.1f}")
        clean = [r for r in rows["single"] if not r[4]]
        ok = len(clean) >= REPEATS // 2 and all(r[2] is not None for r in clean)
        if not ok:
            log("  a run showed no long gap: the redraw was not seen, do not use its numbers")
        # Words. Separate, so a stop here keeps the numbers above.
        words = {s: [bytes.fromhex(x) for x in WORD[s]] for s in (0, 1)}
        try:
            for n in range(REPEATS):
                s = (n + 1) % 2          # set 1 first: region images only
                if n % 5 == 0:
                    link.xfer_cmd(bytes([H.POLY_CHANNEL, H.CMD_IDLE_STATE, 0]), 2000)
                    time.sleep(1.0)
                at = f"word set {s}, round {n}"
                rows["word"].append(run(words[s] + [mapping(SLOT0 + 20 + 10 * s)]))
        except RuntimeError:
            log(f"[probe] no GET_ID reply for 6 s after {at}; handle open: {link.is_open()}")
            back = recover()
            if back:
                step(words[s])
        if rows["word"]:
            show("word", rows["word"])
    except RuntimeError as exc:
        log(f"[probe] stopped: {exc}; rounds done: { {k: len(v) for k, v in rows.items()} }; handle open: {link.is_open()}")
        recover()
    finally:
        if not link.is_open():
            link.open(timeout_s=10.0)
        time.sleep(0.5)
        log(f"[probe] lost GET_ID replies in total: {lost[0]}")
        done = flags(RESET_BITS | 0x20) and flags(H.DISPLAY_OVERLAYS_BIT | H.MIRROR_OVERLAYS_BIT, on=False)
        log(f"[probe] pool, mapping and flags reset: {'ok' if done else 'FAILED'}")
        link.close()
    return ok and done
