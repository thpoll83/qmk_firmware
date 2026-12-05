// Copyright 2026 thpoll83
// SPDX-License-Identifier: GPL-2.0-or-later
//
// keymap_relay.h: what the master answers the host after it relayed a keymap write
// to the slave, and the resend of the stored keymap after a write that was not
// acknowledged.
#include "gtest/gtest.h"

extern "C" {
#include "keymap_relay.h"
}

namespace {
const uint8_t kAcks[]     = {SYNC_ACK, SYNC_ACK_SIG};
const uint8_t kFailures[] = {SYNC_CRC32_ERR, SYNC_NACK_REFUSED, SYNC_BUSY, SYNC_GIVEUP, 0x00, 0xFF};
// split72: 9 stored layers x 10 rows x 8 columns x 2 bytes, 60 data bytes per frame.
const uint16_t kTotal = 1440;
const uint8_t  kChunk = 60;
} // namespace

TEST(KeymapRelay, AnAcknowledgedWriteIsOkWhateverTheLinkStateReads) {
    for (uint8_t ack : kAcks) {
        EXPECT_EQ(KEYMAP_RELAY_OK, keymap_relay_classify(ack, true));
        EXPECT_EQ(KEYMAP_RELAY_OK, keymap_relay_classify(ack, false));
    }
}

TEST(KeymapRelay, EveryOtherAnswerFailsWhileTheLinkIsUp) {
    for (uint8_t ack : kFailures) {
        EXPECT_EQ(KEYMAP_RELAY_FAILED, keymap_relay_classify(ack, true)) << "ack " << int(ack);
    }
}

TEST(KeymapRelay, ABoardWithOneHalfIsNotAnError) {
    for (uint8_t ack : kFailures) {
        EXPECT_EQ(KEYMAP_RELAY_NO_PEER, keymap_relay_classify(ack, false)) << "ack " << int(ack);
    }
}

TEST(KeymapRelay, OnlyAFailureWithTheLinkUpIsReportedToTheHost) {
    EXPECT_TRUE(keymap_relay_host_ok(KEYMAP_RELAY_OK));
    EXPECT_TRUE(keymap_relay_host_ok(KEYMAP_RELAY_NO_PEER));
    EXPECT_FALSE(keymap_relay_host_ok(KEYMAP_RELAY_FAILED));
}

TEST(KeymapRelay, EveryUnacknowledgedWriteAsksForAResend) {
    EXPECT_FALSE(keymap_relay_needs_resync(KEYMAP_RELAY_OK));
    EXPECT_TRUE(keymap_relay_needs_resync(KEYMAP_RELAY_NO_PEER));
    EXPECT_TRUE(keymap_relay_needs_resync(KEYMAP_RELAY_FAILED));
}

TEST(KeymapResync, NothingIsSentUntilAWriteWasLost) {
    keymap_resync_t s      = {};
    uint16_t        offset = 0xAAAA;
    uint8_t         size   = 0xBB;
    EXPECT_FALSE(keymap_resync_next(&s, kTotal, kChunk, &offset, &size));
    EXPECT_EQ(0xAAAA, offset);
    EXPECT_EQ(0xBB, size);
}

TEST(KeymapResync, SendsEveryByteOnceInOrder) {
    keymap_resync_t s = {};
    keymap_resync_mark(&s);
    uint16_t expect = 0;
    int      frames = 0;
    uint16_t offset = 0;
    uint8_t  size   = 0;
    while (keymap_resync_next(&s, kTotal, kChunk, &offset, &size)) {
        ASSERT_EQ(expect, offset);
        ASSERT_EQ(kChunk, size);
        keymap_resync_acked(&s, size, kTotal);
        expect = (uint16_t)(expect + size);
        ASSERT_LE(++frames, 100);
    }
    EXPECT_EQ(kTotal, expect);
    EXPECT_EQ(24, frames);
    EXPECT_FALSE(s.stale);
    EXPECT_EQ(0, s.cursor);
}

TEST(KeymapResync, TheLastFrameIsShortWhenTheTotalIsNotAMultiple) {
    keymap_resync_t s = {};
    keymap_resync_mark(&s);
    uint16_t offset = 0;
    uint8_t  size   = 0;
    ASSERT_TRUE(keymap_resync_next(&s, 100, kChunk, &offset, &size));
    EXPECT_EQ(0, offset);
    EXPECT_EQ(60, size);
    keymap_resync_acked(&s, size, 100);
    EXPECT_TRUE(s.stale);
    ASSERT_TRUE(keymap_resync_next(&s, 100, kChunk, &offset, &size));
    EXPECT_EQ(60, offset);
    EXPECT_EQ(40, size);
    keymap_resync_acked(&s, size, 100);
    EXPECT_FALSE(s.stale);
    EXPECT_FALSE(keymap_resync_next(&s, 100, kChunk, &offset, &size));
}

TEST(KeymapResync, AFrameThatWasNotAcknowledgedIsSentAgain) {
    keymap_resync_t s = {};
    keymap_resync_mark(&s);
    uint16_t offset = 0;
    uint8_t  size   = 0;
    ASSERT_TRUE(keymap_resync_next(&s, kTotal, kChunk, &offset, &size));
    keymap_resync_acked(&s, size, kTotal);
    ASSERT_TRUE(keymap_resync_next(&s, kTotal, kChunk, &offset, &size));
    EXPECT_EQ(60, offset);
    // No keymap_resync_acked(): the same frame comes back.
    uint16_t again = 0;
    ASSERT_TRUE(keymap_resync_next(&s, kTotal, kChunk, &again, &size));
    EXPECT_EQ(60, again);
}

TEST(KeymapResync, ALostWriteDuringAResendStartsItAgainFromZero) {
    keymap_resync_t s = {};
    keymap_resync_mark(&s);
    uint16_t offset = 0;
    uint8_t  size   = 0;
    for (int i = 0; i < 5; i++) {
        ASSERT_TRUE(keymap_resync_next(&s, kTotal, kChunk, &offset, &size));
        keymap_resync_acked(&s, size, kTotal);
    }
    EXPECT_EQ(300, s.cursor);
    keymap_resync_mark(&s);
    ASSERT_TRUE(keymap_resync_next(&s, kTotal, kChunk, &offset, &size));
    EXPECT_EQ(0, offset);
}

TEST(KeymapResync, AnAckWithNoResendPendingChangesNothing) {
    keymap_resync_t s = {};
    keymap_resync_acked(&s, kChunk, kTotal);
    EXPECT_FALSE(s.stale);
    EXPECT_EQ(0, s.cursor);
}

TEST(KeymapResync, AnAckLargerThanTheRestStopsAtTheTotal) {
    keymap_resync_t s = {};
    keymap_resync_mark(&s);
    s.cursor = 1430;
    keymap_resync_acked(&s, kChunk, kTotal);
    EXPECT_FALSE(s.stale);
    EXPECT_EQ(0, s.cursor);
}

TEST(KeymapResync, AZeroChunkOrAnEmptyKeymapSendsNothing) {
    keymap_resync_t s = {};
    keymap_resync_mark(&s);
    uint16_t offset = 7;
    uint8_t  size   = 7;
    EXPECT_FALSE(keymap_resync_next(&s, kTotal, 0, &offset, &size));
    EXPECT_FALSE(keymap_resync_next(&s, 0, kChunk, &offset, &size));
    EXPECT_EQ(7, offset);
    EXPECT_EQ(7, size);
}
