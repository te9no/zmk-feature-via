# zmk-feature-via

VIA-compatible Raw HID module for ZMK. This provides a USB HID interface to read/write keymaps at runtime by mapping VIA keycodes to ZMK `&kp` bindings.

## Status
- Implements a minimal subset of the VIA protocol needed for basic keymap editing.
- Only simple keycodes (`0x0000` or `0x0001`–`0x00FF`) are supported and mapped to `&none` / `&kp`.
- Other VIA features (macros, encoders, layout options, Vial extensions) are currently unimplemented.

## Enable
Add to your `prj.conf` (or keyboard `.conf`):

```
CONFIG_ZMK_FEATURE_VIA=y
```

Optional overrides:
```
CONFIG_ZMK_VIA_HID_USAGE_PAGE=0xFF60
CONFIG_ZMK_VIA_HID_USAGE=0x61
CONFIG_ZMK_VIA_REPORT_SIZE=32
CONFIG_ZMK_VIA_HID_DEVICE="HID_1"
CONFIG_ZMK_VIA_PROTOCOL_VERSION=0x000C
CONFIG_ZMK_VIA_FIRMWARE_VERSION=0x00000000
CONFIG_ZMK_VIA_AUTOSAVE=y
```

## Notes
- This module selects `SETTINGS` and `ZMK_KEYMAP_SETTINGS_STORAGE` to persist changes. If autosave is disabled, changes will be lost on reboot.
- The VIA HID endpoint uses a second HID interface (`HID_1`). Ensure your board/USB setup supports `CONFIG_USB_HID_DEVICE_COUNT=2`.
- For keys that are not `&kp` or `&none`, VIA will show `KC_NO`.

## Next steps (Vial)
For Vial support, implement additional command handlers (custom values, encoders, macros) and expand the keycode translation layer beyond basic HID keycodes.
