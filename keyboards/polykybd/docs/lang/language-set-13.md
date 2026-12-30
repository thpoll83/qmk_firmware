# Language set 13: eight languages of North America

Added 2026-12-29 on request of the maintainer, from the comparison of our languages with the
layouts of the three systems. 282 → 290 languages. Only macOS has layouts for them.

| Code | Language tag | Language | macOS layout | Keys that differ from US |
|---|---|---|---|---|
| cw-US | `cho-US` | Choctaw | Choctaw | ʋ on `[`, line below on `]`, ʼ on `'` |
| ci-US | `cic-US` | Chickasaw | Chickasaw | ´ ^ and the line below on `[` `]` `;`, ʼ on `'` |
| mu-US | `mus-US` | Mvskoke (Creek) | Mvskoke | ē on Q, ^ and ˛ on `\` |
| ap-US | `apw-US` | Western Apache | Apache | ˛ on `[`, ˛´ on `]`, ł on `;`, ´ on `/`, ʼ on `'` |
| np-US | `nez-US` | Nez Perce | Nez Perce | Shift types á é í ó ú ł x̣, ʼ on `'`, · on `` ` `` |
| ls-US | `lut-US` | Lushootseed | Lushootseed | ə š ʷ ʔ ǰ x̌ č ɬ, Shift types q̓ w̓ t̓ y̓ p̓ dᶻ k̓ l̓ c̓ č̓ ƛ̓ |
| mc-CA | `mic-CA` | Mi'kmaw | Mi'kmaw | ɨ on `[`, ô on `]`, ˘ on `;`, ¯ on `/`, ʼ on `'` |
| pq-CA | `pqm-CA` | Wolastoqey | Wolastoqey | ĩ on `[`, ô on `]`, ə on `;` |

Example, the L key of Nez Perce. It shows `l`, and `ł` while Shift is held.

| Active layout | L types | Shift + L types |
|---|---|---|
| macOS, Nez Perce | l | ł |
| Windows or Linux, US | l | L, or ł when the keyboard types Unicode |

Windows and Linux show the characters of the macOS layout. The host app offers the US layout
there, or the keyboard types Unicode.

`lang/scripts/_gen_set13_cols.py` writes the columns. `lang/tests/set13_test.py` fails when a
letter or a dead key is missing.

## Decisions

*Maintainer*: the maintainer decided it. *Default*: chosen without a decision of the maintainer.

| Decision | Who | Reason |
|---|---|---|
| The eight languages | *Maintainer*, 2026-12-29 | |
| Two-letter codes `cw` `ci` `mu` `ap` `np` `ls` `mc` `pq` | *Default* | the languages have no ISO 639-1 code. The key shows the language tag (cho-US, mic-CA) |
| `apw`, Western Apache, for Apple's "Apache" | *Default* | the layout has the letters of Western Apache (ł, ogonek with acute) |
| The Shift letters of Nez Perce and Lushootseed show only while Shift is held | *Maintainer*, 2026-12-30 | the keycaps stay calm at rest, as in the other languages |
| Hints for á é í ó ú on Option (ci-US, ap-US), none for š ž ɣ ṉ, ɬ (mu-US) and ʷ š ƛ x̂ (np-US) | *Default* | the first are in everyday words. No source shows the others in the everyday spelling. They show while Option is held |
| Flag of the Mi'kmaq Grand Council for mc-CA, upright cross with the star near the pole | *Default* | sources show it in both orientations. Its star and crescent are solid black, as on the flags of set 12 |
| Badges for the others: part of the national flag and Ʋ C M Ą N ə W | *Default* | their flags have seals or pictures that cannot be read at 51×34 px, or the language belongs to several nations. Two letters would run into the language tag |

## Fonts and dead keys

- New letters: ɨ ɬ ʔ in the resident font `_Schwa_`, and 14 letters with a mark that Unicode has no
  character for (x̌ x̣ x̂ q̓ w̓ t̓ y̓ p̓ k̓ l̓ ƛ̓ c̓ č̓ dᶻ) in `_LatinJoined_` of the `asia` pack, version 10.
- Six dead-key glyphs: [`dead-keys.md`](dead-keys.md) → *The line below and two accents*.
- The keyboard composes a̱ á̱ ą́ ę̄ and the like when it types Unicode
  ([`user-languages.md`](../features/user-languages.md) → *Dead keys*).

## Tested

- The keycaps of all eight languages on Windows, Linux and macOS in `oled_preview.py`. No legend
  is cut.
- Composing in `make test:polykybd_compose`.
- Not tested: a keyboard, and typing on Windows, Linux or macOS.
- ⚠️ No reader of these languages has checked the keycaps.
