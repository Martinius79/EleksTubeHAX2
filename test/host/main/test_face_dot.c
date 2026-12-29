// SPDX-License-Identifier: GPL-3.0-or-later
// Host tests for components/faceview: the dots of the date made from a colon.

#include <stdlib.h>
#include <string.h>

#include "face_dot.h"
#include "test_groups.h"
#include "unity.h"

#define W 80
#define H 160

static uint8_t s_row[W * 2];

static void put(int x, uint16_t v)
{
    s_row[2 * x] = (uint8_t)(v >> 8);
    s_row[2 * x + 1] = (uint8_t)v;
}

static uint16_t get(int x)
{
    return (uint16_t)(s_row[2 * x] << 8 | s_row[2 * x + 1]);
}

/** Row `y` of a colon: white dots at rows 55 and 105 (half size 5), red glow up to 12, blue tube.
 */
static void colon_row(int y, bool square)
{
    for (int x = 0; x < W; x++) {
        int dx = abs(x - 40), dy = abs(y - 55) < abs(y - 105) ? abs(y - 55) : abs(y - 105);
        int m = dx > dy ? dx : dy, d2 = square ? m * m : dx * dx + dy * dy;
        put(x, d2 <= 25 ? 0xFFFF : d2 <= 144 ? 0x7804 : 0x0004);
    }
}

static void blank_row(void)
{
    for (int x = 0; x < W; x++) {
        put(x, 0x0004);
    }
}

static bool measure(face_dot_t *dot, bool square)
{
    face_dot_work_t *work = calloc(1, sizeof(*work));
    TEST_ASSERT_NOT_NULL(work);
    for (int y = 0; y < H; y++) {
        colon_row(y, square);
        face_dot_find_row(work, W, H, (uint16_t)y, s_row);
    }
    bool found = face_dot_found(work, W, H, dot);
    for (int y = 0; found && y < H; y++) {
        colon_row(y, square);
        face_dot_measure_row(work, dot, (uint16_t)y, s_row, false);
        blank_row();
        face_dot_measure_row(work, dot, (uint16_t)y, s_row, true);
    }
    face_dot_finish(work, dot);
    free(work);
    return found;
}

/** Place the dot below a "digit": a white bar down to row `foot`. */
static void place(face_dot_t *dot, int foot)
{
    face_dot_work_t *work = calloc(1, sizeof(*work));
    TEST_ASSERT_NOT_NULL(work);
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            put(x, y >= 20 && y <= foot && x >= 30 && x < 50 ? 0xFFFF : 0);
        }
        face_dot_find_row(work, W, H, (uint16_t)y, s_row);
    }
    face_dot_place(dot, work);
    free(work);
}

static void test_dot_from_colon(void)
{
    for (int square = 0; square < 2; square++) {
        face_dot_t dot;
        TEST_ASSERT_TRUE(measure(&dot, square));
        TEST_ASSERT_FLOAT_WITHIN(0.6f, 40, dot.cx);
        TEST_ASSERT_FLOAT_WITHIN(0.6f, 105, dot.cy);
        TEST_ASSERT_FLOAT_WITHIN(0.6f, 5.5f, dot.r);
        TEST_ASSERT_EQUAL(square, dot.square);
        place(&dot, 130);
        TEST_ASSERT_TRUE(dot.x + dot.scale * dot.r < W && dot.x > W - 14); // at the right edge
        TEST_ASSERT_TRUE(dot.y - dot.scale * dot.r > 130);                 // below the digit
        TEST_ASSERT_TRUE(dot.y + dot.scale * dot.r < H - 1);               // on the panel
        int x = (int)(dot.x + 0.5f), y = (int)(dot.y + 0.5f);
        blank_row();
        face_dot_draw_row(&dot, (uint16_t)y, s_row);
        TEST_ASSERT_TRUE((get(x) >> 11) > 28 && (get(x) >> 5 & 63) > 56);         // white core
        TEST_ASSERT_TRUE((get(x - 11) >> 11) > 6 && (get(x - 11) >> 5 & 63) < 6); // red glow
        TEST_ASSERT_EQUAL_HEX16(0x0004, get(20));                                 // the tube
        blank_row();
        face_dot_draw_row(&dot, 55, s_row); // nothing at the height of the upper dot
        TEST_ASSERT_EQUAL_HEX16(0x0004, get(x));
    }
}

static void test_no_dot_in_an_empty_or_filled_glyph(void)
{
    face_dot_t dot;
    for (int filled = 0; filled < 2; filled++) {
        face_dot_work_t *work = calloc(1, sizeof(*work));
        TEST_ASSERT_NOT_NULL(work);
        for (int y = 0; y < H; y++) {
            for (int x = 0; x < W; x++) {
                put(x, filled && y > 90 ? 0xFFFF : 0);
            }
            face_dot_find_row(work, W, H, (uint16_t)y, s_row);
        }
        TEST_ASSERT_FALSE(face_dot_found(work, W, H, &dot));
        free(work);
    }
}

static void test_plain_dot(void)
{
    face_dot_t dot;
    face_dot_plain(&dot, W, H, 0x07E0);
    place(&dot, 155); // no room below: moves up, stays on the panel
    TEST_ASSERT_TRUE(dot.y + dot.scale * dot.r < H - 1);
    memset(s_row, 0, sizeof(s_row));
    face_dot_draw_row(&dot, (uint16_t)dot.y, s_row);
    TEST_ASSERT_EQUAL_HEX16(0x07E0, get((int)(dot.x + 0.5f)));
    TEST_ASSERT_EQUAL_HEX16(0, get(20));
}

void run_face_dot_tests(void)
{
    RUN_TEST(test_dot_from_colon);
    RUN_TEST(test_no_dot_in_an_empty_or_filled_glyph);
    RUN_TEST(test_plain_dot);
}
