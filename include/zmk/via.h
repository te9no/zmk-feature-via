#pragma once

#include <stddef.h>
#include <stdint.h>

#define ZMK_VIA_REPORT_SIZE CONFIG_ZMK_VIA_REPORT_SIZE

#define ZMK_VIAL_PROTOCOL_VERSION CONFIG_ZMK_VIAL_PROTOCOL_VERSION

int zmk_via_process_report(const uint8_t *in_report, size_t len, uint8_t *out_report,
                           size_t out_len);

extern const uint8_t zmk_vial_keyboard_uid[8];
extern const uint8_t zmk_vial_keyboard_def[];
extern const uint32_t zmk_vial_keyboard_def_size;
extern const uint8_t zmk_vial_unlock_combo_count;
extern const uint8_t zmk_vial_unlock_combo_rows[];
extern const uint8_t zmk_vial_unlock_combo_cols[];
