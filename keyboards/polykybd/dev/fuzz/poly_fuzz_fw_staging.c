// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Fuzz entry point for lib/drivers/fw_staging.c (poly_fuzz.h): an arbitrary
// sequence of BEGIN, chunk, erase pass, COMMIT, signature, key answer and apply
// calls, checked after every call against a model that is written here and shares
// no code with fw_staging.c. The flash, the clock and core1 are the mock in
// base/tests/fw_staging_mock/, which also counts every broken flash rule.
//
// Input layout (README.md): 3 setup bytes, then operations of 1 opcode byte plus
// fixed argument bytes. An operation whose arguments are cut off ends the input.

#include "poly_fuzz.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "fw_staging_host.h"
#include "lib/drivers/fw_staging.h"
#include "base/fw_stage.h"
#include "base/sync_ack.h"
#include "polymod_crc32.h"

#define SECTOR 4096u
#define PAGE 256u
#define BLOCK 65536u
// The largest image the harness announces as acceptable is 65535 bytes: 16 data
// sectors plus the firmware header sector. One more sector as a guard.
#define MIRROR_BYTES (18u * SECTOR)
#define MAX_OPS 64
#define SLOT_A_OFF 0x000000u
#define SLOT_A_SIZE 0x008000u
#define SLOT_B_OFF 0x040000u
#define SLOT_B_SIZE 0x018000u

enum { R_STAGING, R_FONT_A, R_FONT_B, R_WAD, R_PACK, R_COUNT };
enum { ST_IDLE, ST_ERASING, ST_RECEIVING };
enum { CF_IDLE, CF_PENDING, CF_ACCEPTED, CF_REJECTED };

typedef struct {
    uint32_t base;      // flash offset of the region's first byte
    uint32_t slot_off;  // fw_staging_set_fontpack_slot() arguments (resource targets)
    uint32_t slot_size;
} region_t;

static const region_t k_regions[R_COUNT] = {
    [R_STAGING] = {FW_STAGING_OFFSET, 0, 0},
    [R_FONT_A]  = {FW_RESOURCE_OFFSET + SLOT_A_OFF, SLOT_A_OFF, SLOT_A_SIZE},
    [R_FONT_B]  = {FW_RESOURCE_OFFSET + SLOT_B_OFF, SLOT_B_OFF, SLOT_B_SIZE},
    [R_WAD]     = {FW_RESOURCE_OFFSET + FW_DOOMWAD_SLOT_OFF, FW_DOOMWAD_SLOT_OFF, FW_DOOMWAD_SLOT_SIZE},
    [R_PACK]    = {FW_RESOURCE_OFFSET + FW_DOOMPACK_SLOT_OFF, FW_DOOMPACK_SLOT_OFF, FW_DOOMPACK_SLOT_SIZE},
};

// What the flash must hold in each region.
static uint8_t s_mirror[R_COUNT][MIRROR_BYTES];

// The model. `last_erase_ms` follows the pacing timestamp inside
// fw_staging_process_deferred(), which is never reset, so it is not reset here
// either and the mock's clock never goes back.
static uint32_t m_last_erase_ms;

typedef struct {
    int      stage;
    bool     cut_short;
    bool     hold;       // fw_staging's own core1 hold
    uint8_t  target;
    int      region;
    uint32_t size, crc;  // as announced by the last BEGIN (0 after a refused one)
    uint32_t cursor, buf_fill, run_crc;
    uint8_t  page[PAGE];
    uint32_t erase_next, erase_count;
    bool     sig_present;
    int      confirm;
    uint32_t confirm_at;
    bool     refused_unsigned;
    bool     commit_pending;
    bool     reload_pending;
    uint32_t reloads, rewritten, sig_checks, apply_calls, apply_size;
} model_t;

static model_t m;

// The image of the current stream, as the "host" holds it.
static uint8_t  s_image[65536];
static uint32_t s_image_len;

static void *xmalloc(size_t size) {
    void *p = malloc(size ? size : 1);
    if (!p) abort();
    return p;
}

static bool all_ff(const uint8_t *p, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) {
        if (p[i] != 0xFF) return false;
    }
    return true;
}

static uint32_t data_base(void) { // offset of image byte 0 inside the region's mirror
    return m.target == FW_TARGET_FIRMWARE ? SECTOR : 0;
}

static uint32_t max_size(void) {
    return m.target == FW_TARGET_FIRMWARE ? FW_UP_MAX_SIZE : k_regions[m.region].slot_size;
}

// ── Model: erase ─────────────────────────────────────────────────────────────
// Unit `index` of `count` sectors: a 64 KB block for the firmware target when the
// flash offset is block-aligned and a whole block is left, else one sector.
static uint32_t unit_bytes(uint32_t index, uint32_t count) {
    if (m.target != FW_TARGET_FIRMWARE) return SECTOR;
    const uint32_t off = k_regions[m.region].base + index * SECTOR;
    return (off % BLOCK == 0 && (count - index) * SECTOR >= BLOCK) ? BLOCK : SECTOR;
}

static void model_erase_all(uint32_t count) {
    memset(s_mirror[m.region], 0xFF, count * SECTOR);
}

static void model_erase_pass(uint32_t now) {
    if (m.stage != ST_ERASING) return;
    if (m.erase_next >= m.erase_count) {
        m.stage = ST_RECEIVING;
        return;
    }
    if ((uint32_t)(now - m_last_erase_ms) < FW_ERASE_GAP_MS) return;
    const uint32_t bytes = unit_bytes(m.erase_next, m.erase_count);
    uint8_t       *p     = &s_mirror[m.region][m.erase_next * SECTOR];
    if (!all_ff(p, bytes)) {
        memset(p, 0xFF, bytes);
        m_last_erase_ms = now;
    }
    m.erase_next += bytes / SECTOR;
    if (m.erase_next >= m.erase_count) {
        m.stage = ST_RECEIVING;
        m.hold  = false;
    }
}

// ── Model: BEGIN ─────────────────────────────────────────────────────────────
static void model_begin(uint8_t target, int region, uint32_t size, uint32_t crc, bool deferred) {
    m.target      = target;
    m.region      = region;
    m.cursor      = 0;
    m.buf_fill    = 0;
    m.run_crc     = 0;
    m.sig_present = false;
    m.confirm     = CF_IDLE;
    m.commit_pending = false;
    memset(m.page, 0xFF, PAGE);
    if (size == 0 || size > max_size()) {
        m.size = m.crc = 0;
        // A refused BEGIN stops a running erase and leaves an open stream open.
        if (m.stage == ST_ERASING) m.stage = ST_RECEIVING;
        return;
    }
    m.size      = size;
    m.crc       = crc;
    m.cut_short = false;
    const uint32_t count = (target == FW_TARGET_FIRMWARE ? 1u : 0u) + (size + SECTOR - 1) / SECTOR;
    if (deferred) {
        m.erase_count = count;
        m.erase_next  = 0;
        m.stage       = ST_ERASING;
        m.hold        = true;
    } else {
        model_erase_all(count);
        m.stage = ST_RECEIVING;
    }
}

// ── Model: chunk ─────────────────────────────────────────────────────────────
static void model_flush(void) {
    uint8_t *dst = &s_mirror[m.region][data_base() + (m.cursor - m.buf_fill)];
    for (uint32_t i = 0; i < PAGE; i++) dst[i] &= m.page[i];
    memset(m.page, 0xFF, PAGE);
    m.buf_fill = 0;
}

static bool model_chunk(uint32_t offset, const uint8_t *data, uint32_t len, uint8_t *refusal) {
    *refusal = FW_CHUNK_REFUSAL_NONE;
    if (m.stage != ST_RECEIVING || m.cut_short) {
        *refusal = m.cut_short ? FW_CHUNK_REFUSAL_ERASE_CUT_SHORT : m.stage == ST_IDLE ? FW_CHUNK_REFUSAL_NO_STREAM : FW_CHUNK_REFUSAL_ERASE_PENDING;
        return false;
    }
    if (offset < m.cursor) {
        const uint32_t behind = m.cursor - offset;
        // All of it is staged already, or the image is complete and the rest of
        // the chunk is the padding of the last one.
        if (behind >= len || m.cursor >= m.size) return true;
        data += behind;
        len -= behind;
        offset = m.cursor;
    }
    if (offset != m.cursor) {
        *refusal = FW_CHUNK_REFUSAL_OFFSET_MISMATCH;
        return false;
    }
    if (offset >= m.size) {
        *refusal = FW_CHUNK_REFUSAL_PAST_END;
        return false;
    }
    if (len > m.size - offset) len = m.size - offset;
    m.run_crc = crc32_large(data, len, m.run_crc);
    for (uint32_t i = 0; i < len; i++) {
        m.page[m.buf_fill++] = data[i];
        m.cursor++;
        if (m.buf_fill == PAGE) model_flush();
    }
    return true;
}

// ── Model: COMMIT ────────────────────────────────────────────────────────────
static bool model_finalize(bool defer_reload) {
    m.refused_unsigned = false;
    if (m.buf_fill > 0) model_flush();
    bool           ok  = m.size != 0 && m.cursor == m.size && m.run_crc == m.crc;
    const uint8_t *img = &s_mirror[m.region][data_base()];
    if (m.target == FW_TARGET_DOOMPACK) m.rewritten++;
    if (ok && m.target == FW_TARGET_DOOMWAD) {
        ok = memcmp(img, "IWHX", 4) == 0;
    } else if (ok && m.target == FW_TARGET_DOOMPACK) {
        uint32_t declared;
        memcpy(&declared, img + 8, 4);
        ok = memcmp(img, "PlyX", 4) == 0 && declared <= FW_DOOMPACK_SLOT_SIZE - 64u;
    } else if (ok && m.target == FW_TARGET_FONTPACK) {
        if (defer_reload) {
            m.reload_pending = true;
        } else {
            m.reloads++;
            ok = fw_host.fontpack_slot_ok;
        }
    } else if (ok) {
        if (fw_host.is_master) {
            if (m.sig_present) m.sig_checks++;
            const int sig = !m.sig_present ? 0 : (fw_host.sig_result == 0 ? 1 : -1);
            if (sig == -1) {
                m.refused_unsigned = true;
                m.confirm          = CF_IDLE;
                ok                 = false;
            } else if (sig == 0) {
                switch (m.confirm) {
                    case CF_IDLE:
                        m.confirm    = CF_PENDING;
                        m.confirm_at = fw_host.now_ms;
                        ok           = false;
                        break;
                    case CF_PENDING:
                        ok = false;
                        break;
                    case CF_ACCEPTED:
                        m.confirm = CF_IDLE;
                        break;
                    default:
                        m.confirm          = CF_IDLE;
                        m.refused_unsigned = true;
                        ok                 = false;
                        break;
                }
            } else {
                m.confirm = CF_IDLE;
            }
        }
        if (ok) {
            const uint32_t hdr[3] = {FW_STAGING_MAGIC, m.size, m.crc};
            uint8_t        raw[sizeof(hdr)];
            memcpy(raw, hdr, sizeof(hdr));
            for (uint32_t i = 0; i < sizeof(raw); i++) s_mirror[R_STAGING][i] &= raw[i];
        }
    }
    m.commit_pending = false;
    if (m.stage == ST_ERASING) m.cut_short = true;
    m.stage = ST_IDLE;
    m.hold  = false;
    return ok;
}

// ── Checks after every call ──────────────────────────────────────────────────
static int check_state(void) {
    // 1: no flash rule was broken (alignment, range, the target's window, a
    //    program on bytes that were not erased, interrupts on, core1 running).
    if (fw_host_violations() != 0) return 1;
    // 2: interrupts are on again after the call.
    if (fw_host.irq_off != 0) return 2;
    // 3: the stage is the model's.
    if (fw_staging_fw_up_active() != (m.stage != ST_IDLE)) return 3;
    if (fw_staging_erase_pending() != (m.stage == ST_ERASING)) return 3;
    // 4: the reported target and size are the open stream's, and "none" when idle.
    if (fw_staging_active_target() != (m.stage != ST_IDLE ? m.target : 0xFF)) return 4;
    if (fw_staging_image_size() != (m.stage != ST_IDLE ? m.size : 0)) return 4;
    // 5: the write cursor and the "slot is dirty" answer.
    if (fw_staging_next_offset() != m.cursor) return 5;
    if (fw_staging_written() != (m.cursor > 0 || m.cut_short)) return 5;
    // 6: core1 is held exactly while fw_staging's own hold is in place.
    if (fw_host.core1_holds != (m.hold ? 1u : 0u)) return 6;
    // 7: the confirmation prompt and the refusal reason.
    if (fw_staging_awaiting_confirm() != (m.confirm == CF_PENDING)) return 7;
    if (fw_staging_confirm_in_progress() != (m.confirm != CF_IDLE)) return 7;
    if (fw_staging_refused_unsigned() != m.refused_unsigned) return 7;
    // 8: the apply request.
    if (fw_staging_commit_pending() != m.commit_pending) return 8;
    // 9: every byte of the target's region, and of the staging header and image,
    //    is the model's. The other regions cannot change: the mock allows flash
    //    calls only inside the current target's window (check 1).
    if (memcmp(&fw_host_flash[k_regions[m.region].base], s_mirror[m.region], MIRROR_BYTES) != 0) return 9;
    if (memcmp(&fw_host_flash[FW_STAGING_OFFSET], s_mirror[R_STAGING], MIRROR_BYTES) != 0) return 9;
    // 10: the side effects happened exactly as often as the model says.
    if (fw_host.fontpack_reloads != m.reloads || fw_host.doom_rewritten != m.rewritten) return 10;
    if (fw_host.sig_checks != m.sig_checks || fw_host.apply_calls != m.apply_calls) return 10;
    // 11: the erase position the slave reports.
    fw_staging_status_t st;
    fw_staging_get_status(&st);
    if (st.erase_sector_next != (uint16_t)m.erase_next || st.erase_sector_count != (uint16_t)m.erase_count) return 11;
    return POLY_FUZZ_OK;
}

static void set_window(bool accepted) {
    if (!accepted) {
        fw_host_allow(0, 0); // nothing may be erased or programmed
        return;
    }
    const uint32_t count = (m.target == FW_TARGET_FIRMWARE ? 1u : 0u) + (m.size + SECTOR - 1) / SECTOR;
    fw_host_allow(k_regions[m.region].base, k_regions[m.region].base + count * SECTOR);
}

// ── Operations ───────────────────────────────────────────────────────────────
static int op_begin(const uint8_t *a) {
    const uint8_t target   = a[0] & 3u;
    const bool    deferred = (a[0] & 4u) != 0;
    const int     region   = target == FW_TARGET_FIRMWARE ? R_STAGING : target == FW_TARGET_FONTPACK ? ((a[0] & 8u) ? R_FONT_B : R_FONT_A) : target == FW_TARGET_DOOMWAD ? R_WAD : R_PACK;
    uint32_t      size     = (uint32_t)a[1] | ((uint32_t)a[2] << 8);
    const uint32_t max     = target == FW_TARGET_FIRMWARE ? FW_UP_MAX_SIZE : k_regions[region].slot_size;
    const uint8_t mode     = a[4];
    // The image the host would send: sizes the stager must refuse get no image.
    switch (mode >> 6) {
        case 1: size = 0; break;
        case 2: size = max + 1; break;
        case 3: size = max <= 65535u ? max : size; break; // exactly the slot size, where it fits the mirror
        default: break;
    }
    s_image_len = size <= 65535u ? size : 0;
    uint32_t x  = 0x9E3779B9u * (a[3] + 1u);
    for (uint32_t i = 0; i < s_image_len; i++) {
        x          = x * 1664525u + 1013904223u;
        s_image[i] = (uint8_t)(x >> 24);
    }
    if ((mode & 4u) && s_image_len >= 12) { // the magic and size field of the game slots
        memcpy(s_image, target == FW_TARGET_DOOMWAD ? "IWHX" : "PlyX", 4);
        const uint32_t declared = (mode & 8u) ? FW_DOOMPACK_SLOT_SIZE - 63u : s_image_len;
        memcpy(s_image + 8, &declared, 4);
    }
    uint32_t crc = crc32_large(s_image, s_image_len, 0);
    switch (mode & 3u) {
        case 1: crc ^= 1u; break;
        case 2: crc = 0; break;                                    // the CRC of no bytes
        case 3: crc = crc32_large(s_image, s_image_len / 2, 0); break; // the CRC of the first half
        default: break;
    }

    if (target != FW_TARGET_FIRMWARE) {
        fw_staging_set_fontpack_slot(k_regions[region].slot_off, k_regions[region].slot_size);
    }
    model_begin(target, region, size, crc, deferred);
    set_window(m.size != 0);
    if (deferred) {
        fw_staging_begin_deferred_target(size, crc, target);
    } else {
        fw_staging_begin_target(size, crc, target);
    }
    return check_state();
}

// One chunk call, compared with the model. `buf` is a heap block of exactly `len`
// bytes, so AddressSanitizer reports a read past the chunk. `full` runs every
// check of check_state(); without it only the cursor is compared, for the calls
// inside op_send_rest() (a 64 KB image in 1-byte chunks is 65535 calls).
static int send_chunk(uint32_t offset, uint8_t *buf, uint32_t len, bool corrupt, bool full) {
    for (uint32_t i = 0; i < len; i++) {
        const uint64_t at = (uint64_t)offset + i;
        buf[i]            = at < s_image_len ? s_image[at] : 0xEE;
    }
    if (corrupt && len > 0) buf[len / 2] ^= 0x40;
    uint8_t    want_refusal;
    const bool want = model_chunk(offset, buf, len, &want_refusal);
    const bool got  = fw_staging_write_chunk(offset, buf, (uint8_t)len);
    // 12: the chunk is accepted or refused as the model says.
    if (got != want) return 12;
    // 13: a refusal reports the model's reason (as the slave's chunk handler
    //     records it), an accepted chunk reports none.
    fw_staging_note_chunk_call(offset, got ? SYNC_ACK : SYNC_NACK_REFUSED);
    fw_staging_status_t st;
    fw_staging_get_status(&st);
    if (st.last_chunk_refusal != want_refusal) return 13;
    if (!full) return fw_staging_next_offset() == m.cursor ? POLY_FUZZ_OK : 5;
    return check_state();
}

static int op_chunk(const uint8_t *a) {
    const uint32_t len = a[1];
    uint32_t       offset;
    switch (a[0] & 3u) {
        case 0: offset = m.cursor; break;
        case 1: offset = m.cursor - (a[2] < m.cursor ? a[2] : m.cursor); break; // behind
        case 2: offset = m.cursor + 1u + a[2]; break;                           // ahead
        default: offset = (a[2] & 0x80u) ? 0xFFFFFF00u + a[2] : (uint32_t)a[2] * PAGE; break;
    }
    uint8_t  *buf = (uint8_t *)xmalloc(len);
    const int rc  = send_chunk(offset, buf, len, (a[0] & 4u) != 0, true);
    free(buf);
    return rc;
}

// The rest of the image in chunks of a[0] bytes (56 when 0).
static int op_send_rest(const uint8_t *a) {
    const uint32_t step = a[0] ? a[0] : FW_UP_CHUNK_SIZE;
    uint8_t       *buf  = (uint8_t *)xmalloc(step);
    int            rc   = POLY_FUZZ_OK;
    for (uint32_t guard = 0; rc == POLY_FUZZ_OK && guard < 70000u && m.cursor < m.size && m.stage == ST_RECEIVING && !m.cut_short; guard++) {
        rc = send_chunk(m.cursor, buf, step, false, guard % 64u == 0);
    }
    free(buf);
    return rc == POLY_FUZZ_OK ? check_state() : rc;
}

static int op_erase_pass(const uint8_t *a) {
    fw_host.now_ms += a[0];
    model_erase_pass(fw_host.now_ms);
    fw_staging_process_deferred();
    return check_state();
}

static int op_erase_all(void) {
    for (uint32_t guard = 0; guard < 64 && m.stage == ST_ERASING; guard++) {
        fw_host.now_ms += FW_ERASE_GAP_MS;
        model_erase_pass(fw_host.now_ms);
        fw_staging_process_deferred();
        const int rc = check_state();
        if (rc != POLY_FUZZ_OK) return rc;
    }
    return POLY_FUZZ_OK;
}

static int op_finalize(const uint8_t *a) {
    const bool defer = (a[0] & 1u) != 0;
    const uint32_t checks_before = fw_host.sig_checks;
    const bool     want          = model_finalize(defer);
    const bool     got           = defer ? fw_staging_finalize_defer_reload() : fw_staging_finalize();
    // 14: COMMIT passes exactly when the model's does: a complete stream with the
    //     announced CRC, the target's own check, and for firmware on the master a
    //     valid signature or an accepted prompt.
    if (got != want) return 14;
    // 15: the staged header reads valid exactly when the model wrote one.
    uint32_t hdr[3];
    memcpy(hdr, s_mirror[R_STAGING], sizeof(hdr));
    if (fw_staging_has_valid_staged_image() != (hdr[0] == FW_STAGING_MAGIC && hdr[1] > 0 && hdr[1] <= FW_UP_MAX_SIZE)) return 15;
    // 16: a signature check reads the staged image in flash, all of it.
    if (fw_host.sig_checks != checks_before && (fw_host.sig_msg != &fw_host_flash[FW_STAGING_DATA_OFFSET] || fw_host.sig_len != m.size)) return 16;
    return check_state();
}

static int op_signature(const uint8_t *a) {
    uint8_t *sig = (uint8_t *)xmalloc(FW_SIG_LEN);
    memset(sig, a[0], FW_SIG_LEN);
    fw_staging_set_signature(sig);
    free(sig);
    m.sig_present = true;
    return check_state();
}

static int op_answer(const uint8_t *a) {
    const bool accept = (a[0] & 1u) != 0;
    if (m.confirm == CF_PENDING) m.confirm = accept ? CF_ACCEPTED : CF_REJECTED;
    fw_staging_confirm_answer(accept);
    return check_state();
}

static int op_tick(const uint8_t *a) {
    fw_host.now_ms += (uint32_t)a[0] * 1000u;
    if (m.confirm == CF_PENDING && (uint32_t)(fw_host.now_ms - m.confirm_at) >= FW_CONFIRM_WINDOW_MS) m.confirm = CF_REJECTED;
    fw_staging_confirm_tick();
    return check_state();
}

static int op_env(const uint8_t *a) {
    fw_host.is_master        = (a[0] & 1u) != 0;
    fw_host.sig_result       = (a[0] & 2u) ? -1 : 0;
    fw_host.fontpack_slot_ok = (a[0] & 4u) == 0;
    return POLY_FUZZ_OK;
}

static int op_reload(void) {
    const bool want = m.reload_pending;
    if (want) m.reloads++;
    m.reload_pending = false;
    // 17: the deferred font-pack load runs once per COMMIT that asked for it.
    if (fw_staging_process_fontpack_reload() != want) return 17;
    return check_state();
}

static int op_apply(const uint8_t *a) {
    if (a[0] & 1u) {
        fw_staging_arm_apply();
        m.commit_pending = true;
    } else if (a[0] & 2u) {
        fw_staging_cancel_apply();
        m.commit_pending = false;
        return check_state();
    }
    uint32_t hdr[3];
    memcpy(hdr, s_mirror[R_STAGING], sizeof(hdr));
    fw_apply_verdict_t want = FW_APPLY_NO_IMAGE;
    if (hdr[0] == FW_STAGING_MAGIC) {
        // The header is written only by a COMMIT that passed, so its size fits the mirror.
        want = crc32_large(&s_mirror[R_STAGING][SECTOR], hdr[1], 0) == hdr[2] ? FW_APPLY_OK : FW_APPLY_BAD_CRC;
    }
    uint32_t size = 0xA1A1A1A1u, expect = 0xB2B2B2B2u, actual = 0xC3C3C3C3u;
    // 18: the flash verdict is the model's, and "no image" leaves the outputs alone.
    if (fw_staging_verify_staged_flash(&size, &expect, &actual) != want) return 18;
    if (want == FW_APPLY_NO_IMAGE && (size != 0xA1A1A1A1u || expect != 0xB2B2B2B2u || actual != 0xC3C3C3C3u)) return 18;
    if (want != FW_APPLY_NO_IMAGE && (size != hdr[1] || expect != hdr[2])) return 18;
    fw_staging_apply_and_reboot();
    // 19: the applier runs only for an image whose flash CRC matches, with the
    //     header's size, and the request is cleared in every case.
    if (want == FW_APPLY_OK) {
        m.apply_calls++;
        m.apply_size = hdr[1];
        if (fw_host.apply_size != hdr[1]) return 19;
    }
    m.commit_pending = false;
    return check_state();
}

int poly_fuzz_fw_staging(const uint8_t *data, size_t size) {
    if (size < 3) return POLY_FUZZ_OK;
    fw_host_reset();
    memset(&m, 0, sizeof(m));
    memset(m.page, 0xFF, PAGE);
    s_image_len = 0;

    // Setup: what each region holds before the first BEGIN (2 bits per region:
    // blank, all 0xA5, one cleared byte, blank), and the environment.
    const uint16_t fill = (uint16_t)(data[0] | (data[1] << 8));
    for (int r = 0; r < R_COUNT; r++) {
        memset(s_mirror[r], 0xFF, MIRROR_BYTES);
        const unsigned kind = (fill >> (2 * r)) & 3u;
        if (kind == 1) {
            memset(s_mirror[r], 0xA5, MIRROR_BYTES);
        } else if (kind == 2) {
            s_mirror[r][((fill >> 10) & 0x0Fu) * SECTOR + 7] = 0x7F;
        }
        if (kind == 1 || kind == 2) fw_host_write(k_regions[r].base, s_mirror[r], MIRROR_BYTES);
    }
    (void)op_env(&data[2]);
    fw_host_allow(0, 0);
    fw_staging_init();
    int rc = check_state();

    static const uint8_t k_args[12] = {5, 3, 1, 1, 0, 1, 1, 1, 1, 1, 0, 1};
    size_t               pos        = 3;
    for (int ops = 0; rc == POLY_FUZZ_OK && ops < MAX_OPS && pos < size; ops++) {
        const uint8_t op = data[pos++] % 12u;
        if (size - pos < k_args[op]) break;
        const uint8_t *a = &data[pos];
        pos += k_args[op];
        switch (op) {
            case 0: rc = op_begin(a); break;
            case 1: rc = op_chunk(a); break;
            case 2: rc = op_send_rest(a); break;
            case 3: rc = op_erase_pass(a); break;
            case 4: rc = op_erase_all(); break;
            case 5: rc = op_finalize(a); break;
            case 6: rc = op_signature(a); break;
            case 7: rc = op_answer(a); break;
            case 8: rc = op_tick(a); break;
            case 9: rc = op_env(a); break;
            case 10: rc = op_reload(); break;
            default: rc = op_apply(a); break;
        }
    }
    return rc;
}
