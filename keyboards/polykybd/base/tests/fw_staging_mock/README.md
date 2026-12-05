# fw_staging_mock/

The hardware that `lib/drivers/fw_staging.c` uses, replaced for a host build. The unit
tests (`../fw_staging_tests.cpp`, `make test:polykybd_fw_staging`) and the fuzz target
`fw_staging` (`../../../dev/fuzz/`) compile `fw_staging.c` itself with
`-DFW_STAGING_HOST_TEST` and this folder first on the include path.

| file | replaces |
|---|---|
| `quantum.h` | QMK: `uprintf`, the timer, `is_keyboard_master()`, `WEAR_LEVELING_BACKING_SIZE` |
| `hardware/flash.h`, `hardware/sync.h` | the pico-sdk flash calls and the interrupt mask |
| `polymod_core1.h` | the core1 service header (ARM instructions); the hold count is in the mock |
| `monocypher-ed25519.h` | the Ed25519 check; the test sets its result |
| `doom/doom_mode.h` | `doom_pack_slot_rewritten()` |
| `fw_staging_host.h`, `fw_staging_host.c` | the mock: an 8 MB flash array, the clock, counters and the rule checks |

The flash model follows NOR flash: an erase sets a range to `0xFF`, a program can only
clear bits. The mock counts each broken rule in `fw_host.bad_*`:

- an erase or program that is not aligned, or outside the flash;
- an erase or program outside the window the test allowed (`fw_host_allow()`);
- a program that changes a byte which is not `0xFF` (the range was not erased). A
  program of the value the byte already has is allowed;
- an erase or program with interrupts on, or with core1 running.

`fw_host_violations()` is the sum. Every test and every fuzz input ends with a check
that it is 0.

`fw_staging.c` differs in this build in three places only, all marked
`FW_STAGING_HOST_TEST`: the three watchdog scratch registers are variables, the RAM
applier `fw_staging_do_apply()` is the mock's (it records the call), and
`fw_staging_host_reset()` puts the file's variables back to their power-on values.
