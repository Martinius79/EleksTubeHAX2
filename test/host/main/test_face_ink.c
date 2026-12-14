// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for components/faceview: main colour of the digits of a face.

#include <stdlib.h>

#include "etf.h"
#include "face_ink.h"
#include "faces.h"
#include "test_groups.h"
#include "unity.h"

static void add(face_ink_t *ink, uint16_t color, int n)
{
    const uint8_t px[2] = {(uint8_t)(color >> 8), (uint8_t)color};
    for (int i = 0; i < n; i++) {
        face_ink_add(ink, px, 1);
    }
}

static void test_ink_on_dark_and_light_background(void)
{
    face_ink_t ink = {0};
    add(&ink, 0x0000, 900);
    add(&ink, 0x3000, 200); // a dim glow does not count
    add(&ink, 0xF800, 100);
    add(&ink, 0xFFFF, 2); // nor do a few stray pixels alone
    uint16_t c = face_ink_color(&ink);
    TEST_ASSERT_GREATER_THAN(28, c >> 11);
    TEST_ASSERT_LESS_THAN(6, c >> 5 & 63);

    face_ink_t light = {0};
    add(&light, 0xFFFF, 900);
    add(&light, 0x0010, 100);
    TEST_ASSERT_EQUAL_HEX16(0x0010, face_ink_color(&light));
}

static void test_ink_without_contrast_is_white(void)
{
    face_ink_t ink = {0};
    TEST_ASSERT_EQUAL_HEX16(0xFFFF, face_ink_color(&ink));
    add(&ink, 0x1234, 100);
    TEST_ASSERT_EQUAL_HEX16(0xFFFF, face_ink_color(&ink));
}

static void test_ink_of_the_fallback_faces(void)
{
    for (size_t i = 0; i < faces_fallback_count(); i++) {
        const faces_builtin_t *f = faces_fallback_at(i);
        etf_source_t src;
        etf_face_t face;
        etf_source_from_memory(&src, f->data, (uint32_t)f->size);
        TEST_ASSERT_EQUAL(ESP_OK, etf_open(&face, &src));
        const etf_glyph_t *g = etf_find(&face, '8');
        size_t size = etf_dec_work_size(g);
        void *work = malloc(size);
        uint8_t *row = malloc((size_t)g->w * 2);
        etf_dec_t dec;
        TEST_ASSERT_EQUAL(ESP_OK, etf_dec_begin(&dec, &face, g, work, size));
        face_ink_t ink = {0};
        const uint8_t bg[2] = {(uint8_t)(g->bg_color >> 8), (uint8_t)g->bg_color};
        face_ink_add(&ink, bg, 1);
        for (int y = 0; y < g->h; y++) {
            TEST_ASSERT_EQUAL(ESP_OK, etf_dec_row(&dec, row));
            face_ink_add(&ink, row, g->w);
        }
        uint16_t c = face_ink_color(&ink);
        TEST_ASSERT_GREATER_THAN(60, (c >> 11) + (c >> 5 & 63) + (c & 31)); // bright on black
        free(row);
        free(work);
        etf_close(&face);
    }
}

void run_face_ink_tests(void)
{
    RUN_TEST(test_ink_on_dark_and_light_background);
    RUN_TEST(test_ink_without_contrast_is_white);
    RUN_TEST(test_ink_of_the_fallback_faces);
}
