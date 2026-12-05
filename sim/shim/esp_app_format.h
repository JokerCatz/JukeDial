// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/* The image header types for the host (devinfo.c reads the running image's length from them; esp_partition.h's fake factory partition serves one). Layout as IDF's. */
#include <stdint.h>
#define ESP_IMAGE_HEADER_MAGIC 0xE9
#define ESP_IMAGE_MAX_SEGMENTS 16
typedef struct __attribute__((packed)) {
    uint8_t magic, segment_count, spi_mode, spi_speed_size;
    uint32_t entry_addr;
    uint8_t wp_pin, spi_pin_drv[3];
    uint16_t chip_id;
    uint8_t min_chip_rev;
    uint16_t min_chip_rev_full, max_chip_rev_full;
    uint8_t reserved[4];
    uint8_t hash_appended;
} esp_image_header_t;
typedef struct { uint32_t load_addr, data_len; } esp_image_segment_header_t;
_Static_assert(sizeof(esp_image_header_t) == 24, "IDF's header is 24 bytes");
