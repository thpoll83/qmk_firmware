# ---------------------------------------------------------------------------
# Main-thread stack: 0xAE0 (2784 B), up from ChibiOS's 2 KB default (0x800).
# ---------------------------------------------------------------------------
# An Ed25519 check (FW-2 firmware COMMIT, FW-9 doom pack load) needs ~1.66 KB on
# its own: crypto_eddsa_check_equation 1088 B + fe_mul 360 B + the wrappers
# (-fstack-usage, Cortex-M0+ -Os). Under main -> keyboard_task -> housekeeping
# -> doom_pack_load, plus an IRQ frame, that crossed 0x800: the slave HardFaulted
# mid-verify with sp=0x200403f8, 8 bytes below the stack base 0x20040400 (rig,
# 2026-10-07, the doom pack load raced a split IRQ).
# The stack lives in SCRATCH_X (ram4, 4 KB) with the 1 KB exception stack and
# ChibiOS's core0 instance `ch0` (0x120 B, .ram4_clear). 0x1000 - 0x400 - 0x120
# = 0xAE0 fills the bank exactly, so this costs no main RAM; anything larger fails
# the link ("region `ram4' overflowed"), which is the guard.
USE_PROCESS_STACKSIZE = 0xAE0


# pico-sdk host header uses K&R-style empty () prototype; suppress the warning it triggers
CFLAGS += -Wno-strict-prototypes

# ---------------------------------------------------------------------------
# QMK's EE_HANDS flash targets do nothing here — refuse them
# ---------------------------------------------------------------------------
# uf2-split-left / dfu-util-split-right and friends add -DINIT_EE_HANDS_LEFT|RIGHT
# (platforms/chibios/flash.mk). That define is read ONLY inside the EE_HANDS branch
# of is_keyboard_left_impl(), and PolyKybd does not define EE_HANDS: handedness
# lives in a flash sector of its own (base/hand_stamp.h) so it survives the
# wear-levelling wipe that a zeroed EEPROM byte reports as a confident `right`.
#
# So these targets would build a perfectly good image that sets no handedness at
# all -- a silent no-op on the one command whose entire purpose is to set it, on a
# board where the symptom is "the halves do not talk". Fail here instead, naming
# the replacement; readme.md documents it.
POLY_EE_HANDS_GOALS := uf2-split-left uf2-split-right dfu-util-split-left dfu-util-split-right
ifneq (,$(filter $(MAKECMDGOALS),$(POLY_EE_HANDS_GOALS)))
$(error PolyKybd does not use EE_HANDS, so $(filter $(MAKECMDGOALS),$(POLY_EE_HANDS_GOALS)) would set no handedness. \
Build the image with the plain `uf2` target, then set the side with a stamp UF2: \
`python3 keyboards/polykybd/dev/tools/make_hand_uf2.py --side left|right` (or take the \
polykybd-handedness-*.uf2 pair from any firmware release). See keyboards/polykybd/readme.md)
endif

# ---------------------------------------------------------------------------
# -Wcast-align on OUR sources only (the HID-apply brick class)
# ---------------------------------------------------------------------------
# fw_staging's page buffer was `static uint8_t page_buf[256]` (alignment 1) and
# was word-copied through a `(uint32_t *)` cast. The linker put it at a byte
# offset, the unaligned STMIA HardFaulted the M0+ inside a function that never
# returns, and the board came back only over BOOTSEL — shipped in a release
# (qmk#258). -Wcast-align names exactly that: "cast increases required alignment
# of target type". With -Werror already on, it is now a build failure on the PR
# that writes it, which is the only place a bisect can still find it — the brick
# itself was a LAYOUT effect (a macro PR grew .bss and moved the buffer), so the
# guilty commit never touched the failing code.
#
# ⚠️ SCOPED BY PATH, deliberately. EXTRAFLAGS lands last on EVERY compile line,
# upstream QMK / ChibiOS / pico-sdk included, and analysing 30k commits of other
# people's code is the trap that kept CodeQL out of this repo. The $< filter is
# the same per-recipe mechanism the doom block below uses.
#
# ⚠️ The WHOLE doom tree is excluded, not just the vendored engine. The engine is
# a third-party snapshot nobody is going to clean up; our own doom sources are
# excluded for a different and more interesting reason — `doom_arena_at()`
# returns `uint8_t *` because that signature IS the pack ABI (doom_pack_abi.h,
# handed to a SIGNED .plyx), so every `(doom_mirror_t *)doom_arena_at(...)` is a
# widening cast the check cannot be satisfied about without editing a
# cross-boundary contract. Those offsets are `_Static_assert`ed 4-aligned in
# doom_arena.h instead, which is the substance; the one such cast OUTSIDE the
# doom tree (lib/split_link/split_sync.c) carries a narrow pragma pointing at those asserts.
#
# ⚠️ A path filter that matches NOTHING fails open: the flag simply never
# applies and the guard looks installed while doing nothing. Verify by building
# with a deliberate misalignment and confirming it FAILS, not by reading the
# make output.
#
# Casts from `void *` do not warn (GCC exempts them), so the split-link CRC store
# in lib/split_link/bridge_helper.c is unaffected — and is separately safe, since every caller
# passes a struct whose first member is a uint32_t.
# modules/polykybd/ is ours too (polymod_crc32 / _rle / _ltr559); polymod_monocypher
# is vendored, so it is excluded alongside the doom tree.
POLY_CAST_ALIGN_SRC = $(filter keyboards/polykybd/% modules/polykybd/%,$<)
POLY_CAST_ALIGN_SKIP = $(filter keyboards/polykybd/doom/% modules/polykybd/polymod_monocypher/%,$<)
EXTRAFLAGS += $(if $(POLY_CAST_ALIGN_SRC),$(if $(POLY_CAST_ALIGN_SKIP),,-Wcast-align))

# ---------------------------------------------------------------------------
# System clock — 200 MHz
# ---------------------------------------------------------------------------
# The RP2040 clock is NOT set by QMK — ChibiOS's hal_lld_init() (and, earlier,
# the double-tap-reset __late_init) calls the pico-sdk clocks_init(), which
# reads the compile-time SYS_CLK_KHZ / PLL_SYS_* defines. Nothing used to
# override them, so every PolyKybd build before this ran at the SDK default
# 125 MHz (NOT the 133 MHz several comments here used to claim — that is the
# chip's old rated maximum, never the configured clock).
#
# Raspberry Pi certified the RP2040 for 200 MHz in 2025, but only at a core
# voltage of >= 1.15 V (datasheet section 2.15.3); 1.10 V remains the 133 MHz
# operating point. Newer pico-sdk raises VREG for you when SYS_CLK_MHZ=200 —
# the SDK vendored here predates that AND does not compile hardware_vreg at
# all, so POLYKYBD_VREG_VSEL below drives the raise by hand (see the patch to
# platforms/chibios/bootloaders/rp2040.c, tracked in docs/build/upstream-patches.md).
# Without it the board would run its whole boot — including the 1000 ms
# double-tap window — at 200 MHz on 1.10 V, i.e. out of spec.
#
# PLL: 12 MHz XOSC x 100 = 1200 MHz VCO / 6 / 1 = 200 MHz. That is the only
# solution in the SDK's VCO range [750, 1600] MHz, since the VCO must be both
# a multiple of the 12 MHz reference and 200 MHz x an integer post-divider.
#
# ⚠️ The peripherals do NOT need re-tuning at 200 MHz, and that is a property of
# how they are configured rather than luck: SPI (SPI_DIVISOR), I2C, the PIO
# split UART and WS2812 all derive their dividers from the LIVE clk_sys, and USB
# runs off its own 48 MHz PLL. The one fixed divider is XIP flash, set in boot2
# at clk_sys/PICO_FLASH_SPI_CLKDIV (4) — 50 MHz here, versus 31.25 at 125 MHz,
# both far inside any QSPI part's rating. If you ever add a clock, re-check that
# list rather than assuming it stays true.
#
# The 125 MHz opt-out (`-e POLYKYBD_SYS_CLK=125`) was removed in 2026-11. Changing
# the clock means picking a VCO/postdiv triple AND the core voltage its frequency
# is certified at.
OPT_DEFS += -DSYS_CLK_KHZ=200000 \
            -DPLL_SYS_VCO_FREQ_KHZ=1200000 \
            -DPLL_SYS_POSTDIV1=6 \
            -DPLL_SYS_POSTDIV2=1 \
            -DPOLYKYBD_VREG_VSEL=0xC

# Split-link baud. The default is the SERIAL_USART_SPEED in config.h (1843200);
# `-e POLYKYBD_SPLIT_BAUD=460800` rebuilds the old speed for an A/B run on the rig
# (any value the PIO divider can represent is accepted; the extended HIL soak's
# crc_err / transport_fail counters are the verdict, not whether it links).
ifneq ($(strip $(POLYKYBD_SPLIT_BAUD)),)
    OPT_DEFS += -DSERIAL_USART_SPEED=$(strip $(POLYKYBD_SPLIT_BAUD))
endif

# OS detection (QMK feature): fingerprints the USB enumeration (wLength pattern) to
# guess the host OS. Used as the AUTO-mode fallback for the active-OS state — the
# only source on machines where the host app can't run (locked-down) or doesn't
# exist (Android, which it reports as Linux). The host push (HID cmd 29) wins when
# present. Do NOT also set OS_DETECTION_DEBUG_ENABLE — it conflicts with
# DYNAMIC_KEYMAP (see quantum/os_detection.h).
OS_DETECTION_ENABLE = yes

# polykybd.c is the keyboard-named source — QMK compiles it automatically, so
# it must NOT be listed here too (a second copy in SRC causes a duplicate
# definition at link time once the file defines symbols, e.g. the POLYKYBD_HIL
# is_keyboard_master_impl override).
# keys_com/poly_keymap.c holds the shared keymap logic compiled for every variant
# (split72, split42). Each variant's keymaps/default/keymap.c carries only its
# data (keymaps[] / encoder_map[] / g_led_config).
# base/fw_up_verdict.c is listed HERE, not in the per-variant rules.mk where the other
# base/*.c sources live: its consumer (lib/fw_update/split_fw_up.c) is in this shared list, so a
# variant that forgot the line would simply fail to link — exactly the split72/split42
# drift the shared keymap exists to prevent. It also gets the strict PolyKybd warning
# flags applied below, which the per-variant base sources do not. The same argument
# covers features/emoji/emoji_layer.c and features/hints/os_hints.c.
POLY_SRC := keys_com/poly_keymap.c keys_com/latin_picker.c keys_com/render_key.c keys_com/tutorial_board.c keys_com/housekeeping.c keys_com/rgb.c keys_com/tap_hold.c keys_com/custom_keys.c keys_com/record.c keys_com/power.c keys_com/key_render_helpers.c keys_com/display_sync.c keys_com/board_init.c keys_com/layer_names.c keys_com/regional_flags.c keys_com/ime_candidates.c lib/system/boot_diag.c lib/split_link/side.c lib/system/state.c lib/system/state_store.c lib/split_link/split_sync.c lib/fw_update/split_fw_up.c lib/fw_update/fw_apply.c lib/display/multicore_exec.c lib/hid/hid_com.c lib/fw_update/hid_fw_up.c lib/hid/hid_fontpack.c lib/display/fill_overlay.c lib/system/poly_util.c keys_com/matrix_helper.c lib/split_link/bridge_helper.c lib/display/oled_helper.c keys_com/keycode_helper.c keys_com/mru.c keys_com/lang_layer.c features/anim/startup_anim.c features/anim/tutorial.c features/anim/focus_ring.c features/anim/key_attention.c features/anim/menu_cascade.c features/anim/lang_sparkle.c features/anim/screen_fx.c base/screen_fx_plan.c features/anim/tutorial_rgb.c base/tutorial_plan.c features/anim/demo_mode.c base/demo_plan.c features/modes/mines_mode.c base/mines_plan.c features/modes/ai_mode.c base/ai_events.c base/attn_guide.c base/idle_poem_plan.c features/emoji/emoji_layer.c features/hints/os_hints.c base/fw_up_verdict.c keys_com/poly_macro.c keys_com/poly_macro_record.c base/macro_decode.c base/macro_record.c lib/peripherals/ltr559_policy.c base/legend_plan.c base/ime_key_plan.c base/ime_held_slots.c base/font_lookup.c lib/drivers/crash_record.c base/hand_stamp.c lib/drivers/hw_uid.c base/core1_suspend.c base/fw_stage.c base/prc_record.c base/icon_lib.c base/emoji_dict.c base/compose_table.c lib/split_link/slave_data.c base/idle_style.c
SRC += $(POLY_SRC)


# features/emoji/emoji_layer.c is listed here, not in a keymap's rules.mk: the keyboard-level
# keys_com/poly_keymap.c / lib/split_link/split_sync.c call into it (emj_*), and they also include keys_com/layers.h.
# Both used to live under <variant>/keymaps/default/ — layers.h resolved only through
# QMK's keymap include path and emoji_layer.c only through that keymap's rules.mk — so
# every keyboard-level source depended on one particular keymap, and split72:revision2
# could neither compile nor link. layers.h is now in keys_com/, at the keyboard level.
# NOTE: ENCODER_MAP_ENABLE deliberately stays per-keymap — `qmk lint --strict` rejects
# encoder_map as a keyboard-level feature, and the map itself is keymap data.

# Extra compiler warnings for the PolyKybd (non-QMK-core) sources ONLY. QMK already
# builds with -Wall -Werror globally, but -Wall does NOT include -Wtype-limits — the
# warning that would have caught the `uint8_t s < 340` spark-loop overflow that hung
# the keyboard. -Wextra adds it (plus -Wsign-compare, -Wshadow-ish family, etc.).
# Scoped per-object via FILE_SPECIFIC_CFLAGS (the same hook QMK uses for board hooks)
# so QMK core stays quiet. -Werror is inherited from the global CFLAGS, so these are
# hard errors for our files — a build FAILS rather than shipping the bug.
# -Wextra brings in -Wtype-limits (the bug-catcher). The two suppressed categories
# are pure noise for this codebase: -Wunused-parameter fires on QMK's fixed callback
# signatures (the param can't be dropped), and -Wold-style-declaration is GCC ordering
# pedantry (`const static` vs `static const`). Everything else in -Wextra stays a hard
# error (global -Werror), so a real always-true comparison / sign mismatch fails the build.
POLY_WARN_CFLAGS := -Wextra -Wno-unused-parameter -Wno-old-style-declaration
define POLY_APPLY_WARN
$(INTERMEDIATE_OUTPUT)/$(patsubst %.c,%.o,$(patsubst ./%,%,$1)): FILE_SPECIFIC_CFLAGS += $(POLY_WARN_CFLAGS)
endef
# PolyKybd's own sources inside its community modules get the same flags. The module
# build adds them to SRC (modules/polykybd/*/rules.mk), so they are not in POLY_SRC.
# The module's main <name>.c is compiled by its absolute path, which this pattern does
# not match, so only the extra files are listed.
POLY_MODULE_WARN_SRC := modules/polykybd/polymod_core1/polymod_core1_owner.c \
                        modules/polykybd/polymod_core1/polymod_core1_owner_hw.c \
                        modules/polykybd/polymod_cirque_gestures/polymod_cirque_gesture_fsm.c \
                        modules/polykybd/polymod_oled_i2c_diag/polymod_oled_i2c_diag_hw.c \
                        modules/polykybd/polymod_oled_i2c_diag/polymod_oled_i2c_diag_log.c
$(foreach s,$(POLY_SRC) $(POLY_MODULE_WARN_SRC),$(eval $(call POLY_APPLY_WARN,$(s))))

# Bulk pipe: a CDC-ACM (virtual serial) interface whose bulk endpoints carry
# large host->keyboard transfers that raw HID (one 64-byte report per 1 ms USB
# frame) cannot. ON by default; `-e POLYKYBD_BULK_PIPE=no` drops the interface
# and the parser. Prototype: measurement commands only (keyboards/polykybd/
# docs/protocol/bulk-pipe.md has the assessment and the numbers). Costs two interfaces, three
# endpoints and (CDC_IN_CAPACITY + CDC_OUT_CAPACITY) x 64 B of RAM (config.h).
POLYKYBD_BULK_PIPE ?= yes
ifeq ($(strip $(POLYKYBD_BULK_PIPE)), yes)
    VIRTSER_ENABLE = yes
    OPT_DEFS += -DPOLYKYBD_BULK_PIPE
    SRC += lib/hid/poly_pipe.c
endif

# `-e POLYKYBD_FULL_LANG_TABLES=yes` compiles the readable legend tables of lang_lut.c in
# place of lang_compact.h, for an A/B run on the rig.
ifeq ($(strip $(POLYKYBD_FULL_LANG_TABLES)), yes)
    OPT_DEFS += -DPOLYKYBD_FULL_LANG_TABLES
endif

# Optional main-loop timing instrumentation (OFF by default). Measures the per-
# iteration loop time (== the matrix-scan interval), split by overlay vs normal
# iterations, plus the blocking time spent in send_to_bridge(). Purpose: measure
# whether overlay transfers stall the loop enough to miss key scans, instead of
# guessing. Build with `-e POLYKYBD_LOOP_PROFILE=yes`; needs CONSOLE_ENABLE for the
# uprintf readout. Zero cost in a normal build (all hooks are no-op inlines).
ifeq ($(strip $(POLYKYBD_LOOP_PROFILE)), yes)
    OPT_DEFS += -DPOLYKYBD_LOOP_PROFILE
    SRC += dev/profiling/loop_profile.c
endif

# USB bus-reset race stress (OFF by default, never in a release). Masks interrupts
# in erase-sized windows while the host enumerates, and counts in the USB ISR how
# often a bus reset and a SETUP are handled in one pass (dev/diag/usb_stress.h). The
# rig drives it with dev/tools/hil_probes/usb_reset_race.py. Needs CONSOLE_ENABLE for
# the `usbdiag:` readout.
ifeq ($(strip $(POLYKYBD_USB_STRESS)), yes)
    OPT_DEFS += -DPOLYKYBD_USB_STRESS -DPOLYKYBD_USB_RACE_DIAG
    SRC += dev/diag/usb_stress.c
    # The A side of an A/B run: Contrib's original SETUP-before-reset order.
    ifeq ($(strip $(POLYKYBD_USB_LEGACY_RESET_ORDER)), yes)
        OPT_DEFS += -DPOLYKYBD_USB_LEGACY_RESET_ORDER
    endif
endif

# FW-2: the Ed25519 image-signature verify used by fw_staging.c (firmware signing)
# comes from the vendored Monocypher, now the polymod_monocypher community module
# (listed in both variants' keyboard.json "modules" arrays, which is the enable).

# HIL test station build: fix the split role at compile time per side instead of
# using VBUS detection, because both halves are USB-powered on the rig and the
# two identical boards are told apart only by the test station, which flashes a
# per-side image. Opt-in only — pass one of:
#   -e POLYKYBD_HIL=left    left half  -> forced master
#   -e POLYKYBD_HIL=right   right half -> forced slave (usb_disconnect)
#   -e POLYKYBD_HIL=yes      alias for 'left' (master)
#   -e POLYKYBD_HIL=stamp    role from this half's handedness stamp: LEFT -> master,
#                            RIGHT -> slave. One image runs on either half, so a
#                            firmware apply (which copies the master's image to the
#                            slave) leaves the slave a slave. The fwapply job uses it,
#                            with POLYKYBD_FORCE_HAND=right on the right image.
# Applies to all polykybd variants (split72, split42). Normal builds leave it
# unset and keep stock USB_VBUS_PIN detection. The override lives in polykybd.c.
ifneq ($(filter yes left right stamp,$(strip $(POLYKYBD_HIL))),)
    OPT_DEFS += -DPOLYKYBD_HIL
    ifeq ($(strip $(POLYKYBD_HIL)), right)
        OPT_DEFS += -DPOLYKYBD_HIL_SLAVE
    endif
    ifeq ($(strip $(POLYKYBD_HIL)), stamp)
        OPT_DEFS += -DPOLYKYBD_HIL_STAMP
    endif
endif

# PROVISIONING build: stamp this half's handedness from the image itself.
#
#   -e POLYKYBD_FORCE_HAND=left     this image stamps the half as LEFT at boot
#   -e POLYKYBD_FORCE_HAND=right    ... as RIGHT
#
# The stamp sector (base/hand_stamp.h) is written through the same stamp_write()
# the host's HID cmd 25 uses, from keyboard_pre_init_user(), and only when the
# sector does not already say this -- so no page is burned per boot. This exists
# because the standalone 512-byte stamp UF2 (dev/tools/make_hand_uf2.py) is currently
# unexplained-broken on hardware, while an ordinary multi-block firmware .uf2
# flashes fine; a provisioning IMAGE sidesteps the whole question.
#
# ⚠️ NOT for a release, and not for general use: an image carrying this rewrites
# the side on every boot that disagrees, which is exactly what the neutral release
# .uf2 avoids so a firmware update can never flip a half. Flash the normal image
# again once the half is provisioned -- the stamp persists.
#
# A typo must fail the BUILD rather than silently produce a neutral image: an
# unset variable is the normal case, but a non-empty value that is not
# left|right is a mistake nothing downstream would report.
ifneq ($(strip $(POLYKYBD_FORCE_HAND)),)
    ifeq ($(strip $(POLYKYBD_FORCE_HAND)), left)
        OPT_DEFS += -DPOLYKYBD_FORCE_HAND_LEFT
    else ifeq ($(strip $(POLYKYBD_FORCE_HAND)), right)
        OPT_DEFS += -DPOLYKYBD_FORCE_HAND_RIGHT
    else
        $(error POLYKYBD_FORCE_HAND must be `left` or `right`, got `$(POLYKYBD_FORCE_HAND)`)
    endif
endif

# "Can it run Doom?" easter egg — dev-harness build (see docs/archive/doom-feasibility.md and
# doom/README.md). Opt-in only: `qmk compile ... -e POLYKYBD_DOOM=yes` compiles
# the game-mode scaffold (overlay-pool borrow, keycap blitter, IDDQD trigger).
# Normal builds pay zero bytes — doom_mode.h stubs every hook to an inline no-op.
#
# `-e POLYKYBD_DOOM_PACK=yes` builds the SHIPPING-SHAPE flavour instead
# (docs/design/doom-pack.md): the firmware side of the executable-pack split —
# mode machinery + blitter + fire demo + the PlyX pack loader, with the
# engine expected in the DOOMPACK flash slot and every doom_shim_* call
# dispatched through the pack's export table. No engine sources and no
# printf/alloc wraps (those exist for the in-image engine). Its linker script
# only pins the overlay pool (MCU_LDSCRIPT below).
ifeq ($(strip $(POLYKYBD_DOOM_PACK)), yes)
    POLYKYBD_DOOM = yes
    OPT_DEFS += -DPOLYKYBD_DOOM_PACK
endif
# Runtime combos and tap dance (HID cmd 48, keys_com/poly_combos.c): every build except the
# DOOM monolith, the developer build with the engine linked in. It has ~3.3 KB of RAM
# left, the release workflow still has to link it, and nothing in the DOOM pack
# comes from the keyboard code (build_pack.sh takes only the engine objects), so
# leaving the ~1 KB out of it changes nothing users run.
#
# ⚠️ The two feature switches are set through $(eval), not as `COMBO_ENABLE = yes`:
# QMK's info generator reads rules.mk as TEXT (lib/python/qmk/makefile.py), ignores
# the ifeq, and puts any literal `*_ENABLE = yes` into every build's info_rules.mk,
# so the monolith got COMBO_ENABLE without the tables and failed to compile
# keymap_introspection.c. A non-boolean value is refused by its schema instead.
# Every keymap.c must #include "keys_com/poly_combos_keymap.h" for the two stub tables
# (docs/build/variants.md).
# Monolith = DOOM on and the pack NOT `yes` (unset or an explicit `no`), as for MIDI below.
ifeq ($(strip $(POLYKYBD_DOOM)):$(filter yes,$(strip $(POLYKYBD_DOOM_PACK))), yes:)
    # monolith: no runtime combos / tap dance
else
    $(eval COMBO_ENABLE := yes)
    $(eval TAP_DANCE_ENABLE := yes)
    OPT_DEFS += -DPOLY_RUNTIME_COMBOS
    SRC += keys_com/poly_combos.c
    # User language slots (HID cmd 51, keys_com/user_lang.c): read in place from flash,
    # 56 B of RAM per half. Left out of the monolith with the combos; it NACKs every op
    # but info, which reports no slots.
    OPT_DEFS += -DPOLY_USER_LANG
    SRC += keys_com/user_lang.c keys_com/user_lang_type.c keys_com/ime_convert.c
    # The host tutorial (HID cmd 49, features/anim/host_tutorial.c): same reasoning, ~180 B of
    # RAM per half. The monolith NACKs cmd 49 as an unknown command, and the host then
    # runs a tutorial with the focus ring only.
    OPT_DEFS += -DPOLY_HOST_TUTORIAL
    SRC += features/anim/host_tutorial.c base/host_tutorial_plan.c
endif

# USB MIDI (send-only, MIDI_ADVANCED; config.h has the buffer sizes). The keyboard
# shows up as a class-compliant MIDI input, and the MIDI layer (_ML) plays notes
# through it. ON for every flavour except the DOOM monolith (POLYKYBD_DOOM=yes
# without POLYKYBD_DOOM_PACK): that build only exists to compile the engine objects
# for the .plyx pack and has the least RAM to spare. It sits here, after the block
# above, because the pack flavour sets POLYKYBD_DOOM itself, so "monolith" is DOOM
# without DOOM_PACK.
# Measured cost (split72, send-only, 2 send buffers): see config.h.
# ⚠️ Assign MIDI_ENABLE on EVERY path, `no` first. QMK's data-driven step reads this
# file without evaluating the conditionals, sees the `= yes` below and generates
# `MIDI_ENABLE ?= yes` in .build/.../info_rules.mk. A path that leaves the variable
# unset therefore gets MIDI anyway: the monolith did, until this line.
MIDI_ENABLE = no
# Monolith = DOOM on and the pack NOT `yes` (unset or an explicit `no`).
ifneq ($(strip $(POLYKYBD_DOOM)):$(filter yes,$(strip $(POLYKYBD_DOOM_PACK))), yes:)
    MIDI_ENABLE = yes
    # The legends read the synced settings; the monolith, without MIDI, draws the
    # keycodes as plain QMK names would (nothing), and saves the buffer.
    SRC += features/modes/midi_legend.c
endif

# Our own RGB matrix effects (rgb_matrix_kb.inc): FIREPLACE, a low fire on the thumb row
# (model base/fire_plan.c). Keyboard custom effects sit after every built-in effect in
# the enum, so no built-in effect index moves. ON for every flavour except the DOOM
# monolith, like MIDI above: with gcc 15.2 its 141 B of RAM per half pushed the monolith
# 256 B past the RAM bank ("cannot move location counter backwards", qmk_firmware#521).
# `no` first on every path, as for MIDI_ENABLE.
RGB_MATRIX_CUSTOM_KB = no
ifneq ($(strip $(POLYKYBD_DOOM)):$(filter yes,$(strip $(POLYKYBD_DOOM_PACK))), yes:)
    RGB_MATRIX_CUSTOM_KB = yes
    SRC += base/fire_plan.c
endif
ifeq ($(strip $(POLYKYBD_DOOM)), yes)
    OPT_DEFS += -DPOLYKYBD_DOOM
    SRC += doom/doom_mode.c doom/doom_blit.c doom/doom_fire.c
ifeq ($(strip $(POLYKYBD_DOOM_PACK)), yes)
    SRC += doom/doom_pack_load.c
    # Pack flavour pins the overlay pool at the RAM origin so the engine
    # pack's RAM base is a build-independent constant — a flashed .plyx then
    # survives firmware rebuilds. See ld/RP2040_FLASH_TIMECRIT_DOOMPACK.ld.
    MCU_LDSCRIPT = RP2040_FLASH_TIMECRIT_DOOMPACK
else
    # No savegames in v1 (field round 29): the upstream flags drop Load/Save
    # Game from the menus and compile the save/load machinery out. A future
    # extension can restore them by routing the save-slot flash writes
    # through the firmware's staged-write machinery (picoflash.c is stubbed
    # in qmk_shim.c — see doom/README.md "Known v1 limits").
    OPT_DEFS += -DNO_USE_LOAD=1 -DNO_USE_SAVE=1
    # Doom builds use a keyboard-local linker script: the engine's zero-init
    # statics and the overlay pool share one .doom_shared block (RAM is
    # otherwise fully committed). See ld/RP2040_FLASH_TIMECRIT_DOOM.ld.
    MCU_LDSCRIPT = RP2040_FLASH_TIMECRIT_DOOM
    # Route ALL printf output through the core-aware relay in doom/qmk_shim.c:
    # core1 (the game) must never enter QMK's console path — sendchar suspends
    # the calling ChibiOS thread and core1 has none (it wedged the engine boot
    # on real hardware, 2026-07-03). putchar_ is lib/printf's output funnel
    # (quantum/logging/print.c).
    LDFLAGS += -Wl,--wrap=putchar_
    # Same principle for the allocator: core1 allocations go to the zone
    # (upstream wraps malloc/calloc/free via pico_wrap_function +
    # USE_ZONE_FOR_MALLOC), core0 keeps the real newlib heap. Defense-in-depth:
    # no live engine malloc/strdup call site survives the tiny-build #ifdefs
    # today (nm-verified), but newlib's lock/sbrk path is as core1-hostile as
    # the console, so keep it covered. Implementations in doom/qmk_shim.c.
    LDFLAGS += -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=free \
               -Wl,--wrap=realloc -Wl,--wrap=strdup
    SRC += doom/qmk_shim.c
endif
    # First engine slice from the vendored rp2040-doom snapshot (doom/engine/):
    # pure math/data units with no platform backend, compiled as-is to prove the
    # engine sources build inside QMK's flag/include environment.
    # The engine include dirs are appended LAST, so every existing include keeps
    # resolving exactly as before (first -I hit wins — QMK code still finds
    # keyboards/polykybd/config.h first); only the engine's cross-directory
    # includes (src/doom -> src, e.g. "doomtype.h") resolve through these. The
    # engine's own config.h (engine/src/config.h, our generated stand-in for the
    # upstream CMake one) wins inside engine files via same-directory resolution.
    # pico-sdk extras the engine uses beyond QMK's default set: pico_sync
    # semaphores (frame handoff), binary_info (no-op'd), pico_time, the
    # hardware interpolators (pd_render) and the pico divider wrappers.
    DOOM_INC := -Ikeyboards/polykybd/doom/engine/src \
                -Ikeyboards/polykybd/doom/engine/src/doom \
                -Ikeyboards/polykybd/doom/engine/src/pico \
                -Ilib/pico-sdk/src/common/pico_sync/include \
                -Ilib/pico-sdk/src/common/pico_binary_info/include \
                -Ilib/pico-sdk/src/common/pico_time/include \
                -Ilib/pico-sdk/src/rp2_common/hardware_interp/include \
                -Ilib/pico-sdk/src/common/pico_divider/include
    CFLAGS   += $(DOOM_INC)
    # ALL_CXXFLAGS uses CXXFLAGS, not CFLAGS — pd_render.cpp needs the same dirs.
    CXXFLAGS += $(DOOM_INC)
    # The vintage id headers use K&R `()` prototypes (d_think.h actionf_v,
    # d_loop.h). QMK's common_rules.mk force-enables -Wstrict-prototypes AFTER
    # keyboard CFLAGS, but EXTRAFLAGS lands last on the compile line, so this
    # wins. Doom dev builds only — normal builds keep the strict warning.
    # The unused-* trio mirrors upstream's own small_doom_common compile options
    # (the heavily #ifdef'd tiny build leaves dead locals/functions behind).
    # -Wno-error demotions (not full suppressions — the warnings stay visible):
    # the id code returns const objects through non-const wad_file_t* and prints
    # XIP addresses with %p from integer macros; upstream builds without -Werror.
    # strict-prototypes / discarded-qualifiers are C-only diagnostics that
    # cc1plus REJECTS under -Werror, so they're expanded per-recipe: EXTRAFLAGS
    # is referenced from the compile commands where $< is the source file — the
    # $(filter) drops them for .cpp sources (and the harmless link expansion).
    EXTRAFLAGS += $(if $(filter %.cpp,$<),,-Wno-strict-prototypes -Wno-error=discarded-qualifiers) \
                  -Wno-unused-function \
                  -Wno-unused-but-set-variable \
                  -Wno-unused-but-set-parameter \
                  -Wno-unused-variable \
                  -Wno-error=format \
                  -Wno-error=maybe-uninitialized \
                  -Wno-error=cpp
    # Force-include the doom_tiny define set. The config.h route alone is not
    # enough: several engine files test feature guards BEFORE their first
    # include (e.g. m_config.c's !NO_USE_BOUND_CONFIG wrap / SDL include), which
    # upstream covers by passing defines on the compiler command line — this
    # does the same. Build-wide but doom-builds-only; verified no QMK/ChibiOS/
    # pico-sdk-compiled source reads any of these macros (PICO_ON_DEVICE=1 is
    # simply true for this target).
    EXTRAFLAGS += -include keyboards/polykybd/doom/engine/src/doom_tiny_defs.h
ifneq ($(strip $(POLYKYBD_DOOM_PACK)), yes)
    SRC += doom/engine/src/tables.c \
           doom/engine/src/m_bbox.c \
           doom/engine/src/m_fixed.c \
           doom/engine/src/d_mode.c \
           doom/engine/src/m_cheat.c \
           doom/engine/src/doom/m_random.c \
           doom/engine/src/doom/doomdef.c \
           doom/engine/src/doom/doomstat.c \
           doom/engine/src/doom/dstrings.c \
           doom/engine/src/doom/d_items.c \
           doom/engine/src/doom/sounds.c
    # Slice 3: memory + WAD layer (zone allocator on the borrowed pool; WHX wad
    # memory-mapped at the XIP resource address — USE_MEMORY_WAD/NO_FILE_ACCESS,
    # so only the memory w_file backend is compiled).
    SRC += doom/engine/src/z_zone.c \
           doom/engine/src/w_wad.c \
           doom/engine/src/w_main.c \
           doom/engine/src/w_file.c \
           doom/engine/src/w_file_memory.c \
           doom/engine/src/d_event.c \
           doom/engine/src/deh_str.c
    # Slice 4a: remaining support layer (game lib minus platform backends and
    # the music stack — i_main.c stays out, QMK owns main()).
    SRC += doom/engine/src/m_argv.c \
           doom/engine/src/m_misc.c \
           doom/engine/src/m_config.c \
           doom/engine/src/m_controls.c \
           doom/engine/src/v_video.c \
           doom/engine/src/sha1.c \
           doom/engine/src/memio.c \
           doom/engine/src/w_checksum.c \
           doom/engine/src/d_loop.c \
           doom/engine/src/d_iwad.c \
           doom/engine/src/aes_prng.c \
           doom/engine/src/net_client.c \
           doom/engine/src/tiny_huff.c \
           doom/engine/src/musx_decoder.c \
           doom/engine/src/image_decoder.c
    # Slice 4b: the whole src/doom game core (the `doom` CMake target list).
    SRC += doom/engine/src/doom/am_map.c \
           doom/engine/src/doom/deh_ammo.c \
           doom/engine/src/doom/deh_bexstr.c \
           doom/engine/src/doom/deh_cheat.c \
           doom/engine/src/doom/deh_doom.c \
           doom/engine/src/doom/deh_frame.c \
           doom/engine/src/doom/deh_misc.c \
           doom/engine/src/doom/deh_ptr.c \
           doom/engine/src/doom/deh_sound.c \
           doom/engine/src/doom/deh_thing.c \
           doom/engine/src/doom/deh_weapon.c \
           doom/engine/src/doom/d_main.c \
           doom/engine/src/doom/d_net.c \
           doom/engine/src/doom/f_finale.c \
           doom/engine/src/doom/f_wipe.c \
           doom/engine/src/doom/g_game.c \
           doom/engine/src/doom/hu_lib.c \
           doom/engine/src/doom/hu_stuff.c \
           doom/engine/src/doom/info.c \
           doom/engine/src/doom/m_menu.c \
           doom/engine/src/doom/p_ceilng.c \
           doom/engine/src/doom/p_doors.c \
           doom/engine/src/doom/p_enemy.c \
           doom/engine/src/doom/p_floor.c \
           doom/engine/src/doom/p_inter.c \
           doom/engine/src/doom/p_lights.c \
           doom/engine/src/doom/p_map.c \
           doom/engine/src/doom/p_maputl.c \
           doom/engine/src/doom/p_mobj.c \
           doom/engine/src/doom/p_plats.c \
           doom/engine/src/doom/p_pspr.c \
           doom/engine/src/doom/p_saveg.c \
           doom/engine/src/doom/p_setup.c \
           doom/engine/src/doom/p_sight.c \
           doom/engine/src/doom/p_spec.c \
           doom/engine/src/doom/p_switch.c \
           doom/engine/src/doom/p_telept.c \
           doom/engine/src/doom/p_tick.c \
           doom/engine/src/doom/p_user.c \
           doom/engine/src/doom/r_bsp.c \
           doom/engine/src/doom/r_data.c \
           doom/engine/src/doom/r_data_whd.c \
           doom/engine/src/doom/r_draw.c \
           doom/engine/src/doom/r_main.c \
           doom/engine/src/doom/r_plane.c \
           doom/engine/src/doom/r_segs.c \
           doom/engine/src/doom/r_sky.c \
           doom/engine/src/doom/r_things.c \
           doom/engine/src/doom/s_sound.c \
           doom/engine/src/doom/statdump.c \
           doom/engine/src/doom/st_lib.c \
           doom/engine/src/doom/st_stuff.c \
           doom/engine/src/doom/wi_stuff.c
    # Slice 5: the column renderer (C++, PICODOOM_RENDER_NEWHOPE).
    SRC += doom/engine/src/pd_render.cpp
    # pico_sync semaphores for the renderer's core0/core1 choreography + their
    # spinlock underpinnings (QMK compiles neither by default). ⚠️ Runtime
    # audit still owed: next_striped_spin_lock_num() hands out SIO spinlocks
    # with no knowledge of ChibiOS's own spinlock use — verify the claimed
    # range before first boot of the rooted engine.
    SRC += lib/pico-sdk/src/common/pico_sync/sem.c \
           lib/pico-sdk/src/common/pico_sync/lock_core.c \
           lib/pico-sdk/src/rp2_common/hardware_sync/sync.c
endif
endif

# FW-2: enforce firmware image signatures. Only an image carrying a valid Ed25519
# signature over the project key (base/fw_pubkey.h) is applied.
#
# Enabled 2026-08-04, after the full chain was verified on hardware: a signed
# release produced "image signature OK" and a byte-flipped signature produced
# "INVALID", so the check is known to discriminate rather than rubber-stamp.
#
# There is a deliberate escape hatch for unsigned developer builds: at COMMIT the
# keyboard turns its keycaps into an ACCEPT/REJECT dialog (big A on the left half's
# home-row index key, big R on the right's) and waits up to FW_CONFIRM_WINDOW_MS
# for a press. The answer comes off the MATRIX and not over HID because the HID
# flash surface is exactly what this defends — an acknowledgement sent over it
# would be forgeable by the attacker it is meant to stop. BOOTSEL/UF2 also remains
# unaffected (it bypasses fw_staging entirely), so this can never brick a board.
OPT_DEFS += -DFW_REQUIRE_SIGNATURE

# ---------------------------------------------------------------------------
# Build identity: the git branch, printed in the boot banner beside QMK_GIT_HASH
# ---------------------------------------------------------------------------
# FW_VERSION cannot tell test builds apart: every build of one version reports it.
# The banner prints `build <branch>@<hash> <date>` so a console log names the image
# that wrote it. CI checks out a detached HEAD, so GitHub's own variables come
# first: GITHUB_HEAD_REF is the PR's branch, GITHUB_REF_NAME a push's branch or tag.
# Only path-safe characters survive, so a branch name cannot break the quoting.
ifdef SKIP_GIT
    POLY_GIT_BRANCH := NA
else
    POLY_GIT_BRANCH := $(or $(GITHUB_HEAD_REF),$(GITHUB_REF_NAME),$(shell git -C $(TOP_DIR) rev-parse --abbrev-ref HEAD 2>/dev/null))
endif
POLY_GIT_BRANCH := $(shell printf '%s' '$(subst ',,$(POLY_GIT_BRANCH))' | tr -cd 'A-Za-z0-9._/-')
OPT_DEFS += -DPOLY_GIT_BRANCH=\"$(or $(POLY_GIT_BRANCH),unknown)\"

# ---------------------------------------------------------------------------
# Deliberate crashes, for exercising lib/drivers/crash_record.* on real hardware
# ---------------------------------------------------------------------------
# `qmk compile ... -e POLYKYBD_CRASH_TEST=yes` compiles dev/diag/crash_test.c and makes a
# key chord (LCtrl+LShift+LAlt + a digit) fault the board on purpose. Every other
# part of the crash record has been driven end to end already; the FAULT HANDLERS
# themselves never have, so the naked HardFault_Handler, the stacked-frame read,
# the _unhandled_exception funnel, the watchdog-timeout synthesis and the
# core1/slave paths are all unproven. This is how they get proven.
#
# ⚠️ TEST BUILDS ONLY -- never ship this in a release image. A normal build
# compiles the inline no-ops in dev/diag/crash_test.h and pays nothing.
# First-run boot intro (Eden + the tutorial): ON by default since 1.0.0; opt out with
# `-e POLYKYBD_BOOT_INTRO=no`. It plays once per board (the EEPROM marker), and again
# only after RESET Eden. See the note at the guard in keys_com/poly_keymap.c for why the old
# "default OFF" is lifted.
# ⚠️ HIL images default it OFF: a rig board boots with a pending marker, nobody presses
# a key, so the lesson would never finish and would own the displays, the brightness
# and the layer stack for every graded test after the boot. A HIL build that wants it
# can still pass `-e POLYKYBD_BOOT_INTRO=yes`.
ifneq ($(filter yes left right stamp,$(strip $(POLYKYBD_HIL))),)
    POLYKYBD_BOOT_INTRO ?= no
endif
POLYKYBD_BOOT_INTRO ?= yes
ifeq ($(strip $(POLYKYBD_BOOT_INTRO)), yes)
    OPT_DEFS += -DPOLYKYBD_BOOT_INTRO
endif

# Tutorial TEST build: `-e POLYKYBD_TUTORIAL_TEST=yes` plays the first-run experience
# (Eden, then the tutorial) once per FLASHED BUILD: the boot marker's "played" value is
# keyed to the build stamp (boot_done_value() in lib/system/state.c), so a new image plays, a
# finished lesson stays finished, and RESET Eden replays it. It is the same boot path
# POLYKYBD_BOOT_INTRO gates, so it also exercises the pre-watchdog start. ⚠️ TEST BUILDS ONLY.
ifeq ($(strip $(POLYKYBD_TUTORIAL_TEST)), yes)
    OPT_DEFS += -DPOLYKYBD_TUTORIAL_TEST
endif

# Debug build: `-e POLYKYBD_DEBUG=yes` boots with debug_enable on, as if DB_TOGG had been
# pressed. That turns on the key log in process_record_user() and the commands that
# debug_enable gates: cmd 14 (key injection) and cmd 23 (bootloader entry). The rig's
# tutorial job (qmk-test.yml `tutorial-test`) flashes this build and presses keys with
# cmd 14. ⚠️ TEST BUILDS ONLY: on a user's board any host program could type with it.
ifeq ($(strip $(POLYKYBD_DEBUG)), yes)
    OPT_DEFS += -DPOLYKYBD_DEBUG
endif

# Power diagnostic (OFF by default, never in a release). Shows USB, main-loop,
# suspend-loop and split-link counters on both status OLEDs and prints `pdiag`
# console lines, to see what the board does on USB power with no working host
# (dev/diag/power_diag.h).
ifeq ($(strip $(POLYKYBD_POWER_DIAG)), yes)
    OPT_DEFS += -DPOLYKYBD_POWER_DIAG
    SRC += dev/diag/power_diag.c
    $(eval $(call POLY_APPLY_WARN,dev/diag/power_diag.c))
endif

ifeq ($(strip $(POLYKYBD_CRASH_TEST)), yes)
    OPT_DEFS += -DPOLYKYBD_CRASH_TEST
    SRC += dev/diag/crash_test.c
    $(eval $(call POLY_APPLY_WARN,dev/diag/crash_test.c))
endif

# ---------------------------------------------------------------------------
# Vendored ChibiOS-Contrib RP2040 USB driver
# ---------------------------------------------------------------------------
# platforms/chibios/platform.mk takes PLATFORM_MK when the file exists and falls
# back to Contrib's own platform.mk when it does NOT -- silently, so a typo here
# would build the unpatched driver with a green build. Refuse instead.
# Rationale and the drop-the-copy procedure: docs/build/upstream-patches.md ->
# "ChibiOS-Contrib RP2040 USB driver".
PLATFORM_MK := keyboards/polykybd/lib/chibios_overrides/platform.mk
ifeq ($(wildcard $(PLATFORM_MK)),)
    $(error $(PLATFORM_MK) is missing -- the build would silently use Contrib's unpatched RP2040 USB driver)
endif

# Upstream-patch guard: config.h sets SERIAL_PIO_RX_DMA, which only the patched
# platforms/chibios/drivers/vendor/RP/RP2040/serial_vendor.c implements. That patch
# defines serial_vendor_rx_dma_present; requiring the symbol makes a QMK update that
# drops the patch fail to link (docs/build/upstream-patches.md).
LDFLAGS += -Wl,--require-defined=serial_vendor_rx_dma_present
