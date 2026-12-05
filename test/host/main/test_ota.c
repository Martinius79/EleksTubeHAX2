// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the firmware image check (components/ota/ota_image.c).

#include <string.h>

#include "ota.h"
#include "test_groups.h"
#include "unity.h"

/** A minimal app image start: header (mode, speed/size, chip) and app descriptor. */
static void make_image(uint8_t *buf, uint8_t mode, uint8_t speed_size, uint16_t chip,
                       const char *project, const char *version)
{
    memset(buf, 0, OTA_HEADER_BYTES);
    buf[0] = 0xE9;
    buf[1] = 5;
    buf[2] = mode;
    buf[3] = speed_size;
    buf[12] = (uint8_t)chip;
    buf[13] = (uint8_t)(chip >> 8);
    const uint8_t magic[] = {0x32, 0x54, 0xCD, 0xAB};
    memcpy(buf + 32, magic, 4);
    strncpy((char *)buf + 48, version, 32);
    strncpy((char *)buf + 80, project, 32);
}

static void test_parse_header(void)
{
    uint8_t img[OTA_HEADER_BYTES];
    ota_image_info_t info;
    make_image(img, 2, 0x40, 0, "elekstubehax2", "v1.2-3-gabc");
    TEST_ASSERT_EQUAL(ESP_OK, ota_parse_header(img, sizeof(img), &info));
    TEST_ASSERT_EQUAL_STRING("elekstubehax2", info.project);
    TEST_ASSERT_EQUAL_STRING("v1.2-3-gabc", info.version);
    TEST_ASSERT_EQUAL(0, info.chip_id);
    TEST_ASSERT_EQUAL(2, info.spi_mode);
    TEST_ASSERT_EQUAL_HEX8(0x40, info.spi_speed_size);
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_SIZE, ota_parse_header(img, OTA_HEADER_BYTES - 1, &info));
    img[0] = 0;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, ota_parse_header(img, sizeof(img), &info));
    make_image(img, 2, 0x40, 0, "x", "y");
    img[32] = 0; // no app descriptor
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_ARG, ota_parse_header(img, sizeof(img), &info));
}

static void test_full_length_strings_are_terminated(void)
{
    uint8_t img[OTA_HEADER_BYTES];
    ota_image_info_t info;
    make_image(img, 2, 0x40, 0, "", "");
    memset(img + 48, 'v', 32); // version without NUL
    memset(img + 80, 'p', 32);
    TEST_ASSERT_EQUAL(ESP_OK, ota_parse_header(img, sizeof(img), &info));
    TEST_ASSERT_EQUAL(32, strlen(info.version));
    TEST_ASSERT_EQUAL(32, strlen(info.project));
}

static void test_compatible(void)
{
    uint8_t a[OTA_HEADER_BYTES], b[OTA_HEADER_BYTES];
    ota_image_info_t run, img;
    char msg[64];
    make_image(a, 2, 0x30, 0, "elekstubehax2", "old");
    ota_parse_header(a, sizeof(a), &run);

    make_image(b, 2, 0x30, 0, "elekstubehax2", "new");
    ota_parse_header(b, sizeof(b), &img);
    TEST_ASSERT_TRUE(ota_compatible(&img, &run, msg, sizeof(msg)));

    make_image(b, 2, 0x30, 0, "other", "new");
    ota_parse_header(b, sizeof(b), &img);
    TEST_ASSERT_FALSE(ota_compatible(&img, &run, msg, sizeof(msg)));
    TEST_ASSERT_EQUAL_STRING("not an EleksTubeHAX2 firmware", msg);

    make_image(b, 2, 0x30, 9, "elekstubehax2", "new"); // ESP32-S3
    ota_parse_header(b, sizeof(b), &img);
    TEST_ASSERT_FALSE(ota_compatible(&img, &run, msg, sizeof(msg)));
    TEST_ASSERT_EQUAL_STRING("built for another chip", msg);

    make_image(b, 0, 0x30, 0, "elekstubehax2", "new"); // QIO instead of DIO
    ota_parse_header(b, sizeof(b), &img);
    TEST_ASSERT_FALSE(ota_compatible(&img, &run, msg, sizeof(msg)));
    make_image(b, 2, 0x20, 0, "elekstubehax2", "new"); // 4 MB instead of 8 MB
    ota_parse_header(b, sizeof(b), &img);
    TEST_ASSERT_FALSE(ota_compatible(&img, &run, msg, sizeof(msg)));
    TEST_ASSERT_EQUAL_STRING("built for another flash variant (size, mode or speed)", msg);
}

void run_ota_tests(void)
{
    RUN_TEST(test_parse_header);
    RUN_TEST(test_full_length_strings_are_terminated);
    RUN_TEST(test_compatible);
}
