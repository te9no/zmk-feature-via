/*
 * VIA support for ZMK (Raw HID)
 *
 * Minimal subset of VIA protocol commands to enable runtime keymap updates.
 */

#include <string.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <zmk/behavior.h>
#include <zmk/keymap.h>
#include <zmk/physical_layouts.h>
#include <zmk/matrix_transform.h>

#include <dt-bindings/zmk/hid_usage_pages.h>
#include <zmk/hid.h>

#include <zmk/via.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#define VIA_PROTOCOL_VERSION CONFIG_ZMK_VIA_PROTOCOL_VERSION
#define VIA_FIRMWARE_VERSION CONFIG_ZMK_VIA_FIRMWARE_VERSION

enum via_command_id {
    VIA_ID_GET_PROTOCOL_VERSION = 0x01,
    VIA_ID_GET_KEYBOARD_VALUE = 0x02,
    VIA_ID_SET_KEYBOARD_VALUE = 0x03,
    VIA_ID_DYNAMIC_KEYMAP_GET_KEYCODE = 0x04,
    VIA_ID_DYNAMIC_KEYMAP_SET_KEYCODE = 0x05,
    VIA_ID_DYNAMIC_KEYMAP_RESET = 0x06,
    VIA_ID_UNHANDLED = 0x07,
    VIA_ID_CUSTOM_SET_VALUE = 0x08,
    VIA_ID_CUSTOM_GET_VALUE = 0x09,
    VIA_ID_CUSTOM_SAVE = 0x0A,
    VIA_ID_CUSTOM_GET_SAVE = 0x0B,
    VIA_ID_GET_FIRMWARE_VERSION = 0x0C,
    VIA_ID_DYNAMIC_KEYMAP_MACRO_GET_COUNT = 0x0D,
    VIA_ID_DYNAMIC_KEYMAP_MACRO_GET_BUFFER_SIZE = 0x0E,
    VIA_ID_DYNAMIC_KEYMAP_MACRO_GET_BUFFER = 0x0F,
    VIA_ID_DYNAMIC_KEYMAP_MACRO_SET_BUFFER = 0x10,
    VIA_ID_DYNAMIC_KEYMAP_MACRO_RESET = 0x11,
    VIA_ID_DYNAMIC_KEYMAP_GET_LAYER_COUNT = 0x12,
    VIA_ID_DYNAMIC_KEYMAP_GET_BUFFER = 0x13,
    VIA_ID_DYNAMIC_KEYMAP_SET_BUFFER = 0x14,
    VIA_ID_DYNAMIC_KEYMAP_GET_ENCODER = 0x15,
    VIA_ID_DYNAMIC_KEYMAP_SET_ENCODER = 0x16,
    VIA_ID_BOOTLOADER_JUMP = 0x17,
    VIA_ID_DYNAMIC_KEYMAP_MACRO_GET_BUFFER_FULL = 0x18,
    VIA_ID_DYNAMIC_KEYMAP_MACRO_SET_BUFFER_FULL = 0x19,
};

enum via_keyboard_value_id {
    VIA_KB_ID_UPTIME = 0x01,
    VIA_KB_ID_LAYOUT_OPTIONS = 0x02,
    VIA_KB_ID_SWITCH_MATRIX_STATE = 0x03,
    VIA_KB_ID_FIRMWARE_VERSION = 0x04,
    VIA_KB_ID_DEVICE_INDICATION = 0x05,
};

static const char *via_kp_behavior = DEVICE_DT_NAME(DT_NODELABEL(kp));
static const char *via_none_behavior = DEVICE_DT_NAME(DT_NODELABEL(none));

static bool behavior_matches(const char *a, const char *b) {
    return a && b && (a == b || strcmp(a, b) == 0);
}

static int32_t via_row_col_to_position(uint8_t row, uint8_t col) {
    const struct zmk_physical_layout *const *layouts = NULL;
    size_t count = zmk_physical_layouts_get_list(&layouts);
    if (!layouts || count == 0) {
        return -EINVAL;
    }

    int selected = zmk_physical_layouts_get_selected();
    if (selected < 0 || (size_t)selected >= count) {
        selected = 0;
    }

    zmk_matrix_transform_t mt = layouts[selected]->matrix_transform;
    if (!mt) {
        return -EINVAL;
    }

    return zmk_matrix_transform_row_column_to_position(mt, row, col);
}

static zmk_keymap_layer_id_t via_layer_from_index(uint8_t index) {
    zmk_keymap_layer_id_t id = zmk_keymap_layer_index_to_id(index);
    if (id == ZMK_KEYMAP_LAYER_ID_INVAL) {
        return ZMK_KEYMAP_LAYER_ID_INVAL;
    }

    return id;
}

static uint16_t via_binding_to_keycode(const struct zmk_behavior_binding *binding) {
    if (!binding || !binding->behavior_dev) {
        return 0x0000;
    }

    if (behavior_matches(binding->behavior_dev, via_none_behavior)) {
        return 0x0000;
    }

    if (behavior_matches(binding->behavior_dev, via_kp_behavior)) {
        uint32_t usage = binding->param1;
        if (ZMK_HID_USAGE_PAGE(usage) == HID_USAGE_KEY) {
            return (uint16_t)ZMK_HID_USAGE_ID(usage);
        }
    }

    return 0x0000;
}

static int via_keycode_to_binding(uint16_t keycode, struct zmk_behavior_binding *binding) {
    if (!binding) {
        return -EINVAL;
    }

    memset(binding, 0, sizeof(*binding));

    if (keycode == 0x0000) {
        binding->behavior_dev = via_none_behavior;
        return 0;
    }

    if (keycode <= 0x00FF) {
        binding->behavior_dev = via_kp_behavior;
        binding->param1 = ZMK_HID_USAGE(HID_USAGE_KEY, keycode);
        return 0;
    }

    return -ENOTSUP;
}

static void via_write_u16(uint8_t *dest, uint16_t value) {
    dest[0] = (uint8_t)(value & 0xFF);
    dest[1] = (uint8_t)(value >> 8);
}

static void via_write_u32(uint8_t *dest, uint32_t value) {
    dest[0] = (uint8_t)(value & 0xFF);
    dest[1] = (uint8_t)((value >> 8) & 0xFF);
    dest[2] = (uint8_t)((value >> 16) & 0xFF);
    dest[3] = (uint8_t)((value >> 24) & 0xFF);
}

int zmk_via_process_report(const uint8_t *in_report, size_t len, uint8_t *out_report,
                           size_t out_len) {
    if (!in_report || !out_report) {
        return -EINVAL;
    }

    if (len < ZMK_VIA_REPORT_SIZE || out_len < ZMK_VIA_REPORT_SIZE) {
        return -EINVAL;
    }

    memcpy(out_report, in_report, ZMK_VIA_REPORT_SIZE);

    switch (in_report[0]) {
    case VIA_ID_GET_PROTOCOL_VERSION:
        via_write_u16(&out_report[1], VIA_PROTOCOL_VERSION);
        break;
    case VIA_ID_GET_FIRMWARE_VERSION:
        via_write_u32(&out_report[1], VIA_FIRMWARE_VERSION);
        break;
    case VIA_ID_GET_KEYBOARD_VALUE: {
        switch (in_report[1]) {
        case VIA_KB_ID_UPTIME: {
            uint32_t uptime = k_uptime_get_32();
            via_write_u32(&out_report[2], uptime);
            break;
        }
        case VIA_KB_ID_LAYOUT_OPTIONS:
            via_write_u16(&out_report[2], 0x0000);
            break;
        case VIA_KB_ID_SWITCH_MATRIX_STATE:
            memset(&out_report[2], 0, ZMK_VIA_REPORT_SIZE - 2);
            break;
        case VIA_KB_ID_FIRMWARE_VERSION:
            via_write_u32(&out_report[2], VIA_FIRMWARE_VERSION);
            break;
        case VIA_KB_ID_DEVICE_INDICATION:
            out_report[2] = 0x00;
            break;
        default:
            out_report[0] = VIA_ID_UNHANDLED;
            break;
        }
        break;
    }
    case VIA_ID_SET_KEYBOARD_VALUE:
        /* Layout options/device indication not supported yet. */
        break;
    case VIA_ID_DYNAMIC_KEYMAP_GET_LAYER_COUNT:
        out_report[1] = ZMK_KEYMAP_LAYERS_LEN;
        break;
    case VIA_ID_DYNAMIC_KEYMAP_GET_KEYCODE: {
        uint8_t layer_index = in_report[1];
        uint8_t row = in_report[2];
        uint8_t col = in_report[3];

        int32_t position = via_row_col_to_position(row, col);
        zmk_keymap_layer_id_t layer_id = via_layer_from_index(layer_index);
        if (position < 0 || layer_id == ZMK_KEYMAP_LAYER_ID_INVAL) {
            out_report[0] = VIA_ID_UNHANDLED;
            break;
        }

        const struct zmk_behavior_binding *binding =
            zmk_keymap_get_layer_binding_at_idx(layer_id, (uint8_t)position);
        uint16_t keycode = via_binding_to_keycode(binding);
        via_write_u16(&out_report[4], keycode);
        break;
    }
    case VIA_ID_DYNAMIC_KEYMAP_SET_KEYCODE: {
        uint8_t layer_index = in_report[1];
        uint8_t row = in_report[2];
        uint8_t col = in_report[3];
        uint16_t keycode = (uint16_t)(in_report[4] | (in_report[5] << 8));

        int32_t position = via_row_col_to_position(row, col);
        zmk_keymap_layer_id_t layer_id = via_layer_from_index(layer_index);
        if (position < 0 || layer_id == ZMK_KEYMAP_LAYER_ID_INVAL) {
            out_report[0] = VIA_ID_UNHANDLED;
            break;
        }

        struct zmk_behavior_binding binding;
        int ret = via_keycode_to_binding(keycode, &binding);
        if (ret != 0) {
            out_report[0] = VIA_ID_UNHANDLED;
            break;
        }

        ret = zmk_keymap_set_layer_binding_at_idx(layer_id, (uint8_t)position, binding);
        if (ret != 0) {
            out_report[0] = VIA_ID_UNHANDLED;
            break;
        }

#if IS_ENABLED(CONFIG_ZMK_VIA_AUTOSAVE)
        zmk_keymap_save_changes();
#endif
        break;
    }
    case VIA_ID_DYNAMIC_KEYMAP_RESET:
        zmk_keymap_reset_settings();
        break;
    default:
        out_report[0] = VIA_ID_UNHANDLED;
        break;
    }

    return 0;
}
