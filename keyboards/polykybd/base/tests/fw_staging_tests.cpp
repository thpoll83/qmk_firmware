// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// lib/drivers/fw_staging.c on the host: the BEGIN / chunk / COMMIT stream of a
// firmware image, a font-pack bundle and the two game slots, against a mocked NOR
// flash (fw_staging_mock/README.md). Every test ends with a check that no flash
// rule was broken (TearDown).
#include "gtest/gtest.h"

#include <cstring>
#include <vector>

extern "C" {
#include "fw_staging_host.h"
#include "hardware/flash.h"
#include "lib/drivers/fw_staging.h"
#include "fw_stage.h"
#include "sync_ack.h"
#include "polymod_crc32.h"
}

namespace {

const uint32_t kSector = 4096;
const uint32_t kData   = FW_STAGING_DATA_OFFSET;

std::vector<uint8_t> make_image(uint32_t size, uint32_t seed = 1) {
    std::vector<uint8_t> v(size);
    uint32_t             x = seed * 2654435761u + 12345u;
    for (uint32_t i = 0; i < size; i++) {
        x    = x * 1664525u + 1013904223u;
        v[i] = (uint8_t)(x >> 24);
    }
    return v;
}

uint32_t crc_of(const std::vector<uint8_t> &v) {
    return crc32_large(v.data(), (uint32_t)v.size(), 0);
}

uint32_t round_up(uint32_t v, uint32_t to) {
    return (v + to - 1) / to * to;
}

bool flash_is(uint32_t offset, uint32_t bytes, uint8_t value) {
    for (uint32_t i = 0; i < bytes; i++) {
        if (fw_host_flash[offset + i] != value) return false;
    }
    return true;
}

uint32_t flash_word(uint32_t offset) {
    uint32_t w;
    memcpy(&w, &fw_host_flash[offset], 4);
    return w;
}

// One housekeeping pass after the erase gap.
void erase_pass() {
    fw_host.now_ms += FW_ERASE_GAP_MS;
    fw_staging_process_deferred();
}

void finish_erase() {
    for (int i = 0; i < 4096 && fw_staging_erase_pending(); i++) erase_pass();
    ASSERT_FALSE(fw_staging_erase_pending());
}

// Sends image[from, to) in chunks of `step`. Returns false at the first refusal.
bool send(const std::vector<uint8_t> &image, uint32_t from, uint32_t to, uint32_t step) {
    for (uint32_t off = from; off < to; off += step) {
        const uint32_t len = (to - off < step) ? to - off : step;
        if (!fw_staging_write_chunk(off, image.data() + off, (uint8_t)len)) return false;
    }
    return true;
}

// The refusal reason as the slave reports it: the chunk handler records it with
// the ack it returns.
uint8_t refusal_of_last_chunk() {
    fw_staging_note_chunk_call(0, SYNC_NACK_REFUSED);
    fw_staging_status_t st;
    fw_staging_get_status(&st);
    return st.last_chunk_refusal;
}

fw_staging_status_t status() {
    fw_staging_status_t st;
    fw_staging_get_status(&st);
    return st;
}

class FwStaging : public ::testing::Test {
  protected:
    void SetUp() override {
        fw_host_reset();
        fw_staging_init();
    }
    void TearDown() override {
        EXPECT_EQ(0u, fw_host.bad_align) << "erase or program not aligned";
        EXPECT_EQ(0u, fw_host.bad_range) << "erase or program outside the flash";
        EXPECT_EQ(0u, fw_host.bad_window) << "erase or program outside the target's region";
        EXPECT_EQ(0u, fw_host.bad_unerased) << "program changed a byte that was not erased";
        EXPECT_EQ(0u, fw_host.bad_irq_on) << "flash call with interrupts on";
        EXPECT_EQ(0u, fw_host.bad_core1_running) << "flash call with core1 running";
        EXPECT_EQ(0u, fw_host.bad_release) << "core1 released more often than held";
        EXPECT_EQ(0u, fw_host.irq_off) << "interrupts left off";
    }

    // BEGIN (deferred), the whole erase, every chunk. The image is then ready for COMMIT.
    void stage_firmware(const std::vector<uint8_t> &image, uint32_t step = FW_UP_CHUNK_SIZE) {
        fw_staging_begin_deferred((uint32_t)image.size(), crc_of(image));
        finish_erase();
        ASSERT_TRUE(send(image, 0, (uint32_t)image.size(), step));
        ASSERT_EQ(image.size(), fw_staging_next_offset());
    }

    void expect_header(const std::vector<uint8_t> &image) {
        EXPECT_EQ(FW_STAGING_MAGIC, flash_word(FW_STAGING_OFFSET));
        EXPECT_EQ(image.size(), flash_word(FW_STAGING_OFFSET + 4));
        EXPECT_EQ(crc_of(image), flash_word(FW_STAGING_OFFSET + 8));
    }

    void expect_no_header() {
        EXPECT_TRUE(flash_is(FW_STAGING_OFFSET, 256, 0xFF));
        EXPECT_FALSE(fw_staging_has_valid_staged_image());
    }

    void sign() {
        uint8_t sig[FW_SIG_LEN];
        memset(sig, 0x5A, sizeof(sig));
        fw_staging_set_signature(sig);
    }
};

// The mock's own rule: a program changes erased bytes only, also when the change
// would only clear bits.
TEST(FwStagingMock, AProgramThatChangesBytesThatAreNotErasedIsCounted) {
    fw_host_reset();
    std::vector<uint8_t> page(FW_HOST_PAGE, 0xF0);
    flash_range_program(FW_STAGING_OFFSET, page.data(), page.size());
    EXPECT_EQ(0u, fw_host.bad_unerased);
    // The same bytes again change nothing.
    flash_range_program(FW_STAGING_OFFSET, page.data(), page.size());
    EXPECT_EQ(0u, fw_host.bad_unerased);
    // 0xF0 -> 0x80 clears bits only. The flash would take it; the stager must not do it.
    std::fill(page.begin(), page.end(), 0x80);
    flash_range_program(FW_STAGING_OFFSET, page.data(), page.size());
    EXPECT_EQ(1u, fw_host.bad_unerased);
    EXPECT_EQ(0x80, fw_host_flash[FW_STAGING_OFFSET]);
    fw_host_reset();
    EXPECT_EQ(0u, fw_host_violations());
    EXPECT_EQ(0xFF, fw_host_flash[FW_STAGING_OFFSET]);
}

// ── BEGIN ────────────────────────────────────────────────────────────────────

TEST_F(FwStaging, SyncBeginErasesTheHeaderAndTheImageSectorsOnly) {
    // 0x10010 bytes: 17 data sectors plus the header sector.
    const uint32_t size  = 0x10010;
    const uint32_t bytes = kSector + round_up(size, kSector);
    fw_host_fill(FW_STAGING_OFFSET, bytes + kSector, 0x00);
    fw_host_allow(FW_STAGING_OFFSET, FW_STAGING_OFFSET + bytes);

    fw_staging_begin(size, 0x1234);

    EXPECT_TRUE(flash_is(FW_STAGING_OFFSET, bytes, 0xFF));
    EXPECT_TRUE(flash_is(FW_STAGING_OFFSET + bytes, kSector, 0x00));
    EXPECT_EQ(bytes, fw_host.erase_bytes);
    // One 64 KB block at the block-aligned start, then two 4 KB sectors.
    EXPECT_EQ(3u, fw_host.erase_calls);
    EXPECT_TRUE(fw_staging_fw_up_active());
    EXPECT_FALSE(fw_staging_erase_pending());
    EXPECT_EQ(FW_TARGET_FIRMWARE, fw_staging_active_target());
    EXPECT_EQ(size, fw_staging_image_size());
    EXPECT_EQ(0u, fw_host.core1_holds);
}

TEST_F(FwStaging, ABlankRangeIsNotErased) {
    fw_staging_begin(0x10010, 0x1234);
    EXPECT_EQ(0u, fw_host.erase_calls);
    EXPECT_TRUE(fw_staging_fw_up_active());
}

TEST_F(FwStaging, OnlyTheSectorsThatHoldDataAreErased) {
    // One dirty sector in the third position: the block read is not blank, so the
    // first unit (a block) is erased; the two sectors after it are blank.
    const uint32_t size = 0x10010;
    fw_host_fill(FW_STAGING_OFFSET + 2 * kSector, 1, 0x00);
    fw_staging_begin(size, 0);
    EXPECT_EQ(1u, fw_host.erase_calls);
    EXPECT_EQ(FW_STAGING_OFFSET, fw_host.last_erase_offset);
    EXPECT_EQ(65536u, fw_host.last_erase_bytes);
}

TEST_F(FwStaging, BeginRefusesSizeZero) {
    fw_host_fill(FW_STAGING_OFFSET, 2 * kSector, 0x00);
    fw_staging_begin_deferred(0, 0);
    EXPECT_FALSE(fw_staging_fw_up_active());
    EXPECT_FALSE(fw_staging_erase_pending());
    EXPECT_EQ(0xFF, fw_staging_active_target());
    EXPECT_EQ(0u, fw_staging_image_size());
    erase_pass();
    EXPECT_EQ(0u, fw_host.erase_calls);
    EXPECT_EQ(0u, fw_host.core1_holds);
    const uint8_t b[4] = {1, 2, 3, 4};
    EXPECT_FALSE(fw_staging_write_chunk(0, b, 4));
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_EQ(0u, fw_host.program_calls);
}

TEST_F(FwStaging, BeginRefusesOneByteMoreThanTheMaximum) {
    fw_staging_begin_deferred(FW_UP_MAX_SIZE + 1, 0);
    EXPECT_FALSE(fw_staging_fw_up_active());
    EXPECT_FALSE(fw_staging_erase_pending());
    fw_staging_begin(FW_UP_MAX_SIZE + 1, 0);
    EXPECT_FALSE(fw_staging_fw_up_active());
    EXPECT_EQ(0u, fw_host.erase_calls);
}

// The largest image: its erase must stop below the sectors taken from the top of
// the staging region (combo store, handedness stamp, crash archive, apply log).
TEST_F(FwStaging, TheMaximumSizeIsAcceptedAndItsEraseStopsBelowTheComboStore) {
    fw_host_fill(FW_STAGING_OFFSET, FW_RESOURCE_OFFSET - FW_STAGING_OFFSET, 0x00);
    fw_host_allow(FW_STAGING_OFFSET, FW_COMBO_STORE_OFFSET);
    fw_staging_begin_deferred(FW_UP_MAX_SIZE, 0);
    EXPECT_TRUE(fw_staging_erase_pending());
    EXPECT_EQ(1u + FW_UP_MAX_SIZE / kSector, status().erase_sector_count);
    finish_erase();
    EXPECT_TRUE(flash_is(FW_STAGING_OFFSET, kSector + FW_UP_MAX_SIZE, 0xFF));
    EXPECT_TRUE(flash_is(FW_COMBO_STORE_OFFSET, FW_RESOURCE_OFFSET - FW_COMBO_STORE_OFFSET, 0x00));
    EXPECT_EQ(kSector + FW_UP_MAX_SIZE, fw_host.erase_bytes);
}

// ── The deferred erase ───────────────────────────────────────────────────────

TEST_F(FwStaging, TheDeferredEraseRunsOneUnitPerPassAndHoldsCore1) {
    const uint32_t size = 3 * kSector; // header + 3 sectors, all dirty, no whole block
    fw_host_fill(FW_STAGING_OFFSET, 4 * kSector, 0x00);
    fw_host_allow(FW_STAGING_OFFSET, FW_STAGING_OFFSET + 4 * kSector);
    fw_staging_begin_deferred(size, 0);
    EXPECT_EQ(0u, fw_host.erase_calls); // BEGIN itself erases nothing
    EXPECT_TRUE(fw_staging_erase_pending());
    EXPECT_TRUE(fw_staging_fw_up_active());
    EXPECT_EQ(1u, fw_host.core1_holds);
    for (uint32_t i = 1; i <= 4; i++) {
        erase_pass();
        EXPECT_EQ(i, fw_host.erase_calls);
        EXPECT_EQ(FW_STAGING_OFFSET + (i - 1) * kSector, fw_host.last_erase_offset);
        EXPECT_EQ(kSector, fw_host.last_erase_bytes);
    }
    EXPECT_FALSE(fw_staging_erase_pending());
    EXPECT_TRUE(fw_staging_fw_up_active());
    EXPECT_EQ(0u, fw_host.core1_holds); // released when the erase completed
    EXPECT_EQ(4u, status().erase_sector_next);
}

TEST_F(FwStaging, TheNextEraseWaitsForTheGap) {
    fw_host_fill(FW_STAGING_OFFSET, 4 * kSector, 0x00);
    fw_staging_begin_deferred(3 * kSector, 0);
    erase_pass();
    ASSERT_EQ(1u, fw_host.erase_calls);
    fw_staging_process_deferred(); // no time has passed
    EXPECT_EQ(1u, fw_host.erase_calls);
    fw_host.now_ms += FW_ERASE_GAP_MS - 1;
    fw_staging_process_deferred();
    EXPECT_EQ(1u, fw_host.erase_calls);
    fw_host.now_ms += 1;
    fw_staging_process_deferred();
    EXPECT_EQ(2u, fw_host.erase_calls);
}

TEST_F(FwStaging, ChunksAreRefusedWhileTheEraseRuns) {
    const std::vector<uint8_t> image = make_image(300);
    fw_host_fill(FW_STAGING_OFFSET, 2 * kSector, 0x00);
    fw_staging_begin_deferred(300, crc_of(image));
    EXPECT_FALSE(fw_staging_write_chunk(0, image.data(), 56));
    EXPECT_EQ(FW_CHUNK_REFUSAL_ERASE_PENDING, refusal_of_last_chunk());
    EXPECT_EQ(0u, fw_staging_next_offset());
    erase_pass();
    EXPECT_FALSE(fw_staging_write_chunk(0, image.data(), 56)); // one of two units done
    finish_erase();
    EXPECT_TRUE(fw_staging_write_chunk(0, image.data(), 56));
}

TEST_F(FwStaging, ProcessDeferredWithNoEraseDoesNothing) {
    fw_host_fill(FW_STAGING_OFFSET, 2 * kSector, 0x00);
    erase_pass();
    erase_pass();
    EXPECT_EQ(0u, fw_host.erase_calls);
    EXPECT_EQ(2u, status().process_deferred_calls);
    EXPECT_EQ(0u, status().process_deferred_advances);
}

// ── Chunks ───────────────────────────────────────────────────────────────────

TEST_F(FwStaging, AWholeImageIsStagedAndStamped) {
    const std::vector<uint8_t> image = make_image(1000);
    fw_host_fill(FW_STAGING_OFFSET, 3 * kSector, 0x00);
    fw_host_allow(FW_STAGING_OFFSET, kData + kSector);
    stage_firmware(image);
    sign();
    EXPECT_FALSE(fw_staging_has_valid_staged_image());

    EXPECT_TRUE(fw_staging_finalize());

    EXPECT_EQ(0, memcmp(&fw_host_flash[kData], image.data(), image.size()));
    EXPECT_TRUE(flash_is(kData + 1000, kSector - 1000, 0xFF));
    expect_header(image);
    EXPECT_TRUE(fw_staging_has_valid_staged_image());
    EXPECT_FALSE(fw_staging_fw_up_active());
    EXPECT_FALSE(fw_staging_commit_pending()); // COMMIT does not arm the apply
    EXPECT_EQ(0u, fw_host.core1_holds);
    uint32_t size = 0, want = 0, got = 0;
    EXPECT_EQ(FW_APPLY_OK, fw_staging_verify_staged_flash(&size, &want, &got));
    EXPECT_EQ(1000u, size);
    EXPECT_EQ(crc_of(image), want);
    EXPECT_EQ(want, got);
}

TEST_F(FwStaging, EveryChunkLengthGivesTheSameFlash) {
    const std::vector<uint8_t> image = make_image(2100, 7);
    const uint32_t steps[] = {1, 55, 56, 57, 200, 236, 255};
    for (uint32_t step : steps) {
        fw_host_reset();
        fw_staging_init();
        stage_firmware(image, step);
        sign();
        ASSERT_TRUE(fw_staging_finalize()) << "step " << step;
        ASSERT_EQ(0, memcmp(&fw_host_flash[kData], image.data(), image.size())) << "step " << step;
        ASSERT_TRUE(flash_is(kData + 2100, kSector - 2100, 0xFF)) << "step " << step;
        ASSERT_EQ(0u, fw_host_violations()) << "step " << step;
    }
}

TEST_F(FwStaging, AnImageOfExactlyOnePageNeedsNoPaddingFlush) {
    const std::vector<uint8_t> image = make_image(256, 3);
    stage_firmware(image, 128);
    EXPECT_EQ(1u, fw_host.program_calls); // the page was written when it filled
    sign();
    EXPECT_TRUE(fw_staging_finalize());
    EXPECT_EQ(2u, fw_host.program_calls); // plus the header
    EXPECT_EQ(0, memcmp(&fw_host_flash[kData], image.data(), 256));
}

TEST_F(FwStaging, TheLastChunkIsCutAtTheImageSize) {
    // The HID path always sends 56 bytes; the bytes past the image are padding.
    const std::vector<uint8_t> image = make_image(100, 5);
    std::vector<uint8_t>       wire  = image;
    wire.resize(112, 0xAB);
    fw_staging_begin_deferred(100, crc_of(image));
    finish_erase();
    ASSERT_TRUE(fw_staging_write_chunk(0, wire.data(), 56));
    ASSERT_TRUE(fw_staging_write_chunk(56, wire.data() + 56, 56));
    EXPECT_EQ(100u, fw_staging_next_offset());
    sign();
    EXPECT_TRUE(fw_staging_finalize());
    EXPECT_EQ(0, memcmp(&fw_host_flash[kData], image.data(), 100));
    EXPECT_TRUE(flash_is(kData + 100, 156, 0xFF)); // the 0xAB padding was not written
}

TEST_F(FwStaging, AChunkAtOrPastTheImageSizeIsRefused) {
    const std::vector<uint8_t> image = make_image(100, 5);
    stage_firmware(image, 50);
    const uint8_t extra[8] = {0};
    EXPECT_FALSE(fw_staging_write_chunk(100, extra, 8));
    EXPECT_EQ(FW_CHUNK_REFUSAL_PAST_END, refusal_of_last_chunk());
    EXPECT_EQ(100u, fw_staging_next_offset());
    sign();
    EXPECT_TRUE(fw_staging_finalize()); // the refused chunk did not change the CRC
}

TEST_F(FwStaging, AChunkAheadOfTheCursorIsRefusedAndWritesNothing) {
    const std::vector<uint8_t> image = make_image(600, 9);
    fw_staging_begin_deferred(600, crc_of(image));
    finish_erase();
    ASSERT_TRUE(send(image, 0, 56, 56));
    EXPECT_FALSE(fw_staging_write_chunk(57, image.data() + 57, 56));  // one byte ahead
    EXPECT_EQ(FW_CHUNK_REFUSAL_OFFSET_MISMATCH, refusal_of_last_chunk());
    EXPECT_FALSE(fw_staging_write_chunk(112, image.data() + 112, 56)); // one chunk ahead
    EXPECT_EQ(56u, fw_staging_next_offset());
    EXPECT_EQ(0u, fw_host.program_calls);
    // The stream continues from the cursor and still verifies.
    ASSERT_TRUE(send(image, 56, 600, 56));
    sign();
    EXPECT_TRUE(fw_staging_finalize());
    EXPECT_EQ(0, memcmp(&fw_host_flash[kData], image.data(), 600));
}

TEST_F(FwStaging, ARepeatedChunkIsAcknowledgedAndNotWrittenAgain) {
    const std::vector<uint8_t> image = make_image(600, 11);
    fw_staging_begin_deferred(600, crc_of(image));
    finish_erase();
    ASSERT_TRUE(send(image, 0, 280, 56)); // one page written, 24 bytes buffered
    const uint32_t programs = fw_host.program_calls;
    // The same bytes again, and different bytes at an offset already staged.
    EXPECT_TRUE(fw_staging_write_chunk(224, image.data() + 224, 56));
    const uint8_t junk[56] = {0};
    EXPECT_TRUE(fw_staging_write_chunk(0, junk, 56));
    EXPECT_EQ(280u, fw_staging_next_offset());
    EXPECT_EQ(programs, fw_host.program_calls);
    ASSERT_TRUE(send(image, 280, 600, 56));
    sign();
    EXPECT_TRUE(fw_staging_finalize());
    EXPECT_EQ(0, memcmp(&fw_host_flash[kData], image.data(), 600));
}

TEST_F(FwStaging, AChunkThatOverlapsTheCursorWritesOnlyTheNewBytes) {
    // A 56-byte chunk landed and its ack was lost; the sender repeats it as the
    // start of a 236-byte chunk.
    const std::vector<uint8_t> image = make_image(600, 13);
    fw_staging_begin_deferred(600, crc_of(image));
    finish_erase();
    ASSERT_TRUE(fw_staging_write_chunk(0, image.data(), 56));
    ASSERT_TRUE(fw_staging_write_chunk(0, image.data(), 236));
    EXPECT_EQ(236u, fw_staging_next_offset());
    // One byte before the cursor up to one byte after it.
    ASSERT_TRUE(fw_staging_write_chunk(235, image.data() + 235, 2));
    EXPECT_EQ(237u, fw_staging_next_offset());
    ASSERT_TRUE(send(image, 237, 600, 236));
    sign();
    EXPECT_TRUE(fw_staging_finalize());
    EXPECT_EQ(0, memcmp(&fw_host_flash[kData], image.data(), 600));
}

// The HID path sends 56 bytes for every chunk. When the ack of the last chunk is
// lost, the repeat starts behind the cursor and its padding reaches past the image.
TEST_F(FwStaging, ARepeatedLastChunkWithPaddingIsAcknowledged) {
    const std::vector<uint8_t> image = make_image(100, 5);
    std::vector<uint8_t>       wire  = image;
    wire.resize(112, 0xAB);
    fw_staging_begin_deferred(100, crc_of(image));
    finish_erase();
    ASSERT_TRUE(fw_staging_write_chunk(0, wire.data(), 56));
    ASSERT_TRUE(fw_staging_write_chunk(56, wire.data() + 56, 56));
    ASSERT_EQ(100u, fw_staging_next_offset());
    EXPECT_TRUE(fw_staging_write_chunk(56, wire.data() + 56, 56));
    EXPECT_EQ(FW_CHUNK_REFUSAL_NONE, refusal_of_last_chunk());
    EXPECT_TRUE(fw_staging_write_chunk(0, wire.data(), 236)); // from the start, longer
    EXPECT_EQ(100u, fw_staging_next_offset());
    sign();
    EXPECT_TRUE(fw_staging_finalize());
    EXPECT_EQ(0, memcmp(&fw_host_flash[kData], image.data(), 100));
    EXPECT_TRUE(flash_is(kData + 100, 156, 0xFF));
}

TEST_F(FwStaging, AChunkBeforeInitIsRefused) {
    fw_host_reset(); // without fw_staging_init()
    const uint8_t b[4] = {0};
    EXPECT_FALSE(fw_staging_write_chunk(0, b, 4));
    EXPECT_EQ(FW_CHUNK_REFUSAL_NOT_INITIALIZED, refusal_of_last_chunk());
    EXPECT_FALSE(fw_staging_finalize());
}

TEST_F(FwStaging, AChunkWithNoBeginIsRefused) {
    const uint8_t b[56] = {0};
    EXPECT_FALSE(fw_staging_write_chunk(0, b, 56));
    EXPECT_EQ(FW_CHUNK_REFUSAL_NO_STREAM, refusal_of_last_chunk());
    EXPECT_EQ(0u, fw_staging_next_offset());
    EXPECT_FALSE(fw_staging_written());
}

// ── COMMIT ───────────────────────────────────────────────────────────────────

TEST_F(FwStaging, AWrongCrcIsRefusedAndNoHeaderIsWritten) {
    const std::vector<uint8_t> image = make_image(1000);
    fw_staging_begin_deferred(1000, crc_of(image) ^ 1u);
    finish_erase();
    ASSERT_TRUE(send(image, 0, 1000, 56));
    sign();
    EXPECT_FALSE(fw_staging_finalize());
    expect_no_header();
    EXPECT_FALSE(fw_staging_refused_unsigned());
    EXPECT_FALSE(fw_staging_awaiting_confirm());
    EXPECT_EQ(0u, fw_host.sig_checks);
    EXPECT_FALSE(fw_staging_fw_up_active());
    EXPECT_EQ(0u, fw_host.core1_holds);
    EXPECT_EQ(FW_APPLY_NO_IMAGE, fw_staging_verify_staged_flash(NULL, NULL, NULL));
}

TEST_F(FwStaging, OneChangedByteIsRefused) {
    std::vector<uint8_t> image = make_image(1000);
    const uint32_t       crc   = crc_of(image);
    image[777] ^= 0x01;
    fw_staging_begin_deferred(1000, crc);
    finish_erase();
    ASSERT_TRUE(send(image, 0, 1000, 56));
    sign();
    EXPECT_FALSE(fw_staging_finalize());
    expect_no_header();
}

// A COMMIT must not pass for bytes that never arrived, also when the announced CRC
// equals the CRC of the part that did arrive.
TEST_F(FwStaging, AnIncompleteStreamIsRefusedAlsoWhenItsCrcMatches) {
    const std::vector<uint8_t> image = make_image(1000);
    const std::vector<uint8_t> half(image.begin(), image.begin() + 504);
    fw_staging_begin_deferred(1000, crc_of(half));
    finish_erase();
    ASSERT_TRUE(send(image, 0, 504, 56));
    sign();
    EXPECT_FALSE(fw_staging_finalize());
    expect_no_header();
    EXPECT_EQ(0u, fw_host.sig_checks);
}

TEST_F(FwStaging, AStreamWithNoChunkIsRefusedAlsoWhenTheAnnouncedCrcIsZero) {
    // The running CRC starts at 0.
    fw_staging_begin_deferred(1000, 0);
    finish_erase();
    EXPECT_FALSE(fw_staging_finalize());
    expect_no_header();
    EXPECT_FALSE(fw_staging_awaiting_confirm());
}

TEST_F(FwStaging, ACommitWithNoBeginIsRefusedAndTouchesNothing) {
    // An older staged image is in the header sector.
    const uint32_t old_hdr[3] = {FW_STAGING_MAGIC, 4096, 0xCAFEF00D};
    fw_host_write(FW_STAGING_OFFSET, old_hdr, sizeof(old_hdr));
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_FALSE(fw_staging_finalize_defer_reload());
    EXPECT_EQ(0u, fw_host.program_calls);
    EXPECT_EQ(0u, fw_host.sig_checks);
    EXPECT_FALSE(fw_staging_awaiting_confirm());
    EXPECT_FALSE(fw_staging_confirm_in_progress());
    EXPECT_EQ(4096u, flash_word(FW_STAGING_OFFSET + 4));
    EXPECT_TRUE(fw_staging_has_valid_staged_image());
}

TEST_F(FwStaging, ACommitAfterARefusedBeginIsRefused) {
    fw_staging_begin_deferred(FW_UP_MAX_SIZE + 1, 0);
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_EQ(0u, fw_host.program_calls);
    EXPECT_FALSE(fw_staging_awaiting_confirm());
}

TEST_F(FwStaging, AChunkAfterACommitIsRefusedUntilTheNextBegin) {
    const std::vector<uint8_t> image = make_image(1000);
    fw_staging_begin_deferred(1000, crc_of(image));
    finish_erase();
    ASSERT_TRUE(send(image, 0, 280, 56));
    EXPECT_FALSE(fw_staging_finalize()); // incomplete: the stream is over
    const uint32_t programs = fw_host.program_calls;
    EXPECT_FALSE(fw_staging_write_chunk(280, image.data() + 280, 56));
    EXPECT_EQ(FW_CHUNK_REFUSAL_NO_STREAM, refusal_of_last_chunk());
    EXPECT_FALSE(fw_staging_write_chunk(0, image.data(), 56)); // a repeat too
    EXPECT_EQ(280u, fw_staging_next_offset());
    EXPECT_EQ(programs, fw_host.program_calls);
    EXPECT_TRUE(fw_staging_written()); // the slot holds data: the next BEGIN must erase
}

TEST_F(FwStaging, ARepeatedCommitGivesTheSameAnswer) {
    // The master repeats COMMIT when the slave's answer was lost.
    const std::vector<uint8_t> image = make_image(1000);
    fw_host.is_master = false;
    stage_firmware(image);
    EXPECT_TRUE(fw_staging_finalize());
    EXPECT_TRUE(fw_staging_finalize());
    expect_header(image);
    EXPECT_EQ(0, memcmp(&fw_host_flash[kData], image.data(), 1000));
}

TEST_F(FwStaging, ACommitDuringTheEraseStopsItAndTheSlotCountsAsDirty) {
    const std::vector<uint8_t> image = make_image(3 * kSector);
    fw_host_fill(FW_STAGING_OFFSET, 4 * kSector, 0x00);
    fw_staging_begin_deferred(3 * kSector, crc_of(image));
    erase_pass();
    ASSERT_TRUE(fw_staging_erase_pending());
    ASSERT_EQ(1u, fw_host.core1_holds);

    EXPECT_FALSE(fw_staging_finalize());

    EXPECT_FALSE(fw_staging_erase_pending());
    EXPECT_FALSE(fw_staging_fw_up_active());
    EXPECT_EQ(0u, fw_host.core1_holds);
    EXPECT_TRUE(fw_staging_written());
    // The erase does not go on without the hold.
    erase_pass();
    erase_pass();
    EXPECT_EQ(1u, fw_host.erase_calls);
    // Chunk 0 would otherwise go to sectors that were never erased.
    EXPECT_FALSE(fw_staging_write_chunk(0, image.data(), 56));
    EXPECT_EQ(FW_CHUNK_REFUSAL_ERASE_CUT_SHORT, refusal_of_last_chunk());
    EXPECT_EQ(0u, fw_host.program_calls);
    // The next BEGIN drops the dirty mark at once, erases again, and the stream
    // then works.
    fw_staging_begin_deferred(3 * kSector, crc_of(image));
    ASSERT_EQ(0u, fw_staging_next_offset());
    EXPECT_FALSE(fw_staging_written());
    finish_erase();
    ASSERT_TRUE(send(image, 0, (uint32_t)image.size(), 236));
    sign();
    EXPECT_TRUE(fw_staging_finalize());
    EXPECT_EQ(0, memcmp(&fw_host_flash[kData], image.data(), image.size()));
}

// ── Abort and restart ────────────────────────────────────────────────────────

TEST_F(FwStaging, ANewBeginDropsTheOldStreamAndErasesWhatItWrote) {
    const std::vector<uint8_t> a = make_image(5000, 21);
    const std::vector<uint8_t> b = make_image(700, 22);
    fw_staging_begin_deferred(5000, crc_of(a));
    finish_erase();
    ASSERT_TRUE(send(a, 0, 4000, 236));
    ASSERT_TRUE(fw_staging_written());

    fw_staging_begin_deferred(700, crc_of(b));
    EXPECT_EQ(0u, fw_staging_next_offset());
    EXPECT_FALSE(fw_staging_written());
    EXPECT_EQ(700u, fw_staging_image_size());
    finish_erase();
    ASSERT_TRUE(send(b, 0, 700, 56));
    sign();
    EXPECT_TRUE(fw_staging_finalize());
    EXPECT_EQ(0, memcmp(&fw_host_flash[kData], b.data(), 700));
    EXPECT_TRUE(flash_is(kData + 700, kSector - 700, 0xFF));
    expect_header(b);
}

TEST_F(FwStaging, ABeginDuringTheEraseStartsTheEraseAgainWithOneHold) {
    fw_host_fill(FW_STAGING_OFFSET, 8 * kSector, 0x00);
    fw_staging_begin_deferred(3 * kSector, 0);
    erase_pass();
    erase_pass();
    fw_staging_begin_deferred(5 * kSector, 0); // another image
    EXPECT_EQ(1u, fw_host.core1_holds);         // not a second hold
    EXPECT_EQ(0u, status().erase_sector_next);
    EXPECT_EQ(6u, status().erase_sector_count);
    finish_erase();
    EXPECT_TRUE(flash_is(FW_STAGING_OFFSET, 6 * kSector, 0xFF));
    EXPECT_TRUE(flash_is(FW_STAGING_OFFSET + 6 * kSector, 2 * kSector, 0x00));
    EXPECT_EQ(0u, fw_host.core1_holds);
}

TEST_F(FwStaging, TheSameImageCanBeStagedTwice) {
    const std::vector<uint8_t> image = make_image(1000);
    for (int round = 0; round < 2; round++) {
        stage_firmware(image);
        sign();
        ASSERT_TRUE(fw_staging_finalize()) << "round " << round;
        expect_header(image);
    }
}

// The slave's COMMIT ack is recorded per attempt (the master reads it to classify
// a lost answer), so a BEGIN clears the previous attempt's.
TEST_F(FwStaging, BeginClearsThePreviousCommitAck) {
    fw_staging_note_commit_ack(SYNC_NACK_REFUSED);
    EXPECT_EQ(SYNC_NACK_REFUSED, status().last_commit_ack);
    fw_staging_begin_deferred(100, 0);
    EXPECT_EQ(0u, status().last_commit_ack);
    fw_staging_note_commit_ack(SYNC_ACK);
    fw_staging_begin(100, 0);
    EXPECT_EQ(0u, status().last_commit_ack);
}

// ── The signature and the confirmation prompt (FW_REQUIRE_SIGNATURE) ─────────

TEST_F(FwStaging, AValidSignatureIsCheckedOverTheStagedImageInFlash) {
    const std::vector<uint8_t> image = make_image(1000);
    stage_firmware(image);
    sign();
    EXPECT_TRUE(fw_staging_finalize());
    EXPECT_EQ(1u, fw_host.sig_checks);
    EXPECT_EQ(&fw_host_flash[kData], fw_host.sig_msg);
    EXPECT_EQ(1000u, fw_host.sig_len);
    EXPECT_EQ(0x5A, fw_host.sig_seen[0]);
    EXPECT_EQ(0x5A, fw_host.sig_seen[63]);
    EXPECT_FALSE(fw_staging_confirm_in_progress());
}

TEST_F(FwStaging, AnInvalidSignatureIsRefusedWithNoPrompt) {
    const std::vector<uint8_t> image = make_image(1000);
    stage_firmware(image);
    sign();
    fw_host.sig_result = -1;
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_TRUE(fw_staging_refused_unsigned());
    EXPECT_FALSE(fw_staging_awaiting_confirm());
    EXPECT_FALSE(fw_staging_confirm_in_progress());
    expect_no_header();
    // A key press cannot let it through.
    fw_staging_confirm_answer(true);
    EXPECT_FALSE(fw_staging_finalize());
    expect_no_header();
}

TEST_F(FwStaging, AnUnsignedImageWaitsForTheKeyAndAcceptStampsIt) {
    const std::vector<uint8_t> image = make_image(1000);
    stage_firmware(image);
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_TRUE(fw_staging_awaiting_confirm());
    EXPECT_TRUE(fw_staging_confirm_in_progress());
    EXPECT_FALSE(fw_staging_refused_unsigned());
    expect_no_header();
    EXPECT_FALSE(fw_staging_finalize()); // the host polls again
    EXPECT_TRUE(fw_staging_awaiting_confirm());
    expect_no_header();

    fw_staging_confirm_answer(true);
    EXPECT_FALSE(fw_staging_awaiting_confirm());
    EXPECT_TRUE(fw_staging_confirm_in_progress()); // until the COMMIT that uses it
    EXPECT_TRUE(fw_staging_finalize());
    EXPECT_FALSE(fw_staging_confirm_in_progress());
    expect_header(image);
    EXPECT_EQ(0u, fw_host.sig_checks); // nothing to check without a signature
}

TEST_F(FwStaging, RejectRefusesTheUnsignedImage) {
    const std::vector<uint8_t> image = make_image(1000);
    stage_firmware(image);
    EXPECT_FALSE(fw_staging_finalize());
    fw_staging_confirm_answer(false);
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_TRUE(fw_staging_refused_unsigned());
    EXPECT_FALSE(fw_staging_confirm_in_progress());
    expect_no_header();
}

TEST_F(FwStaging, OnlyTheFirstAnswerCounts) {
    const std::vector<uint8_t> image = make_image(1000);
    stage_firmware(image);
    EXPECT_FALSE(fw_staging_finalize());
    fw_staging_confirm_answer(false);
    fw_staging_confirm_answer(true);
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_TRUE(fw_staging_refused_unsigned());
    expect_no_header();
}

TEST_F(FwStaging, AnAnswerWithNoPromptIsIgnored) {
    const std::vector<uint8_t> image = make_image(1000);
    fw_staging_confirm_answer(true); // before anything was staged
    stage_firmware(image);
    fw_staging_confirm_answer(true); // staged, but COMMIT has not asked yet
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_TRUE(fw_staging_awaiting_confirm());
    expect_no_header();
}

// The slave's BEGIN handler (flash_stage_begin, split_fw_up.c) answers a BEGIN for the
// image it already began from fw_staging_begin_retry(). A COMMIT that arrived after
// the erase and before the first chunk leaves no stream and a clean slot.
TEST_F(FwStaging, ARepeatedBeginAfterACommitWithNoChunkOpensTheStreamAgain) {
    const std::vector<uint8_t> image = make_image(1000);
    fw_staging_begin_deferred(1000, crc_of(image));
    EXPECT_EQ(FW_BEGIN_RETRY_BUSY, fw_staging_begin_retry());
    finish_erase();
    EXPECT_EQ(FW_BEGIN_RETRY_READY, fw_staging_begin_retry());
    EXPECT_FALSE(fw_staging_finalize());
    ASSERT_FALSE(fw_staging_erase_pending());
    ASSERT_FALSE(fw_staging_written());
    // "Ready" here would be wrong: no stream is open, so every chunk is refused.
    EXPECT_FALSE(fw_staging_write_chunk(0, image.data(), 56));
    EXPECT_EQ(FW_CHUNK_REFUSAL_NO_STREAM, refusal_of_last_chunk());
    ASSERT_EQ(FW_BEGIN_RETRY_RESTART, fw_staging_begin_retry());
    // What the handler does on RESTART.
    fw_staging_begin_deferred(1000, crc_of(image));
    finish_erase();
    EXPECT_EQ(FW_BEGIN_RETRY_READY, fw_staging_begin_retry());
    ASSERT_TRUE(send(image, 0, 1000, 56));
    sign();
    EXPECT_TRUE(fw_staging_finalize());
    expect_header(image);
    // After a COMMIT the slot holds data: the same BEGIN erases again.
    EXPECT_EQ(FW_BEGIN_RETRY_RESTART, fw_staging_begin_retry());
}

TEST_F(FwStaging, ThePromptTimesOutToARefusal) {
    const std::vector<uint8_t> image = make_image(1000);
    stage_firmware(image);
    EXPECT_FALSE(fw_staging_finalize());
    fw_host.now_ms += FW_CONFIRM_WINDOW_MS - 1;
    fw_staging_confirm_tick();
    EXPECT_TRUE(fw_staging_awaiting_confirm());
    fw_host.now_ms += 1;
    fw_staging_confirm_tick();
    EXPECT_FALSE(fw_staging_awaiting_confirm());
    fw_staging_confirm_answer(true); // too late
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_TRUE(fw_staging_refused_unsigned());
    expect_no_header();
}

TEST_F(FwStaging, OneAcceptCoversOneImage) {
    const std::vector<uint8_t> image = make_image(1000);
    stage_firmware(image);
    EXPECT_FALSE(fw_staging_finalize());
    fw_staging_confirm_answer(true);
    EXPECT_TRUE(fw_staging_finalize());
    // The same unsigned image again: the prompt comes back.
    stage_firmware(image);
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_TRUE(fw_staging_awaiting_confirm());
    expect_no_header(); // BEGIN erased the first header
}

TEST_F(FwStaging, BeginDropsAnAcceptThatWasNotUsed) {
    const std::vector<uint8_t> a = make_image(1000, 31);
    const std::vector<uint8_t> b = make_image(1000, 32);
    stage_firmware(a);
    EXPECT_FALSE(fw_staging_finalize());
    fw_staging_confirm_answer(true); // accepted image A, not committed
    stage_firmware(b);               // another image
    EXPECT_FALSE(fw_staging_confirm_in_progress());
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_TRUE(fw_staging_awaiting_confirm());
    expect_no_header();
}

TEST_F(FwStaging, BeginDropsTheSignatureOfTheStreamBefore) {
    const std::vector<uint8_t> a = make_image(1000, 31);
    const std::vector<uint8_t> b = make_image(1000, 32);
    stage_firmware(a);
    sign();
    stage_firmware(b);
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_EQ(0u, fw_host.sig_checks);
    EXPECT_TRUE(fw_staging_awaiting_confirm());
}

TEST_F(FwStaging, ARefusalReasonDoesNotCarryOverToTheNextCommit) {
    const std::vector<uint8_t> image = make_image(1000);
    stage_firmware(image);
    sign();
    fw_host.sig_result = -1;
    EXPECT_FALSE(fw_staging_finalize());
    ASSERT_TRUE(fw_staging_refused_unsigned());
    // The next attempt fails on its CRC, not on its signature.
    fw_staging_begin_deferred(1000, crc_of(image) ^ 1u);
    finish_erase();
    ASSERT_TRUE(send(image, 0, 1000, 56));
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_FALSE(fw_staging_refused_unsigned());
}

TEST_F(FwStaging, TheSlaveStampsWithoutASignatureCheck) {
    const std::vector<uint8_t> image = make_image(1000);
    fw_host.is_master = false;
    stage_firmware(image);
    EXPECT_TRUE(fw_staging_finalize_defer_reload());
    EXPECT_EQ(0u, fw_host.sig_checks);
    EXPECT_FALSE(fw_staging_confirm_in_progress());
    expect_header(image);
    EXPECT_EQ(0u, fw_host.fontpack_reloads);
}

// ── Apply ────────────────────────────────────────────────────────────────────

TEST_F(FwStaging, ApplyRunsOnlyForAStagedImageWhoseFlashCrcMatches) {
    const std::vector<uint8_t> image = make_image(5000);
    fw_host.is_master = false;
    stage_firmware(image);
    ASSERT_TRUE(fw_staging_finalize());
    fw_staging_arm_apply();
    EXPECT_TRUE(fw_staging_commit_pending());
    EXPECT_TRUE(fw_staging_board_is_flashing());
    fw_staging_apply_and_reboot();
    EXPECT_EQ(1u, fw_host.apply_calls);
    EXPECT_EQ(5000u, fw_host.apply_size);
    EXPECT_EQ(1u, fw_host.watchdog_stops);
    EXPECT_FALSE(fw_staging_commit_pending());
}

TEST_F(FwStaging, ApplyWithNoStagedImageDisarmsAndDoesNothing) {
    fw_staging_arm_apply();
    fw_staging_apply_and_reboot();
    EXPECT_EQ(0u, fw_host.apply_calls);
    EXPECT_EQ(0u, fw_host.watchdog_stops);
    EXPECT_FALSE(fw_staging_commit_pending());
}

TEST_F(FwStaging, ApplyRefusesAStagedImageThatChangedInFlash) {
    const std::vector<uint8_t> image = make_image(5000);
    fw_host.is_master = false;
    stage_firmware(image);
    ASSERT_TRUE(fw_staging_finalize());
    fw_host_flash[kData + 4321] ^= 0x10; // one bit, after COMMIT verified the stream
    uint32_t size = 0, want = 0, got = 0;
    EXPECT_EQ(FW_APPLY_BAD_CRC, fw_staging_verify_staged_flash(&size, &want, &got));
    EXPECT_EQ(5000u, size);
    EXPECT_NE(want, got);
    fw_staging_arm_apply();
    fw_staging_apply_and_reboot();
    EXPECT_EQ(0u, fw_host.apply_calls);
    EXPECT_FALSE(fw_staging_commit_pending());
}

TEST_F(FwStaging, VerifyLeavesItsOutputsAloneWhenNothingIsStaged) {
    uint32_t size = 0x11, want = 0x22, got = 0x33;
    EXPECT_EQ(FW_APPLY_NO_IMAGE, fw_staging_verify_staged_flash(&size, &want, &got));
    EXPECT_EQ(0x11u, size);
    EXPECT_EQ(0x22u, want);
    EXPECT_EQ(0x33u, got);
}

TEST_F(FwStaging, AStagedHeaderIsValidOnlyWithASizeInRange) {
    uint32_t hdr[3] = {FW_STAGING_MAGIC, 0, 0};
    fw_host_write(FW_STAGING_OFFSET, hdr, sizeof(hdr));
    EXPECT_FALSE(fw_staging_has_valid_staged_image());
    hdr[1] = 1;
    fw_host_write(FW_STAGING_OFFSET, hdr, sizeof(hdr));
    EXPECT_TRUE(fw_staging_has_valid_staged_image());
    hdr[1] = FW_UP_MAX_SIZE;
    fw_host_write(FW_STAGING_OFFSET, hdr, sizeof(hdr));
    EXPECT_TRUE(fw_staging_has_valid_staged_image());
    hdr[1] = FW_UP_MAX_SIZE + 1;
    fw_host_write(FW_STAGING_OFFSET, hdr, sizeof(hdr));
    EXPECT_FALSE(fw_staging_has_valid_staged_image());
    hdr[0] = FW_STAGING_MAGIC ^ 1u;
    hdr[1] = 4096;
    fw_host_write(FW_STAGING_OFFSET, hdr, sizeof(hdr));
    EXPECT_FALSE(fw_staging_has_valid_staged_image());
}

TEST_F(FwStaging, CancelAndRebootFlags) {
    fw_staging_arm_apply();
    fw_staging_cancel_apply();
    EXPECT_FALSE(fw_staging_commit_pending());
    EXPECT_FALSE(fw_staging_board_is_flashing());
    fw_staging_arm_reboot();
    EXPECT_TRUE(fw_staging_reboot_pending());
    EXPECT_TRUE(fw_staging_board_is_flashing());
}

// ── The resource targets ─────────────────────────────────────────────────────

const uint32_t kSlotOff  = 0x40000;
const uint32_t kSlotSize = 0x8000;
const uint32_t kSlot     = FW_RESOURCE_OFFSET + kSlotOff;

TEST_F(FwStaging, AFontPackIsWrittenInPlaceInSectorStepsWithNoHeader) {
    const std::vector<uint8_t> pack = make_image(0x2345, 41);
    fw_host_fill(kSlot - kSector, kSlotSize + 2 * kSector, 0x00);
    fw_host_allow(kSlot, kSlot + kSlotSize);
    fw_staging_set_fontpack_slot(kSlotOff, kSlotSize);
    fw_staging_begin_deferred_target((uint32_t)pack.size(), crc_of(pack), FW_TARGET_FONTPACK);
    EXPECT_EQ(FW_TARGET_FONTPACK, fw_staging_active_target());
    EXPECT_EQ(kSlotOff, fw_staging_fontpack_slot_off());
    finish_erase();
    EXPECT_EQ(3u, fw_host.erase_calls); // 3 sectors, never a 64 KB block
    EXPECT_EQ(3 * kSector, fw_host.erase_bytes);
    ASSERT_TRUE(send(pack, 0, (uint32_t)pack.size(), 236));

    EXPECT_TRUE(fw_staging_finalize());

    EXPECT_EQ(0, memcmp(&fw_host_flash[kSlot], pack.data(), pack.size()));
    EXPECT_EQ(1u, fw_host.fontpack_reloads);
    EXPECT_EQ(kSlotOff, fw_host.fontpack_slot_asked);
    EXPECT_EQ(0u, fw_host.sig_checks);
    EXPECT_TRUE(flash_is(FW_STAGING_OFFSET, 256, 0xFF)); // no staging header
    EXPECT_TRUE(flash_is(kSlot - kSector, kSector, 0x00));
    EXPECT_TRUE(flash_is(kSlot + 3 * kSector, kSector, 0x00));
}

TEST_F(FwStaging, AFontPackThatDoesNotLoadIsRefused) {
    const std::vector<uint8_t> pack = make_image(600, 42);
    fw_staging_set_fontpack_slot(kSlotOff, kSlotSize);
    fw_staging_begin_deferred_target(600, crc_of(pack), FW_TARGET_FONTPACK);
    finish_erase();
    ASSERT_TRUE(send(pack, 0, 600, 56));
    fw_host.fontpack_slot_ok = false;
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_EQ(1u, fw_host.fontpack_reloads);
}

TEST_F(FwStaging, AFontPackWithAWrongCrcIsNotLoaded) {
    const std::vector<uint8_t> pack = make_image(600, 42);
    fw_staging_set_fontpack_slot(kSlotOff, kSlotSize);
    fw_staging_begin_deferred_target(600, crc_of(pack) ^ 1u, FW_TARGET_FONTPACK);
    finish_erase();
    ASSERT_TRUE(send(pack, 0, 600, 56));
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_EQ(0u, fw_host.fontpack_reloads);
}

TEST_F(FwStaging, TheSlaveLoadsAFontPackLaterFromHousekeeping) {
    const std::vector<uint8_t> pack = make_image(600, 43);
    fw_host.is_master = false;
    fw_staging_set_fontpack_slot(kSlotOff, kSlotSize);
    fw_staging_begin_deferred_target(600, crc_of(pack), FW_TARGET_FONTPACK);
    finish_erase();
    ASSERT_TRUE(send(pack, 0, 600, 56));
    fw_host.fontpack_slot_ok = false; // not asked on this path
    EXPECT_TRUE(fw_staging_finalize_defer_reload());
    EXPECT_EQ(0u, fw_host.fontpack_reloads);
    EXPECT_TRUE(fw_staging_process_fontpack_reload());
    EXPECT_EQ(1u, fw_host.fontpack_reloads);
    EXPECT_FALSE(fw_staging_process_fontpack_reload());
    EXPECT_EQ(1u, fw_host.fontpack_reloads);
}

TEST_F(FwStaging, AResourceImageMayFillItsSlotAndNotOneByteMore) {
    fw_staging_set_fontpack_slot(kSlotOff, kSlotSize);
    fw_staging_begin_deferred_target(kSlotSize + 1, 0, FW_TARGET_FONTPACK);
    EXPECT_FALSE(fw_staging_fw_up_active());
    fw_host_fill(kSlot, kSlotSize + kSector, 0x00);
    fw_host_allow(kSlot, kSlot + kSlotSize);
    fw_staging_begin_deferred_target(kSlotSize, 0, FW_TARGET_FONTPACK);
    EXPECT_TRUE(fw_staging_fw_up_active());
    finish_erase();
    EXPECT_EQ(kSlotSize, fw_host.erase_bytes);
    EXPECT_TRUE(flash_is(kSlot + kSlotSize, kSector, 0x00));
}

TEST_F(FwStaging, TheGameDataNeedsItsMagic) {
    std::vector<uint8_t> whx = make_image(900, 51);
    for (int round = 0; round < 2; round++) {
        if (round == 1) memcpy(whx.data(), "IWHX", 4);
        fw_staging_set_fontpack_slot(FW_DOOMWAD_SLOT_OFF, FW_DOOMWAD_SLOT_SIZE);
        fw_staging_begin_deferred_target(900, crc_of(whx), FW_TARGET_DOOMWAD);
        finish_erase();
        ASSERT_TRUE(send(whx, 0, 900, 236));
        EXPECT_EQ(round == 1, fw_staging_finalize());
        EXPECT_EQ(0u, fw_host.fontpack_reloads);
        EXPECT_EQ(0u, fw_host.doom_rewritten);
    }
    EXPECT_EQ(0, memcmp(&fw_host_flash[FW_RESOURCE_OFFSET + FW_DOOMWAD_SLOT_OFF], whx.data(), 900));
}

struct PackCase {
    const char *magic;
    uint32_t    declared;
    bool        ok;
};

TEST_F(FwStaging, TheEnginePackNeedsItsMagicAndASizeThatFitsTheSlot) {
    const PackCase cases[] = {
        {"PlyX", 1000, true},
        {"PlyX", FW_DOOMPACK_SLOT_SIZE - 64, true},
        {"PlyX", FW_DOOMPACK_SLOT_SIZE - 63, false},
        {"PlyY", 1000, false},
    };
    uint32_t rewritten = 0;
    for (const PackCase &c : cases) {
        std::vector<uint8_t> pack = make_image(900, 52);
        memcpy(pack.data(), c.magic, 4);
        memcpy(pack.data() + 8, &c.declared, 4);
        fw_staging_set_fontpack_slot(FW_DOOMPACK_SLOT_OFF, FW_DOOMPACK_SLOT_SIZE);
        fw_staging_begin_deferred_target(900, crc_of(pack), FW_TARGET_DOOMPACK);
        finish_erase();
        ASSERT_TRUE(send(pack, 0, 900, 236));
        EXPECT_EQ(c.ok, fw_staging_finalize()) << c.magic << " " << c.declared;
        // The loader's cached refusal is dropped whatever the result.
        EXPECT_EQ(++rewritten, fw_host.doom_rewritten);
    }
}

// A transfer that failed also changed the slot, so the loader's cached verdict is
// dropped then too.
TEST_F(FwStaging, AFailedEnginePackTransferAlsoDropsTheLoadersVerdict) {
    std::vector<uint8_t> pack = make_image(900, 53);
    memcpy(pack.data(), "PlyX", 4);
    fw_staging_set_fontpack_slot(FW_DOOMPACK_SLOT_OFF, FW_DOOMPACK_SLOT_SIZE);
    fw_staging_begin_deferred_target(900, crc_of(pack) ^ 1u, FW_TARGET_DOOMPACK);
    finish_erase();
    ASSERT_TRUE(send(pack, 0, 900, 236));
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_EQ(1u, fw_host.doom_rewritten);
    // Not for the other targets.
    fw_staging_begin_deferred(900, 0);
    finish_erase();
    EXPECT_FALSE(fw_staging_finalize());
    EXPECT_EQ(1u, fw_host.doom_rewritten);
}

TEST_F(FwStaging, TheEnginePackSlotEndsBelowTheEeprom) {
    const uint32_t slot = FW_RESOURCE_OFFSET + FW_DOOMPACK_SLOT_OFF;
    fw_host_fill(slot, FW_DOOMPACK_SLOT_SIZE + FW_EEPROM_RESERVE_SIZE, 0x00);
    fw_host_allow(slot, FW_HOST_FLASH_BYTES - FW_EEPROM_RESERVE_SIZE);
    fw_staging_set_fontpack_slot(FW_DOOMPACK_SLOT_OFF, FW_DOOMPACK_SLOT_SIZE);
    fw_staging_begin_deferred_target(FW_DOOMPACK_SLOT_SIZE, 0, FW_TARGET_DOOMPACK);
    finish_erase();
    EXPECT_TRUE(flash_is(FW_HOST_FLASH_BYTES - FW_EEPROM_RESERVE_SIZE, FW_EEPROM_RESERVE_SIZE, 0x00));
    EXPECT_EQ(FW_DOOMPACK_SLOT_SIZE, fw_host.erase_bytes);
}

// ── Records of the last apply, read at init ──────────────────────────────────

TEST_F(FwStaging, InitReadsTheWatchdogScratchOnceAndClearsIt) {
    fw_host_reset();
    fw_host_scratch[0] = 0xB0070000u | 37u;
    fw_host_scratch[1] = 0xB007D01Eu;
    fw_host_scratch[2] = 5;
    fw_staging_init();
    uint32_t sector = 0, spins = 0;
    bool     done   = false;
    ASSERT_TRUE(fw_staging_apply_breadcrumb(&sector, &done, &spins));
    EXPECT_EQ(37u, sector);
    EXPECT_TRUE(done);
    EXPECT_EQ(5u, spins);
    EXPECT_EQ(0u, fw_host_scratch[0]);
    EXPECT_EQ(0u, fw_host_scratch[1]);
    EXPECT_EQ(0u, fw_host_scratch[2]);
}

TEST_F(FwStaging, WithNoApplyBeforeThisBootNothingIsReported) {
    EXPECT_FALSE(fw_staging_apply_breadcrumb(NULL, NULL, NULL));
    EXPECT_FALSE(fw_staging_last_apply_completed(NULL, NULL, NULL));
    EXPECT_FALSE(fw_staging_last_apply_diff(NULL, NULL, NULL));
    EXPECT_FALSE(fw_staging_apply_progress(NULL, NULL, NULL));
    EXPECT_FALSE(fw_staging_apply_started());
    EXPECT_FALSE(fw_staging_apply_marks(NULL, NULL, NULL, NULL, NULL));
}

TEST_F(FwStaging, InitReadsTheApplyRecordAndTheSectorLog) {
    fw_host_reset();
    const uint32_t done[7] = {0xD09EF1A5u, 121, 492916, 3, 0x1234, 0xAAAA, 0xBBBB};
    fw_host_write(FW_STAGING_OFFSET + 256, done, sizeof(done));
    const uint32_t sectors[] = {16, 17, 120, 1, 0};
    for (uint32_t i = 0; i < 5; i++) {
        const uint32_t w = 0x5EC70000u | sectors[i];
        fw_host_write(FW_APPLY_LOG_OFFSET + i * 256, &w, 4);
    }
    const uint32_t start = 0x57A27EDDu;
    fw_host_write(FW_APPLY_LOG_OFFSET + 127 * 256, &start, 4);
    const uint32_t pre[2] = {0xB1000001u, 0x10000};
    fw_host_write(FW_APPLY_LOG_OFFSET + 121 * 256, pre, sizeof(pre));
    fw_staging_init();

    uint32_t a = 0, b = 0, c = 0;
    ASSERT_TRUE(fw_staging_last_apply_completed(&a, &b, &c));
    EXPECT_EQ(121u, a);
    EXPECT_EQ(492916u, b);
    EXPECT_EQ(3u, c);
    ASSERT_TRUE(fw_staging_last_apply_diff(&a, &b, &c));
    EXPECT_EQ(0x1234u, a);
    EXPECT_EQ(0xAAAAu, b);
    EXPECT_EQ(0xBBBBu, c);
    ASSERT_TRUE(fw_staging_apply_progress(&a, &b, &c));
    EXPECT_EQ(0u, a);
    EXPECT_EQ(120u, b);
    EXPECT_EQ(5u, c);
    EXPECT_TRUE(fw_staging_apply_started());
    uint32_t stage = 0, addr = 0;
    ASSERT_TRUE(fw_staging_apply_marks(&stage, &addr, NULL, NULL, NULL));
    EXPECT_EQ(1u, stage);
    EXPECT_EQ(0x10000u, addr);
}

// ── The status record the slave reports ──────────────────────────────────────

TEST_F(FwStaging, TheStatusRecordFollowsTheStream) {
    fw_staging_status_t st = status();
    EXPECT_EQ(1, st.initialized);
    EXPECT_EQ(0, st.fw_up_active);
    fw_host_fill(FW_STAGING_OFFSET, 2 * kSector, 0x00);
    fw_staging_note_begin_call();
    fw_staging_begin_deferred(300, 0);
    st = status();
    EXPECT_EQ(1, st.fw_up_active);
    EXPECT_EQ(1, st.erase_pending);
    EXPECT_EQ(2, st.erase_sector_count);
    EXPECT_EQ(1, st.begin_handler_calls);
    finish_erase();
    const std::vector<uint8_t> image = make_image(300);
    ASSERT_TRUE(fw_staging_write_chunk(0, image.data(), 56));
    fw_staging_note_chunk_call(0, SYNC_ACK);
    fw_staging_note_chunk_call(56, SYNC_CRC32_ERR);
    st = status();
    EXPECT_EQ(0, st.erase_pending);
    EXPECT_EQ(56u, st.next_offset);
    EXPECT_EQ(56u, st.last_chunk_offset);
    EXPECT_EQ(SYNC_CRC32_ERR, st.last_chunk_ack);
    EXPECT_EQ(2, st.chunk_handler_calls);
    EXPECT_EQ(1, st.chunk_handler_errors);
    EXPECT_EQ(FW_CHUNK_REFUSAL_NONE, st.last_chunk_refusal); // a CRC error is no refusal
    EXPECT_EQ(2, st.process_deferred_advances);
    fw_staging_get_status(NULL); // no crash
}

} // namespace
