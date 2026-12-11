# PolyKybd v1.15.0 User languages
The protocol moves from 40 to 41. Update PolyKybdHost to v1.30.3 first. With an older host the keyboard works as before, but you cannot fill the user language slots.

## 1.15.0: User languages 🌐
- **Three slots for keycap languages of your own.** Each slot holds the legends of 54 keys (normal, Shift, Caps Lock, AltGr) and a language code. Both halves keep the slots in flash.
- **A new code adds a language** to the end of the language list. Each press of the Globe key steps to the next language, filled slots included. A slot without a matching flag shows an outline flag with its slot number.
- **A built-in code replaces that language** while the slot is filled. Clear the slot to get the built-in language back.
- Fill a slot with PolyKybdHost 1.30.0 or newer: `polyctl lang define`, or an AI assistant.
