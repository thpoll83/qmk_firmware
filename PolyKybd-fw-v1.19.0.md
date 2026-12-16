# PolyKybd v1.19.0 40 new languages, screen effects
The protocol moves from 41 to 43. Update PolyKybdHost to v1.34.0 first, then this firmware. An older host does not know the new languages, the screen effects or the larger asia font pack.

## 1.16.1 to 1.19.0: 40 new languages 🌏
42 new layouts (Tigrinya and Northern Sami have two each), 203 in total.

- **Asia:** Kannada 🇮🇳, Malayalam 🇮🇳, Odia 🇮🇳, Sinhala 🇱🇰, Gujarati 🇮🇳, Punjabi 🇮🇳, Assamese 🇮🇳, Sindhi 🇵🇰, Kashmiri 🇮🇳, Uyghur 🇨🇳, Khmer 🇰🇭, Lao 🇱🇦, Burmese 🇲🇲, Tibetan 🇨🇳, Dzongkha 🇧🇹, Dhivehi 🇲🇻, Javanese 🇮🇩 and Sundanese 🇮🇩.
- **Africa:** Tigrinya 🇪🇷 🇪🇹, Hausa 🇳🇬, Igbo 🇳🇬, Zulu 🇿🇦, Xhosa 🇿🇦, Somali 🇸🇴, Wolof 🇸🇳, Kinyarwanda 🇷🇼, Tamazight 🇲🇦 (Tifinagh, with a drawn Amazigh flag) and N'Ko 🇬🇳.
- **Europe and Central Asia:** Albanian 🇦🇱, Breton 🇫🇷, Romanian 🇲🇩, Norwegian Bokmål 🇳🇴, Turkmen 🇹🇲, Tatar 🇷🇺, Bashkir 🇷🇺, Kurdish 🇹🇷, Yiddish (with its own flag), Greenlandic 🇬🇱, Scottish Gaelic 🏴󠁧󠁢󠁳󠁣󠁴󠁿 and Northern Sami 🇸🇪 🇫🇮.
- **Legends per OS:** where Linux, macOS and Windows type different characters (Hausa, Igbo and Yoruba, and on Linux several of the new layouts), the keycaps follow the host OS.
- A Shift or AltGr legend too big for its corner is drawn at half size. Holding the key draws it full size.
- ⚠️ **The asia font pack slot grows to 256 KB** for the new scripts (protocol 43, 1.18.0).
- **Danish fix:** æ is now on the ; key and ø on the ' key. They were swapped.

## 1.15.2, 1.17.1 and 1.17.2: Screen effects ❄️
Snow, rain, stars, bubbles and confetti drawn over the keycaps of split72, started from the host (`polyctl fx`).

- Up to 48 particles per half, and a per-key mode for dense snow.
- Sprites at 2x or 4x size, with smoothed edges.
- No flicker. A firmware or font-pack flash stops a running effect.

## 1.15.1: User language keys
The language layer has keys for your own language slots: three on split72, two on split42. An empty slot leaves its key blank.
