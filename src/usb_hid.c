#include <string.h>

#include <zephyr/device.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <zephyr/usb/class/hid.h>
#include <zephyr/usb/class/usb_hid.h>

#include <zmk/usb.h>
#include <zmk/hid.h>
#include <zmk/via.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

BUILD_ASSERT(CONFIG_HID_INTERRUPT_EP_MPS >= CONFIG_ZMK_VIA_REPORT_SIZE,
             "CONFIG_HID_INTERRUPT_EP_MPS must fit a complete VIA HID report");

static const struct device *via_hid_dev;

static K_SEM_DEFINE(hid_sem, 1, 1);

static void in_ready_cb(const struct device *dev) { k_sem_give(&hid_sem); }

#define HID_GET_REPORT_TYPE_MASK 0xff00
#define HID_REPORT_TYPE_OUTPUT 0x200
#define HID_REPORT_TYPE_FEATURE 0x300

#define HID_USAGE_PAGE16(page, page2)                                                              \
    HID_ITEM(HID_ITEM_TAG_USAGE_PAGE, HID_ITEM_TYPE_GLOBAL, 2), page, page2
#define HID_USAGE_PAGE16_SINGLE(a) HID_USAGE_PAGE16((a & 0xFF), ((a >> 8) & 0xFF))

static const uint8_t via_hid_report_desc[] = {
    HID_USAGE_PAGE16_SINGLE(CONFIG_ZMK_VIA_HID_USAGE_PAGE),
    HID_USAGE(CONFIG_ZMK_VIA_HID_USAGE),
    HID_COLLECTION(0x01),

    HID_LOGICAL_MIN8(0x00),
    HID_LOGICAL_MAX16(0xFF, 0x00),
    HID_REPORT_SIZE(0x08),
    HID_REPORT_COUNT(CONFIG_ZMK_VIA_REPORT_SIZE),

    HID_USAGE(0x01),
    HID_INPUT(ZMK_HID_MAIN_VAL_DATA | ZMK_HID_MAIN_VAL_VAR | ZMK_HID_MAIN_VAL_ABS),

    HID_USAGE(0x02),
    HID_OUTPUT(ZMK_HID_MAIN_VAL_DATA | ZMK_HID_MAIN_VAL_VAR | ZMK_HID_MAIN_VAL_ABS |
               ZMK_HID_MAIN_VAL_NON_VOL),

    HID_END_COLLECTION,
};

struct via_report_msg {
    uint8_t data[CONFIG_ZMK_VIA_REPORT_SIZE];
    uint8_t len;
};

K_MSGQ_DEFINE(via_report_msgq, sizeof(struct via_report_msg),
              CONFIG_ZMK_VIA_REPORT_QUEUE_SIZE, 4);

static struct k_work via_work;

static int via_queue_report(const uint8_t *data, size_t len) {
    if (!data || len != CONFIG_ZMK_VIA_REPORT_SIZE) {
        return -EINVAL;
    }

    struct via_report_msg msg = {.len = (uint8_t)len};
    memcpy(msg.data, data, len);

    if (k_msgq_put(&via_report_msgq, &msg, K_NO_WAIT) != 0) {
        LOG_WRN("VIA HID: Report queue full");
        return -ENOMEM;
    }

    k_work_submit(&via_work);
    return 0;
}

static void out_ready_cb(const struct device *dev) {
    uint8_t data[CONFIG_ZMK_VIA_REPORT_SIZE];
    uint32_t bytes_read = 0;
    int ret = hid_int_ep_read(dev, data, sizeof(data), &bytes_read);
    if (ret != 0) {
        LOG_WRN("VIA HID: Failed to read OUT report (%d)", ret);
        return;
    }

    if (via_queue_report(data, bytes_read) != 0) {
        LOG_WRN("VIA HID: Invalid OUT report size %u", bytes_read);
    }
}

static int get_report_cb(const struct device *dev, struct usb_setup_packet *setup, int32_t *len,
                         uint8_t **data) {
    return -ENOTSUP;
}

static int set_report_cb(const struct device *dev, struct usb_setup_packet *setup, int32_t *len,
                         uint8_t **data) {
    uint16_t report_type = setup->wValue & HID_GET_REPORT_TYPE_MASK;
    if (report_type != HID_REPORT_TYPE_OUTPUT && report_type != HID_REPORT_TYPE_FEATURE) {
        LOG_WRN("VIA HID: Unsupported report type %u", report_type >> 8);
        return -ENOTSUP;
    }

    if (*len != CONFIG_ZMK_VIA_REPORT_SIZE) {
        LOG_WRN("VIA HID: Invalid report size %d", *len);
        return -EINVAL;
    }

    return via_queue_report(*data, *len);
}

static const struct hid_ops ops = {
    .int_in_ready = in_ready_cb,
    .int_out_ready = out_ready_cb,
    .get_report = get_report_cb,
    .set_report = set_report_cb,
};

static void via_send_report(const uint8_t *report, uint8_t len) {
    if (k_sem_take(&hid_sem, K_MSEC(30)) != 0) {
        LOG_WRN("VIA HID: Timed out waiting for IN endpoint");
        return;
    }

    int err = hid_int_ep_write(via_hid_dev, report, len, NULL);
    if (err) {
        k_sem_give(&hid_sem);
        LOG_WRN("VIA HID: Failed to send report (%d)", err);
    }
}

static void via_process_work(struct k_work *work) {
    struct via_report_msg msg;

    while (k_msgq_get(&via_report_msgq, &msg, K_NO_WAIT) == 0) {
        uint8_t response[CONFIG_ZMK_VIA_REPORT_SIZE];
        if (zmk_via_process_report(msg.data, msg.len, response, sizeof(response)) == 0) {
            via_send_report(response, CONFIG_ZMK_VIA_REPORT_SIZE);
        }
    }
}

static int via_hid_init(void) {
    via_hid_dev = device_get_binding(CONFIG_ZMK_VIA_HID_DEVICE);
    if (via_hid_dev == NULL) {
        LOG_ERR("VIA HID: Unable to locate HID device %s", CONFIG_ZMK_VIA_HID_DEVICE);
        return -EINVAL;
    }

    k_work_init(&via_work, via_process_work);

    usb_hid_register_device(via_hid_dev, via_hid_report_desc, sizeof(via_hid_report_desc), &ops);
    usb_hid_init(via_hid_dev);

    return 0;
}

SYS_INIT(via_hid_init, APPLICATION, CONFIG_APPLICATION_INIT_PRIORITY);
