# zmk-feature-via

VIA-compatible Raw HID module for ZMK. This provides a USB HID interface to read/write keymaps at runtime by mapping VIA keycodes to ZMK `&kp` bindings.

## Status
- Implements a minimal subset of the VIA protocol needed for basic keymap editing.
- Implements the core Vial protocol handshake (`vial_get_keyboard_id`, `vial_get_size`,
  `vial_get_def`) and unlock commands.
- Only simple keycodes (`0x0000` or `0x0001`–`0x00FF`) are supported and mapped to `&none` / `&kp`.
- Other VIA/Vial features (macros, encoders, layout options, QMK settings, dynamic entries)
  are currently unimplemented.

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
CONFIG_ZMK_VIAL_PROTOCOL_VERSION=0x00000006
CONFIG_ZMK_VIAL_KEYBOARD_UID=0x0011223344556677
CONFIG_ZMK_VIAL_KEYBOARD_DEF_SIZE=0
CONFIG_ZMK_VIAL_INSECURE=n
```

## Notes
- This module selects `SETTINGS` and `ZMK_KEYMAP_SETTINGS_STORAGE` to persist changes. If autosave is disabled, changes will be lost on reboot.
- The VIA HID endpoint uses a second HID interface (`HID_1`). Ensure your board/USB setup supports `CONFIG_USB_HID_DEVICE_COUNT=2`.
- For keys that are not `&kp` or `&none`, VIA will show `KC_NO`.
- Vial unlock is handled in firmware without checking physical keypresses yet; enable
  `CONFIG_ZMK_VIAL_INSECURE` or provide your own unlock logic if you need stricter security.

## Vial definition data
Vial requires the keyboard definition data to be served by firmware. This module exposes weak
symbols you can override in your keymap or keyboard code:

- `zmk_vial_keyboard_uid[8]` (unique ID for your keyboard)
- `zmk_vial_keyboard_def[]` and `zmk_vial_keyboard_def_size` (binary data from `vial.json`)
- `zmk_vial_unlock_combo_*` (optional row/col pairs)

If you do not override these, the definition size defaults to `0` and Vial will not load your
layout. A simple way to provide data is to add a small C file in your keymap that defines the
symbols with the generated Vial definition bytes.

## Next steps (Vial)
Implement additional command handlers (custom values, encoders, macros, QMK settings, dynamic
entries) and expand the keycode translation layer beyond basic HID keycodes.
