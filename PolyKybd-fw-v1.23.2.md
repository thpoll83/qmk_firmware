# PolyKybd-fw-v1.23.2 240 languages
Protocol 45 → 48. Update PolyKybd Host to 1.39.2 first, then this firmware. The font packs use a new format. PolyKybd Host 1.39.2 flashes them once after the update; until then the keycaps show only Latin, Cyrillic and Greek. To go back to firmware 1.21.x, go back to PolyKybd Host 1.37.1 too.

## 1.23.1 and 1.23.2: Corrected keycap legends 🔤
A check of the first hand-made layouts against Windows found wrong or missing legends. The keycaps now show what the OS types.
- **Arabic:** all 18 Arabic layouts were rebuilt from the Windows Arabic 101 layout.
- **Right-to-left layouts:** brackets show the mirrored form that appears on screen, in Arabic, Persian, Urdu, Hebrew, Yiddish and 7 more.
- **Fixed legends** in Italian, German, Dutch, Swedish, Finnish, Danish, Norwegian Nynorsk, French, Turkish, Greek, Belarusian, Kazakh, Bulgarian, Romanian (ș ț with comma below), Ukrainian (ё Ё) and Polish.

## 1.23.0: European languages 🇪🇺
- **17 new languages, 240 in total:** Montenegrin, Occitan, Lower Sorbian, Kashubian, Silesian, Asturian, Friulian, Sicilian, Crimean Tatar, Chuvash and Ossetian show the letters of their Linux layout on <kbd>AltGr</kbd>. Frisian, Corsican, Sardinian, Walloon, Cornish and Manx use their country's layout.
- New flags for Montenegro and the Isle of Man.

## 1.22.3: User languages with a language tag 🔖
- A user language slot stores a language tag (`haw-NZ`, `sr-Latn-RS`) and keeps its language number when built-in languages are added.
- ⚠️ A slot stored by an earlier firmware is empty after the update. Keep its JSON file and store it again.

## 1.22.2: Font pack format 4
One font can hold more than 64 KB, which leaves room for about 160 more flags. The font packs change format with it.

## 1.22.1: Language tags
The keyboard reports a language tag for every language, and the language keys moved to keycode 0xA000. Keymaps with language keys are converted on the first start.

## 1.22.0: African and Pacific languages 🌍
- **20 new languages, 223 in total:** Akan, Ewe, Fula, Kikuyu, Tswana, Bambara and Kabyle with their own letters. Oromo, Chichewa, Shona, Kirundi, Sesotho, Luganda, Marshallese, Malagasy, Lingala, Tok Pisin, Bislama, Chamorro and Cook Islands Māori use their country's layout.

## 1.21.5: Faster connect
PolyKybd Host reads the language list in one report instead of seven (protocol 46).
