#pragma once

#include <stdint.h>
#include <stdbool.h>

enum refresh_mode { START_FIRST_HALF, START_SECOND_HALF, DONE_ALL, ALL_AT_ONCE };

// Records current timestamp for idle timeout tracking and idle display animation.
// Marks idle tracking active. Global variables: last_update, idle_tracking
// ⚠️ Call this only for real user activity: a keypress, a wake (key / proximity / host
// stop-idle) or a deliberate host command. For "redraw" use request_disp_refresh().
// Overlay-upload paths must not call it: the host re-pushes overlays on every focus
// change, which would keep the board from ever idling and would re-enable idle
// tracking after disable_idle_tracking().
void update_performed(void);

uint32_t get_last_update(void);

// Disables idle-timeout tracking (suspend / host display-off / turn-off reached).
void disable_idle_tracking(void);

// True while the idle-timeout logic in housekeeping should run. The timestamp is a
// full uint32_t, so this is a SEPARATE flag rather than a sign bit — that is what
// keeps idle working past ~24.86 days of uptime (when timer_read32() sets bit 31)
// and lets the timestamp be backdated below the epoch without colliding with a
// sentinel. Global variables: idle_tracking
bool is_idle_tracking(void);

// Backdate the activity timestamp by `ms` milliseconds and (re)enable tracking, so
// the idle fade begins `ms` ms sooner (used by the host "start idle" command to make
// it begin immediately). Uses modular uint32 arithmetic, so it is correct even in
// the first `ms` ms after boot — the old signed `timer_read32() - ms` underflowed
// there and was clamped to 0, which read as "just active" and never idled.
void backdate_last_update(uint32_t ms);

uint32_t get_time_since_last_update(void);

// Requests full display refresh on all displays at once.
// Global variables: g_refresh
void request_disp_refresh(void);

// Overlay-burst coalescing (config.h OVERLAY_COALESCE_*). note_overlay_activity()
// timestamps every bulk overlay/mapping command (hid_com.c on the master, the bridged
// handlers in split_sync.c on the slave); sync_and_refresh_displays() defers a fresh
// render while overlay_activity_elapsed() is small, but flushes once
// overlay_pending_count() reaches the threshold. The render path calls
// clear_overlay_pending().
// Globals: g_last_overlay, g_overlay_pending
void     note_overlay_activity(void);
uint32_t overlay_activity_elapsed(void);
uint16_t overlay_pending_count(void);
void     clear_overlay_pending(void);

// A render takes 50-107 ms, and a refresh can be requested meanwhile (core1 after
// decoding an image; on the slave every user_sync_* handler, on the split-protocol
// thread). Call begin_disp_refresh() when a fresh render (ALL_AT_ONCE,
// START_FIRST_HALF) starts and finish_disp_refresh() instead of
// set_disp_refresh(DONE_ALL) when it ends: it leaves ALL_AT_ONCE pending if a request
// came in, which DONE_ALL would erase.
// Globals: g_refresh, g_refresh_requested
void begin_disp_refresh(void);
void finish_disp_refresh(void);

void set_disp_refresh(enum refresh_mode mode);

enum refresh_mode get_refresh_mode(void) ;

