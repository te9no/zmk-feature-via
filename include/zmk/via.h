#pragma once

#include <stddef.h>
#include <stdint.h>

#define ZMK_VIA_REPORT_SIZE CONFIG_ZMK_VIA_REPORT_SIZE

int zmk_via_process_report(const uint8_t *in_report, size_t len, uint8_t *out_report,
                           size_t out_len);
