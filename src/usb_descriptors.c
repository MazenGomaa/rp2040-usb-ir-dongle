// USB descriptors: one vendor-specific interface with a bulk OUT / bulk IN pair
// on the same endpoint number (0x01 / 0x81). The app scans each interface for
// exactly that: a bulk OUT and a bulk IN sharing an endpoint number.
// No CDC or other interfaces, so the app cannot pick the wrong pair.

#include <string.h>

#include "config.h"
#include "pico/unique_id.h"
#include "tusb.h"

enum { ITF_NUM_VENDOR = 0, ITF_NUM_TOTAL };

#define EPNUM_VENDOR_OUT 0x01
#define EPNUM_VENDOR_IN 0x81

enum { STRID_LANGID = 0, STRID_MANUFACTURER, STRID_PRODUCT, STRID_SERIAL, STRID_VENDOR_ITF };

static const tusb_desc_device_t desc_device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = 0x00,  // class defined per interface
    .bDeviceSubClass = 0x00,
    .bDeviceProtocol = 0x00,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USB_VID,
    .idProduct = USB_PID,
    .bcdDevice = 0x0100,
    .iManufacturer = STRID_MANUFACTURER,
    .iProduct = STRID_PRODUCT,
    .iSerialNumber = STRID_SERIAL,
    .bNumConfigurations = 1,
};

uint8_t const *tud_descriptor_device_cb(void) {
    return (uint8_t const *)&desc_device;
}

#define CONFIG_TOTAL_LEN (TUD_CONFIG_DESC_LEN + TUD_VENDOR_DESC_LEN)

static const uint8_t desc_configuration[] = {
    // config number, interface count, string index, total length, attributes, power in mA
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN, 0x00, 250),
    // interface number, string index, EP OUT, EP IN, EP size
    TUD_VENDOR_DESCRIPTOR(ITF_NUM_VENDOR, STRID_VENDOR_ITF, EPNUM_VENDOR_OUT, EPNUM_VENDOR_IN, 64),
};

uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
    (void)index;
    return desc_configuration;
}

static uint16_t desc_str[33];

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void)langid;
    char serial[2 * PICO_UNIQUE_BOARD_ID_SIZE_BYTES + 1];
    const char *str;
    uint8_t chr_count;

    switch (index) {
        case STRID_LANGID:
            desc_str[1] = 0x0409;  // English (US)
            chr_count = 1;
            desc_str[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * chr_count + 2));
            return desc_str;
        case STRID_MANUFACTURER:
            str = USB_MANUFACTURER;
            break;
        case STRID_PRODUCT:
            str = USB_PRODUCT;
            break;
        case STRID_SERIAL:
            pico_get_unique_board_id_string(serial, sizeof(serial));
            str = serial;
            break;
        case STRID_VENDOR_ITF:
            str = "IR Transmitter";
            break;
        default:
            return NULL;
    }

    chr_count = (uint8_t)strlen(str);
    if (chr_count > 32) chr_count = 32;
    for (uint8_t i = 0; i < chr_count; i++) desc_str[1 + i] = (uint16_t)str[i];
    desc_str[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2 * chr_count + 2));
    return desc_str;
}
