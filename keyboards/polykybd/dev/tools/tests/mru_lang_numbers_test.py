# Copyright 2026 thpoll83
# SPDX-License-Identifier: GPL-2.0-or-later
"""The language recents keep 16-bit language numbers, so a language above 251 (the last one
with a one-byte number) is remembered. Compiles keys_com/mru.c with the C compiler (CC, else
cc) and takes the numbers through the EEPROM and split sync form."""
import os
import subprocess
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
POLY = os.path.abspath(os.path.join(HERE, "..", "..", ".."))

PROGRAM = r"""
#include <stdio.h>
#include <string.h>
#include "keys_com/mru.h"

void request_disp_refresh(void) {}

static const poly_lang_t numbers[] = {0, 250, 251, 252, 254, 255, 256, 300, 511, 8175, 8176, 8191};
#define COUNT (sizeof(numbers) / sizeof(numbers[0]))

static int check(const char* what) {
    for (unsigned i = 0; i < COUNT; i++) {
        if (mru_lang_get((uint8_t)(COUNT - 1u - i)) != numbers[i]) {
            printf("%s: %u became %u\n", what, numbers[i], mru_lang_get((uint8_t)(COUNT - 1u - i)));
            return 1;
        }
    }
    return 0;
}

int main(void) {
    uint8_t emoji[MRU_EMOJI_PACKED], lo[MRU_CAP], hi[MRU_CAP];
    _Static_assert(COUNT == MRU_CAP, "one number per slot");
    mru_init();
    for (unsigned i = 0; i < COUNT; i++) mru_lang_push(numbers[i]);
    if (check("push")) return 1;
    mru_emoji_pack(emoji);
    mru_lang_pack(lo, hi);
    mru_init();
    mru_load(emoji, lo, hi);
    if (check("load")) return 1;
    mru_init();
    mru_apply_sync(emoji, lo, hi);
    return check("sync");
}
"""


class MruLanguageNumbersTest(unittest.TestCase):

    def test_numbers_above_a_byte_survive_storage_and_sync(self):
        with tempfile.TemporaryDirectory() as tmp:
            main, program = os.path.join(tmp, "main.c"), os.path.join(tmp, "mru")
            with open(main, "w", encoding="utf-8") as f:
                f.write(PROGRAM)
            subprocess.run([os.environ.get("CC", "cc"), "-std=gnu11", "-I", POLY, main,
                            os.path.join(POLY, "keys_com", "mru.c"), "-o", program], check=True)
            ran = subprocess.run([program], capture_output=True, text=True)
            self.assertEqual((ran.returncode, ran.stdout), (0, ""))


if __name__ == "__main__":
    unittest.main()
