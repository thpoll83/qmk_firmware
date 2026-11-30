# PolyKybd v1.13.43 macOS shortcuts
The protocol stays at 39, so firmware and host can be updated independently. The new macOS shortcut hints draw five of their icons from the `symbol` font pack in PolyKybdHost v1.28.56, so update the host first.

## 1.13.43: Bootloader keeps the key lighting
Entering the bootloader no longer changes the LEDs under the keys. Both halves keep the effect that was running.

## 1.13.42: macOS shortcuts 🍎
- **Keycap hints for 17 macOS system shortcuts** while you hold the modifiers. They cover screenshots (Cmd+Shift+3/4/5, also to the clipboard), Spaces, Mission Control and App Exposé (Ctrl+arrows), Force Quit, log out, hide other apps, the Dock, VoiceOver and emoji (Ctrl+Cmd+Space).
- **On macOS, PrtSc shows F13, and Scroll Lock and Pause show brightness down and up**, which is what macOS does with these keys.

## 1.13.41: Update light on both halves
- After a firmware update, the LEDs go dark as soon as the board powers up, so the slave's orange light no longer stays on about 2 s longer.
- The update light now starts and ends on both halves together.
- A plain restart no longer lights the slave orange.
