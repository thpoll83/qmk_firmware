# PolyKybd v1.20.0 Display turn-off setting
The protocol moves from 43 to 44, and the font-pack format from 2 to 3. Update PolyKybdHost to v1.35.0 first, then this firmware: an older host cannot flash the new font packs, so the keycaps show only the built-in fonts.

## 1.20.0: Display turn-off setting 🌙
- **Displays off after 5, 10, 20, 30 or 60 minutes**, set from the host (Settings > Keyboard, or `polyctl turn-off`). 20 minutes stays the default.
- **Turn off now:** the host can switch the keycap displays off at once, which it does when a Mac wakes in the background with its display asleep.

## 1.19.3: More free memory 🔤
The firmware reads the font packs in place instead of copying them, which frees 5.4 KB of memory.

- ⚠️ The font packs have a new format. After the update the host flashes all of them once; until then the keycaps show only the built-in fonts.
