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
#include <dt-bindings/zmk/keys.h>
#include <dt-bindings/zmk/outputs.h>
#include <dt-bindings/zmk/pointing.h>
#include <zmk/hid.h>

#include <zmk/via.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#define VIA_PROTOCOL_VERSION CONFIG_ZMK_VIA_PROTOCOL_VERSION
#define VIA_FIRMWARE_VERSION CONFIG_ZMK_VIA_FIRMWARE_VERSION
#define VIAL_PROTOCOL_VERSION CONFIG_ZMK_VIAL_PROTOCOL_VERSION

#define VIAL_COMMAND_PREFIX 0xFE
#define VIAL_UNLOCK_COUNTER_MAX 10

/* QMK keycode ranges changed in Vial protocol 6. Match the table Pipette selects. */
#define QK_LAYER_TAP 0x4000
#if VIAL_PROTOCOL_VERSION >= 6
#define QK_MOD_TAP 0x2000
#define QK_TO 0x5200
#define QK_MOMENTARY 0x5220
#define QK_TOGGLE_LAYER 0x5260
#define QK_ONE_SHOT_LAYER 0x5280
#define QK_ONE_SHOT_MOD 0x52A0
#define QK_BOOT 0x7C00
#define QK_REBOOT 0x7C01
#define QK_CAPS_WORD_TOGGLE 0x7C73
#define QK_REPEAT_KEY 0x7C79
#define QK_KB 0x7E00

#define QMK_KC_MS_UP 0x00CD
#define QMK_KC_BTN1 0x00D1
#define QMK_KC_BTN5 0x00D5
#define QMK_KC_WH_UP 0x00D9
#define QMK_KC_WH_RIGHT 0x00DC
#else
#define QK_MOD_TAP 0x6000
#define QK_TO 0x5000
#define QK_MOMENTARY 0x5100
#define QK_TOGGLE_LAYER 0x5300
#define QK_ONE_SHOT_LAYER 0x5400
#define QK_ONE_SHOT_MOD 0x5500
#define QK_BOOT 0x5C00
#define QK_KB 0x5F80

#define QMK_KC_MS_UP 0x00F0
#define QMK_KC_BTN1 0x00F4
#define QMK_KC_BTN5 0x00F8
#define QMK_KC_WH_UP 0x00F9
#define QMK_KC_WH_RIGHT 0x00FC
#endif

enum via_user_keycode_offset {
    VIA_USER_BT_CLEAR = 0,
    VIA_USER_BT_PROFILE_0 = 1,
    VIA_USER_BT_PROFILE_4 = 5,
    VIA_USER_BT_CLEAR_ALL = 6,
    VIA_USER_BT_NEXT = 7,
    VIA_USER_BT_PREVIOUS = 8,
    VIA_USER_STUDIO_UNLOCK = 9,
    VIA_USER_KEYBOARD_0 = 10,
    VIA_USER_CAPS_WORD = 11,
    VIA_USER_KEY_REPEAT = 12,
    VIA_USER_OUTPUT_TOGGLE = 13,
    VIA_USER_OUTPUT_USB = 14,
    VIA_USER_OUTPUT_BLE = 15,
    VIA_USER_SYSTEM_RESET = 16,
};

BUILD_ASSERT(VIA_PROTOCOL_VERSION < 0x0008 ||
                 (CONFIG_ZMK_VIA_MATRIX_ROWS > 0 && CONFIG_ZMK_VIA_MATRIX_COLS > 0),
             "VIA protocol 8+ requires CONFIG_ZMK_VIA_MATRIX_ROWS and _COLS");

enum via_command_id {
    VIA_ID_GET_PROTOCOL_VERSION = 0x01,
    VIA_ID_GET_KEYBOARD_VALUE = 0x02,
    VIA_ID_SET_KEYBOARD_VALUE = 0x03,
    VIA_ID_DYNAMIC_KEYMAP_GET_KEYCODE = 0x04,
    VIA_ID_DYNAMIC_KEYMAP_SET_KEYCODE = 0x05,
    VIA_ID_DYNAMIC_KEYMAP_RESET = 0x06,
    VIA_ID_CUSTOM_SET_VALUE = 0x07,
    VIA_ID_CUSTOM_GET_VALUE = 0x08,
    VIA_ID_CUSTOM_SAVE = 0x09,
    VIA_ID_EEPROM_RESET = 0x0A,
    VIA_ID_BOOTLOADER_JUMP = 0x0B,
    VIA_ID_DYNAMIC_KEYMAP_MACRO_GET_COUNT = 0x0C,
    VIA_ID_DYNAMIC_KEYMAP_MACRO_GET_BUFFER_SIZE = 0x0D,
    VIA_ID_DYNAMIC_KEYMAP_MACRO_GET_BUFFER = 0x0E,
    VIA_ID_DYNAMIC_KEYMAP_MACRO_SET_BUFFER = 0x0F,
    VIA_ID_DYNAMIC_KEYMAP_MACRO_RESET = 0x10,
    VIA_ID_DYNAMIC_KEYMAP_GET_LAYER_COUNT = 0x11,
    VIA_ID_DYNAMIC_KEYMAP_GET_BUFFER = 0x12,
    VIA_ID_DYNAMIC_KEYMAP_SET_BUFFER = 0x13,
    VIA_ID_DYNAMIC_KEYMAP_GET_ENCODER = 0x14,
    VIA_ID_DYNAMIC_KEYMAP_SET_ENCODER = 0x15,
    VIA_ID_UNHANDLED = 0xFF,
};

enum vial_command_id {
    VIAL_GET_KEYBOARD_ID = 0x00,
    VIAL_GET_SIZE = 0x01,
    VIAL_GET_DEF = 0x02,
    VIAL_GET_ENCODER = 0x03,
    VIAL_SET_ENCODER = 0x04,
    VIAL_GET_UNLOCK_STATUS = 0x05,
    VIAL_UNLOCK_START = 0x06,
    VIAL_UNLOCK_POLL = 0x07,
    VIAL_LOCK = 0x08,
    VIAL_QMK_SETTINGS_QUERY = 0x09,
    VIAL_QMK_SETTINGS_GET = 0x0A,
    VIAL_QMK_SETTINGS_SET = 0x0B,
    VIAL_QMK_SETTINGS_RESET = 0x0C,
    VIAL_DYNAMIC_ENTRY_OP = 0x0D,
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
static const char *via_trans_behavior = DEVICE_DT_NAME(DT_NODELABEL(trans));
#if DT_NODE_EXISTS(DT_NODELABEL(mt))
static const char *via_mt_behavior = DEVICE_DT_NAME(DT_NODELABEL(mt));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(lt))
static const char *via_lt_behavior = DEVICE_DT_NAME(DT_NODELABEL(lt));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(mo))
static const char *via_mo_behavior = DEVICE_DT_NAME(DT_NODELABEL(mo));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(to))
static const char *via_to_behavior = DEVICE_DT_NAME(DT_NODELABEL(to));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(tog))
static const char *via_tog_behavior = DEVICE_DT_NAME(DT_NODELABEL(tog));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(sl))
static const char *via_sl_behavior = DEVICE_DT_NAME(DT_NODELABEL(sl));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(sk))
static const char *via_sk_behavior = DEVICE_DT_NAME(DT_NODELABEL(sk));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(mkp))
static const char *via_mkp_behavior = DEVICE_DT_NAME(DT_NODELABEL(mkp));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(mmv))
static const char *via_mmv_behavior = DEVICE_DT_NAME(DT_NODELABEL(mmv));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(msc))
static const char *via_msc_behavior = DEVICE_DT_NAME(DT_NODELABEL(msc));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(sys_reset))
static const char *via_reset_behavior = DEVICE_DT_NAME(DT_NODELABEL(sys_reset));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(bootloader))
static const char *via_bootloader_behavior = DEVICE_DT_NAME(DT_NODELABEL(bootloader));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(caps_word))
static const char *via_caps_word_behavior = DEVICE_DT_NAME(DT_NODELABEL(caps_word));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(key_repeat))
static const char *via_key_repeat_behavior = DEVICE_DT_NAME(DT_NODELABEL(key_repeat));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(out))
static const char *via_output_behavior = DEVICE_DT_NAME(DT_NODELABEL(out));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(bt))
static const char *via_bt_behavior = DEVICE_DT_NAME(DT_NODELABEL(bt));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(studio_unlock))
static const char *via_studio_unlock_behavior = DEVICE_DT_NAME(DT_NODELABEL(studio_unlock));
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(tog_ls))
static const char *via_tog_ls_behavior = DEVICE_DT_NAME(DT_NODELABEL(tog_ls));
#endif

static bool vial_unlocked;
static bool vial_unlock_in_progress;
static uint8_t vial_unlock_counter;

static bool behavior_matches(const char *a, const char *b) {
    return a && b && (a == b || strcmp(a, b) == 0);
}

static uint8_t zmk_modifier_to_qmk(uint32_t usage) {
    if (ZMK_HID_USAGE_PAGE(usage) != HID_USAGE_KEY) {
        return 0;
    }

    uint16_t id = ZMK_HID_USAGE_ID(usage);
    if (id >= 0xE0 && id <= 0xE3) {
        return (uint8_t)(1U << (id - 0xE0));
    }
    if (id >= 0xE4 && id <= 0xE7) {
        return (uint8_t)(0x10U | (1U << (id - 0xE4)));
    }
    return 0;
}

static uint32_t qmk_modifier_to_zmk(uint8_t mod) {
    uint8_t side = mod & 0x10;
    uint8_t bits = mod & 0x0F;
    if (bits == 0 || (bits & (bits - 1)) != 0) {
        return 0;
    }

    uint8_t index = 0;
    while ((bits >>= 1) != 0) {
        index++;
    }
    return ZMK_HID_USAGE(HID_USAGE_KEY, (0xE0 + (side ? 4 : 0) + index));
}

static uint8_t zmk_mod_mask_to_qmk(uint8_t mods) {
    if (mods == 0) {
        return 0;
    }
    if ((mods & 0xF0) == 0) {
        return mods;
    }
    if ((mods & 0x0F) == 0) {
        return 0x10 | (mods >> 4);
    }
    return 0; /* QMK's 5-bit wrapper cannot mix left- and right-side modifiers. */
}

static uint8_t qmk_mod_mask_to_zmk(uint8_t mods) {
    uint8_t bits = mods & 0x0F;
    if (bits == 0 || (mods & ~0x1F) != 0) {
        return 0;
    }
    return (mods & 0x10) ? (bits << 4) : bits;
}

static uint16_t mouse_button_to_qmk(uint32_t buttons) {
    for (uint8_t index = 0; index < 5; index++) {
        if (buttons == (1U << index)) {
            return QMK_KC_BTN1 + index;
        }
    }
    return 0;
}

struct via_consumer_keycode {
    uint16_t qmk;
    uint32_t zmk;
};

static const struct via_consumer_keycode via_consumer_keycodes[] = {
    {0x00A8, C_MUTE},       {0x00A9, C_VOL_UP},       {0x00AA, C_VOL_DN},
    {0x00AB, C_NEXT},       {0x00AC, C_PREV},         {0x00AD, C_STOP},
    {0x00AE, C_PLAY_PAUSE}, {0x00B0, C_EJECT},        {0x00BB, C_FAST_FORWARD},
    {0x00BC, C_REWIND},     {0x00BD, C_BRIGHTNESS_INC}, {0x00BE, C_BRIGHTNESS_DEC},
};

static uint16_t consumer_usage_to_qmk(uint32_t usage) {
    for (size_t i = 0; i < ARRAY_SIZE(via_consumer_keycodes); i++) {
        if (via_consumer_keycodes[i].zmk == usage) {
            return via_consumer_keycodes[i].qmk;
        }
    }
    return 0;
}

static uint32_t qmk_to_consumer_usage(uint16_t keycode) {
    for (size_t i = 0; i < ARRAY_SIZE(via_consumer_keycodes); i++) {
        if (via_consumer_keycodes[i].qmk == keycode) {
            return via_consumer_keycodes[i].zmk;
        }
    }
    return 0;
}

__weak uint16_t zmk_via_custom_binding_to_keycode(const struct zmk_behavior_binding *binding) {
    ARG_UNUSED(binding);
    return 0;
}

__weak int zmk_via_custom_keycode_to_binding(uint16_t keycode,
                                             struct zmk_behavior_binding *binding) {
    ARG_UNUSED(keycode);
    ARG_UNUSED(binding);
    return -ENOTSUP;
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

    if (behavior_matches(binding->behavior_dev, via_trans_behavior)) {
        return 0x0001;
    }

    if (behavior_matches(binding->behavior_dev, via_kp_behavior)) {
        uint32_t usage = binding->param1;
        if (ZMK_HID_USAGE_PAGE(usage) == HID_USAGE_KEY) {
            uint16_t id = ZMK_HID_USAGE_ID(usage);
            uint8_t mods = zmk_mod_mask_to_qmk((uint8_t)(usage >> 24));
            return mods ? ((uint16_t)mods << 8) | id : id;
        }
        uint16_t consumer = consumer_usage_to_qmk(usage);
        if (consumer != 0) {
            return consumer;
        }
    }

#if DT_NODE_EXISTS(DT_NODELABEL(mt))
    if (behavior_matches(binding->behavior_dev, via_mt_behavior)) {
        uint8_t mod = zmk_modifier_to_qmk(binding->param1);
        if (mod && ZMK_HID_USAGE_PAGE(binding->param2) == HID_USAGE_KEY) {
            return QK_MOD_TAP | ((uint16_t)mod << 8) | ZMK_HID_USAGE_ID(binding->param2);
        }
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(lt))
    if (behavior_matches(binding->behavior_dev, via_lt_behavior) && binding->param1 < 16 &&
        ZMK_HID_USAGE_PAGE(binding->param2) == HID_USAGE_KEY) {
        return QK_LAYER_TAP | ((uint16_t)binding->param1 << 8) |
               ZMK_HID_USAGE_ID(binding->param2);
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(mo))
    if (behavior_matches(binding->behavior_dev, via_mo_behavior) && binding->param1 < 32) {
        return QK_MOMENTARY + binding->param1;
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(to))
    if (behavior_matches(binding->behavior_dev, via_to_behavior) && binding->param1 < 32) {
        return QK_TO + binding->param1;
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(tog))
    if (behavior_matches(binding->behavior_dev, via_tog_behavior) && binding->param1 < 32) {
        return QK_TOGGLE_LAYER + binding->param1;
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(sl))
    if (behavior_matches(binding->behavior_dev, via_sl_behavior) && binding->param1 < 32) {
        return QK_ONE_SHOT_LAYER + binding->param1;
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(sk))
    if (behavior_matches(binding->behavior_dev, via_sk_behavior)) {
        uint8_t mod = zmk_modifier_to_qmk(binding->param1);
        if (mod) {
            return QK_ONE_SHOT_MOD + mod;
        }
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(mkp))
    if (behavior_matches(binding->behavior_dev, via_mkp_behavior)) {
        return mouse_button_to_qmk(binding->param1);
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(mmv))
    if (behavior_matches(binding->behavior_dev, via_mmv_behavior)) {
        switch (binding->param1) {
        case MOVE_UP:
            return QMK_KC_MS_UP;
        case MOVE_DOWN:
            return QMK_KC_MS_UP + 1;
        case MOVE_LEFT:
            return QMK_KC_MS_UP + 2;
        case MOVE_RIGHT:
            return QMK_KC_MS_UP + 3;
        }
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(msc))
    if (behavior_matches(binding->behavior_dev, via_msc_behavior)) {
        switch (binding->param1) {
        case SCRL_UP:
            return QMK_KC_WH_UP;
        case SCRL_DOWN:
            return QMK_KC_WH_UP + 1;
        case SCRL_LEFT:
            return QMK_KC_WH_UP + 2;
        case SCRL_RIGHT:
            return QMK_KC_WH_UP + 3;
        }
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(sys_reset))
    if (behavior_matches(binding->behavior_dev, via_reset_behavior)) {
#if VIAL_PROTOCOL_VERSION >= 6
        return QK_REBOOT;
#else
        return QK_KB + VIA_USER_SYSTEM_RESET;
#endif
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(bootloader))
    if (behavior_matches(binding->behavior_dev, via_bootloader_behavior)) {
        return QK_BOOT;
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(caps_word))
    if (behavior_matches(binding->behavior_dev, via_caps_word_behavior)) {
#if VIAL_PROTOCOL_VERSION >= 6
        return QK_CAPS_WORD_TOGGLE;
#else
        return QK_KB + VIA_USER_CAPS_WORD;
#endif
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(key_repeat))
    if (behavior_matches(binding->behavior_dev, via_key_repeat_behavior)) {
#if VIAL_PROTOCOL_VERSION >= 6
        return QK_REPEAT_KEY;
#else
        return QK_KB + VIA_USER_KEY_REPEAT;
#endif
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(out))
    if (behavior_matches(binding->behavior_dev, via_output_behavior)) {
        switch (binding->param1) {
        case OUT_TOG:
            return QK_KB + VIA_USER_OUTPUT_TOGGLE;
        case OUT_USB:
            return QK_KB + VIA_USER_OUTPUT_USB;
        case OUT_BLE:
            return QK_KB + VIA_USER_OUTPUT_BLE;
        }
    }
#endif

    uint16_t custom = zmk_via_custom_binding_to_keycode(binding);
    if (custom != 0) {
        return custom;
    }

#if DT_NODE_EXISTS(DT_NODELABEL(bt))
    if (behavior_matches(binding->behavior_dev, via_bt_behavior)) {
        if (binding->param1 == 0 && binding->param2 == 0) {
            return QK_KB + VIA_USER_BT_CLEAR;
        }
        if (binding->param1 == 3 && binding->param2 < 5) {
            return QK_KB + VIA_USER_BT_PROFILE_0 + binding->param2;
        }
        if (binding->param1 == 4 && binding->param2 == 0) {
            return QK_KB + VIA_USER_BT_CLEAR_ALL;
        }
        if (binding->param1 == 1 && binding->param2 == 0) {
            return QK_KB + VIA_USER_BT_NEXT;
        }
        if (binding->param1 == 2 && binding->param2 == 0) {
            return QK_KB + VIA_USER_BT_PREVIOUS;
        }
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(studio_unlock))
    if (behavior_matches(binding->behavior_dev, via_studio_unlock_behavior)) {
        return QK_KB + VIA_USER_STUDIO_UNLOCK;
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(tog_ls))
    if (behavior_matches(binding->behavior_dev, via_tog_ls_behavior)) {
        return QK_KB + VIA_USER_KEYBOARD_0;
    }
#endif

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

    if (keycode == 0x0001) {
        binding->behavior_dev = via_trans_behavior;
        return 0;
    }

    if (keycode > 0x00FF && keycode < 0x2000) {
        uint8_t mods = qmk_mod_mask_to_zmk(keycode >> 8);
        if (!mods) {
            return -ENOTSUP;
        }
        binding->behavior_dev = via_kp_behavior;
        binding->param1 = ((uint32_t)mods << 24) |
                          ZMK_HID_USAGE(HID_USAGE_KEY, (keycode & 0xFF));
        return 0;
    }

    if (keycode >= QK_MOD_TAP && keycode < QK_MOD_TAP + 0x2000) {
#if DT_NODE_EXISTS(DT_NODELABEL(mt))
        uint32_t mod = qmk_modifier_to_zmk((keycode >> 8) & 0x1F);
        if (!mod) {
            return -ENOTSUP;
        }
        binding->behavior_dev = via_mt_behavior;
        binding->param1 = mod;
        binding->param2 = ZMK_HID_USAGE(HID_USAGE_KEY, (keycode & 0xFF));
        return 0;
#else
        return -ENOTSUP;
#endif
    }

    if (keycode >= QK_LAYER_TAP && keycode < QK_LAYER_TAP + 0x1000) {
#if DT_NODE_EXISTS(DT_NODELABEL(lt))
        binding->behavior_dev = via_lt_behavior;
        binding->param1 = (keycode >> 8) & 0x0F;
        binding->param2 = ZMK_HID_USAGE(HID_USAGE_KEY, (keycode & 0xFF));
        return 0;
#else
        return -ENOTSUP;
#endif
    }

#if DT_NODE_EXISTS(DT_NODELABEL(to))
    if (keycode >= QK_TO && keycode < QK_TO + 32) {
        binding->behavior_dev = via_to_behavior;
        binding->param1 = keycode - QK_TO;
        return 0;
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(mo))
    if (keycode >= QK_MOMENTARY && keycode < QK_MOMENTARY + 32) {
        binding->behavior_dev = via_mo_behavior;
        binding->param1 = keycode - QK_MOMENTARY;
        return 0;
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(tog))
    if (keycode >= QK_TOGGLE_LAYER && keycode < QK_TOGGLE_LAYER + 32) {
        binding->behavior_dev = via_tog_behavior;
        binding->param1 = keycode - QK_TOGGLE_LAYER;
        return 0;
    }
#endif
#if DT_NODE_EXISTS(DT_NODELABEL(sl))
    if (keycode >= QK_ONE_SHOT_LAYER && keycode < QK_ONE_SHOT_LAYER + 32) {
        binding->behavior_dev = via_sl_behavior;
        binding->param1 = keycode - QK_ONE_SHOT_LAYER;
        return 0;
    }
#endif

    if (keycode >= QK_ONE_SHOT_MOD && keycode < QK_ONE_SHOT_MOD + 32) {
#if DT_NODE_EXISTS(DT_NODELABEL(sk))
        uint32_t mod = qmk_modifier_to_zmk(keycode - QK_ONE_SHOT_MOD);
        if (!mod) {
            return -ENOTSUP;
        }
        binding->behavior_dev = via_sk_behavior;
        binding->param1 = mod;
        return 0;
#else
        return -ENOTSUP;
#endif
    }

    if (keycode >= QMK_KC_BTN1 && keycode <= QMK_KC_BTN5) {
#if DT_NODE_EXISTS(DT_NODELABEL(mkp))
        binding->behavior_dev = via_mkp_behavior;
        binding->param1 = 1U << (keycode - QMK_KC_BTN1);
        return 0;
#else
        return -ENOTSUP;
#endif
    }

    if (keycode >= QMK_KC_MS_UP && keycode <= QMK_KC_MS_UP + 3) {
#if DT_NODE_EXISTS(DT_NODELABEL(mmv))
        static const uint32_t moves[] = {MOVE_UP, MOVE_DOWN, MOVE_LEFT, MOVE_RIGHT};
        binding->behavior_dev = via_mmv_behavior;
        binding->param1 = moves[keycode - QMK_KC_MS_UP];
        return 0;
#else
        return -ENOTSUP;
#endif
    }
    if (keycode >= QMK_KC_WH_UP && keycode <= QMK_KC_WH_RIGHT) {
#if DT_NODE_EXISTS(DT_NODELABEL(msc))
        static const uint32_t scrolls[] = {SCRL_UP, SCRL_DOWN, SCRL_LEFT, SCRL_RIGHT};
        binding->behavior_dev = via_msc_behavior;
        binding->param1 = scrolls[keycode - QMK_KC_WH_UP];
        return 0;
#else
        return -ENOTSUP;
#endif
    }

    if (keycode == QK_BOOT) {
#if DT_NODE_EXISTS(DT_NODELABEL(bootloader))
        binding->behavior_dev = via_bootloader_behavior;
        return 0;
#else
        return -ENOTSUP;
#endif
    }
#if VIAL_PROTOCOL_VERSION >= 6
    if (keycode == QK_REBOOT) {
#if DT_NODE_EXISTS(DT_NODELABEL(sys_reset))
        binding->behavior_dev = via_reset_behavior;
        return 0;
#else
        return -ENOTSUP;
#endif
    }
    if (keycode == QK_CAPS_WORD_TOGGLE) {
#if DT_NODE_EXISTS(DT_NODELABEL(caps_word))
        binding->behavior_dev = via_caps_word_behavior;
        return 0;
#else
        return -ENOTSUP;
#endif
    }
    if (keycode == QK_REPEAT_KEY) {
#if DT_NODE_EXISTS(DT_NODELABEL(key_repeat))
        binding->behavior_dev = via_key_repeat_behavior;
        return 0;
#else
        return -ENOTSUP;
#endif
    }
#endif

    if (keycode == QK_KB + VIA_USER_CAPS_WORD) {
#if DT_NODE_EXISTS(DT_NODELABEL(caps_word))
        binding->behavior_dev = via_caps_word_behavior;
        return 0;
#else
        return -ENOTSUP;
#endif
    }
    if (keycode == QK_KB + VIA_USER_KEY_REPEAT) {
#if DT_NODE_EXISTS(DT_NODELABEL(key_repeat))
        binding->behavior_dev = via_key_repeat_behavior;
        return 0;
#else
        return -ENOTSUP;
#endif
    }
    if (keycode >= QK_KB + VIA_USER_OUTPUT_TOGGLE &&
        keycode <= QK_KB + VIA_USER_OUTPUT_BLE) {
#if DT_NODE_EXISTS(DT_NODELABEL(out))
        static const uint32_t outputs[] = {OUT_TOG, OUT_USB, OUT_BLE};
        binding->behavior_dev = via_output_behavior;
        binding->param1 = outputs[keycode - (QK_KB + VIA_USER_OUTPUT_TOGGLE)];
        return 0;
#else
        return -ENOTSUP;
#endif
    }
    if (keycode == QK_KB + VIA_USER_SYSTEM_RESET) {
#if DT_NODE_EXISTS(DT_NODELABEL(sys_reset))
        binding->behavior_dev = via_reset_behavior;
        return 0;
#else
        return -ENOTSUP;
#endif
    }

    uint32_t consumer = qmk_to_consumer_usage(keycode);
    if (consumer != 0) {
        binding->behavior_dev = via_kp_behavior;
        binding->param1 = consumer;
        return 0;
    }

    int custom_ret = zmk_via_custom_keycode_to_binding(keycode, binding);
    if (custom_ret != -ENOTSUP) {
        return custom_ret;
    }

    if (keycode >= QK_KB + VIA_USER_BT_CLEAR &&
        keycode <= QK_KB + VIA_USER_BT_PREVIOUS) {
#if DT_NODE_EXISTS(DT_NODELABEL(bt))
        binding->behavior_dev = via_bt_behavior;
        if (keycode == QK_KB + VIA_USER_BT_CLEAR) {
            binding->param1 = 0;
        } else if (keycode <= QK_KB + VIA_USER_BT_PROFILE_4) {
            binding->param1 = 3;
            binding->param2 = keycode - (QK_KB + VIA_USER_BT_PROFILE_0);
        } else if (keycode == QK_KB + VIA_USER_BT_CLEAR_ALL) {
            binding->param1 = 4;
        } else if (keycode == QK_KB + VIA_USER_BT_NEXT) {
            binding->param1 = 1;
        } else {
            binding->param1 = 2;
        }
        return 0;
#else
        return -ENOTSUP;
#endif
    }
    if (keycode == QK_KB + VIA_USER_STUDIO_UNLOCK) {
#if DT_NODE_EXISTS(DT_NODELABEL(studio_unlock))
        binding->behavior_dev = via_studio_unlock_behavior;
        return 0;
#else
        return -ENOTSUP;
#endif
    }
    if (keycode == QK_KB + VIA_USER_KEYBOARD_0) {
#if DT_NODE_EXISTS(DT_NODELABEL(tog_ls))
        binding->behavior_dev = via_tog_ls_behavior;
        return 0;
#else
        return -ENOTSUP;
#endif
    }

    if (keycode <= 0x00FF && !(keycode >= QMK_KC_MS_UP && keycode <= QMK_KC_WH_RIGHT)) {
        binding->behavior_dev = via_kp_behavior;
        binding->param1 = ZMK_HID_USAGE(HID_USAGE_KEY, keycode);
        return 0;
    }

    return -ENOTSUP;
}

static void via_write_be16(uint8_t *dest, uint16_t value) {
    dest[0] = (uint8_t)(value >> 8);
    dest[1] = (uint8_t)(value & 0xFF);
}

static void via_write_be32(uint8_t *dest, uint32_t value) {
    dest[0] = (uint8_t)((value >> 24) & 0xFF);
    dest[1] = (uint8_t)((value >> 16) & 0xFF);
    dest[2] = (uint8_t)((value >> 8) & 0xFF);
    dest[3] = (uint8_t)(value & 0xFF);
}

static void vial_write_le32(uint8_t *dest, uint32_t value) {
    dest[0] = (uint8_t)(value & 0xFF);
    dest[1] = (uint8_t)((value >> 8) & 0xFF);
    dest[2] = (uint8_t)((value >> 16) & 0xFF);
    dest[3] = (uint8_t)((value >> 24) & 0xFF);
}

static void vial_init_unlock_state(void) {
    if (IS_ENABLED(CONFIG_ZMK_VIAL_INSECURE) || zmk_vial_unlock_combo_count == 0) {
        vial_unlocked = true;
    }
}

static void vial_handle_get_keyboard_id(uint8_t *out_report) {
    memset(out_report, 0, ZMK_VIA_REPORT_SIZE);
    vial_write_le32(&out_report[0], VIAL_PROTOCOL_VERSION);
    memcpy(&out_report[4], zmk_vial_keyboard_uid, 8);
    out_report[12] = 0x00;
}

static void vial_handle_get_size(uint8_t *out_report) {
    memset(out_report, 0, ZMK_VIA_REPORT_SIZE);
    vial_write_le32(&out_report[0], zmk_vial_keyboard_def_size);
}

static void vial_handle_get_def(const uint8_t *in_report, uint8_t *out_report) {
    memset(out_report, 0, ZMK_VIA_REPORT_SIZE);

    uint32_t page = (uint32_t)in_report[2] | ((uint32_t)in_report[3] << 8) |
                    ((uint32_t)in_report[4] << 16) | ((uint32_t)in_report[5] << 24);
    uint32_t start = (uint32_t)page * ZMK_VIA_REPORT_SIZE;
    if (start >= zmk_vial_keyboard_def_size) {
        return;
    }

    uint32_t remaining = zmk_vial_keyboard_def_size - start;
    uint32_t to_copy = remaining < ZMK_VIA_REPORT_SIZE ? remaining : ZMK_VIA_REPORT_SIZE;
    memcpy(out_report, &zmk_vial_keyboard_def[start], to_copy);
}

static void vial_handle_get_unlock_status(uint8_t *out_report) {
    memset(out_report, 0xFF, ZMK_VIA_REPORT_SIZE);

    out_report[0] = vial_unlocked ? 1 : 0;
    out_report[1] = vial_unlock_in_progress ? 1 : 0;

    for (uint8_t i = 0; i < MIN(zmk_vial_unlock_combo_count, 15); i++) {
        out_report[2 + i * 2] = zmk_vial_unlock_combo_rows[i];
        out_report[2 + i * 2 + 1] = zmk_vial_unlock_combo_cols[i];
    }
}

static void vial_handle_unlock_start(void) {
    if (vial_unlocked) {
        vial_unlock_in_progress = false;
        return;
    }

    vial_unlock_in_progress = true;
    vial_unlock_counter = VIAL_UNLOCK_COUNTER_MAX;
}

static void vial_handle_unlock_poll(uint8_t *out_report) {
    if (vial_unlock_in_progress && vial_unlock_counter > 0) {
        vial_unlock_counter--;
        if (vial_unlock_counter == 0) {
            vial_unlock_in_progress = false;
            vial_unlocked = true;
        }
    }

    memset(out_report, 0, ZMK_VIA_REPORT_SIZE);
    out_report[0] = vial_unlocked ? 1 : 0;
    out_report[1] = vial_unlock_in_progress ? 1 : 0;
    out_report[2] = vial_unlock_counter;
}

static void vial_handle_lock(void) {
    if (IS_ENABLED(CONFIG_ZMK_VIAL_INSECURE) || zmk_vial_unlock_combo_count == 0) {
        vial_unlocked = true;
        return;
    }

    vial_unlocked = false;
    vial_unlock_in_progress = false;
    vial_unlock_counter = 0;
}

static int via_buffer_offset_to_key(uint16_t offset, uint8_t *layer, uint8_t *row, uint8_t *col,
                                    bool *low_byte) {
    if (CONFIG_ZMK_VIA_MATRIX_ROWS <= 0 || CONFIG_ZMK_VIA_MATRIX_COLS <= 0) {
        return -ENOTSUP;
    }

    const uint32_t key_index = offset / 2;
    const uint32_t keys_per_layer =
        CONFIG_ZMK_VIA_MATRIX_ROWS * CONFIG_ZMK_VIA_MATRIX_COLS;
    if (key_index >= keys_per_layer * ZMK_KEYMAP_LAYERS_LEN) {
        return -EINVAL;
    }

    *layer = key_index / keys_per_layer;
    const uint32_t position_in_layer = key_index % keys_per_layer;
    *row = position_in_layer / CONFIG_ZMK_VIA_MATRIX_COLS;
    *col = position_in_layer % CONFIG_ZMK_VIA_MATRIX_COLS;
    *low_byte = (offset & 1) != 0;
    return 0;
}

static int via_get_keycode(uint8_t layer_index, uint8_t row, uint8_t col, uint16_t *keycode) {
    zmk_keymap_layer_id_t layer_id = via_layer_from_index(layer_index);
    if (layer_id == ZMK_KEYMAP_LAYER_ID_INVAL) {
        return -EINVAL;
    }

    int32_t position = via_row_col_to_position(row, col);
    if (position < 0 || position > UINT8_MAX) {
        *keycode = 0x0000;
        return 0;
    }

    const struct zmk_behavior_binding *binding =
        zmk_keymap_get_layer_binding_at_idx(layer_id, (uint8_t)position);
    if (!binding) {
        return -EINVAL;
    }

    *keycode = via_binding_to_keycode(binding);
    return 0;
}

static int via_set_keycode(uint8_t layer_index, uint8_t row, uint8_t col, uint16_t keycode) {
    zmk_keymap_layer_id_t layer_id = via_layer_from_index(layer_index);
    if (layer_id == ZMK_KEYMAP_LAYER_ID_INVAL) {
        return -EINVAL;
    }

    int32_t position = via_row_col_to_position(row, col);
    if (position < 0 || position > UINT8_MAX) {
        return keycode == 0x0000 ? 0 : -EINVAL;
    }

    struct zmk_behavior_binding binding;
    int ret = via_keycode_to_binding(keycode, &binding);
    if (ret != 0) {
        return ret;
    }

    return zmk_keymap_set_layer_binding_at_idx(layer_id, (uint8_t)position, binding);
}

static int via_get_keymap_buffer(uint16_t offset, uint8_t size, uint8_t *dest) {
    for (uint8_t i = 0; i < size; i++) {
        uint8_t layer;
        uint8_t row;
        uint8_t col;
        bool low_byte;
        int ret = via_buffer_offset_to_key(offset + i, &layer, &row, &col, &low_byte);
        if (ret != 0) {
            return ret;
        }

        uint16_t keycode;
        ret = via_get_keycode(layer, row, col, &keycode);
        if (ret != 0) {
            return ret;
        }

        dest[i] = low_byte ? (uint8_t)(keycode & 0xFF) : (uint8_t)(keycode >> 8);
    }

    return 0;
}

static int via_set_keymap_buffer(uint16_t offset, uint8_t size, const uint8_t *source) {
    uint8_t processed = 0;
    while (processed < size) {
        const uint16_t byte_offset = offset + processed;
        uint8_t layer;
        uint8_t row;
        uint8_t col;
        bool low_byte;
        int ret = via_buffer_offset_to_key(byte_offset, &layer, &row, &col, &low_byte);
        if (ret != 0) {
            return ret;
        }

        uint16_t keycode;
        ret = via_get_keycode(layer, row, col, &keycode);
        if (ret != 0) {
            return ret;
        }

        if (low_byte) {
            keycode = (keycode & 0xFF00) | source[processed++];
        } else {
            keycode = (keycode & 0x00FF) | ((uint16_t)source[processed++] << 8);
            if (processed < size) {
                keycode = (keycode & 0xFF00) | source[processed++];
            }
        }

        ret = via_set_keycode(layer, row, col, keycode);
        if (ret != 0) {
            return ret;
        }
    }

    return 0;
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

    vial_init_unlock_state();

    switch (in_report[0]) {
    case VIAL_COMMAND_PREFIX: {
        switch (in_report[1]) {
        case VIAL_GET_KEYBOARD_ID:
            vial_handle_get_keyboard_id(out_report);
            break;
        case VIAL_GET_SIZE:
            vial_handle_get_size(out_report);
            break;
        case VIAL_GET_DEF:
            vial_handle_get_def(in_report, out_report);
            break;
        case VIAL_GET_UNLOCK_STATUS:
            vial_handle_get_unlock_status(out_report);
            break;
        case VIAL_UNLOCK_START:
            vial_handle_unlock_start();
            memset(out_report, 0, ZMK_VIA_REPORT_SIZE);
            break;
        case VIAL_UNLOCK_POLL:
            vial_handle_unlock_poll(out_report);
            break;
        case VIAL_LOCK:
            vial_handle_lock();
            memset(out_report, 0, ZMK_VIA_REPORT_SIZE);
            break;
        default:
            out_report[0] = VIA_ID_UNHANDLED;
            break;
        }
        break;
    }
    case VIA_ID_GET_PROTOCOL_VERSION:
        via_write_be16(&out_report[1], VIA_PROTOCOL_VERSION);
        break;
    case VIA_ID_GET_KEYBOARD_VALUE: {
        switch (in_report[1]) {
        case VIA_KB_ID_UPTIME: {
            uint32_t uptime = k_uptime_get_32();
            via_write_be32(&out_report[2], uptime);
            break;
        }
        case VIA_KB_ID_LAYOUT_OPTIONS:
            via_write_be32(&out_report[2], 0x00000000);
            break;
        case VIA_KB_ID_SWITCH_MATRIX_STATE:
            memset(&out_report[2], 0, ZMK_VIA_REPORT_SIZE - 2);
            break;
        case VIA_KB_ID_FIRMWARE_VERSION:
            via_write_be32(&out_report[2], VIA_FIRMWARE_VERSION);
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
    case VIA_ID_DYNAMIC_KEYMAP_MACRO_GET_COUNT:
        out_report[1] = 0;
        break;
    case VIA_ID_DYNAMIC_KEYMAP_MACRO_GET_BUFFER_SIZE:
        via_write_be16(&out_report[1], 0);
        break;
    case VIA_ID_DYNAMIC_KEYMAP_GET_KEYCODE: {
        uint8_t layer_index = in_report[1];
        uint8_t row = in_report[2];
        uint8_t col = in_report[3];

        uint16_t keycode;
        if (via_get_keycode(layer_index, row, col, &keycode) != 0) {
            out_report[0] = VIA_ID_UNHANDLED;
            break;
        }

        via_write_be16(&out_report[4], keycode);
        break;
    }
    case VIA_ID_DYNAMIC_KEYMAP_SET_KEYCODE: {
        uint8_t layer_index = in_report[1];
        uint8_t row = in_report[2];
        uint8_t col = in_report[3];
        uint16_t keycode = (uint16_t)((in_report[4] << 8) | in_report[5]);
        if (via_set_keycode(layer_index, row, col, keycode) != 0) {
            out_report[0] = VIA_ID_UNHANDLED;
            break;
        }

#if IS_ENABLED(CONFIG_ZMK_VIA_AUTOSAVE)
        zmk_keymap_save_changes();
#endif
        break;
    }
    case VIA_ID_DYNAMIC_KEYMAP_GET_BUFFER: {
        uint16_t offset = (uint16_t)((in_report[1] << 8) | in_report[2]);
        uint8_t size = in_report[3];
        if (size > ZMK_VIA_REPORT_SIZE - 4 ||
            via_get_keymap_buffer(offset, size, &out_report[4]) != 0) {
            out_report[0] = VIA_ID_UNHANDLED;
        }
        break;
    }
    case VIA_ID_DYNAMIC_KEYMAP_SET_BUFFER: {
        uint16_t offset = (uint16_t)((in_report[1] << 8) | in_report[2]);
        uint8_t size = in_report[3];
        if (size > ZMK_VIA_REPORT_SIZE - 4 ||
            via_set_keymap_buffer(offset, size, &in_report[4]) != 0) {
            out_report[0] = VIA_ID_UNHANDLED;
            break;
        }
#if IS_ENABLED(CONFIG_ZMK_VIA_AUTOSAVE)
        zmk_keymap_save_changes();
#endif
        break;
    }
    case VIA_ID_DYNAMIC_KEYMAP_RESET:
    case VIA_ID_EEPROM_RESET:
        zmk_keymap_reset_settings();
        break;
    default:
        out_report[0] = VIA_ID_UNHANDLED;
        break;
    }

    return 0;
}
