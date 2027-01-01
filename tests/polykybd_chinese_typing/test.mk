# The real keyboards/polykybd/keys_com/user_lang_type.c under QMK's own event handling: what
# the keyboard sends when it types Chinese with a host that converts. The mock is the one of
# the Korean test.
UNICODE_COMMON = yes
AUTO_SHIFT_ENABLE = yes
CAPS_WORD_ENABLE = yes
EXTRAKEY_ENABLE = yes

POLYKYBD_PATH := keyboards/polykybd
VPATH += $(TOP_DIR)/tests/polykybd_korean_typing $(TOP_DIR)/tests/polykybd_korean_typing/mock $(POLYKYBD_PATH) modules/polykybd/polymod_hangul modules/polykybd/polymod_kana modules/polykybd/polymod_crc32
OPT_DEFS += -DPOLY_USER_LANG
SRC += \
	$(POLYKYBD_PATH)/keys_com/user_lang_type.c \
	$(POLYKYBD_PATH)/keys_com/ime_convert.c \
	$(POLYKYBD_PATH)/base/compose_table.c \
	$(POLYKYBD_PATH)/base/ime_held_slots.c \
	modules/polykybd/polymod_hangul/polymod_hangul.c \
	modules/polykybd/polymod_kana/polymod_kana.c \
	modules/polykybd/polymod_crc32/polymod_crc32.c \
	tests/polykybd_korean_typing/mock/korean_mock.c
