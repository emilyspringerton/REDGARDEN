#ifndef REDGARDEN_TOUCH_RULES_H
#define REDGARDEN_TOUCH_RULES_H
/* touch_rules.h -- generated from PARENA/stdlib/redgarden/touch_rules.prn (scripts/gen_touch_rules.sh).
 * Finger-on-glass decisions for the Android arena client; android/rg_touch.c is the plumbing.
 * Bool results are int 0/1 (the PARENA C ABI). */
int rgt_btn_none(void);
int rgt_btn_q(void);
int rgt_btn_w(void);
int rgt_btn_e(void);
int rgt_btn_item(void);
int rgt_btn_shop(void);
int rgt_btn_menu(void);
int rgt_btn_score(void);
int rgt_btn_reset(void);
int rgt_btn_count(void);
int rgt_btn_cx(int id);                       /* permille of screen width */
int rgt_btn_cy(int id);                       /* permille of screen height */
int rgt_btn_r(int id);                        /* permille of the short edge */
int rgt_btn_radius_px(int id, int short_edge);
int rgt_button_at(int x, int y, int w, int h, int reset_live);
int rgt_tap_slop_px(int short_edge);
int rgt_is_tap(int dx_px, int dy_px, int short_edge);
int rgt_pinch_step_px(int short_edge);
int rgt_pinch_wheel_steps(int spread_delta_px, int short_edge);
int rgt_orbit_px(int drag_px, int sens_permille);
#endif
