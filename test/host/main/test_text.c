// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for the stroke font, layout helpers and scenes (components/text).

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
    const char *need = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:-+./<>?% ";
    for (const char *c = need; *c; c++) {
        const char msg[2] = {*c, 0};
        TEST_ASSERT_TRUE_MESSAGE(text_has_glyph(*c), msg);
    }
    TEST_ASSERT_TRUE(text_has_glyph('a')); // lower case maps to upper case
    TEST_ASSERT_FALSE(text_has_glyph('#'));
}

static void test_every_glyph_is_drawn_inside_the_cell(void)
{
    const char *all = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:-+./<>?%";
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

static void expect_wrap(const char *s, int cols, int max_lines, const char *want)
{
    char lines[4][TEXT_LINE_MAX + 1];
    int n = text_wrap(s, cols, lines, max_lines);
    char got[128] = "";
    for (int i = 0; i < n; i++) {
        strcat(got, i ? "|" : "");
        strcat(got, lines[i]);
    }
    TEST_ASSERT_EQUAL_STRING_MESSAGE(want, got, s);
}

static void test_wrap(void)
{
    expect_wrap("Clock face", 10, 3, "Clock face");
    expect_wrap("Clock face", 6, 3, "Clock|face");
    expect_wrap("neon-outline-c", 8, 3, "neon-|outline-|c");
    expect_wrap("Brightness", 6, 3, "Bright|ness"); // a word longer than a line is split
    expect_wrap("Leading zero", 7, 1, "Leading");   // cut to max_lines
    expect_wrap("  a   b ", 5, 2, "a b");
    expect_wrap("", 5, 2, "");
    expect_wrap("192.168.178.123", 9, 3, "192.168.|178.123");
}

static void test_marquee(void)
{
    char out[7];
    text_marquee("On", 6, 0, 300, out);
    TEST_ASSERT_EQUAL_STRING("  ON  ", out);
    text_marquee("Brightness", 6, 0, 300, out); // pauses at the start ...
    TEST_ASSERT_EQUAL_STRING("BRIGHT", out);
    text_marquee("Brightness", 6, 4 * 300, 300, out);
    TEST_ASSERT_EQUAL_STRING("BRIGHT", out);
    text_marquee("Brightness", 6, 5 * 300, 300, out); // ... then one character per step
    TEST_ASSERT_EQUAL_STRING("RIGHTN", out);
    text_marquee("Brightness", 6, 9 * 300, 300, out); // ... and pauses at the end
    TEST_ASSERT_EQUAL_STRING("HTNESS", out);
    text_marquee("Brightness", 6, 11 * 300, 300, out);
    TEST_ASSERT_EQUAL_STRING("HTNESS", out);
    text_marquee("Brightness", 6, 12 * 300, 300, out); // period 4 + 4 + 4 steps
    TEST_ASSERT_EQUAL_STRING("BRIGHT", out);
}

#define SW 40
#define SH 30

static uint16_t spx(const uint8_t *img, int x, int y)
{
    const uint8_t *p = img + ((size_t)y * SW + x) * 2;
    return (uint16_t)(p[0] << 8 | p[1]);
}

static void test_scene_render(void)
{
    text_scene_t sc;
    text_scene_clear(&sc, 0x0001);
    text_scene_rect(&sc, 2, 3, 4, 2, 0xF800);
    text_scene_frame(&sc, 10, 10, 10, 8, 2, 0x07E0);
    uint16_t w = text_scene_text(&sc, 24, 4, 14, 0xFFFF, "I");
    TEST_ASSERT_EQUAL(text_cell_w(14), w);
    static uint8_t img[SW * SH * 2];
    text_scene_render_rows(&sc, SW, 0, SH, img);
    TEST_ASSERT_EQUAL_HEX16(0x0001, spx(img, 0, 0)); // background
    TEST_ASSERT_EQUAL_HEX16(0xF800, spx(img, 2, 3)); // rectangle
    TEST_ASSERT_EQUAL_HEX16(0xF800, spx(img, 5, 4));
    TEST_ASSERT_EQUAL_HEX16(0x0001, spx(img, 6, 4));
    TEST_ASSERT_EQUAL_HEX16(0x07E0, spx(img, 15, 10));            // frame: top edge
    TEST_ASSERT_EQUAL_HEX16(0x07E0, spx(img, 11, 14));            // left edge
    TEST_ASSERT_EQUAL_HEX16(0x0001, spx(img, 15, 14));            // inside stays background
    TEST_ASSERT_EQUAL_HEX16(0x07E0, spx(img, 18, 14));            // right edge
    TEST_ASSERT_EQUAL_HEX16(0xFFFF, spx(img, 24 + w / 2, 4 + 7)); // the I's stem
    // rows rendered in slices give the same pixels
    static uint8_t part[SW * 5 * 2];
    text_scene_render_rows(&sc, SW, 9, 5, part);
    TEST_ASSERT_EQUAL_MEMORY(img + (size_t)9 * SW * 2, part, sizeof(part));
    // text running over the right edge is clipped, not wrapped
    text_scene_clear(&sc, 0);
    text_scene_text(&sc, SW - 4, 0, 14, 0xFFFF, "WW");
    text_scene_render_rows(&sc, SW, 0, SH, img);
    TEST_ASSERT_EQUAL_HEX16(0x0000, spx(img, 0, 7));
}

static void test_scene_diff(void)
{
    text_scene_t a, b;
    text_scene_clear(&a, 0);
    text_scene_text(&a, 0, 10, 20, 0xFFFF, "AB");
    text_scene_rect(&a, 0, 100, 50, 6, 0xFFFF);
    b = a;
    uint16_t y0 = 0, y1 = 0;
    TEST_ASSERT_FALSE(text_scene_diff(&a, &b, 240, &y0, &y1));
    b.el[1].w = 60; // a longer progress bar: only its rows
    TEST_ASSERT_TRUE(text_scene_diff(&a, &b, 240, &y0, &y1));
    TEST_ASSERT_EQUAL(100, y0);
    TEST_ASSERT_EQUAL(106, y1);
    b.count = 1; // the bar disappears
    TEST_ASSERT_TRUE(text_scene_diff(&a, &b, 240, &y0, &y1));
    TEST_ASSERT_EQUAL(100, y0);
    text_scene_clear(&b, 0); // rebuilt the same way: equal again (padding is zeroed)
    text_scene_text(&b, 0, 10, 20, 0xFFFF, "AB");
    text_scene_rect(&b, 0, 100, 50, 6, 0xFFFF);
    TEST_ASSERT_FALSE(text_scene_diff(&a, &b, 240, &y0, &y1));
    text_scene_text(&b, 0, 300, 20, 0xFFFF, "X"); // below the panel: clipped away
    TEST_ASSERT_FALSE(text_scene_diff(&a, &b, 240, &y0, &y1));
    b.bg = 1;
    TEST_ASSERT_TRUE(text_scene_diff(&a, &b, 240, &y0, &y1));
    TEST_ASSERT_EQUAL(0, y0);
    TEST_ASSERT_EQUAL(240, y1);
}

static void test_scene_scale(void)
{
    text_scene_t sc;
    text_scene_clear(&sc, 0x0000);
    text_scene_text(&sc, 10, 184, 14, 0xFFFF, "OK: EXIT");
    text_scene_frame(&sc, 2, 2, 131, 236, 3, 0xFFFF);
    text_scene_rect(&sc, 0, 0, 135, 240, 0x1234);
    text_scene_t same = sc;
    text_scene_scale(&same, 135, 240, 135, 240); // large panels: unchanged
    TEST_ASSERT_EQUAL_MEMORY(&sc, &same, sizeof(sc));
    text_scene_scale(&sc, 135, 240, 80, 160); // factor 0.592, 142 rows centred: 9 above
    TEST_ASSERT_EQUAL(6, sc.el[0].x);
    TEST_ASSERT_EQUAL(9 + 109, sc.el[0].y); // the hint line is on the small panel now
    TEST_ASSERT_EQUAL(8, sc.el[0].h);
    TEST_ASSERT_EQUAL(2, sc.el[1].thick);
    TEST_ASSERT_EQUAL(0, sc.el[2].x);
    TEST_ASSERT_EQUAL(9, sc.el[2].y);
    TEST_ASSERT_EQUAL(80, sc.el[2].w);
    TEST_ASSERT_EQUAL(142, sc.el[2].h);
    TEST_ASSERT_LESS_OR_EQUAL(160, sc.el[2].y + sc.el[2].h);
}

void run_text_tests(void)
{
    RUN_TEST(test_scene_scale);
    RUN_TEST(test_wrap);
    RUN_TEST(test_marquee);
    RUN_TEST(test_scene_render);
    RUN_TEST(test_scene_diff);
    RUN_TEST(test_charset_for_the_menu);
    RUN_TEST(test_every_glyph_is_drawn_inside_the_cell);
    RUN_TEST(test_shapes);
    RUN_TEST(test_unknown_shows_question_mark_and_row_slices_match);
    RUN_TEST(test_anti_aliased_edges);
}
