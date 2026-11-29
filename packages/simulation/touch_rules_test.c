/* touch_rules_test.c -- hand-derived checks on the PARENA touch rules (host build, no SDL). */
#include <stdio.h>
#include "touch_rules.h"
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
int main(void) {
    /* 1280x720: Q centre = (700*1280/1000, 870*720/1000) = (896, 626); radius 80*720/1000 = 57 px */
    CHECK(rgt_btn_radius_px(rgt_btn_q(), 720) == 57);
    CHECK(rgt_button_at(896, 626, 1280, 720, 0) == rgt_btn_q());
    CHECK(rgt_button_at(896 + 57, 626, 1280, 720, 0) == rgt_btn_q());     /* on the rim */
    CHECK(rgt_button_at(896 + 58, 626, 1280, 720, 0) == rgt_btn_none());  /* just off it */
    CHECK(rgt_button_at(1050, 626, 1280, 720, 0) == rgt_btn_w());         /* W centre (1049.6 -> 1049, 626) */
    CHECK(rgt_button_at(1203, 626, 1280, 720, 0) == rgt_btn_e());         /* E centre (1203, 626) */
    CHECK(rgt_button_at(1203, 496, 1280, 720, 0) == rgt_btn_item());      /* item (1203, 496) */
    CHECK(rgt_button_at(1203, 388, 1280, 720, 0) == rgt_btn_shop());      /* shop (1203, 388) */
    CHECK(rgt_button_at(1203, 280, 1280, 720, 0) == rgt_btn_score());     /* score (1203, 280) */
    CHECK(rgt_button_at(793, 50, 1280, 720, 0) == rgt_btn_menu());        /* menu (793, 50) */
    /* reset only exists once the match is over */
    CHECK(rgt_button_at(640, 432, 1280, 720, 0) == rgt_btn_none());
    CHECK(rgt_button_at(640, 432, 1280, 720, 1) == rgt_btn_reset());
    CHECK(rgt_button_at(100, 300, 1280, 720, 1) == rgt_btn_none());       /* open world */
    /* portrait-ish screen: radius follows the short edge */
    CHECK(rgt_btn_radius_px(rgt_btn_e(), 1080) == 86);
    CHECK(rgt_btn_cx(99) == -1 && rgt_btn_cy(99) == -1);
    /* tap slop: 4% of short edge, floor 12 */
    CHECK(rgt_tap_slop_px(1080) == 43);
    CHECK(rgt_tap_slop_px(200) == 12);
    CHECK(rgt_is_tap(43, -43, 1080) == 1);
    CHECK(rgt_is_tap(44, 0, 1080) == 0);
    CHECK(rgt_is_tap(0, -44, 1080) == 0);
    /* pinch: one notch per 7% of short edge (1080 -> 75 px), floor 16 */
    CHECK(rgt_pinch_step_px(1080) == 75);
    CHECK(rgt_pinch_step_px(100) == 16);
    CHECK(rgt_pinch_wheel_steps(74, 1080) == 0);
    CHECK(rgt_pinch_wheel_steps(150, 1080) == 2);
    CHECK(rgt_pinch_wheel_steps(-75, 1080) == -1);
    /* orbit */
    CHECK(rgt_orbit_px(10, 1000) == 10);
    CHECK(rgt_orbit_px(10, 1500) == 15);
    CHECK(rgt_orbit_px(100000, 1000) == 300);
    CHECK(rgt_orbit_px(-100000, 1000) == -300);
    printf(fails ? "touch_rules: %d FAILED\n" : "touch_rules: all passed\n", fails);
    return fails != 0;
}
