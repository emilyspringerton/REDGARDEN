/* hero_bodies.c -- see hero_bodies.h. The home of this file is REDGARDEN/packages/render; SHANKPIT carries a copy. */
#include "hero_bodies.h"

#include <math.h>
#include <string.h>

/* ULTRA LOW POLY (founder 2026-12-23: "LOW POLY / ULTRA LOW POLY"): few, big, flat facets. A hero is under HERO_TRIS triangles
 * (hero_bodies.h, checked by the test). If something small has to be said, it is a card: two triangles. */

/* ---- unit shapes: a box 12 triangles, a spike 6, a six-sided cylinder 20, its cone 10, a ball 20, a card 2 ---- */
static float g_v[HB_SHAPES][24 * 3 * 6];
static int g_n[HB_SHAPES], g_built;

static void tri(int s, const float *a, const float *b, const float *c) {
    float u[3], v[3], n[3], l; const float *q[3]; int i, k;
    q[0] = a; q[1] = b; q[2] = c;
    for (i = 0; i < 3; i++) { u[i] = b[i] - a[i]; v[i] = c[i] - a[i]; }
    n[0] = u[1] * v[2] - u[2] * v[1]; n[1] = u[2] * v[0] - u[0] * v[2]; n[2] = u[0] * v[1] - u[1] * v[0];
    l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l < 1e-9f) return;
    for (k = 0; k < 3; k++) { float *o = &g_v[s][g_n[s]++ * 6]; for (i = 0; i < 3; i++) { o[i] = q[k][i]; o[i + 3] = n[i] / l; } }
}
static void quad(int s, const float *a, const float *b, const float *c, const float *d) { tri(s, a, b, c); tri(s, a, c, d); }
/* a prism on the y axis, `seg` sides, r0 wide at the bottom and r1 at the top (0: a point) */
static void prism(int s, int seg, float turn, float r0, float r1) {
    float b[8][3], t[8][3]; int i;
    for (i = 0; i < seg; i++) {
        float a = turn + 6.2831853f * (float)i / (float)seg;
        b[i][0] = sinf(a) * r0; b[i][1] = -0.5f; b[i][2] = cosf(a) * r0; t[i][0] = sinf(a) * r1; t[i][1] = 0.5f; t[i][2] = cosf(a) * r1;
    }
    for (i = 0; i < seg; i++) quad(s, b[i], b[(i + 1) % seg], t[(i + 1) % seg], t[i]);
    for (i = 1; i + 1 < seg; i++) { tri(s, b[0], b[i + 1], b[i]); tri(s, t[0], t[i], t[i + 1]); }
}
static void build(void) {
    static const float card[4][3] = { { -.5f, -.5f, 0 }, { .5f, -.5f, 0 }, { .5f, .5f, 0 }, { -.5f, .5f, 0 } }, lo[3] = { 0, -.5f, 0 }, hi[3] = { 0, .5f, 0 };
    float a[5][3], b[5][3]; int i;
    if (g_built) return;
    prism(HB_BOX, 4, 0.78539816f, 0.70710678f, 0.70710678f); prism(HB_TAPER, 4, 0.78539816f, 0.70710678f, 0.43f); prism(HB_SPIKE, 4, 0.78539816f, 0.70710678f, 0);
    prism(HB_CYL, 6, 0.52359878f, 0.55f, 0.55f); prism(HB_CONE, 6, 0.52359878f, 0.55f, 0);
    for (i = 0; i < 5; i++) {                             /* a ball is an icosahedron */
        float p = 1.2566371f * (float)i, q = p + 0.62831853f;
        a[i][0] = sinf(p) * 0.5f; a[i][1] = -0.22f; a[i][2] = cosf(p) * 0.5f; b[i][0] = sinf(q) * 0.5f; b[i][1] = 0.22f; b[i][2] = cosf(q) * 0.5f;
    }
    for (i = 0; i < 5; i++) { int n = (i + 1) % 5; tri(HB_BALL, lo, a[n], a[i]); tri(HB_BALL, a[i], a[n], b[i]); tri(HB_BALL, a[n], b[n], b[i]); tri(HB_BALL, b[i], b[n], hi); }
    quad(HB_CARD, card[0], card[1], card[2], card[3]);
    g_built = 1;
}
int hero_body_shape(int shape, const float **verts) {
    build();
    if (shape < 0 || shape >= HB_SHAPES) return 0;
    *verts = g_v[shape];
    return g_n[shape];
}

/* ---- the pen: a matrix stack, like GL's, and one call per shape ---- */
#define DEEP 16
static struct {
    float m[DEEP][16]; int d;
    HeroDrawFn draw; void *ctx;
    const HeroPose *p;
    float grow;                   /* > 0: the rim pass */
    float t, s, c, pace;          /* its own clock in seconds; the walk: sine, cosine, how fast */
    float act;                    /* how far into the pose, 0..1 and back */
    float still;                  /* 0: dead */
    float hand[16];
} K;
#define P (K.p)

static void mul(const float r[16]) {
    float o[16]; int i, j; float *m = K.m[K.d];
    for (i = 0; i < 4; i++) for (j = 0; j < 4; j++) o[i * 4 + j] = m[j] * r[i * 4] + m[4 + j] * r[i * 4 + 1] + m[8 + j] * r[i * 4 + 2] + m[12 + j] * r[i * 4 + 3];
    memcpy(m, o, sizeof o);
}
static void push(void) { if (K.d + 1 < DEEP) { memcpy(K.m[K.d + 1], K.m[K.d], sizeof K.m[0]); K.d++; } }
static void pop(void) { if (K.d > 0) K.d--; }
static void at(float x, float y, float z) { float r[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }; r[12] = x; r[13] = y; r[14] = z; mul(r); }
static void rx(float d) { float a = d * 0.017453293f, s = sinf(a), c = cosf(a), r[16] = { 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 }; r[5] = c; r[6] = s; r[9] = -s; r[10] = c; mul(r); }
static void ry(float d) { float a = d * 0.017453293f, s = sinf(a), c = cosf(a), r[16] = { 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 }; r[0] = c; r[2] = -s; r[8] = s; r[10] = c; mul(r); }
static void rz(float d) { float a = d * 0.017453293f, s = sinf(a), c = cosf(a), r[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }; r[0] = c; r[1] = s; r[4] = -s; r[5] = c; mul(r); }

/* colours are 0xRRGGBB, or whose side it is */
#define TEAM (-1)
#define TEAM_DARK (-2)
static void emit(int shape, float x, float y, float z, float w, float h, float d, int col, int glow) {
    float r[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 }, rgb[3]; int i;
    if (K.grow > 0.0f) { w += w < 0 ? -2 * K.grow : 2 * K.grow; h += h < 0 ? -2 * K.grow : 2 * K.grow; d += d < 0 ? -2 * K.grow : 2 * K.grow; }
    if (col < 0) for (i = 0; i < 3; i++) rgb[i] = P->team[i] * (col == TEAM ? 1.0f : 0.55f);
    else { rgb[0] = (float)(col >> 16 & 255) / 255.0f; rgb[1] = (float)(col >> 8 & 255) / 255.0f; rgb[2] = (float)(col & 255) / 255.0f; }
    r[0] = w; r[5] = h; r[10] = d; r[12] = x; r[13] = y; r[14] = z;
    push(); mul(r); K.draw(K.ctx, shape, K.m[K.d], rgb, glow); pop();
}
/* a part; something lit; a card facing +z (gone from the rim and from far away), and a lit one. A negative h AND d stands the shape
 * on its head */
static void part(int s, float x, float y, float z, float w, float h, float d, int c) { emit(s, x, y, z, w, h, d, c, 0); }
static void lit(int s, float x, float y, float z, float w, float h, float d, int c) { if (K.grow <= 0.0f) emit(s, x, y, z, w, h, d, c, 1); }
static void card(float x, float y, float z, float w, float h, int c) { if (K.grow <= 0.0f && !P->plain) emit(HB_CARD, x, y, z, w, h, 1, c, 0); }
static void glim(float x, float y, float z, float w, float h, int c) { if (K.grow <= 0.0f) emit(HB_CARD, x, y, z, w, h, 1, c, 1); }

static float mix(float a, float b, float k) { return a + (b - a) * k; }
static float clamp1(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float ease(float v) { v = clamp1(v); return v * v * (3.0f - 2.0f * v); }
static float wave(float hz, float off) { return sinf((K.t * hz + off) * 6.2831853f); }

/* ---- a person: what most of them stand on ---- */
typedef struct {
    float hip, thigh, calf;                      /* leg length, thickness above and below the knee */
    float waist, chest, depth, trunk;            /* the trunk: widths, front to back, height */
    float sh, arm, upper, lower;                 /* half the shoulders' width; the arms */
    float lean, stride, sway, breath;            /* degrees forward; of leg swing at a run; of roll in the walk; how much it breathes */
    float rest[2][3];                            /* left, right arm when idle: reach forward, spread out, elbow (degrees) */
    int c_thigh, c_calf, c_foot, c_waist, c_chest, c_upper, c_lower, c_hand;
    void (*under)(void);                         /* at the hips, not leaning: a skirt, a tail */
    void (*dress)(void);                         /* the trunk, hips at 0 */
    void (*head)(void);                          /* the neck at 0 */
    void (*left)(void);  void (*right)(void);    /* in the hand, the arm along -y */
    int left_busy;                               /* its left hand has better things to do than steady a gun */
    int skirt;                                   /* it hides the thighs: nobody draws them */
} Rig;
static const Rig *R;

static void legs(float swing) {
    int i;
    for (i = 0; i < 2; i++) {
        float side = i ? -1.0f : 1.0f, sw = side * swing * K.s, kn = swing * 0.95f * clamp1(side * K.c) + 5.0f, up = R->hip * 0.5f, lo = R->hip - up;
        if (P->airborne && !P->dead) { sw = i ? -12.0f : 38.0f; kn = i ? 40.0f : 58.0f; }
        push();
        at(side * (R->waist * 0.5f - R->thigh * 0.42f), R->hip, 0);
        rz(side * 2.5f); rx(-sw);
        if (!R->skirt) part(HB_TAPER, 0, -up * 0.5f, 0, R->thigh * 1.2f, -up - 0.1f, -R->thigh * 1.3f, R->c_thigh);
        at(0, -up, 0); rx(kn);
        part(HB_TAPER, 0, -lo * 0.5f + 0.12f, 0, R->calf * 1.25f, -lo + 0.1f, -R->calf * 1.3f, R->c_calf);
        rx(-kn * 0.35f);
        part(HB_TAPER, 0, -lo + 0.22f, R->calf * 0.42f, R->calf * 1.3f, 0.5f, R->calf * 2.2f, R->c_foot);
        pop();
    }
}

/* one arm: i 0 left, 1 right */
static void arm(int i, float swing) {
    float side = i ? -1.0f : 1.0f, breath = R->breath * wave(0.27f, (float)i * 0.5f), w = K.act, t = P->act_t;
    float reach = R->rest[i][0] + breath * 3.0f - side * swing * 0.6f * K.s, spread = R->rest[i][1] + breath, elbow = R->rest[i][2] + K.pace * 26.0f;
    if (P->armed && i) { reach = 76.0f + P->pitch + breath + 9.0f * P->recoil; spread = 2.0f; elbow = 12.0f; }
    if (P->armed && !i && !R->left_busy) { reach = 58.0f + P->pitch * 0.9f + 7.0f * P->recoil; spread = -26.0f; elbow = 42.0f; }
    if (w > 0.0f && !(P->armed && i && P->act != HB_ACT_RAISE && P->act != HB_ACT_SLAM)) {
        float r = reach, s = spread, e = elbow;
        switch (P->act) {
        case HB_ACT_POINT: if (!i || !P->armed) { r = (i ? 40.0f : 92.0f) + P->pitch; s = 2; e = i ? 40.0f : 2.0f; } break;
        case HB_ACT_LUNGE: r = i ? -30.0f : 82.0f; s = 14; e = 24; break;
        case HB_ACT_PULL: r = 88.0f + P->pitch; s = 10; e = 6.0f + 88.0f * ease(t * 1.6f); break;          /* reaches out, then hauls it in */
        case HB_ACT_SLAM: r = mix(165.0f, 34.0f, ease((t - 0.28f) * 5.0f)); s = mix(-16, 12, ease((t - 0.28f) * 5.0f)); e = mix(30, 8, ease((t - 0.28f) * 5.0f)); break;
        case HB_ACT_RAISE: r = 150.0f; s = -30; e = 10; break;                                 /* past the shoulder, out is the other way */
        default: break;
        }
        reach = mix(reach, r, w); spread = mix(spread, s, w); elbow = mix(elbow, e, w);
    }
    if (P->dead) { reach = 10.0f + side * 12.0f; spread = 28.0f; elbow = 14.0f; }
    push();
    at(side * R->sh, R->trunk - R->arm * 0.55f, 0);
    rx(R->lean); rz(side * spread); rx(-reach - (P->dead ? 0 : R->lean * 2.0f) + (P->dead ? 0 : R->lean));
    part(HB_TAPER, 0, -R->upper * 0.5f + 0.12f, 0, R->arm * 1.45f, -R->upper - 0.24f, -R->arm * 1.45f, R->c_upper);
    at(0, -R->upper, 0); rx(-elbow);
    part(HB_TAPER, 0, -R->lower * 0.5f, 0, R->arm * 1.15f, -R->lower - 0.2f, -R->arm * 1.15f, R->c_lower);
    at(0, -R->lower, 0);
    if (R->c_hand != R->c_lower) part(HB_BOX, 0, -0.15f, 0.02f, R->arm * 0.86f, 0.46f, R->arm * 0.95f, R->c_hand);
    if (i) { push(); at(0, -0.22f, 0.02f); rx(90.0f); memcpy(K.hand, K.m[K.d], sizeof K.hand); pop(); }
    if (i ? R->right != 0 : R->left != 0) { if (i) R->right(); else R->left(); }
    pop();
}

static void person(const Rig *r) {
    float swing, lunge = P->act == HB_ACT_LUNGE ? K.act : 0.0f, slam = P->act == HB_ACT_SLAM ? K.act * ease((P->act_t - 0.28f) * 5.0f) : 0.0f;
    float breath = r->breath * wave(0.27f, 0.2f);
    R = r;
    swing = r->stride * (K.pace > 0.02f ? 0.3f + 0.7f * K.pace : 0.0f);
    push();
    if (!P->head_only) {
        at(0, 0.12f * fabsf(K.c) * K.pace * K.still, 0);
        legs(swing);
    }
    at(0, r->hip, 0);
    rz(r->sway * K.s * K.pace);
    if (r->under && !P->head_only) r->under();
    rx(r->lean * (0.6f + 0.4f * K.pace) + 7.0f * K.pace + 22.0f * lunge + 20.0f * slam);
    ry(-swing * 0.16f * K.s);
    part(HB_TAPER, 0, r->trunk * 0.5f, 0, r->chest * 1.06f, -r->trunk, -r->depth * (1.16f + 0.03f * breath), r->c_chest);
    if (r->dress) r->dress();
    arm(0, swing); arm(1, swing);
    push();
    at(0, r->trunk + 0.02f + 0.02f * breath, 0.02f);
    rx(-(r->lean + 7.0f * K.pace) * 0.8f - 10.0f * slam);
    rx(P->dead ? 12.0f : -P->pitch * 0.35f);
    ry(P->dead ? 24.0f : swing * 0.12f * K.s);
    if (r->head) r->head();
    pop();
    pop();
}

/* ---- things more than one of them has ---- */
/* a cloak or a coat's tail: slabs down the back, lifting as you run. y0: where it hangs from */
static void cloak(int n, float y0, float z0, float w0, float w1, float len, int c, int c2) {
    int i; float seg = len / (float)n;
    push(); at(0, y0, z0); rx(6.0f);
    for (i = 0; i < n; i++) {
        float w = mix(w0, w1, (float)i / (float)(n > 1 ? n - 1 : 1));
        rx(K.still * (K.pace * (i ? 14.0f / (float)n : 13.0f) + (1.2f + 3.0f * K.pace) * wave(0.35f + 0.9f * K.pace, -(float)i * 0.16f)));
        part(HB_BOX, 0, -seg * 0.5f, 0, w, seg * 1.06f, 0.16f, i & 1 ? c2 : c);
        at(0, -seg, 0);
    }
    pop();
}
static void eyes(float y, float z, float gap, float w, float h, int c) {
    int i, shut = P->dead || (K.still > 0 && fmodf(K.t, 3.7f) < 0.11f);
    for (i = -1; i <= 1; i += 2) card((float)i * gap, y, z, w, shut ? h * 0.25f : h, c);
}
/* a crow or a raven, standing at the origin, facing +z; flap 0..1 */
static void crow(float s, float flap, int c, int beak, float look) {
    int i;
    push();
    push(); at(0, 0.36f * s, -0.12f * s); rx(-72.0f); part(HB_TAPER, 0, 0, 0, 0.50f * s, -1.10f * s, -0.44f * s, c); pop();
    for (i = -1; i <= 1; i += 2) { push(); at((float)i * 0.20f * s, 0.46f * s, 0); rz((float)i * (-168.0f + flap * (88.0f + 45.0f * wave(4.0f, 0)))); part(HB_SPIKE, 0, 0.45f * s, -0.05f * s, 0.12f * s, (0.7f + 0.7f * flap) * s, 0.62f * s, c); pop(); }
    at(0, 0.66f * s, 0.30f * s); ry(look);
    part(HB_BOX, 0, 0.08f * s, 0, 0.32f * s, 0.32f * s, 0.36f * s, c);
    push(); at(0, 0.04f * s, 0.34f * s); rx(96.0f); part(HB_SPIKE, 0, 0, 0, 0.16f * s, 0.42f * s, 0.16f * s, beak); pop();
    pop();
}

/* ==== 104. THE UNICORN, ALLEGEDLY A ROBOT. "The less believable claim, still standing." Nothing here settles it: the seams could be
 * tailoring, the bolt at the horn could be jewellery. The spaghetti is real. ==== */
#define U_HIDE 0xF3EFE8
#define U_SEAM 0xB9B4BE
#define U_MANE 0xE46CC0
#define U_MANE2 0x8F6BE0
#define U_GOLD 0xF0BE4A
static void unicorn_under(void) { push(); at(0, 0.25f, -0.62f); rx(16.0f + 30.0f * K.pace + 5.0f * wave(0.5f, 0)); part(HB_TAPER, 0, -1.2f, 0, 0.75f, 2.5f, 0.6f, U_MANE); pop(); }
static void unicorn_dress(void) {
    int i;
    part(HB_CYL, 0, 2.46f, -0.02f, 1.75f, 0.5f, 1.65f, TEAM);                                        /* a scarf. It says it does not feel the cold */
    push(); at(0.46f, 2.30f, 0.80f); rz(7.0f); rx(-4.0f - 8.0f * K.pace); part(HB_BOX, 0, -0.62f, 0, 0.52f, 1.3f, 0.16f, TEAM_DARK); pop();
    push(); at(0, 1.02f, 0.64f); rx(6.5f); card(0, 0, 0, 1.1f, 0.85f, 0x3A3642); pop();              /* the vent */
    for (i = -1; i <= 1; i++) {                                                                       /* what comes out of it */
        push(); at(0.32f * (float)i, 0.85f, 0.76f); rx(-9.0f + 7.0f * wave(0.6f, (float)i * 0.21f)); rz(6.0f * wave(0.45f, (float)i * 0.3f));
        part(HB_SPIKE, 0, -0.42f - 0.12f * (float)(i & 1), 0, 0.20f, -0.85f - 0.24f * (float)(i & 1), -0.20f, 0xF6D67A); pop();
    }
    if (K.act > 0.05f && P->act == HB_ACT_RAISE) for (i = 0; i < 3; i++) {
        float k = fmodf(K.t * 1.4f + (float)i * 0.33f, 1.0f);
        push(); at(-0.4f + 0.4f * (float)i, 1.0f + 2.4f * k, 1.1f + 0.5f * k); rz(45.0f + 90.0f * k); lit(HB_BOX, 0, 0, 0, 0.3f + 0.5f * k, 0.3f + 0.5f * k, 0.3f + 0.5f * k, 0xF2F0F5); pop();
    }
}
static void unicorn_head(void) {
    int i; float nod = 2.0f * wave(0.4f, 0) * K.still;
    part(HB_TAPER, 0, 0.45f, -0.05f, 1.15f, 1.3f, 1.3f, U_HIDE);                                     /* the neck */
    push(); at(0, 0.95f, -0.62f); rx(-6.0f); part(HB_TAPER, 0, 0, 0, 0.42f, 2.5f, 0.62f, U_MANE2); pop();
    at(0, 1.12f, 0.12f); rx(nod);
    part(HB_BOX, 0, 0.22f, 0, 1.06f, 1.0f, 1.12f, U_HIDE);
    push(); at(0, -0.02f, 1.12f); rx(104.0f); part(HB_TAPER, 0, 0, 0, 0.94f, 1.6f, 0.86f, U_HIDE); pop();
    for (i = -1; i <= 1; i += 2) {
        push(); at((float)i * 0.40f, 0.92f, -0.22f); rz((float)i * -14.0f); part(HB_SPIKE, 0, 0, 0, 0.38f, 0.70f, 0.30f, U_HIDE); pop();
        push(); at((float)i * 0.53f, 0.36f, 0.16f); ry((float)i * 90.0f);                             /* one eye is an eye. The other one is a light */
        if (i > 0) card(0, 0, 0.01f, 0.30f, P->dead ? 0.08f : 0.36f, 0x1E1A2A); else if (P->dead) card(0, 0, 0.01f, 0.30f, 0.30f, 0x5A1020); else glim(0, 0, 0.01f, 0.34f, 0.34f, fmodf(K.t, 2.6f) < 0.09f ? 0x5A1020 : 0xFF3B52);
        pop();
        card((float)i * 0.30f, 0.52f, 0.57f, 0.24f, 0.22f, i > 0 || P->dead ? 0x1E1A2A : 0xFF3B52);
    }
    part(HB_TAPER, 0, 0.84f, 0.22f, 0.66f, 0.40f, 0.80f, U_MANE);                                    /* a fringe */
    push(); at(0, 0.98f, 0.42f); rx(24.0f); ry(45.0f); part(HB_SPIKE, 0, 0.85f, 0, 0.44f, 1.75f, 0.44f, U_GOLD); pop();   /* the horn */
}
static const Rig k_unicorn = { 3.0f, 0.78f, 0.62f, 1.62f, 2.2f, 1.28f, 2.45f, 1.30f, 0.62f, 1.2f, 1.15f, 3, 34, 4, 1.0f, { { 34, 10, 58 }, { 8, 12, 14 } },
    U_HIDE, U_SEAM, 0x6B5F6E, U_HIDE, U_HIDE, U_HIDE, U_SEAM, 0x6B5F6E, unicorn_under, unicorn_dress, unicorn_head, 0, 0, 0, 0 };

/* ==== 103. A DUCK, REPORTEDLY TELEKINETIC. "The duck is wearing a tuxedo." It has legs and uses them, unhurried. It does not touch
 * its gun: the gun is beside it. ==== */
#define D_WHITE 0xF7F5EE
#define D_TUX 0x17171D
#define D_BILL 0xF39A2B
static void duck(void) {
    int i; float wad = 9.0f * K.s * K.pace, hop = 0.10f * fabsf(K.c) * K.pace, br = 1.0f + 0.012f * wave(0.3f, 0) * K.still, w = K.act, lift = P->act == HB_ACT_RAISE || P->act == HB_ACT_PULL || P->act == HB_ACT_SLAM ? w : 0.0f;
    float sw = 26.0f * (K.pace > 0.02f ? 0.3f + 0.7f * K.pace : 0.0f);
    push(); at(0, hop + 0.35f * lift, 0);                                                             /* it leaves the ground a little when it concentrates */
    if (!P->head_only) for (i = 0; i < 2; i++) {
        float side = i ? -1.0f : 1.0f, a = side * sw * K.s;
        push(); at(side * 0.62f, 1.55f, -0.05f); rx(P->airborne ? (i ? 30.0f : 12.0f) : -a);
        part(HB_BOX, 0, -0.68f, 0, 0.30f, 1.35f, 0.30f, D_BILL);
        at(0, -1.40f, 0.10f); rx(P->airborne ? 34.0f : a * 0.6f);
        push(); at(0, 0, 0.35f); rx(-90.0f); part(HB_TAPER, 0, 0, 0, 1.25f, -1.35f, -0.24f, D_BILL); pop();   /* webbed */
        pop();
    }
    rz(wad); rx(3.0f + 5.0f * K.pace + (P->act == HB_ACT_LUNGE ? 25.0f * w : 0));
    if (!P->head_only) {
        part(HB_BALL, 0, 2.75f, -0.05f, 3.0f * br, 3.7f, 2.75f * br, D_TUX);                        /* a very good fit */
        push(); at(0, 3.05f, 1.06f); rx(-9.0f); part(HB_TAPER, 0, 0, 0, 1.05f, -1.75f, -0.45f, 0xFBFAF6); pop();     /* the shirt */
        part(HB_CYL, 0, 1.95f, 0.05f, 2.45f, 0.50f, 2.45f, TEAM);                                   /* the cummerbund is his side's */
        push(); at(0, 2.35f, -1.35f); rx(-58.0f); part(HB_SPIKE, 0, 0, 0, 1.1f, 1.5f, 0.6f, D_WHITE); pop();   /* and behind it, a duck */
        push(); at(0.86f, 3.40f, 1.02f); ry(26.0f); card(0, 0, 0.12f, 0.34f, 0.26f, TEAM); pop();     /* pocket square */
        push(); at(-0.86f, 3.10f, 1.10f); ry(-26.0f); card(0, 0, 0.12f, 0.44f, 0.56f, 0xF2F4F7); card(0, 0.16f, 0.14f, 0.44f, 0.18f, 0x1F3F8F); pop();   /* GOVERNMENT, it says */
        for (i = 0; i < 2; i++) {                                                                     /* wings, in sleeves */
            float side = i ? -1.0f : 1.0f, out = 8.0f + 4.0f * wave(0.27f, (float)i * 0.5f) * K.still + 60.0f * lift + (P->airborne ? 55.0f + 25.0f * wave(5.0f, 0) : 0) + (P->dead ? 40.0f : 0), fwd = 4.0f + (P->act == HB_ACT_POINT && !i ? 80.0f * w : 0) + 50.0f * lift;
            push(); at(side * 1.12f, 3.75f, 0); rz(side * out); rx(-fwd);
            part(HB_TAPER, side * 0.08f, -0.95f, 0, 0.44f, -2.1f, -1.3f, D_TUX);
            part(HB_TAPER, side * 0.08f, -2.12f, 0, 0.30f, -0.62f, -0.85f, D_WHITE);
            pop();
        }
    }
    push(); at(0, 4.15f, 0.12f); rz(-wad * 0.8f); rx(-P->pitch * 0.4f + (P->dead ? 30.0f : 0)); ry(7.0f * wave(0.11f, 0) * K.still);
    part(HB_BOX, 0, 0.25f, 0, 0.85f, 1.0f, 0.85f, D_WHITE);
    for (i = -1; i <= 1; i += 2) { push(); at((float)i * 0.34f, 0.10f, 0.62f); rz((float)i * 90.0f); part(HB_SPIKE, 0, 0, 0, 0.46f, -0.66f, -0.28f, 0x0C0C10); pop(); }   /* bow tie */
    push(); at(0, 1.36f, 0.05f); part(HB_BALL, 0, 0, 0, 2.0f, 1.95f, 2.0f, D_WHITE); pop();
    push(); at(0, 1.10f, 1.30f); rx(90.0f + 8.0f * P->recoil); part(HB_TAPER, 0, 0, 0, 1.0f, 1.1f, 0.42f, D_BILL); pop();
    for (i = -1; i <= 1; i += 2) {
        push(); at((float)i * 0.42f, 1.62f, 0.86f); ry((float)i * 20.0f); rx(-10.0f);
        if (lift > 0.1f && !P->dead) glim(0, 0, 0.09f, 0.32f, 0.42f, 0x9FF0FF); else card(0, 0, 0.09f, 0.32f, P->dead ? 0.09f : 0.42f, 0x15151B);
        rz((float)i * 9.0f); card(0, 0.27f, 0.11f, 0.48f, 0.12f, 0xB9B5A6); pop();                    /* unimpressed */
    }
    push(); at(0, 2.30f, -0.18f); rx(-35.0f); part(HB_SPIKE, 0, 0.12f, 0, 0.46f, 0.75f, 0.40f, D_WHITE); pop();   /* slicked back */
    part(HB_BOX, 0.96f, 1.36f, 0.0f, 0.18f, 0.34f, 0.34f, 0x33333F);                                  /* the earpiece */
    pop();
    /* what it is not touching: where its gun is, a coin, a folder with nothing it can discuss */
    push(); at(-1.95f, 3.55f + 0.08f * wave(0.5f, 0) * K.still, 0.55f - 0.25f * P->recoil); rx(-P->pitch - 6.0f * P->recoil); rz(4.0f * wave(0.23f, 0) * K.still);
    memcpy(K.hand, K.m[K.d], sizeof K.hand);
    if (!P->armed && !P->head_only) part(HB_BOX, 0, 0, 0.3f, 0.24f, 0.36f, 1.1f, 0x2B2B33);
    pop();
    if (!P->dead && !P->head_only) for (i = 0; i < 2; i++) {
        float a = K.t * (0.9f + 2.4f * lift) + 3.14159f * (float)i, r2 = 2.2f + 0.5f * lift;
        push(); at(sinf(a) * r2, 5.0f + 0.35f * wave(0.31f, 0.4f * (float)i) + 0.7f * lift, cosf(a) * r2 * 0.8f); ry(a * 57.3f + 90.0f * K.t); rz(12.0f);
        part(HB_BOX, 0, 0, 0, i ? 0.70f : 0.40f, i ? 0.90f : 0.40f, 0.09f, i ? 0xD9B67A : 0xE9C04D);
        pop();
    }
    pop();
}

/* ==== 25. BUER, THE WHEEL-PHYSICIAN. Five legs and no combat power. "The wheel turns toward what's ailing." He rolls; the coat, the
 * face and the bedside manner stay level. ==== */
static void doc_wheel(void) {
    int i; float roll = P->walk ? P->walk->phase * 57.29578f : 0.0f, cy = 0, w = K.act, up = P->act == HB_ACT_RAISE ? w : 0.0f, turn[5], bend[5];
    float spin = roll + 3.0f * wave(0.13f, 0) * K.still + (P->act == HB_ACT_LUNGE ? 360.0f * ease(P->act_t) : 0.0f) + 72.0f * up * ease(P->act_t);
    for (i = 0; i < 5; i++) {                                                                         /* straight underneath, folded away going over the top */
        float a = fmodf(spin + 72.0f * (float)i, 360.0f), y; if (a < 0) a += 360.0f;
        if (a > 180.0f) a -= 360.0f;
        turn[i] = a; bend[i] = 6.0f + 138.0f * ease((fabsf(a) - 36.0f) / 50.0f);
        y = 1.35f * cosf(a * 0.0174533f) + 1.50f * cosf((a + bend[i]) * 0.0174533f);
        if (y > cy) cy = y;                                                                           /* he stands on whichever is longest: he lurches */
    }
    push(); at(0, 0.02f, 0);
    if (!P->head_only) {
        push(); at(0, cy, -0.05f);                                                                    /* the wheel: five legs, five polished shoes */
        push(); rz(90.0f); part(HB_CYL, 0, 0, 0, 1.75f, 2.15f, 1.75f, 0xF4F5F7); pop();             /* the hub, white like the coat, and whose it is */
        for (i = -1; i <= 1; i += 2) { push(); ry((float)i * 90.0f); rz(45.0f); card(0, 0, 1.085f, 0.75f, 0.75f, TEAM); pop(); }
        for (i = 0; i < 5; i++) {
            push(); at(0.16f * (float)((i * 2) % 5 - 2), 0, 0); rx(turn[i]);
            part(HB_TAPER, 0, -0.72f, 0, 0.88f, -1.5f, -0.95f, i & 1 ? 0x34425C : 0x3D4D6B);
            at(0, -1.35f, 0); rx(bend[i]);
            part(HB_TAPER, 0, -0.62f, 0, 0.68f, -1.35f, -0.72f, 0x2B374E);
            rx(-bend[i] * 0.2f); part(HB_TAPER, 0, -1.30f, 0.20f, 0.66f, 0.42f, 1.20f, 0x4A2E1E);
            pop();
        }
        pop();
    }
    push(); at(0, (P->head_only ? 2.75f : cy) + 1.02f, 0.05f); rx(2.0f + 4.0f * K.pace);              /* what rides on it */
    part(HB_TAPER, 0, 0.72f, 0, 2.25f, 2.0f, 1.55f, 0xF4F5F7);
    push(); at(0, 0.85f, 0.62f); rx(-8.0f); card(0, 0, 0, 0.62f, 1.4f, 0x9DB7D6); card(0, 0, 0.03f, 0.24f, 1.3f, TEAM);         /* shirt, tie */
    card(0.68f, 0.05f, 0.02f, 0.44f, 0.14f, 0xD2453E); card(0.68f, 0.05f, 0.03f, 0.14f, 0.44f, 0xD2453E); card(-0.66f, 0.12f, 0.02f, 0.30f, 0.46f, 0x5F9A44); pop();   /* the cross, and the virtues of herbs */
    for (i = 0; i < 2; i++) {                                                                          /* arms: the right one is steady, the left one has the bag */
        float side = i ? -1.0f : 1.0f, reach = i ? (P->armed ? 72.0f + P->pitch + 8.0f * P->recoil : 14.0f) : 10.0f - 8.0f * K.pace * K.s, el = i ? 14.0f : 12.0f, sp = i ? 4.0f : 12.0f;
        if (up > 0 && (!i || !P->armed)) { reach = mix(reach, 140.0f, up); sp = mix(sp, -34.0f, up); }
        else if (w > 0 && !i) reach = mix(reach, 88.0f, w);
        if (P->dead) { reach = 8; sp = 30; }
        push(); at(side * 1.06f, 1.32f, 0); rz(side * sp); rx(-reach);
        part(HB_TAPER, 0, -0.42f, 0, 0.72f, -1.3f, -0.72f, 0xF4F5F7);
        at(0, -1.0f, 0); rx(-el); part(HB_TAPER, 0, -0.45f, 0, 0.60f, -1.1f, -0.60f, 0xE2E5EA);
        part(HB_BOX, 0, -1.10f, 0.02f, 0.40f, 0.40f, 0.44f, 0xC99A78);
        if (i) { push(); at(0, -1.16f, 0.02f); rx(90.0f); memcpy(K.hand, K.m[K.d], sizeof K.hand); pop(); }
        else if (!P->head_only) { rx(reach * 0.85f + el); at(0, -1.30f, 0); part(HB_TAPER, 0, -0.42f, 0, 0.62f, 0.95f, 1.40f, 0x6B3F28); push(); ry(90.0f); card(0, -0.45f, 0.30f, 0.44f, 0.15f, 0xF4F5F7); card(0, -0.45f, 0.31f, 0.15f, 0.44f, 0xF4F5F7); pop(); }
        pop();
    }
    push(); at(0, 1.66f, 0.05f); rx(-P->pitch * 0.35f); ry(4.0f * wave(0.17f, 0) * K.still);           /* a kind face, over half-moons */
    part(HB_BOX, 0, 0.50f, 0, 0.98f, 1.2f, 1.0f, 0xC99A78);
    part(HB_TAPER, 0, 0.92f, -0.16f, 1.20f, 0.80f, 1.08f, 0xB9BDC6);
    eyes(0.60f, 0.515f, 0.24f, 0.18f, 0.18f, 0x26352B);
    for (i = -1; i <= 1; i += 2) card((float)i * 0.24f, 0.46f, 0.52f, 0.36f, 0.07f, 0xD8B04A);
    part(HB_SPIKE, 0, 0.02f, 0.46f, 0.72f, -0.66f, -0.30f, 0xE4E6EA);                                 /* a moustache and a beard, in one */
    push(); at(0, 1.05f, 0.42f); rx(-14.0f); rz(45.0f); glim(0, 0, 0.10f, 0.42f, 0.42f, 0xE6EEF8); card(0, 0, 0.11f, 0.13f, 0.13f, 0x2A2D35); pop();   /* the head mirror */
    pop();
    if (up > 0.05f) for (i = 0; i < 5; i++) { float q = fmodf(K.t * 0.8f + (float)i / 5.0f, 1.0f), a = (float)i * 1.2566f; push(); at(sinf(a) * 2.0f, -1.5f + 4.6f * q, cosf(a) * 2.0f); glim(0, 0, 0, 0.5f, 0.16f, 0x8CF0A8); glim(0, 0, 0.01f, 0.16f, 0.5f, 0x8CF0A8); pop(); }
    pop(); pop();
}

/* ==== 68. THE MORRIGAN, ONCE REFUSED. The crow on the shoulder is how everyone finds out. The cloth over her arm is the one she
 * washed clean, for someone who has not died yet; she will not say why. Three forms: an eel, a wolf, a heifer. ==== */
#define M_BLACK 0x1B1822
#define M_FEATH 0x262233
#define M_SKIN 0xE8DDD8
static void morrigan_under(void) { part(HB_TAPER, 0, -1.15f, 0, 2.0f, 3.0f, 1.5f, 0x3A1420); }         /* a red skirt gone black */
static void morrigan_dress(void) {
    int i;
    cloak(2, 2.35f, -0.62f, 2.1f, 3.0f, 5.0f, M_BLACK, M_FEATH);
    for (i = 0; i < 5; i++) {                                                                         /* feathers over the shoulders */
        push(); at(0, 2.45f, -0.12f); ry(90.0f + 45.0f * (float)i); at(0, 0, i == 0 || i == 4 ? 1.05f : 0.85f); rx(-24.0f - 26.0f * K.act * (P->act == HB_ACT_RAISE || P->act == HB_ACT_SLAM));
        part(HB_SPIKE, 0, -0.45f, 0, 0.95f, -1.35f, -0.24f, i & 1 ? 0x342E47 : M_FEATH); pop();
    }
    part(HB_BOX, 0, 0.32f, 0, 1.30f, 0.42f, 1.0f, TEAM);
    push(); at(0.98f, 2.62f, -0.05f);                                                                  /* she has one form that never leaves */
    if (P->act == HB_ACT_POINT || P->act == HB_ACT_SLAM) at(0.2f * K.act, 1.5f * K.act, 1.4f * K.act);
    crow(1.15f, P->dead ? 0.0f : K.act, 0x121018, 0x4A4654, 24.0f * wave(0.21f, 0) * (fmodf(K.t, 5.0f) < 2.5f ? 1.0f : -0.4f));
    pop();
}
static void morrigan_head(void) {
    int i;
    part(HB_TAPER, 0, 0.55f, 0.04f, 0.84f, -1.25f, -0.92f, M_SKIN);
    part(HB_BOX, 0, 0.45f, -0.32f, 1.10f, 2.0f, 0.62f, 0x5E1420);                                    /* dark red, to the waist */
    part(HB_TAPER, 0, 1.16f, -0.02f, 1.12f, 0.36f, 1.10f, 0x5E1420);
    for (i = -1; i <= 1; i++) { push(); at(0, 1.22f, -0.20f); rz(38.0f * (float)i); part(HB_SPIKE, 0, 0.48f, 0, 0.42f, 0.95f, 0.18f, M_FEATH); pop(); }
    eyes(0.72f, 0.475f, 0.21f, 0.20f, 0.14f, 0xB3122A);
    card(0, 0.55f, 0.470f, 0.74f, 0.14f, TEAM_DARK);                                                  /* a band of woad below the eyes */
    card(0, 0.27f, 0.46f, 0.26f, 0.08f, 0x6E1220);
}
static void morrigan_left(void) {
    push(); at(0, 0.55f, 0); rx(R->rest[0][0] + R->rest[0][2]);                                       /* the cloth: white, clean. It hangs straight */
    part(HB_TAPER, 0, -0.55f, 0.05f, 0.72f, 1.6f, 0.92f, 0xFDFDFB);
    pop();
}
static void morrigan_right(void) {
    if (P->armed) return;
    push(); at(0, -0.22f, 0.06f); rx(-R->rest[1][0]);                                                 /* a spear, as in the story */
    part(HB_BOX, 0, 0.4f, 0, 0.16f, 6.4f, 0.16f, 0x4B3A2A); part(HB_SPIKE, 0, 4.1f, 0, 0.50f, 1.2f, 0.18f, 0xB9BECB);
    pop();
}
static const Rig k_morrigan = { 3.35f, 0.56f, 0.46f, 1.12f, 1.42f, 0.86f, 2.35f, 0.92f, 0.42f, 1.18f, 1.15f, 2, 17, 1.5f, 1.0f, { { 20, 14, 62 }, { 16, 14, 34 } },
    0x2C1019, 0x15121B, 0x15121B, 0x2A2130, 0x221C2C, 0x2A2438, M_SKIN, M_SKIN, morrigan_under, morrigan_dress, morrigan_head, morrigan_left, morrigan_right, 1, 1 };
/* THREE FORMS: while she charges she is the wolf */
static void morrigan_wolf(void) {
    int i, j; float g = P->act_t * 6.2831853f * 2.0f;
    push(); at(0, 2.75f + 0.25f * sinf(g), 0); rx(6.0f * sinf(g));
    push(); at(0, 0.15f, 1.0f); rx(84.0f); part(HB_TAPER, 0, 0, 0, 1.7f, 2.4f, 1.9f, M_FEATH); pop();
    push(); at(0, 0.10f, -0.9f); rx(-90.0f); part(HB_TAPER, 0, 0, 0, 1.55f, 2.3f, 1.6f, M_BLACK); pop();
    for (i = 0; i < 3; i++) { push(); at(0, 0.95f - 0.12f * (float)i, 1.1f - 1.0f * (float)i); rx(-52.0f); part(HB_SPIKE, 0, 0.2f, 0, 0.9f, 1.2f, 0.4f, M_BLACK); pop(); }
    for (i = -1; i <= 1; i += 2) for (j = -1; j <= 1; j += 2) { push(); at((float)i * 0.62f, -0.30f, (float)j * 1.25f); rx(-(float)j * 46.0f * sinf(g + (float)i * 0.4f)); part(HB_TAPER, 0, -0.72f, 0, 0.62f, -1.6f, -0.70f, M_BLACK); at(0, -1.45f, 0); rx(22.0f); part(HB_TAPER, 0, -0.52f, 0.06f, 0.42f, -1.15f, -0.50f, M_FEATH); pop(); }
    push(); at(0, 0.35f, -1.95f); rx(-64.0f - 12.0f * sinf(g)); part(HB_SPIKE, 0, -0.95f, 0, 0.62f, -2.1f, -0.62f, M_BLACK); pop();
    at(0, 0.72f, 2.15f); rx(8.0f);
    part(HB_BOX, 0, 0.1f, 0, 1.12f, 1.0f, 1.05f, M_FEATH); push(); at(0, -0.12f, 0.95f); rx(92.0f); part(HB_TAPER, 0, 0, 0, 0.78f, 1.2f, 0.70f, M_FEATH); pop();
    for (i = -1; i <= 1; i += 2) { part(HB_SPIKE, (float)i * 0.36f, 0.90f, -0.25f, 0.42f, 0.80f, 0.26f, M_BLACK); glim((float)i * 0.32f, 0.34f, 0.54f, 0.26f, 0.15f, 0xFF3044); }
    part(HB_BOX, 0, 0.02f, -0.62f, 1.30f, 1.0f, 0.30f, TEAM);
    pop();
}

/* ==== 35. GARY, BIFROST SECURITY (OFF-DUTY). "No magic -- extraordinary eyesight, extraordinary aim, and a deep, unresolved exhaustion."
 * Carries a clipboard he does not need to. ==== */
static void gary_dress(void) {
    part(HB_BOX, 0, 0.12f, 0, 1.45f, 0.34f, 1.10f, 0x1D1B1E);
    push(); at(0, 1.32f, 0.58f); rx(6.5f);
    card(0.44f, 0.62f, 0.02f, 0.34f, 0.40f, 0xE2B23F); card(-0.46f, 0.62f, 0.02f, 0.46f, 0.15f, 0xF4F4F0);   /* a badge. Nobody has told him */
    card(0, 0.30f, 0.02f, 0.26f, 1.30f, TEAM); pop();
    part(HB_BOX, 0.86f, 0.12f, 0.05f, 0.32f, 0.62f, 0.42f, 0x24262C);                                 /* the radio */
}
static void gary_head(void) {
    int i;
    part(HB_BOX, 0, 0.50f, 0.02f, 1.0f, 1.2f, 1.0f, 0xD9A27E);
    part(HB_BOX, 0, 0.66f, -0.34f, 1.10f, 0.60f, 0.50f, 0x6E5A48);
    eyes(0.70f, 0.525f, 0.23f, 0.22f, 0.11f, 0x274B75);
    for (i = -1; i <= 1; i += 2) card((float)i * 0.23f, 0.57f, 0.526f, 0.28f, 0.10f, 0x9A6F66);       /* the bags */
    part(HB_SPIKE, 0, 0.52f, 0.56f, 0.24f, 0.36f, 0.26f, 0xCB9270);
    part(HB_TAPER, 0, 0.27f, 0.55f, 0.74f, 0.24f, 0.18f, 0x6E5A48);                                  /* the moustache does the talking */
    part(HB_BOX, 0, 1.04f, -0.02f, 1.12f, 0.20f, 1.12f, TEAM);                                        /* the cap */
    part(HB_CYL, 0, 1.30f, -0.05f, 1.42f, 0.38f, 1.42f, 0x263659);
    push(); at(0, 0.98f, 0.70f); rx(14.0f); part(HB_BOX, 0, 0, 0, 0.92f, 0.10f, 0.52f, 0x14161C); pop();
}
static void gary_left(void) {                                                                         /* the clipboard */
    push(); at(0.04f, -0.28f, 0.10f); rx(-76.0f); ry(-6.0f);
    part(HB_BOX, 0, 0.42f, 0, 1.0f, 1.35f, 0.10f, 0x8A5E38); card(0, 0.38f, 0.06f, 0.84f, 1.14f, 0xF8F7F0); card(0, 0.62f, 0.07f, 0.58f, 0.09f, 0x5A5F6B); card(-0.08f, 0.30f, 0.07f, 0.42f, 0.09f, 0xB3261E);
    pop();
}
static void gary_right(void) {
    if (P->armed) return;
    push(); at(0, -0.22f, 0.05f); rx(76.0f);                                                          /* a long rifle, carried low */
    part(HB_BOX, 0, 0.05f, -0.4f, 0.24f, 0.36f, 1.9f, 0x6B4A2E); part(HB_BOX, 0, 0.14f, 1.8f, 0.16f, 0.18f, 2.8f, 0x2A2D35);
    pop();
}
static const Rig k_gary = { 3.0f, 0.68f, 0.56f, 1.55f, 1.78f, 1.12f, 2.25f, 1.12f, 0.50f, 1.15f, 1.1f, 5, 26, 3, 1.4f, { { 30, 4, 62 }, { 6, 8, 12 } },
    0x26324D, 0x222D45, 0x1B1A1C, 0x9FBCD8, 0xA9C4DD, 0xA9C4DD, 0xD9A27E, 0xD9A27E, 0, gary_dress, gary_head, gary_left, gary_right, 1, 0 };

/* ==== 14. BELETH, THE DETONATION. 2.22 Hz: the heart in the cracked cuirass beats at exactly that, and so do the three points behind
 * her. Every love triangle in the record traces back to her. "Hope is a terror I leash with song." ==== */
#define B_CRIM 0x8E1430
#define B_DARK 0x2A0A18
#define B_HOT 0xFF5C8A
static float beat(void) { float q = fmodf(K.t * 2.22f, 1.0f); return K.still * (q < 0.18f ? q / 0.18f : expf(-(q - 0.18f) * 4.5f)); }
static void beleth_under(void) { part(HB_TAPER, 0, -1.25f, 0, 2.5f, 3.2f, 1.9f, B_CRIM); push(); at(0, -1.25f, 0.80f); rx(-6.6f); card(0, 0, 0, 0.55f, 3.1f, 0x5A0C20); pop(); }
static void beleth_dress(void) {
    int i; float b = beat(), big = P->act == HB_ACT_SLAM || P->act == HB_ACT_POINT ? K.act : 0.0f;
    static const float cr[3][4] = { { 0.40f, 1.72f, 32, 0.8f }, { -0.42f, 1.80f, -36, 0.8f }, { -0.10f, 0.80f, -20, 0.7f } };
    part(HB_BOX, 0, 0.36f, 0, 1.14f, 0.30f, 0.96f, 0xE7B34C);
    push(); rx(5.0f);
    for (i = 0; i < 3; i++) { push(); at(cr[i][0], cr[i][1], 0.40f); rz(cr[i][2]); glim(0, 0, 0, 0.09f + 0.06f * b, cr[i][3], B_HOT); pop(); }   /* cracks */
    push(); at(0, 1.45f, 0.36f); rz(45.0f); lit(HB_BOX, 0, 0, 0, 0.44f + 0.18f * b, 0.44f + 0.18f * b, 0.30f + 0.1f * b, 0xFFD3DF); pop(); pop();   /* the heart */
    push(); at(0, 1.28f, 0); rz(-36.0f); part(HB_BOX, 0, 0, 0, 0.36f, 2.35f, 1.02f, TEAM); pop();    /* a sash */
    for (i = -1; i <= 1; i += 2) { push(); at((float)i * 0.52f, 2.35f, -0.36f); rz((float)i * -20.0f); rx(-14.0f); part(HB_SPIKE, 0, 0.65f, 0, 0.90f, 1.8f, 0.24f, 0xE7B34C); pop();   /* a collar like a stage */
        push(); at((float)i * 1.0f, 2.22f, 0); rz((float)i * -30.0f); part(HB_SPIKE, 0, 0.30f, 0, 0.62f, 1.0f, 0.66f, B_DARK); pop(); }
    push(); at(0, 2.05f, -1.15f - 0.4f * big); rz(K.t * 26.0f * K.still + 200.0f * big);              /* three points: the triangle */
    for (i = 0; i < 3; i++) {
        push(); rz(120.0f * (float)i); at(0, 1.75f + 0.16f * b + 1.3f * big, 0); part(HB_SPIKE, 0, 0.36f, 0, 0.50f, 1.3f, 0.40f, 0xC22A56); pop();
        push(); rz(120.0f * (float)i + 60.0f); glim(0, 0.90f + 0.08f * b + 0.65f * big, 0, 2.6f + 2.2f * big, 0.09f + 0.06f * b, B_HOT); pop();
    }
    pop();
}
static void beleth_head(void) {
    int i;
    part(HB_TAPER, 0, 0.55f, 0.04f, 0.84f, -1.25f, -0.92f, 0xD9A58C);
    part(HB_BOX, 0, 0.68f, -0.24f, 1.14f, 1.36f, 0.82f, B_DARK);                                      /* a hard bob, longer on one side */
    part(HB_BOX, 0.48f, 0.52f, 0.10f, 0.22f, 1.55f, 0.86f, B_DARK);
    push(); at(0.10f, 1.10f, 0.40f); rz(-12.0f); part(HB_BOX, 0, 0, 0, 0.95f, 0.30f, 0.28f, B_DARK); pop();
    eyes(0.72f, 0.475f, 0.21f, 0.22f, 0.15f, 0xE0204F);
    glim(0.22f, 0.46f, 0.475f, 0.07f, 0.36f, B_HOT);                                                  /* one crack got as far as her face */
    card(0, 0.27f, 0.46f, 0.30f, 0.11f, 0xB01238);
    for (i = 0; i < 4; i++) { push(); at(0, 1.36f, -0.10f); ry(45.0f + 90.0f * (float)i); at(0, 0, 0.46f); part(HB_SPIKE, 0, 0.32f, 0, 0.72f, 0.75f, 0.14f, 0xE7B34C); pop(); }   /* she was a king in the old book. She kept the crown */
}
static void beleth_left(void) {                                                                        /* the leash: a ribbon of sound around the wrist */
    int i;
    for (i = 0; i < 5; i++) { float a = K.t * 3.0f + (float)i * 1.1f, r = 0.42f + 0.08f * (float)i; push(); at(sinf(a) * r, 0.45f - 0.34f * (float)i, cosf(a) * r); glim(0, 0, 0, 0.20f, 0.20f, i & 1 ? B_HOT : 0xFFD3DF); pop(); }
}
static const Rig k_beleth = { 3.4f, 0.58f, 0.46f, 1.10f, 1.45f, 0.92f, 2.35f, 0.95f, 0.42f, 1.18f, 1.12f, -1, 17, 2, 1.0f, { { 26, 20, 50 }, { 8, 20, 22 } },
    B_DARK, 0x3A0F20, 0x1A0710, B_CRIM, 0x7A1029, B_DARK, 0xE7B34C, 0xD9A58C, beleth_under, beleth_dress, beleth_head, beleth_left, 0, 1, 1 };

/* ==== 124. MICHAEL, THE RECAST VICTORY. "Still the last second, every time." Everybody else breathes when they stand; he does not: the
 * sword is up, the cape is caught mid-turn, only the fire moves. ==== */
#define V_GOLD 0xE9B949
#define V_IVORY 0xF6F1E2
static void michael_under(void) { part(HB_TAPER, 0, -0.55f, 0, 1.75f, 1.6f, 1.4f, V_IVORY); push(); at(0, -0.65f, 0.70f); rx(-8.0f); card(0, 0, 0, 0.66f, 1.7f, TEAM); pop(); }   /* tabard */
static void michael_dress(void) {
    int i, j; float beatw = P->airborne && !P->dead ? 26.0f * wave(2.2f, 0) : 0.0f, open = P->act == HB_ACT_RAISE ? K.act : 0.0f;
    push(); at(0, 1.66f, 0.56f); rx(6.0f); rz(45.0f); glim(0, 0, 0, 0.50f, 0.50f, 0xFFF6CF); pop();
    for (i = -1; i <= 1; i += 2) {
        push(); at((float)i * 1.16f, 2.22f, 0); rz((float)i * -16.0f); part(HB_TAPER, 0, 0.05f, 0, 1.05f, 0.62f, 1.15f, V_GOLD);
        if (i > 0) { at(0, 0.42f, 0.30f); rx(70.0f); part(HB_SPIKE, 0, 0.1f, 0, 0.60f, 1.0f, 0.50f, 0x3F6B3A); }   /* what is left of the dragon he wears */
        pop();
        push(); at((float)i * 0.30f, 2.15f, -0.62f); ry((float)i * -24.0f); rz((float)i * (beatw + 14.0f * open));                /* the wings: four feathers each */
        for (j = 0; j < 4; j++) { push(); at((float)i * 0.32f * (float)j, 0.22f * (float)j, -0.04f * (float)j); rz((float)i * (24.0f + 25.0f * (float)j)); part(HB_SPIKE, 0, -(1.35f + 0.28f * (float)j), 0, 1.05f, -(2.9f + 0.6f * (float)j), -0.24f, j & 1 ? 0xDDD3B8 : V_IVORY); pop(); }
        pop();
    }
    push(); at(0, 2.2f, -0.58f); rx(14.0f); rz(-9.0f);                                                 /* a cape in a wind that stopped */
    for (i = 0; i < 2; i++) { rx(6.0f + 10.0f * (float)i + 8.0f * K.pace); part(HB_BOX, 0, -0.95f, 0, 1.3f + 0.2f * (float)i, 2.0f, 0.16f, i & 1 ? TEAM_DARK : TEAM); at(0, -1.9f, 0); }
    pop();
}
static void michael_head(void) {
    int i;
    part(HB_TAPER, 0, 0.55f, 0.04f, 0.90f, -1.25f, -0.96f, 0xE3B590);
    part(HB_BOX, 0, 0.78f, -0.26f, 1.12f, 1.0f, 0.78f, 0xD8A23C);
    push(); at(0, 1.16f, 0.12f); rx(-10.0f); part(HB_TAPER, 0, 0, 0, 1.12f, 0.44f, 1.05f, 0xE8B850); pop();
    for (i = -1; i <= 1; i += 2) { if (P->dead) card((float)i * 0.21f, 0.70f, 0.50f, 0.22f, 0.05f, 0x6A4A30); else glim((float)i * 0.21f, 0.70f, 0.50f, 0.22f, 0.16f, 0x6FC4FF); }
    card(0, 0.28f, 0.48f, 0.28f, 0.07f, 0xA8604E);
    if (!P->dead) for (i = 0; i < 6; i++) { push(); at(0, 1.10f, -0.70f); rz(60.0f * (float)i); glim(0, 1.02f, 0, 1.28f, 0.16f, 0xFFEFA6); pop(); }
}
static void flaming_sword(void) {
    int i;
    part(HB_BOX, 0, 0.40f, 0, 1.15f, 0.22f, 0.28f, V_GOLD); part(HB_SPIKE, 0, 1.95f, 0, 0.44f, 3.1f, 0.20f, 0xF4F6FA);
    if (!P->dead) for (i = 0; i < 4; i++) { float q = fmodf(K.t * 1.7f + (float)i * 0.25f, 1.0f), y = 0.8f + 0.65f * (float)i; push(); at(0.24f * wave(1.3f, (float)i * 0.37f), y + 0.7f * q, 0.16f * wave(1.1f, (float)i * 0.53f)); ry(40.0f * (float)i); lit(HB_SPIKE, 0, 0, 0, 0.60f * (1.0f - 0.6f * q), 1.1f, 0.60f * (1.0f - 0.6f * q), q < 0.35f ? 0xFFE27A : q < 0.7f ? 0xFF9A2E : 0xE8481C); pop(); }
}
static void michael_left(void) { if (P->armed && !P->head_only) { push(); at(0, -0.20f, 0.04f); rx(200.0f); flaming_sword(); pop(); } }
static void michael_right(void) { if (!P->armed && !P->head_only) { push(); at(0, -0.20f, 0.04f); rx(200.0f); flaming_sword(); pop(); } }
static const Rig k_michael_armed = { 3.35f, 0.66f, 0.56f, 1.22f, 1.68f, 1.0f, 2.35f, 1.08f, 0.50f, 1.15f, 1.12f, 0, 32, 1, 0.0f, { { 148, -20, 14 }, { 10, 10, 20 } },
    V_IVORY, V_GOLD, 0xC9922E, 0xC98F2B, V_GOLD, V_IVORY, V_GOLD, 0xE3B590, michael_under, michael_dress, michael_head, michael_left, michael_right, 1, 0 };
static const Rig k_michael = { 3.35f, 0.66f, 0.56f, 1.22f, 1.68f, 1.0f, 2.35f, 1.08f, 0.50f, 1.15f, 1.12f, 0, 32, 1, 0.0f, { { 12, 12, 24 }, { 148, -20, 14 } },
    V_IVORY, V_GOLD, 0xC9922E, 0xC98F2B, V_GOLD, V_IVORY, V_GOLD, 0xE3B590, michael_under, michael_dress, michael_head, michael_left, michael_right, 1, 0 };

/* ==== 30. GUNNR, WHO ARGUED WITH A RAVEN. No magic of her own: mail, wool, a good axe. Four notches on the shield, for the times she was
 * right. The raven is on her shoulder and will not look at her. ==== */
#define N_MAIL 0x8C93A1
#define N_WOOL 0x3E5470
#define N_HAIR 0xE3BE6C
static void gunnr_under(void) { part(HB_TAPER, 0, -0.50f, 0, 1.85f, 1.6f, 1.45f, 0x7B8290); }
static void gunnr_dress(void) {
    part(HB_BOX, 0, 0.32f, 0, 1.24f, 0.32f, 1.06f, 0x5A3B22);
    part(HB_TAPER, 0, 2.28f, -0.02f, 2.2f, 0.62f, 1.75f, 0x7A5E42);                                  /* a wolf, once */
    cloak(1, 2.15f, -0.70f, 1.9f, 1.9f, 3.5f, TEAM_DARK, TEAM_DARK);
    push(); at(-0.95f, 2.56f, -0.02f); ry(-128.0f); crow(1.05f, P->airborne ? 1.0f : 0.0f, 0x16151C, 0x33323C, 6.0f * wave(0.13f, 0)); pop();   /* he has nothing to say to her */
    if (P->armed) { push(); at(0.05f, 0.72f, -0.98f); rz(42.0f); part(HB_BOX, 0, 0.1f, 0, 0.16f, 3.2f, 0.16f, 0x6B4A2E); part(HB_TAPER, 0.40f, 1.42f, 0, 0.75f, 0.85f, 0.16f, 0xC4CAD6); pop(); }
}
static void gunnr_head(void) {
    int i;
    part(HB_TAPER, 0, 0.55f, 0.04f, 0.90f, -1.25f, -0.96f, 0xE6B99C);
    for (i = -1; i <= 1; i += 2) { push(); at((float)i * 0.52f, 0.60f, 0.16f); rx(-14.0f); rz((float)i * 4.0f); part(HB_TAPER, 0, -0.85f, 0, 0.42f, -1.9f, -0.42f, N_HAIR); pop(); card((float)i * 0.25f, 0.50f, 0.480f, 0.28f, 0.11f, TEAM); }   /* braids */
    part(HB_BOX, 0, 0.55f, -0.38f, 1.02f, 1.0f, 0.50f, N_HAIR);
    part(HB_CONE, 0, 1.36f, -0.02f, 1.52f, 1.0f, 1.56f, N_MAIL);                                    /* a plain helm. No wings: that is the other ones */
    push(); at(0, 0.72f, 0.56f); card(0, 0, 0, 0.15f, 0.56f, 0x5E6472); pop();
    eyes(0.71f, 0.49f, 0.24f, 0.20f, 0.15f, 0x245566);
    card(0, 0.27f, 0.48f, 0.28f, 0.07f, 0x9A5048);
}
static void gunnr_left(void) {                                                                        /* the shield, on the forearm */
    int i;
    push(); at(0.34f, 0.45f, 0.05f); rz(90.0f);
    part(HB_CYL, 0, 0.02f, 0, 2.65f, 0.20f, 2.65f, 0x5E4128); part(HB_CYL, 0, -0.10f, 0, 2.20f, 0.14f, 2.20f, TEAM);
    part(HB_SPIKE, 0, -0.32f, 0, 0.80f, -0.36f, -0.80f, N_MAIL);
    rx(90.0f); for (i = 0; i < 4; i++) card(0.76f, -0.36f + 0.22f * (float)i, 0.18f, 0.44f, 0.11f, 0xF4F1E6);   /* one, two, three, four */
    pop();
}
static void gunnr_right(void) {
    if (P->armed) return;
    push(); at(0, -0.22f, 0.05f); rx(-96.0f); part(HB_BOX, 0, 0.6f, 0, 0.17f, 3.1f, 0.17f, 0x6B4A2E); push(); at(0, 1.82f, 0.42f); rx(-90.0f); part(HB_TAPER, 0, 0, 0, 0.16f, 0.95f, 1.0f, 0xC4CAD6); pop(); pop();
}
static const Rig k_gunnr = { 3.15f, 0.62f, 0.54f, 1.32f, 1.66f, 1.02f, 2.3f, 1.04f, 0.48f, 1.15f, 1.12f, 3, 32, 3, 1.1f, { { 38, 14, 66 }, { 22, 12, 42 } },
    N_WOOL, 0x6E543B, 0x3B2A1C, N_MAIL, N_MAIL, N_WOOL, 0x5A3B22, 0xE6B99C, gunnr_under, gunnr_dress, gunnr_head, gunnr_left, gunnr_right, 1, 0 };

/* ---- the way in ---- */
static const struct { const char *name; float stride_m, face_y, face_z, face_r; } k_hero[HB_COUNT] = {
    /* ground covered by one full step of each: two footfalls, or once around the wheel */
    { "THE UNICORN", 10.5f, 6.75f, 0.35f, 1.55f }, { "THE DUCK", 6.0f, 5.45f, 0.3f, 1.45f }, { "DOC WHEEL", 16.0f, 6.30f, 0.1f, 1.20f }, { "THE MORRIGAN", 10.0f, 6.45f, 0.1f, 1.35f },
    { "GARY", 8.4f, 5.95f, 0.1f, 1.10f }, { "BELETH", 10.2f, 6.60f, 0.0f, 1.35f }, { "MICHAEL", 11.4f, 6.45f, 0.0f, 1.35f }, { "GUNNR", 10.6f, 6.15f, 0.1f, 1.25f } };

const char *hero_body_name(int hero) { return hero >= 0 && hero < HB_COUNT ? k_hero[hero].name : ""; }
int hero_body_act(int hero, int slot) {
    static const unsigned char act[HB_COUNT][3] = {
        { HB_ACT_LUNGE, HB_ACT_RAISE, HB_ACT_RAISE },   /* DIAGNOSTIC CHARGE, SPAGHETTI VENT, FULL DISCLOSURE */
        { HB_ACT_PULL, HB_ACT_RAISE, HB_ACT_PULL },     /* TELEKINETIC YANK, SMOKE BOMB, TOTAL TELEKINESIS */
        { HB_ACT_RAISE, HB_ACT_LUNGE, HB_ACT_RAISE },   /* BEDSIDE MANNER, HOUSE CALL, NO COMBAT POWER */
        { HB_ACT_POINT, HB_ACT_LUNGE, HB_ACT_SLAM },    /* THE WASHER'S STRIKE, THREE FORMS, THE CROW CONFIRMS IT */
        { HB_ACT_POINT, HB_ACT_POINT, HB_ACT_SLAM },    /* THE PROPERTY, AIMED SHOT, SLOW DOWN, TRACK MEET */
        { HB_ACT_POINT, HB_ACT_PULL, HB_ACT_SLAM },     /* EVERY LOVE TRIANGLE, LEASHED WITH SONG, THE DETONATION */
        { HB_ACT_SLAM, HB_ACT_RAISE, HB_ACT_RAISE },    /* FLAMING SWORD, HEAVEN'S SHIELD, RECAST VICTORY */
        { HB_ACT_SLAM, HB_ACT_SLAM, HB_ACT_POINT } };   /* ARGUED WITH A RAVEN, CONSECRATION, VALHALLA HAS YET TO ADMIT IT */
    return hero >= 0 && hero < HB_COUNT && slot >= 0 && slot < 3 ? act[hero][slot] : HB_ACT_NONE;
}
void hero_body_face(int hero, float *y, float *z, float *r) { int h = hero >= 0 && hero < HB_COUNT ? hero : 0; *y = k_hero[h].face_y; *z = k_hero[h].face_z; *r = k_hero[h].face_r; }

void hero_body_walk(int hero, const HeroPose *p) {
    HeroWalk *w = p->walk; float dt, dx, dz, d, want, k;
    if (!w || hero < 0 || hero >= HB_COUNT) return;
    dt = (float)(int)(p->now_ms - w->ms) * 0.001f; dx = p->x - w->x; dz = p->z - w->z;
    if (!w->ms || dt > 0.5f || dt < 0.0f) { w->x = p->x; w->z = p->z; w->ms = p->now_ms ? p->now_ms : 1u; w->pace = 0; return; }
    if (dt < 0.001f) return;                                       /* twice in a frame */
    d = sqrtf(dx * dx + dz * dz);
    w->x = p->x; w->z = p->z; w->ms = p->now_ms;
    if (d > 14.0f) return;                                         /* it did not walk there */
    want = clamp1(d / dt / 20.0f); k = clamp1(dt * 9.0f);
    w->pace += (want - w->pace) * k;
    w->phase = fmodf(w->phase + 6.2831853f * d / k_hero[hero].stride_m, 6.2831853f);
}

void hero_body_draw(int hero, const HeroPose *p, float grow, HeroDrawFn draw, void *ctx, float hand[16]) {
    int i;
    if (hero < 0 || hero >= HB_COUNT) return;
    memset(K.m[0], 0, sizeof K.m[0]);
    for (i = 0; i < 4; i++) K.m[0][i * 5] = 1.0f;
    K.d = 0; K.draw = draw; K.ctx = ctx; K.p = p; K.grow = grow;
    K.t = (float)(p->now_ms % 1000000u) * 0.001f + (float)(p->id % 64) * 1.37f;
    K.still = p->dead ? 0.0f : 1.0f;
    K.pace = p->walk && !p->dead ? p->walk->pace : 0.0f;
    K.s = p->walk ? sinf(p->walk->phase) : 0.0f; K.c = p->walk ? cosf(p->walk->phase) : 1.0f;
    K.act = p->act && !p->dead ? ease(p->act_t / 0.18f) * (1.0f - ease((p->act_t - 0.65f) / 0.35f)) : 0.0f;
    memcpy(K.hand, K.m[0], sizeof K.hand);
    switch (hero) {
    case HB_UNICORN: person(&k_unicorn); break;
    case HB_DUCK: duck(); break;
    case HB_DOC_WHEEL: doc_wheel(); break;
    case HB_MORRIGAN: if (p->act == HB_ACT_LUNGE && !p->dead && p->act_t < 1.0f) morrigan_wolf(); else person(&k_morrigan); break;
    case HB_GARY: person(&k_gary); break;
    case HB_BELETH: person(&k_beleth); break;
    case HB_MICHAEL: person(p->armed ? &k_michael_armed : &k_michael); break;
    default: person(&k_gunnr); break;
    }
    if (hand) memcpy(hand, K.hand, sizeof K.hand);
}
