# zmk-feature-via

VIA/Vial-compatible Raw HID support for ZMK, with the base protocol needed by
[Pipette](https://github.com/darakuneko/pipette-desktop).

## Pipette compatibility

The module currently supports Pipette's initial connection and basic keymap editing flow:

- Raw HID discovery on usage page `0xFF60`, usage `0x61`
- VIA protocol version, layer count, and 28-byte bulk keymap reads
- Per-key and bulk keymap writes with optional settings persistence
- Vial keyboard UID and XZ-compressed `vial.json` transfer
- Vial unlock commands, or an always-unlocked development mode
- `KC_NO`, `KC_TRNS`, basic keyboard keys, and common consumer/media keys
- Round-trip editing for common ZMK behaviors: `&mt`, `&lt`, `&mo`, `&to`, `&tog`,
  `&sl`, modifier `&sk`, mouse buttons/movement/scrolling, `&caps_word`,
  `&key_repeat`, `&sys_reset`, and `&bootloader`
- ZMK-specific `USERxx` mappings for Bluetooth profile controls, Studio Unlock,
  Caps Word, Key Repeat, output selection, and system reset
- Weak extension hooks for keyboard-specific behaviors

Macros, encoders, lighting, QMK settings, and Vial dynamic entries are not implemented.
Pipette will show those features as unavailable. A custom behavior that has no equivalent
QMK keycode or keyboard-specific hook appears as `KC_NO`; avoid overwriting such positions.

## Add the module

Add the repository to the `projects` section of your ZMK config's `config/west.yml`:

```yaml
manifest:
  remotes:
    - name: te9no
      url-base: https://github.com/te9no
  projects:
    - name: zmk-feature-via
      remote: te9no
      revision: main
  self:
    path: config
```

Pin `revision` to a tested commit for reproducible builds.

## Configure Pipette support

Create a Vial keyboard definition as `config/vial.json`, then add the following to the
central half's `.conf` file. Replace the dimensions and UID with values for your keyboard.

```ini
CONFIG_ZMK_FEATURE_VIA=y
CONFIG_HID_INTERRUPT_EP_MPS=32

# Protocol 9 works with both the native Vial client and Pipette bulk keymap reads.
CONFIG_ZMK_VIA_PROTOCOL_VERSION=0x0009
CONFIG_ZMK_VIA_MATRIX_ROWS=5
CONFIG_ZMK_VIA_MATRIX_COLS=12

# Protocol 2 enables advanced macros; keep this below v4 until dynamic entries exist.
CONFIG_ZMK_VIAL_PROTOCOL_VERSION=0x00000002
CONFIG_ZMK_VIAL_KEYBOARD_UID=0x123456789ABCDEF0
CONFIG_ZMK_VIAL_KEYBOARD_DEF_PATH="vial.json"

# Suitable while bringing up a keyboard. See Security below before distributing firmware.
CONFIG_ZMK_VIAL_INSECURE=y

# Let the native Vial client discover the embedded definition.
CONFIG_ZMK_VIAL_NATIVE_CLIENT=y
CONFIG_USB_DEVICE_SN="vial:f64c2b3c"

# Optional: expose ZMK runtime-macro slots in Vial/Pipette.
CONFIG_ZMK_RUNTIME_MACRO=y
CONFIG_ZMK_VIAL_RUNTIME_MACROS=y
CONFIG_ZMK_VIAL_MACRO_COUNT=8
CONFIG_ZMK_VIAL_MACRO_BUFFER_SIZE=512
```

The HID interrupt endpoint must carry a complete 32-byte VIA report. Zephyr's
legacy USB HID default is 16 bytes, which truncates the second half of every
response and corrupts the embedded Vial definition. The module rejects such a
configuration at build time; set `CONFIG_HID_INTERRUPT_EP_MPS=32` as shown.

`ZMK_VIA_MATRIX_ROWS` and `ZMK_VIA_MATRIX_COLS` must exactly match the `matrix.rows` and
`matrix.cols` values in `vial.json`. Use a unique, nonzero 64-bit UID for each keyboard
design. The module minifies and XZ-compresses the JSON at build time, so no generated C file
is needed.

`ZMK_VIAL_NATIVE_CLIENT` preserves the configured USB serial number instead of Zephyr's
hardware-derived value. Native Vial uses the `vial:f64c2b3c` marker to discover keyboards
whose definition is embedded in firmware.

A minimal definition has this shape; the `layouts.keymap` array must describe the actual
physical layout and matrix positions:

```json
{
  "name": "My ZMK Keyboard",
  "vendorId": "0x2FE3",
  "productId": "0x0100",
  "matrix": { "rows": 5, "cols": 12 },
  "layouts": {
    "keymap": [
      { "x": 0, "y": 0, "matrix": [0, 0] }
    ]
  }
}
```

Keep `vendorId` and `productId` consistent with the firmware's USB VID/PID. Flash the VIA
build to the USB-connected central half, reconnect it by USB, and then open Pipette.

For the built-in ZMK-specific actions, add matching `customKeycodes` entries to `vial.json`
in this order: BT clear, BT profile 0 through 4, BT clear all, BT next, BT previous,
Studio Unlock, one keyboard-specific entry, Caps Word, Key Repeat, output toggle, USB
output, Bluetooth output, and system reset. Entries use the ordinary Vial shape, for example:

```json
"customKeycodes": [
  { "name": "ZMK_BT_CLR", "title": "Clear current Bluetooth profile", "shortName": "BT CLR" },
  { "name": "ZMK_BT_SEL_0", "title": "Select Bluetooth profile 0", "shortName": "BT 0" }
]
```

## Important integration notes

- The module reserves a second USB HID interface, `HID_1`, and sets
  `CONFIG_USB_HID_DEVICE_COUNT=2`. It conflicts with another ZMK feature that already owns
  that interface.
- Pipette/node-hid sends requests through the interrupt OUT endpoint. This module handles
  both interrupt OUT and HID control `SET_REPORT` requests.
- Keymap updates are stored with ZMK keymap settings when `CONFIG_ZMK_VIA_AUTOSAVE=y`, which
  is the default.
- Protocol 8 or newer deliberately fails the build unless matrix rows and columns are set.
  The default protocol remains 7 for non-Pipette users who only need per-key requests.
- A keyboard module can override `zmk_via_custom_binding_to_keycode()` and
  `zmk_via_custom_keycode_to_binding()` to map additional behaviors into its `USERxx` range.

## Security

`CONFIG_ZMK_VIAL_INSECURE=y` leaves editing permanently unlocked. With the default empty unlock
combo the module is also unlocked, and its placeholder combo flow does not yet verify physical
key presses. Do not treat the current unlock mechanism as access control. A keyboard-specific
implementation must add physical verification before relying on it for security.

## Advanced: provide definition bytes manually

If `CONFIG_ZMK_VIAL_KEYBOARD_DEF_PATH` is empty, keyboard code may override these weak symbols:

- `zmk_vial_keyboard_def[]`
- `zmk_vial_keyboard_def_size`
- `zmk_vial_keyboard_uid[8]`
- `zmk_vial_unlock_combo_*`

The definition must be an XZ-compressed Vial JSON document.
