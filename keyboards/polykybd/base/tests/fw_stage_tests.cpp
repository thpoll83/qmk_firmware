// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// fw_stage replaced two flags (s_fw_up_active + s_erase_pending) with one stage.
// These tests pin every transition, including the two that keep the old flags'
// behaviour on purpose.
#include "gtest/gtest.h"

extern "C" {
#include "fw_stage.h"
}

namespace {
const fw_stage_t kAll[] = {FW_STAGE_IDLE, FW_STAGE_ERASING, FW_STAGE_RECEIVING};
} // namespace

TEST(FwStage, SyncBeginReceivesFromAnyStage) {
    for (fw_stage_t s : kAll) {
        EXPECT_EQ(FW_STAGE_RECEIVING, fw_stage_next(s, FW_EV_BEGIN_SYNC));
    }
}

TEST(FwStage, DeferredBeginErasesFromAnyStage) {
    for (fw_stage_t s : kAll) {
        EXPECT_EQ(FW_STAGE_ERASING, fw_stage_next(s, FW_EV_BEGIN_DEFERRED));
    }
}

TEST(FwStage, EraseDoneOpensTheSlotForChunks) {
    EXPECT_EQ(FW_STAGE_RECEIVING, fw_stage_next(FW_STAGE_ERASING, FW_EV_ERASE_DONE));
}

TEST(FwStage, EraseDoneOutsideAnEraseChangesNothing) {
    EXPECT_EQ(FW_STAGE_IDLE, fw_stage_next(FW_STAGE_IDLE, FW_EV_ERASE_DONE));
    EXPECT_EQ(FW_STAGE_RECEIVING, fw_stage_next(FW_STAGE_RECEIVING, FW_EV_ERASE_DONE));
}

TEST(FwStage, FinalizeEndsTheStreamFromAnyStage) {
    for (fw_stage_t s : kAll) {
        EXPECT_EQ(FW_STAGE_IDLE, fw_stage_next(s, FW_EV_FINALIZED));
    }
}

// Old behaviour, kept: a refused BEGIN cleared erase_pending and left
// fw_up_active alone.
TEST(FwStage, RefusedBeginFromIdleStaysIdle) {
    EXPECT_EQ(FW_STAGE_IDLE, fw_stage_next(FW_STAGE_IDLE, FW_EV_BEGIN_REFUSED));
}

TEST(FwStage, RefusedBeginStopsAPendingEraseButNotTheStream) {
    EXPECT_EQ(FW_STAGE_RECEIVING, fw_stage_next(FW_STAGE_ERASING, FW_EV_BEGIN_REFUSED));
}

TEST(FwStage, RefusedBeginLeavesAReceivingStreamOpen) {
    EXPECT_EQ(FW_STAGE_RECEIVING, fw_stage_next(FW_STAGE_RECEIVING, FW_EV_BEGIN_REFUSED));
}

// The full deferred stream as the slave runs it.
TEST(FwStage, DeferredStreamRoundTrip) {
    fw_stage_t s = FW_STAGE_IDLE;
    s = fw_stage_next(s, FW_EV_BEGIN_DEFERRED);
    EXPECT_EQ(FW_STAGE_ERASING, s);
    s = fw_stage_next(s, FW_EV_ERASE_DONE);
    EXPECT_EQ(FW_STAGE_RECEIVING, s);
    s = fw_stage_next(s, FW_EV_FINALIZED);
    EXPECT_EQ(FW_STAGE_IDLE, s);
}

TEST(FwStage, ChunksWaitForTheErase) {
    EXPECT_FALSE(fw_stage_accepts_chunk(FW_STAGE_ERASING, false));
    EXPECT_TRUE(fw_stage_accepts_chunk(FW_STAGE_RECEIVING, false));
}

// With no stream open there is no erased slot to write to: before the first BEGIN,
// and after any finalize.
TEST(FwStage, ChunksAreRefusedWithNoStreamOpen) {
    EXPECT_FALSE(fw_stage_accepts_chunk(FW_STAGE_IDLE, false));
    fw_stage_t s = fw_stage_next(FW_STAGE_IDLE, FW_EV_BEGIN_SYNC);
    ASSERT_TRUE(fw_stage_accepts_chunk(s, false));
    s = fw_stage_next(s, FW_EV_FINALIZED);
    EXPECT_FALSE(fw_stage_accepts_chunk(s, false));
}

// A COMMIT that lands mid-erase stops the erase and ends the stream. The slot is
// partly erased, so chunks must stay refused until a new BEGIN erases it again.
TEST(FwStage, ChunksAreRefusedAfterAFinalizeCutTheEraseShort) {
    fw_stage_t s = fw_stage_next(FW_STAGE_IDLE, FW_EV_BEGIN_DEFERRED);
    s = fw_stage_next(s, FW_EV_FINALIZED);
    ASSERT_EQ(FW_STAGE_IDLE, s);
    EXPECT_FALSE(fw_stage_accepts_chunk(s, true));
    s = fw_stage_next(s, FW_EV_BEGIN_SYNC);
    EXPECT_TRUE(fw_stage_accepts_chunk(s, false));
}

// The name is all a field log shows of a slave's refusal, so each reason must print
// its own name, and a value from a newer build reads "unknown" rather than a wrong
// reason.
TEST(FwStage, ARepeatedBeginWaitsRestartsOrIsReady) {
    EXPECT_EQ(FW_BEGIN_RETRY_BUSY, fw_stage_begin_retry(FW_STAGE_ERASING, false));
    EXPECT_EQ(FW_BEGIN_RETRY_BUSY, fw_stage_begin_retry(FW_STAGE_ERASING, true));
    EXPECT_EQ(FW_BEGIN_RETRY_READY, fw_stage_begin_retry(FW_STAGE_RECEIVING, false));
    EXPECT_EQ(FW_BEGIN_RETRY_RESTART, fw_stage_begin_retry(FW_STAGE_RECEIVING, true));
    EXPECT_EQ(FW_BEGIN_RETRY_RESTART, fw_stage_begin_retry(FW_STAGE_IDLE, true));
    // No stream and a clean slot: a COMMIT came before the first chunk.
    EXPECT_EQ(FW_BEGIN_RETRY_RESTART, fw_stage_begin_retry(FW_STAGE_IDLE, false));
}

TEST(FwStage, EveryChunkRefusalPrintsItsOwnName) {
    EXPECT_STREQ("none", fw_chunk_refusal_name(FW_CHUNK_REFUSAL_NONE));
    EXPECT_STREQ("not-initialized", fw_chunk_refusal_name(FW_CHUNK_REFUSAL_NOT_INITIALIZED));
    EXPECT_STREQ("erase-cut-short", fw_chunk_refusal_name(FW_CHUNK_REFUSAL_ERASE_CUT_SHORT));
    EXPECT_STREQ("erase-pending", fw_chunk_refusal_name(FW_CHUNK_REFUSAL_ERASE_PENDING));
    EXPECT_STREQ("offset-mismatch", fw_chunk_refusal_name(FW_CHUNK_REFUSAL_OFFSET_MISMATCH));
    EXPECT_STREQ("past-end", fw_chunk_refusal_name(FW_CHUNK_REFUSAL_PAST_END));
    EXPECT_STREQ("no-stream", fw_chunk_refusal_name(FW_CHUNK_REFUSAL_NO_STREAM));
    EXPECT_STREQ("unknown", fw_chunk_refusal_name(FW_CHUNK_REFUSAL_NO_STREAM + 1));
    EXPECT_STREQ("unknown", fw_chunk_refusal_name(0xFF));
}
