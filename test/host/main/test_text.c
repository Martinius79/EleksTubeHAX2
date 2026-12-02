// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the stroke font (components/text/text_font.c).

#include <stdlib.h>
#include <string.h>

#include "test_groups.h"
#include "text.h"
#include "unity.h"

#define W 60
#define H 90

static const text_style_t STYLE = {.w = W, .h = H, .stroke = 8, .fg = 0xFFFF, .bg = 0x0000};

static uint16_t px(const uint8_t *img, int x, int y)
{
    const uint8_t *p = img + ((size_t)y * W + x) * 2;
    return (uint16_t)(p[0] << 8 | p[1]);
}

static uint8_t *render(char c)
{
    uint8_t *img = malloc((size_t)W * H * 2);
    TEST_ASSERT_NOT_NULL(img);
    text_render_rows(c, &STYLE, 0, H, img);
    return img;
}

static int lit(const uint8_t *img)
{
    int n = 0;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            n += px(img, x, y) == 0xFFFF;
        }
    }
    return n;
}

static void test_charset_for_the_menu(void)
{
    const char *need = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:-+./<>? ";
    for (const char *c = need; *c; c++) {
        const char msg[2] = {*c, 0};
        TEST_ASSERT_TRUE_MESSAGE(text_has_glyph(*c), msg);
    }
    TEST_ASSERT_TRUE(text_has_glyph('a')); // lower case maps to upper case
    TEST_ASSERT_FALSE(text_has_glyph('#'));
}

static void test_every_glyph_is_drawn_inside_the_cell(void)
{
    const char *all = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:-+./<>?";
    for (const char *c = all; *c; c++) {
        const char msg[2] = {*c, 0};
        uint8_t *img = render(*c);
        TEST_ASSERT_GREATER_THAN_MESSAGE(20, lit(img), msg); // '.' is the smallest
        for (int y = 0; y < H; y++) { // caps stay inside: the outermost pixels are not full
            TEST_ASSERT_NOT_EQUAL_MESSAGE(0xFFFF, px(img, 0, y), msg);
            TEST_ASSERT_NOT_EQUAL_MESSAGE(0xFFFF, px(img, W - 1, y), msg);
        }
        free(img);
    }
}

static void test_shapes(void)
{
    uint8_t *i = render('I'), *space = render(' '), *dash = render('-');
    TEST_ASSERT_EQUAL_HEX16(0xFFFF, px(i, W / 2, H / 2)); // vertical bar in the middle
    TEST_ASSERT_EQUAL_HEX16(0x0000, px(i, 8, H / 2));
    TEST_ASSERT_EQUAL(0, lit(space));
    TEST_ASSERT_EQUAL_HEX16(0xFFFF, px(dash, W / 2, H / 2));
    TEST_ASSERT_EQUAL_HEX16(0x0000, px(dash, W / 2, 10));
    free(i);
    free(space);
    free(dash);
}

static void test_unknown_shows_question_mark_and_row_slices_match(void)
{
    uint8_t *q = render('?'), *hash = render('#');
    TEST_ASSERT_EQUAL_MEMORY(q, hash, (size_t)W * H * 2);
    uint8_t slice[W * 2 * 7];
    text_render_rows('?', &STYLE, 40, 7, slice); // the same rows as part of the full glyph
    TEST_ASSERT_EQUAL_MEMORY(q + (size_t)40 * W * 2, slice, sizeof(slice));
    free(q);
    free(hash);
}

static void test_anti_aliased_edges(void)
{
    uint8_t *img = render('O');
    bool partial = false;
    for (int x = 0; x < W && !partial; x++) {
        uint16_t c = px(img, x, H / 2);
        partial = c != 0 && c != 0xFFFF;
    }
    TEST_ASSERT_TRUE(partial);
    free(img);
}

void run_text_tests(void)
{
    RUN_TEST(test_charset_for_the_menu);
    RUN_TEST(test_every_glyph_is_drawn_inside_the_cell);
    RUN_TEST(test_shapes);
    RUN_TEST(test_unknown_shows_question_mark_and_row_slices_match);
    RUN_TEST(test_anti_aliased_edges);
}
