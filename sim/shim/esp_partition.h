// SPDX-License-Identifier: LGPL-2.1-or-later
#pragma once
/* esp_partition_find_first / esp_partition_read for the host (devinfo.c): app/partitions.csv's table, fixed (nvs 24 KB, factory 0xBF0000, fonts 4 MB); the factory partition holds
 * a one-segment image with its hash appended whose length comes to 6 MB (6,291,456 B). Every other read fails. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "esp_app_format.h"
#include "esp_err.h"
typedef enum { ESP_PARTITION_TYPE_APP = 0x00, ESP_PARTITION_TYPE_DATA = 0x01 } esp_partition_type_t;
typedef enum { ESP_PARTITION_SUBTYPE_APP_FACTORY = 0x00, ESP_PARTITION_SUBTYPE_DATA_NVS = 0x02, ESP_PARTITION_SUBTYPE_ANY = 0xff } esp_partition_subtype_t;
typedef struct { esp_partition_type_t type; int subtype; uint32_t address, size; const char *label; } esp_partition_t;
static inline const esp_partition_t *esp_partition_find_first(esp_partition_type_t t, esp_partition_subtype_t st, const char *label)
{
    static const esp_partition_t P[] = {
        { ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, 0x9000, 0x6000, "nvs" },
        { ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, 0x10000, 0xBF0000, "factory" },
        { ESP_PARTITION_TYPE_DATA, 0x40, 0xC00000, 4u << 20, "fonts" },
    };
    for (size_t i = 0; i < sizeof P / sizeof P[0]; i++)
        if (P[i].type == t && (st == ESP_PARTITION_SUBTYPE_ANY || P[i].subtype == (int)st) && (!label || !strcmp(label, P[i].label))) return &P[i];
    return NULL;
}
static inline esp_err_t esp_partition_read(const esp_partition_t *p, size_t off, void *dst, size_t n)
{
    if (p->type != ESP_PARTITION_TYPE_APP) return ESP_FAIL;
    if (off == 0 && n == sizeof(esp_image_header_t)) {
        esp_image_header_t h;
        memset(&h, 0, sizeof h);
        h.magic = ESP_IMAGE_HEADER_MAGIC; h.segment_count = 1; h.hash_appended = 1;
        memcpy(dst, &h, sizeof h);
        return ESP_OK;
    }
    if (off == sizeof(esp_image_header_t) && n == sizeof(esp_image_segment_header_t)) {
        const esp_image_segment_header_t sh = { 0x42000020, (6u << 20) - 24 - 8 - 48 };   /* 24 + 8 + data, + the checksum byte padded to 16, + 32 = 6 MB */
        memcpy(dst, &sh, sizeof sh);
        return ESP_OK;
    }
    return ESP_FAIL;
}
