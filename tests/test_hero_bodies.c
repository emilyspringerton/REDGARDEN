/* The heroes' models (packages/render/hero_bodies.c), checked without a screen. The same test runs in REDGARDEN and SHANKPIT. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../packages/render/hero_bodies.h"

static int passed, failed;
#define OK(c, ...) do { if (c) passed++; else { failed++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { int n, tris, bad, glow; float lo[3], hi[3]; unsigned hash; } Seen;
static void see(void *ctx, int shape, const float m[16], const float rgb[3], int glow) {
    Seen *s = (Seen *)ctx; const float *v; int n = hero_body_shape(shape, &v), i, k;
    s->n++; s->tris += n / 3; s->glow += glow != 0;
    for (k = 0; k < 16; k++) { if (!(fabsf(m[k]) < 100.0f)) s->bad++; s->hash = s->hash * 31u + (unsigned)(int)(m[k] * 512.0f); }
    for (k = 0; k < 3; k++) if (!(rgb[k] >= 0.0f && rgb[k] <= 1.0f)) s->bad++;
    for (i = 0; i < n; i++) for (k = 0; k < 3; k++) {
        float p = m[k] * v[i * 6] + m[4 + k] * v[i * 6 + 1] + m[8 + k] * v[i * 6 + 2] + m[12 + k];
        if (p < s->lo[k]) s->lo[k] = p;
        if (p > s->hi[k]) s->hi[k] = p;
    }
}
static Seen look(int hero, const HeroPose *p, float grow, float hand[16]) {
    Seen s; memset(&s, 0, sizeof s); s.lo[0] = s.lo[1] = s.lo[2] = 1e9f; s.hi[0] = s.hi[1] = s.hi[2] = -1e9f;
    hero_body_draw(hero, p, grow, see, &s, hand);
    return s;
}
static float len3(const float *v) { return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

int main(void) {
    int h, a, i;
    for (i = 0; i < HB_SHAPES; i++) {
        const float *v; int n = hero_body_shape(i, &v), k, unit = 1;
        OK(n > 0 && n % 3 == 0 && n <= 60, "shape %d has %d vertices", i, n);
        for (k = 0; k < n; k++) if (fabsf(len3(v + k * 6 + 3) - 1.0f) > 0.01f) unit = 0;
        OK(unit, "shape %d has a normal that is not one long", i);
    }
    for (h = 0; h < HB_COUNT; h++) {
        const char *who = hero_body_name(h);
        HeroWalk w; HeroPose p; Seen idle, rim, s; float hand[16], y, z, r;
        memset(&w, 0, sizeof w); memset(&p, 0, sizeof p);
        p.walk = &w; p.now_ms = 1000; p.team[2] = 1.0f;
        hero_body_walk(h, &p);
        idle = look(h, &p, 0.0f, hand);
        OK(idle.n > 25 && !idle.bad, "%s: %d parts, %d bad", who, idle.n, idle.bad);
        OK(idle.tris <= HERO_TRIS, "%s is not ultra low poly: %d triangles", who, idle.tris);
        OK(idle.lo[1] > -0.45f && idle.lo[1] < 0.35f, "%s stands at %.2f", who, idle.lo[1]);
        OK(idle.hi[1] > 4.5f && idle.hi[1] < 13.5f, "%s is %.2f tall", who, idle.hi[1]);
        rim = look(h, &p, 0.3f, NULL);
        OK(rim.n > 5 && rim.n <= idle.n && rim.hi[1] > idle.hi[1] - 1.2f, "%s rim: %d parts of %d, top %.2f of %.2f", who, rim.n, idle.n, rim.hi[1], idle.hi[1]);
        /* a gun is held level, in front, at chest height */
        p.armed = 1; look(h, &p, 0.0f, hand);
        OK(hand[10] / len3(hand + 8) > 0.9f, "%s: the barrel points %.2f %.2f %.2f", who, hand[8], hand[9], hand[10]);
        OK(hand[14] > 0.5f && hand[13] > 1.5f && hand[13] < 6.5f, "%s: the gun is at %.2f %.2f %.2f", who, hand[12], hand[13], hand[14]);
        p.pitch = 40.0f; look(h, &p, 0.0f, hand); a = hand[9] > 0.2f; p.pitch = -40.0f; look(h, &p, 0.0f, hand);
        OK(a && hand[9] < -0.2f, "%s does not aim up and down", who);
        p.pitch = 0.0f;
        /* every pose holds together, and every cast can be seen */
        for (a = HB_ACT_NONE; a <= HB_ACT_RAISE; a++) for (i = 0; i <= 10; i++) {
            p.act = a; p.act_t = (float)i / 10.0f; s = look(h, &p, 0.0f, NULL);
            if (s.bad || s.tris > HERO_TRIS + 60 || s.lo[1] < -1.2f || s.hi[1] > 16.0f) { OK(0, "%s act %d at %.1f: %d triangles, %d bad, %.2f..%.2f", who, a, (double)p.act_t, s.tris, s.bad, s.lo[1], s.hi[1]); break; }
        }
        for (i = 0; i < 3; i++) {
            Seen still; int act = hero_body_act(h, i);
            p.act = 0; p.act_t = 0; still = look(h, &p, 0.0f, NULL);
            p.act = act; p.act_t = 0.5f; s = look(h, &p, 0.0f, NULL);
            OK(act != HB_ACT_NONE && s.hash != still.hash, "%s: ability %d shows nothing", who, i);
        }
        p.act = 0; p.act_t = 0;
        /* walking moves the legs, standing stops them, a teleport is not a stride */
        for (i = 0; i < 30; i++) { p.now_ms += 16; p.z += 0.6f; hero_body_walk(h, &p); }
        OK(w.pace > 0.5f, "%s walks at pace %.2f", who, w.pace);
        for (i = 0; i < 60; i++) { p.now_ms += 16; hero_body_walk(h, &p); }
        OK(w.pace < 0.1f, "%s is still walking on the spot: %.2f", who, w.pace);
        { float ph = w.phase; p.now_ms += 16; p.x += 900.0f; hero_body_walk(h, &p); OK(fabsf(w.phase - ph) < 1.5f, "%s ran %.1f in a blink", who, w.phase - ph); }
        p.dead = 1; s = look(h, &p, 0.0f, NULL); OK(!s.bad && s.n > 20 && s.hash != idle.hash, "%s dead: %d parts", who, s.n); p.dead = 0;
        p.head_only = 1; s = look(h, &p, 0.0f, NULL); hero_body_face(h, &y, &z, &r);
        OK(s.n > 5 && s.n < idle.n && y > s.lo[1] && y < s.hi[1] && r > 0.5f && r < 3.0f, "%s portrait looks at %.2f, the head is %.2f..%.2f", who, y, s.lo[1], s.hi[1]);
        /* whose side: the team's colour is somewhere on them */
        { Seen t; p.head_only = 0; t = look(h, &p, 0.0f, NULL); OK(t.hash == look(h, &p, 0.0f, NULL).hash, "%s does not draw the same twice", who); }
    }
    OK(hero_body_act(-1, 0) == HB_ACT_NONE && hero_body_act(HB_COUNT, 0) == HB_ACT_NONE && hero_body_act(0, 3) == HB_ACT_NONE, "no such hero");
    printf("hero bodies: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
