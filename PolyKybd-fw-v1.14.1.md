# PolyKybd v1.14.1 Repair of a missed keymap write

The protocol stays at 40. This firmware works with PolyKybdHost v1.29.0 and newer, and you can update it without a host update.

## 1.14.1: Repair of a missed keymap write 🔁
- **When the other half misses a key change, the app is now told that the change failed.** Before, it was told the change worked. The keyboard then sends its whole keymap to that half again, so both halves match.
- ⚠️ **If the half with the USB cable loses power before that resend ends, set the key again.**
- **Firmware update of the second half:** a lost reply on the last piece no longer fails the update.
