#include <stdint.h>

#include <zephyr/autoconf.h>

/* Zephyr's weak default derives the serial number from the hardware ID. */
uint8_t *usb_update_sn_string_descriptor(void) {
    static uint8_t serial_number[] = CONFIG_USB_DEVICE_SN;

    return serial_number;
}
