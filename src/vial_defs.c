#include <stdint.h>

#include <zmk/via.h>

const uint8_t zmk_vial_keyboard_uid[8] __attribute__((weak)) = {
    (uint8_t)((uint64_t)CONFIG_ZMK_VIAL_KEYBOARD_UID & 0xFF),
    (uint8_t)(((uint64_t)CONFIG_ZMK_VIAL_KEYBOARD_UID >> 8) & 0xFF),
    (uint8_t)(((uint64_t)CONFIG_ZMK_VIAL_KEYBOARD_UID >> 16) & 0xFF),
    (uint8_t)(((uint64_t)CONFIG_ZMK_VIAL_KEYBOARD_UID >> 24) & 0xFF),
    (uint8_t)(((uint64_t)CONFIG_ZMK_VIAL_KEYBOARD_UID >> 32) & 0xFF),
    (uint8_t)(((uint64_t)CONFIG_ZMK_VIAL_KEYBOARD_UID >> 40) & 0xFF),
    (uint8_t)(((uint64_t)CONFIG_ZMK_VIAL_KEYBOARD_UID >> 48) & 0xFF),
    (uint8_t)(((uint64_t)CONFIG_ZMK_VIAL_KEYBOARD_UID >> 56) & 0xFF),
};

const uint8_t zmk_vial_keyboard_def[1] __attribute__((weak)) = {0};
const uint32_t zmk_vial_keyboard_def_size __attribute__((weak)) =
    CONFIG_ZMK_VIAL_KEYBOARD_DEF_SIZE;

const uint8_t zmk_vial_unlock_combo_count __attribute__((weak)) = 0;
const uint8_t zmk_vial_unlock_combo_rows[1] __attribute__((weak)) = {0};
const uint8_t zmk_vial_unlock_combo_cols[1] __attribute__((weak)) = {0};
