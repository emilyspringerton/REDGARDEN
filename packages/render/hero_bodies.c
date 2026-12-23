/* hero_bodies.c -- see hero_bodies.h. The home of this file is REDGARDEN/packages/render; SHANKPIT carries a copy. */
#include "hero_bodies.h"

#include <math.h>
#include <string.h>

/* ---- unit shapes ---- */
#define SEG 10
static float g_v[HB_SHAPES][720 * 6];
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
/* rings of `seg` points from the bottom up: a box is four, a cylinder ten, a ball several */
static void lathe(int s, int seg, float turn, const float *ry, int rings) {   /* ry: radius, y per ring */
    int i, j; float p[4][3];
    for (j = 0; j + 1 < rings; j++) for (i = 0; i < seg; i++) {
        float a = turn + 6.2831853f * (float)i / (float)seg, b = turn + 6.2831853f * (float)(i + 1) / (float)seg;
        float r0 = ry[j * 2], y0 = ry[j * 2 + 1], r1 = ry[j * 2 + 2], y1 = ry[j * 2 + 3];
        p[0][0] = sinf(a) * r0; p[0][1] = y0; p[0][2] = cosf(a) * r0; p[1][0] = sinf(b) * r0; p[1][1] = y0; p[1][2] = cosf(b) * r0;
        p[2][0] = sinf(b) * r1; p[2][1] = y1; p[2][2] = cosf(b) * r1; p[3][0] = sinf(a) * r1; p[3][1] = y1; p[3][2] = cosf(a) * r1;
        quad(s, p[0], p[1], p[2], p[3]);
    }
}
static void build(void) {
    static const float h = 0.70710678f;                  /* a square's corner, half a unit from the middle on each side */
    static const float box[] = { 0, -.5f, .70710678f, -.5f, .70710678f, .5f, 0, .5f }, taper[] = { 0, -.5f, .70710678f, -.5f, .43f, .5f, 0, .5f };
    static const float spike[] = { 0, -.5f, .70710678f, -.5f, 0, .5f }, cyl[] = { 0, -.5f, .5f, -.5f, .5f, .5f, 0, .5f }, cone[] = { 0, -.5f, .5f, -.5f, 0, .5f };
    float ball[14]; int i;
    (void)h;
    if (g_built) return;
    for (i = 0; i < 7; i++) { float a = -1.5707963f + 3.1415927f * (float)i / 6.0f; ball[i * 2] = 0.5f * cosf(a); ball[i * 2 + 1] = 0.5f * sinf(a); }
    lathe(HB_BOX, 4, 0.78539816f, box, 4); lathe(HB_TAPER, 4, 0.78539816f, taper, 4); lathe(HB_SPIKE, 4, 0.78539816f, spike, 3);
    lathe(HB_CYL, SEG, 0, cyl, 4); lathe(HB_CONE, SEG, 0, cone, 3); lathe(HB_BALL, SEG, 0, ball, 7);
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
/* a part; a small thing (gone from the rim and from far away); something lit. A negative h AND d stands the shape on its head */
static void part(int s, float x, float y, float z, float w, float h, float d, int c) { emit(s, x, y, z, w, h, d, c, 0); }
static void bit(int s, float x, float y, float z, float w, float h, float d, int c) { if (K.grow <= 0.0f && !P->plain) emit(s, x, y, z, w, h, d, c, 0); }
static void lit(int s, float x, float y, float z, float w, float h, float d, int c) { if (K.grow <= 0.0f) emit(s, x, y, z, w, h, d, c, 1); }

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
        part(HB_TAPER, 0, -up * 0.5f, 0, R->thigh * 1.12f, -up, -R->thigh * 1.2f, R->c_thigh);
        at(0, -up, 0); rx(kn);
        part(HB_BOX, 0, 0, 0.02f, R->calf * 1.02f, R->calf * 0.7f, R->calf * 1.05f, R->c_calf);
        part(HB_TAPER, 0, -lo * 0.5f + 0.1f, 0, R->calf * 1.1f, -lo + 0.2f, -R->calf * 1.15f, R->c_calf);
        rx(-kn * 0.35f);
        part(HB_TAPER, 0, -lo + 0.24f, R->calf * 0.42f, R->calf * 1.15f, 0.46f, R->calf * 2.0f, R->c_foot);
        bit(HB_BOX, 0, -lo + 0.05f, R->calf * 0.42f, R->calf * 1.2f, 0.1f, R->calf * 2.06f, 0x15130F);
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
    part(HB_BALL, 0, 0, 0, R->arm * 1.35f, R->arm * 1.35f, R->arm * 1.35f, R->c_upper);
    part(HB_TAPER, 0, -R->upper * 0.5f, 0, R->arm * 1.1f, -R->upper, -R->arm * 1.1f, R->c_upper);
    at(0, -R->upper, 0); rx(-elbow);
    part(HB_TAPER, 0, -R->lower * 0.5f + 0.05f, 0, R->arm * 1.0f, -R->lower - 0.1f, -R->arm * 1.0f, R->c_lower);
    at(0, -R->lower, 0);
    part(HB_BOX, 0, -0.17f, 0.02f, R->arm * 0.78f, 0.40f, R->arm * 0.9f, R->c_hand);
    bit(HB_BOX, -side * R->arm * 0.42f, -0.10f, 0.12f, 0.13f, 0.26f, 0.15f, R->c_hand);          /* a thumb */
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
    if (!P->head_only) {
        part(HB_TAPER, 0, r->trunk * 0.22f, 0, r->waist * 1.12f, r->trunk * 0.5f, r->depth * 1.02f, r->c_waist);
        part(HB_TAPER, 0, r->trunk * 0.70f, 0, r->chest, -r->trunk * 0.62f, -r->depth * (1.12f + 0.03f * breath), r->c_chest);
    } else part(HB_TAPER, 0, r->trunk * 0.70f, 0, r->chest, -r->trunk * 0.62f, -r->depth * 1.12f, r->c_chest);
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
static void eyes(float y, float z, float gap, float w, float h, int white, int iris) {
    int i, shut = K.still > 0 && fmodf(K.t, 3.7f) < 0.11f;
    if (P->dead || shut) { for (i = -1; i <= 1; i += 2) bit(HB_BOX, (float)i * gap, y, z, w, h * 0.22f, 0.05f, 0x2A2020); return; }
    for (i = -1; i <= 1; i += 2) {
        bit(HB_BOX, (float)i * gap, y, z, w, h, 0.05f, white);
        bit(HB_BOX, (float)i * gap, y - h * 0.05f, z + 0.03f, w * 0.48f, h * 0.8f, 0.04f, iris);
    }
}
/* a crow or a raven, standing at the origin, facing +z; flap 0..1 */
static void crow(float s, float flap, int c, int beak, float look) {
    int i;
    push();
    part(HB_BALL, 0, 0.34f * s, 0, 0.42f * s, 0.46f * s, 0.80f * s, c);
    part(HB_TAPER, 0, 0.26f * s, -0.52f * s, 0.30f * s, 0.10f * s, 0.55f * s, c);
    for (i = -1; i <= 1; i += 2) {
        push(); at((float)i * 0.18f * s, 0.42f * s, 0); rz((float)i * flap * (28.0f + 45.0f * wave(4.0f, 0)));
        part(HB_BOX, (float)i * (0.06f + 0.42f * flap) * s, -0.04f * s, -0.12f * s, (0.10f + 0.85f * flap) * s, (0.32f - 0.24f * flap) * s, 0.72f * s, c); pop();
        bit(HB_BOX, (float)i * 0.09f * s, 0.05f * s, 0.05f * s, 0.05f * s, 0.18f * s, 0.05f * s, beak);
    }
    at(0, 0.62f * s, 0.28f * s); ry(look);
    part(HB_BALL, 0, 0.06f * s, 0, 0.34f * s, 0.34f * s, 0.36f * s, c);
    push(); at(0, 0.04f * s, 0.26f * s); rx(96.0f); part(HB_SPIKE, 0, 0, 0, 0.13f * s, 0.34f * s, 0.15f * s, beak); pop();
    for (i = -1; i <= 1; i += 2) bit(HB_BOX, (float)i * 0.15f * s, 0.10f * s, 0.10f * s, 0.05f * s, 0.07f * s, 0.07f * s, 0xF2EFE4);
    pop();
}

/* ==== 104. THE UNICORN, ALLEGEDLY A ROBOT. "The less believable claim, still standing." Nothing here settles it: the seams could be
 * tailoring, the bolt at the horn could be jewellery. The spaghetti is real. ==== */
#define U_HIDE 0xF3EFE8
#define U_SEAM 0xB9B4BE
#define U_MANE 0xE46CC0
#define U_MANE2 0x8F6BE0
#define U_GOLD 0xF0BE4A
static void unicorn_under(void) {
    int i;
    push(); at(0, 0.25f, -0.62f); rx(-28.0f - 14.0f * K.pace);
    for (i = 0; i < 4; i++) { rx(9.0f + 5.0f * wave(0.5f, (float)i * 0.13f)); part(HB_TAPER, 0, -0.38f, 0, 0.62f - 0.10f * (float)i, 0.86f, 0.5f - 0.08f * (float)i, i & 1 ? U_MANE2 : U_MANE); at(0, -0.72f, 0); }
    pop();
}
static void unicorn_dress(void) {
    int i;
    part(HB_CYL, 0, 2.46f, -0.02f, 1.78f, 0.46f, 1.66f, TEAM);                                       /* a scarf. It says it does not feel the cold */
    push(); at(0.44f, 2.30f, 0.78f); rz(7.0f); rx(-4.0f - 8.0f * K.pace); part(HB_BOX, 0, -0.62f, 0, 0.50f, 1.25f, 0.14f, TEAM_DARK); bit(HB_BOX, 0, -1.10f, 0.02f, 0.52f, 0.12f, 0.15f, TEAM); pop();
    for (i = -1; i <= 1; i += 2) { bit(HB_BOX, (float)i * 1.04f, 1.45f, 0.60f, 0.05f, 1.2f, 0.40f, U_SEAM); bit(HB_CYL, (float)i * 0.90f, 0.42f, 0.70f, 0.16f, 0.16f, 0.10f, 0x7D7884); }
    part(HB_BOX, 0, 0.98f, 0.76f, 1.24f, 0.86f, 0.22f, 0x4A4652);                                    /* the vent */
    for (i = 0; i < 4; i++) bit(HB_BOX, 0, 0.68f + 0.2f * (float)i, 0.90f, 1.06f, 0.07f, 0.08f, 0x8A8592);
    for (i = 0; i < 5; i++) {                                                                         /* what comes out of it */
        float x = -0.42f + 0.21f * (float)i, l = 0.55f + 0.28f * (float)((i * 3) % 4) / 3.0f;
        push(); at(x, 0.72f, 0.96f); rx(-8.0f + 7.0f * wave(0.6f, (float)i * 0.21f)); rz(6.0f * wave(0.45f, (float)i * 0.3f));
        bit(HB_CYL, 0, -l * 0.5f, 0, 0.11f, l, 0.11f, 0xF6D67A); pop();
    }
    bit(HB_BALL, 0.18f, 0.80f, 1.02f, 0.34f, 0.34f, 0.34f, 0x8A3B22);
    if (K.act > 0.05f && P->act == HB_ACT_RAISE) for (i = 0; i < 5; i++) {
        float k = fmodf(K.t * 1.4f + (float)i * 0.2f, 1.0f);
        lit(HB_BALL, -0.5f + 0.25f * (float)i, 1.0f + 2.4f * k, 1.1f + 0.5f * k, 0.3f + 0.6f * k, 0.3f + 0.6f * k, 0.3f + 0.6f * k, 0xF2F0F5);
    }
}
static void unicorn_head(void) {
    int i; float nod = 2.0f * wave(0.4f, 0) * K.still;
    part(HB_TAPER, 0, 0.42f, -0.05f, 1.05f, 1.1f, 1.15f, U_HIDE);                                    /* the neck */
    for (i = 0; i < 3; i++) part(HB_BOX, 0, 0.25f + 0.45f * (float)i, -0.68f - 0.04f * (float)i, 0.36f, 0.52f, 0.42f, i & 1 ? U_MANE2 : U_MANE);
    at(0, 1.12f, 0.12f); rx(nod);
    part(HB_BOX, 0, 0.22f, 0, 1.06f, 1.0f, 1.12f, U_HIDE);
    push(); at(0, 0.04f, 1.0f); rx(104.0f); part(HB_TAPER, 0, 0, 0, 0.92f, 1.35f, 0.84f, U_HIDE); pop();
    part(HB_TAPER, 0, -0.14f, 1.52f, 0.56f, 0.46f, 0.34f, 0xD6CACB);                                   /* the muzzle, and sauce on it */
    for (i = -1; i <= 1; i += 2) {
        bit(HB_BOX, (float)i * 0.15f, -0.04f, 1.68f, 0.08f, 0.13f, 0.05f, 0x4A3A40);
        push(); at((float)i * 0.40f, 0.88f, -0.22f); rz((float)i * -14.0f); part(HB_SPIKE, 0, 0, 0, 0.34f, 0.62f, 0.26f, U_HIDE); bit(HB_SPIKE, 0, -0.04f, 0.09f, 0.18f, 0.42f, 0.12f, 0xE9A9B8); pop();
        bit(HB_BOX, (float)i * 0.54f, 0.08f, 0.02f, 0.03f, 0.75f, 0.05f, U_SEAM);                    /* a seam behind the jaw */
        bit(HB_CYL, (float)i * 0.55f, -0.18f, 0.18f, 0.12f, 0.14f, 0.14f, 0x7D7884);
    }
    bit(HB_BOX, 0.14f, -0.34f, 1.67f, 0.22f, 0.12f, 0.08f, 0xC23A1E);
    bit(HB_BOX, 0, -0.27f, 1.69f, 0.46f, 0.04f, 0.04f, 0x5A3B42);
    part(HB_TAPER, 0, 0.80f, 0.30f, 0.62f, 0.42f, 0.66f, U_MANE);                                    /* a fringe */
    part(HB_BOX, 0, 0.55f, -0.62f, 0.42f, 0.9f, 0.36f, U_MANE2);
    if (P->dead) eyes(0.34f, 0.60f, 0.40f, 0.26f, 0.30f, 0, 0);
    else {                                                                                            /* one eye is an eye. The other one is a light */
        bit(HB_BOX, 0.42f, 0.34f, 0.57f, 0.26f, 0.34f, 0.05f, 0x1E1A2A); bit(HB_BOX, 0.46f, 0.42f, 0.60f, 0.09f, 0.10f, 0.03f, 0xFFFFFF);
        bit(HB_CYL, -0.42f, 0.34f, 0.56f, 0.36f, 0.34f, 0.10f, 0x4A4652); lit(HB_BOX, -0.42f, 0.34f, 0.62f, 0.18f, 0.18f, 0.05f, fmodf(K.t, 2.6f) < 0.09f ? 0x5A1020 : 0xFF3B52);
    }
    push(); at(0, 0.98f, 0.42f); rx(24.0f);                                                           /* the horn, and the collar it is bolted on with */
    part(HB_CYL, 0, 0.02f, 0, 0.42f, 0.16f, 0.42f, 0x9A95A2);
    for (i = 0; i < 4; i++) { float w = 0.34f - 0.075f * (float)i; ry(28.0f); part(HB_TAPER, 0, 0.26f + 0.34f * (float)i, 0, w, 0.36f, w, i & 1 ? 0xFFE08A : U_GOLD); }
    lit(HB_BALL, 0, 1.60f, 0, 0.13f, 0.13f, 0.13f, fmodf(K.t, 1.6f) < 0.8f ? 0xFFF6C8 : 0xF0BE4A);
    pop();
}
static void unicorn_left(void) {                                                                      /* the fork it was interrupted with */
    int i;
    push(); at(0, -0.22f, 0.1f); rx(-72.0f);
    bit(HB_BOX, 0, 0.15f, 0, 0.09f, 1.3f, 0.09f, 0xC9CCD6); bit(HB_BOX, 0, 0.86f, 0, 0.34f, 0.10f, 0.08f, 0xC9CCD6);
    for (i = -1; i <= 1; i++) bit(HB_BOX, 0.13f * (float)i, 1.05f, 0, 0.06f, 0.36f, 0.06f, 0xC9CCD6);
    bit(HB_BALL, 0, 1.05f, 0, 0.44f, 0.30f, 0.40f, 0xF6D67A);
    pop();
}
static const Rig k_unicorn = { 3.0f, 0.78f, 0.62f, 1.62f, 2.2f, 1.28f, 2.45f, 1.36f, 0.62f, 1.2f, 1.15f, 3, 34, 4, 1.0f, { { 34, 10, 58 }, { 8, 12, 14 } },
    U_HIDE, U_HIDE, 0x6B5F6E, U_HIDE, U_HIDE, U_HIDE, U_HIDE, 0x6B5F6E, unicorn_under, unicorn_dress, unicorn_head, unicorn_left, 0, 1 };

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
        part(HB_CYL, 0, -0.68f, 0, 0.30f, 1.35f, 0.30f, D_BILL);
        at(0, -1.40f, 0.10f); rx(P->airborne ? 34.0f : a * 0.6f);
        part(HB_TAPER, 0, 0, 0.26f, 1.02f, 0.22f, 1.25f, D_BILL);                                    /* webbed */
        for (int k = -1; k <= 1; k++) part(HB_BOX, 0.34f * (float)k, 0.0f, 0.86f, 0.22f, 0.16f, 0.34f, D_BILL);
        pop();
    }
    rz(wad); rx(3.0f + 5.0f * K.pace + (P->act == HB_ACT_LUNGE ? 25.0f * w : 0));
    if (!P->head_only) {
        part(HB_BALL, 0, 2.35f, -0.05f, 2.75f * br, 2.6f, 2.55f * br, D_TUX);                       /* a very good fit */
        part(HB_BALL, 0, 3.25f, 0.05f, 2.35f * br, 2.3f, 2.05f * br, D_TUX);
        part(HB_BOX, 0, 2.85f, 0.98f, 0.95f, 1.75f, 0.42f, 0xFBFAF6);                               /* the shirt */
        for (i = 0; i < 3; i++) bit(HB_BALL, 0, 2.45f + 0.42f * (float)i, 1.22f, 0.12f, 0.12f, 0.10f, 0x2B2B33);
        for (i = -1; i <= 1; i += 2) {
            push(); at((float)i * 0.62f, 3.05f, 0.98f); rz((float)i * -16.0f); part(HB_BOX, 0, 0, 0.02f, 0.42f, 1.65f, 0.40f, 0x23232B); bit(HB_BOX, (float)i * -0.16f, 0.1f, 0.21f, 0.10f, 1.35f, 0.04f, 0x3A3A46); pop();
            push(); at((float)i * 0.42f, 1.75f, -1.05f); rx(-34.0f - 12.0f * K.pace); rz((float)i * 6.0f); part(HB_TAPER, 0, -0.60f, 0, 0.72f, -1.5f, -0.20f, D_TUX); pop();   /* tails */
        }
        part(HB_CYL, 0, 1.92f, 0.12f, 2.42f, 0.42f, 2.35f, TEAM);                                   /* the cummerbund is his side's */
        push(); at(0, 2.35f, -1.35f); rx(-58.0f); part(HB_TAPER, 0, 0, 0, 1.0f, 1.0f, 0.42f, D_WHITE); pop();   /* and behind it, a duck */
        bit(HB_BOX, 0.78f, 3.42f, 1.06f, 0.30f, 0.22f, 0.10f, TEAM);                                 /* pocket square */
        push(); at(-0.80f, 2.95f, 1.14f); rz(4.0f); bit(HB_BOX, 0, 0, 0, 0.42f, 0.56f, 0.06f, 0xF2F4F7); bit(HB_BOX, 0, 0.18f, 0.04f, 0.42f, 0.16f, 0.03f, 0x1F3F8F); bit(HB_BOX, -0.09f, -0.08f, 0.04f, 0.16f, 0.22f, 0.03f, 0xD9B48A); pop();   /* GOVERNMENT, it says */
        for (i = 0; i < 2; i++) {                                                                     /* wings, in sleeves */
            float side = i ? -1.0f : 1.0f, out = 8.0f + 4.0f * wave(0.27f, (float)i * 0.5f) * K.still + 60.0f * lift + (P->airborne ? 55.0f + 25.0f * wave(5.0f, 0) : 0) + (P->dead ? 40.0f : 0), fwd = 4.0f + (P->act == HB_ACT_POINT && !i ? 80.0f * w : 0) + 50.0f * lift;
            push(); at(side * 1.12f, 3.75f, 0); rz(side * out); rx(-fwd);
            part(HB_TAPER, side * 0.08f, -0.95f, 0, 0.42f, -2.0f, -1.15f, D_TUX);
            bit(HB_BOX, side * 0.09f, -1.86f, 0, 0.46f, 0.16f, 0.98f, 0xFBFAF6);                     /* cuff */
            for (int k = -1; k <= 1; k++) part(HB_TAPER, side * 0.08f, -2.18f, 0.28f * (float)k, 0.24f, -0.62f, -0.26f, D_WHITE);
            pop();
        }
    }
    push(); at(0, 4.15f, 0.12f); rz(-wad * 0.8f); rx(-P->pitch * 0.4f + (P->dead ? 30.0f : 0)); ry(7.0f * wave(0.11f, 0) * K.still);
    part(HB_CYL, 0, 0.18f, 0, 1.02f, 0.9f, 1.02f, D_WHITE);
    part(HB_CYL, 0, 0.12f, 0, 1.12f, 0.26f, 1.12f, 0xFBFAF6);                                        /* collar, bow tie */
    for (i = -1; i <= 1; i += 2) { push(); at((float)i * 0.30f, 0.06f, 0.62f); rz((float)i * 90.0f); part(HB_TAPER, 0, 0, 0, 0.34f, -0.50f, -0.24f, 0x0C0C10); pop(); }
    bit(HB_BOX, 0, 0.06f, 0.66f, 0.18f, 0.20f, 0.26f, 0x2B2B33);
    part(HB_BALL, 0, 1.36f, 0.05f, 1.85f, 1.75f, 1.80f, D_WHITE);
    part(HB_BALL, 0, 1.02f, 0.42f, 1.55f, 1.05f, 1.35f, D_WHITE);                                    /* cheeks */
    push(); at(0, 1.16f, 1.28f); rx(86.0f); part(HB_TAPER, 0, 0, 0, 0.98f, 0.95f, 0.30f, D_BILL); pop();
    push(); at(0, 0.98f, 1.18f); rx(94.0f + 10.0f * P->recoil); part(HB_TAPER, 0, 0, 0, 0.80f, 0.78f, 0.18f, 0xD97F1B); pop();
    for (i = -1; i <= 1; i += 2) bit(HB_BOX, (float)i * 0.17f, 1.33f, 1.32f, 0.07f, 0.05f, 0.14f, 0x8A4E12);
    eyes(1.62f, 0.86f, 0.42f, 0.30f, 0.40f, 0x15151B, lift > 0.1f ? 0x7FE8FF : 0x33333F);
    if (lift > 0.1f) for (i = -1; i <= 1; i += 2) lit(HB_BOX, (float)i * 0.42f, 1.62f, 0.90f, 0.24f, 0.32f, 0.06f, 0x9FF0FF);
    for (i = -1; i <= 1; i += 2) { push(); at((float)i * 0.42f, 1.92f, 0.86f); rz((float)i * 9.0f); bit(HB_BOX, 0, 0, 0, 0.44f, 0.09f, 0.12f, 0xD8D4C6); pop(); }   /* unimpressed */
    part(HB_TAPER, 0, 2.24f, -0.18f, 0.40f, 0.34f, 0.56f, D_WHITE);                                  /* slicked back */
    bit(HB_CYL, 0.92f, 1.42f, 0.0f, 0.14f, 0.24f, 0.24f, 0x33333F); bit(HB_CYL, 0.92f, 0.98f, -0.12f, 0.06f, 0.80f, 0.06f, 0xCFD3DA);   /* the earpiece */
    pop();
    /* what it is not touching: where its gun is, a coin, a folder with nothing it can discuss */
    push(); at(-1.95f, 3.55f + 0.08f * wave(0.5f, 0) * K.still, 0.55f - 0.25f * P->recoil); rx(-P->pitch - 6.0f * P->recoil); rz(4.0f * wave(0.23f, 0) * K.still);
    memcpy(K.hand, K.m[K.d], sizeof K.hand);
    if (!P->armed && !P->head_only) { bit(HB_BOX, 0, 0, 0.3f, 0.20f, 0.28f, 1.0f, 0x2B2B33); bit(HB_BOX, 0, -0.28f, -0.04f, 0.18f, 0.44f, 0.26f, 0x2B2B33); lit(HB_BALL, 0, 0, 0.84f, 0.14f, 0.14f, 0.14f, 0x7FE8FF); }
    pop();
    if (!P->dead && !P->head_only) for (i = 0; i < 2; i++) {
        float a = K.t * (0.9f + 2.4f * lift) + 3.14159f * (float)i, r2 = 2.2f + 0.5f * lift;
        push(); at(sinf(a) * r2, 5.0f + 0.35f * wave(0.31f, 0.4f * (float)i) + 0.7f * lift, cosf(a) * r2 * 0.8f); ry(a * 57.3f + 90.0f * K.t); rz(12.0f);
        if (i) { bit(HB_BOX, 0, 0, 0, 0.62f, 0.80f, 0.07f, 0xD9B67A); bit(HB_BOX, 0, 0.10f, 0.05f, 0.44f, 0.12f, 0.03f, 0xB3261E); }
        else bit(HB_CYL, 0, 0, 0, 0.42f, 0.08f, 0.42f, 0xE9C04D);
        pop();
    }
    pop();
}

/* ==== 25. BUER, THE WHEEL-PHYSICIAN. Five legs and no combat power. "The wheel turns toward what's ailing." He rolls; the coat, the
 * face and the bedside manner stay level. ==== */
static void doc_wheel(void) {
    int i, k; float roll = P->walk ? P->walk->phase * 57.29578f : 0.0f, cy = 0, w = K.act, up = P->act == HB_ACT_RAISE ? w : 0.0f, turn[5], bend[5];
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
        part(HB_BALL, 0, 0, 0, 1.5f, 1.8f, 1.8f, 0x2F3B52);
        for (i = 0; i < 5; i++) {
            push(); at(0.16f * (float)((i * 2) % 5 - 2), 0, 0); rx(turn[i]);
            part(HB_TAPER, 0, -0.72f, 0, 0.82f, -1.45f, -0.86f, 0x34425C);                           /* pinstripe */
            for (k = -1; k <= 1; k += 2) bit(HB_BOX, 0.24f * (float)k, -0.76f, 0, 0.05f, 1.1f, 0.88f, 0x8FA0BE);
            at(0, -1.35f, 0); rx(bend[i]);
            part(HB_TAPER, 0, -0.58f, 0, 0.64f, -1.25f, -0.66f, 0x2B374E);
            for (k = -1; k <= 1; k += 2) bit(HB_BOX, 0.18f * (float)k, -0.55f, 0, 0.05f, 0.9f, 0.68f, 0x8FA0BE);
            bit(HB_BOX, 0, -1.14f, 0, 0.50f, 0.16f, 0.52f, 0xE8E6DE);                                /* sock */
            rx(-bend[i] * 0.2f); part(HB_TAPER, 0, -1.30f, 0.20f, 0.58f, 0.40f, 1.10f, 0x4A2E1E);
            bit(HB_BOX, 0, -1.47f, 0.20f, 0.62f, 0.09f, 1.16f, 0x15100C);
            pop();
        }
        pop();
        for (i = -1; i <= 1; i += 2) {                                                                /* the axle, under a white coat cut around it */
            push(); at((float)i * 0.86f, cy, -0.05f); rz(90.0f); part(HB_CYL, 0, 0, 0, 1.55f, 0.36f, 1.55f, 0xF4F5F7); part(HB_CYL, 0, (float)i * -0.20f, 0, 0.72f, 0.14f, 0.72f, TEAM); pop();
        }
    }
    push(); at(0, (P->head_only ? 2.75f : cy) + 1.02f, 0.05f); rx(2.0f + 4.0f * K.pace);              /* what rides on it */
    part(HB_TAPER, 0, 0.75f, 0, 2.15f, 1.75f, 1.45f, 0xF4F5F7);
    if (!P->head_only) for (i = -1; i <= 1; i += 2) { push(); at((float)i * 0.72f, 0.05f, 0.55f); rz((float)i * 10.0f); part(HB_BOX, 0, -0.55f, 0, 0.62f, 1.5f, 0.16f, 0xE9EBEF); bit(HB_BOX, 0, -0.55f, 0.10f, 0.44f, 0.46f, 0.05f, 0xD4D8DE); pop(); }
    part(HB_BOX, 0, 0.92f, 0.60f, 0.62f, 1.25f, 0.20f, 0x9DB7D6);                                     /* shirt, tie, stethoscope */
    bit(HB_BOX, 0, 0.88f, 0.72f, 0.20f, 1.05f, 0.05f, TEAM);
    for (i = -1; i <= 1; i += 2) { push(); at((float)i * 0.36f, 1.02f, 0.70f); rz((float)i * 12.0f); bit(HB_BOX, 0, 0, 0, 0.09f, 1.15f, 0.09f, 0x23262E); pop(); }
    bit(HB_CYL, 0.26f, 0.42f, 0.78f, 0.34f, 0.12f, 0.34f, 0xC9CCD6);
    bit(HB_BOX, 0.72f, 0.95f, 0.58f, 0.36f, 0.10f, 0.08f, TEAM); bit(HB_BOX, 0.72f, 0.95f, 0.58f, 0.10f, 0.36f, 0.08f, TEAM);   /* the cross */
    for (i = 0; i < 3; i++) { push(); at(-0.72f + 0.12f * (float)(i - 1), 1.05f, 0.62f); rz(-14.0f * (float)(i - 1)); bit(HB_SPIKE, 0, 0.18f, 0, 0.12f, 0.52f, 0.08f, i & 1 ? 0x6FA84C : 0x4F8A3A); pop(); }   /* the virtues of herbs */
    for (i = 0; i < 2; i++) {                                                                          /* arms: the right one is steady, the left one has the bag */
        float side = i ? -1.0f : 1.0f, reach = i ? (P->armed ? 72.0f + P->pitch + 8.0f * P->recoil : 14.0f) : 10.0f - 8.0f * K.pace * K.s, el = i ? 14.0f : 12.0f, sp = i ? 4.0f : 12.0f;
        if (up > 0 && (!i || !P->armed)) { reach = mix(reach, 140.0f, up); sp = mix(sp, -34.0f, up); }
        else if (w > 0 && !i) reach = mix(reach, 88.0f, w);
        if (P->dead) { reach = 8; sp = 30; }
        push(); at(side * 1.06f, 1.32f, 0); rz(side * sp); rx(-reach);
        part(HB_BALL, 0, 0, 0, 0.72f, 0.72f, 0.72f, 0xF4F5F7); part(HB_TAPER, 0, -0.50f, 0, 0.58f, -1.05f, -0.58f, 0xF4F5F7);
        at(0, -1.0f, 0); rx(-el); part(HB_TAPER, 0, -0.45f, 0, 0.52f, -1.0f, -0.52f, 0xEDEFF2); bit(HB_BOX, 0, -0.92f, 0, 0.48f, 0.12f, 0.48f, 0x9DB7D6);
        part(HB_BOX, 0, -1.12f, 0.02f, 0.38f, 0.36f, 0.42f, 0xC99A78);
        if (i) { push(); at(0, -1.16f, 0.02f); rx(90.0f); memcpy(K.hand, K.m[K.d], sizeof K.hand); pop(); }
        else if (!P->head_only) { rx(reach * 0.85f + el); at(0, -1.30f, 0); bit(HB_BOX, 0, 0.02f, 0, 0.10f, 0.20f, 0.60f, 0x2A1A12); part(HB_TAPER, 0, -0.46f, 0, 0.62f, 0.80f, 1.35f, 0x5A3522); bit(HB_BOX, 0, -0.14f, 0, 0.50f, 0.10f, 1.02f, 0xD8B04A); lit(HB_BOX, 0.30f, -0.46f, 0, 0.05f, 0.34f, 0.11f, 0xF4F5F7); lit(HB_BOX, 0.30f, -0.46f, 0, 0.05f, 0.11f, 0.34f, 0xF4F5F7); }
        pop();
    }
    push(); at(0, 1.66f, 0.05f); rx(-P->pitch * 0.35f); ry(4.0f * wave(0.17f, 0) * K.still);           /* a kind face, over half-moons */
    part(HB_CYL, 0, 0.05f, 0, 0.52f, 0.36f, 0.52f, 0xC99A78);
    part(HB_BOX, 0, 0.62f, 0, 0.98f, 0.98f, 1.0f, 0xC99A78);
    part(HB_TAPER, 0, 1.16f, -0.08f, 1.06f, 0.30f, 1.02f, 0xB9BDC6);
    for (i = -1; i <= 1; i += 2) { part(HB_BOX, (float)i * 0.50f, 0.78f, -0.12f, 0.18f, 0.62f, 0.66f, 0xB9BDC6); bit(HB_BOX, (float)i * 0.23f, 0.94f, 0.52f, 0.28f, 0.08f, 0.08f, 0xC4C7CD); }
    part(HB_BOX, 0, 0.66f, -0.46f, 0.90f, 0.78f, 0.20f, 0xB9BDC6);
    eyes(0.74f, 0.51f, 0.23f, 0.20f, 0.18f, 0xF6F3EC, 0x3B5A46);
    for (i = -1; i <= 1; i += 2) { bit(HB_BOX, (float)i * 0.23f, 0.60f, 0.58f, 0.34f, 0.05f, 0.04f, 0xD8B04A); bit(HB_BOX, (float)i * 0.39f, 0.68f, 0.58f, 0.04f, 0.18f, 0.04f, 0xD8B04A); }
    part(HB_BOX, 0, 0.50f, 0.56f, 0.18f, 0.28f, 0.16f, 0xBD8A66);
    part(HB_TAPER, 0, 0.30f, 0.50f, 0.66f, -0.22f, -0.16f, 0xD9DBDF);                                /* moustache, and a small beard */
    part(HB_TAPER, 0, 0.04f, 0.44f, 0.42f, -0.36f, -0.22f, 0xD9DBDF);
    push(); at(0, 1.22f, 0.48f); rx(-18.0f); bit(HB_BOX, 0, -0.16f, -0.08f, 1.06f, 0.10f, 0.12f, 0x2A2D35); part(HB_CYL, 0, 0.10f, 0.02f, 0.1f, 0.1f, 0.1f, 0x2A2D35); rx(90.0f); lit(HB_CYL, 0, 0.08f, -0.10f, 0.46f, 0.08f, 0.46f, 0xE6EEF8); bit(HB_CYL, 0, 0.13f, -0.10f, 0.12f, 0.04f, 0.12f, 0x2A2D35); pop();   /* the head mirror */
    pop();
    if (up > 0.05f) for (i = 0; i < 6; i++) { float q = fmodf(K.t * 0.8f + (float)i / 6.0f, 1.0f), a = (float)i * 1.05f; push(); at(sinf(a) * 2.0f, -1.5f + 4.6f * q, cosf(a) * 2.0f); lit(HB_BOX, 0, 0, 0, 0.44f, 0.13f, 0.13f, 0x8CF0A8); lit(HB_BOX, 0, 0, 0, 0.13f, 0.44f, 0.13f, 0x8CF0A8); pop(); }
    pop(); pop();
}

/* ==== 68. THE MORRIGAN, ONCE REFUSED. The crow on the shoulder is how everyone finds out. The cloth over her arm is the one she
 * washed clean, for someone who has not died yet; she will not say why. Three forms: an eel, a wolf, a heifer. ==== */
#define M_BLACK 0x1B1822
#define M_FEATH 0x262233
#define M_SKIN 0xE8DDD8
static void morrigan_under(void) {
    int i;
    for (i = 0; i < 4; i++) { push(); ry(-54.0f + 36.0f * (float)i); part(HB_TAPER, 0, -1.25f, 0.42f, 0.98f, 2.7f, 0.16f, i & 1 ? 0x3A1420 : 0x2C1019); pop(); }   /* a red skirt gone black */
}
static void morrigan_dress(void) {
    int i, j;
    cloak(5, 2.35f, -0.62f, 2.0f, 3.3f, 5.0f, M_BLACK, M_FEATH);
    for (j = 0; j < 3; j++) for (i = 0; i < 7; i++) {                                                 /* feathers, in rows, over the shoulders */
        float a = -96.0f + 32.0f * (float)i, r = 1.02f + 0.16f * (float)j;
        push(); at(0, 2.42f - 0.36f * (float)j, -0.12f); ry(180.0f + a); at(0, 0, r * (fabsf(a) > 60 ? 1.12f : 0.80f)); rx(-24.0f + 7.0f * (float)j - 26.0f * K.act * (P->act == HB_ACT_RAISE || P->act == HB_ACT_SLAM));
        if (j == 0) part(HB_SPIKE, 0, -0.30f, 0, 0.56f, -0.98f, -0.14f, M_FEATH); else bit(HB_SPIKE, 0, -0.30f, 0, 0.56f, -0.98f, -0.14f, j & 1 ? M_BLACK : 0x342E47);
        pop();
    }
    part(HB_BOX, 0, 0.32f, 0, 1.42f, 0.34f, 1.0f, 0x4B3A2A);
    bit(HB_CYL, 0, 0.32f, 0.50f, 0.42f, 0.42f, 0.14f, TEAM);
    part(HB_BALL, 0.0f, 2.18f, 0.50f, 0.44f, 0.44f, 0.24f, TEAM);                                    /* the clasp */
    for (i = 0; i < 3; i++) bit(HB_BOX, 0, 0.80f + 0.36f * (float)i, 0.56f, 0.70f - 0.12f * (float)i, 0.07f, 0.05f, 0x6D5A3E);
    push(); at(0.98f, 2.62f, -0.05f);                                                                  /* she has one form that never leaves */
    if (P->act == HB_ACT_POINT || P->act == HB_ACT_SLAM) at(0.2f * K.act, 1.5f * K.act, 1.4f * K.act);
    crow(1.15f, P->dead ? 0.0f : K.act, 0x121018, 0x4A4654, 24.0f * wave(0.21f, 0) * (fmodf(K.t, 5.0f) < 2.5f ? 1.0f : -0.4f));
    pop();
}
static void morrigan_head(void) {
    int i;
    part(HB_CYL, 0, 0.08f, 0, 0.42f, 0.34f, 0.42f, M_SKIN);
    part(HB_TAPER, 0, 0.66f, 0.02f, 0.80f, -1.02f, -0.88f, M_SKIN);
    part(HB_BOX, 0, 1.12f, -0.14f, 0.98f, 0.42f, 1.04f, 0x4E0F18);                                   /* dark red, to the waist */
    for (i = -1; i <= 1; i += 2) { push(); at((float)i * 0.47f, 1.10f, 0.02f); rz((float)i * 4.0f); part(HB_BOX, 0, -0.95f, 0, 0.24f, 2.1f, 0.62f, 0x4E0F18); bit(HB_BOX, (float)i * 0.02f, -1.1f, 0.30f, 0.16f, 1.9f, 0.10f, 0x7A1A26); pop(); }
    part(HB_BOX, 0, 0.35f, -0.52f, 0.92f, 1.9f, 0.26f, 0x43101A);
    part(HB_TAPER, 0, 1.02f, -0.30f, 1.26f, 0.95f, 0.98f, M_BLACK);                                  /* the hood, back off the face */
    for (i = 0; i < 5; i++) { push(); at(0, 1.22f, -0.28f); rz(-56.0f + 28.0f * (float)i); part(HB_SPIKE, 0, 0.52f, 0, 0.24f, 0.82f - 0.12f * fabsf((float)i - 2.0f), 0.13f, M_FEATH); pop(); }
    eyes(0.74f, 0.45f, 0.20f, 0.19f, 0.13f, 0xF4F0EE, 0x8E1525);
    for (i = -1; i <= 1; i += 2) { push(); at((float)i * 0.20f, 0.88f, 0.46f); rz((float)i * 14.0f); bit(HB_BOX, 0, 0, 0, 0.26f, 0.05f, 0.05f, 0x3A0D14); pop(); }
    bit(HB_BOX, 0, 0.62f, 0.47f, 0.84f, 0.12f, 0.04f, TEAM_DARK);                                     /* a band of woad across the eyes, below them */
    bit(HB_BOX, 0, 0.58f, 0.52f, 0.12f, 0.24f, 0.12f, 0xDCCFC9); bit(HB_BOX, 0, 0.36f, 0.44f, 0.26f, 0.06f, 0.05f, 0x6E1220);
}
static void morrigan_left(void) {
    push(); at(0, 0.55f, 0); rx(R->rest[0][0] + R->rest[0][2]);                                       /* the cloth: white, dripping, clean. It hangs straight */
    part(HB_BOX, 0, 0.02f, 0.02f, 0.66f, 0.12f, 0.78f, 0xFDFDFB);
    part(HB_BOX, 0, -0.72f, 0.36f, 0.60f, 1.45f, 0.10f, 0xFDFDFB); part(HB_BOX, 0, -0.52f, -0.34f, 0.60f, 1.05f, 0.10f, 0xF1F2F2);
    if (!P->dead) lit(HB_BALL, 0.1f, -1.5f - 1.2f * fmodf(K.t * 0.8f, 1.0f), 0.36f, 0.08f, 0.15f, 0.08f, 0xBFE6FF);
    pop();
}
static void morrigan_right(void) {
    if (P->armed) return;
    push(); at(0, -0.22f, 0.06f); rx(90.0f - R->rest[1][0]);                                          /* a spear, as in the story */
    part(HB_CYL, 0, 0, 0.6f, 0.14f, 0.1f, 0.1f, 0x4B3A2A); rx(-90.0f); part(HB_CYL, 0, 0.4f, 0, 0.14f, 6.4f, 0.14f, 0x4B3A2A); part(HB_SPIKE, 0, 4.1f, 0, 0.42f, 1.15f, 0.12f, 0xB9BECB); bit(HB_BOX, 0, 3.4f, 0, 0.22f, 0.36f, 0.22f, TEAM);
    pop();
}
static const Rig k_morrigan = { 3.35f, 0.56f, 0.46f, 1.12f, 1.42f, 0.86f, 2.35f, 0.92f, 0.42f, 1.18f, 1.15f, 2, 28, 1.5f, 1.0f, { { 20, 14, 62 }, { 16, 14, 34 } },
    0x2C1019, 0x15121B, 0x15121B, 0x2A2130, 0x221C2C, 0x2A2438, M_SKIN, M_SKIN, morrigan_under, morrigan_dress, morrigan_head, morrigan_left, morrigan_right, 1 };
/* THREE FORMS: while she charges she is the wolf */
static void morrigan_wolf(void) {
    int i, j; float g = P->act_t * 6.2831853f * 2.0f;
    push(); at(0, 2.75f + 0.25f * sinf(g), 0); rx(6.0f * sinf(g));
    part(HB_BALL, 0, 0.25f, 0.95f, 1.85f, 2.1f, 2.5f, M_FEATH); part(HB_BALL, 0, 0.05f, -0.95f, 1.45f, 1.6f, 2.5f, M_BLACK);
    for (i = 0; i < 6; i++) { push(); at(0, 1.18f - 0.10f * (float)i, 1.5f - 0.62f * (float)i); rx(-52.0f); part(HB_SPIKE, 0, 0.2f, 0, 0.62f, 0.95f, 0.3f, M_BLACK); pop(); }
    for (i = -1; i <= 1; i += 2) for (j = -1; j <= 1; j += 2) { push(); at((float)i * 0.62f, -0.35f, (float)j * 1.25f); rx(-(float)j * 46.0f * sinf(g + (float)i * 0.4f)); part(HB_TAPER, 0, -0.72f, 0, 0.58f, -1.6f, -0.62f, M_BLACK); at(0, -1.45f, 0); rx(22.0f); part(HB_TAPER, 0, -0.45f, 0, 0.36f, -1.0f, -0.36f, M_FEATH); part(HB_BOX, 0, -0.92f, 0.16f, 0.44f, 0.22f, 0.66f, M_BLACK); pop(); }
    push(); at(0, 0.35f, -2.05f); rx(-64.0f - 12.0f * sinf(g)); part(HB_SPIKE, 0, -0.95f, 0, 0.62f, -2.1f, -0.62f, M_BLACK); pop();
    at(0, 0.72f, 2.15f); rx(8.0f);
    part(HB_BOX, 0, 0.1f, 0, 1.12f, 1.0f, 1.05f, M_FEATH); push(); at(0, -0.08f, 0.9f); rx(92.0f); part(HB_TAPER, 0, 0, 0, 0.72f, 1.1f, 0.55f, M_FEATH); pop();
    part(HB_BOX, 0, -0.42f, 0.72f, 0.46f, 0.16f, 0.85f, 0x3A0D14);
    for (i = -1; i <= 1; i += 2) { part(HB_SPIKE, (float)i * 0.36f, 0.86f, -0.25f, 0.36f, 0.72f, 0.22f, M_BLACK); lit(HB_BOX, (float)i * 0.30f, 0.26f, 0.53f, 0.22f, 0.12f, 0.06f, 0xFF3044); bit(HB_SPIKE, (float)i * 0.18f, -0.34f, 1.25f, 0.09f, -0.24f, -0.09f, 0xF4F0EE); }
    part(HB_BOX, 0, 0.02f, -0.62f, 1.22f, 0.9f, 0.26f, TEAM);
    pop();
}

/* ==== 35. GARY, BIFROST SECURITY (OFF-DUTY). "No magic -- extraordinary eyesight, extraordinary aim, and a deep, unresolved exhaustion."
 * Carries a clipboard he does not need to. ==== */
static void gary_dress(void) {
    int i; static const int arc[5] = { 0xE0413A, 0xF0973A, 0xF2D544, 0x4FB85A, 0x4A7FD8 };
    part(HB_BALL, 0, 0.62f, 0.34f, 1.62f, 1.25f, 1.15f, 0x9FBCD8);                                    /* off duty */
    push(); at(-0.36f, -0.10f, 0.50f); rz(5.0f); part(HB_BOX, 0, 0, 0, 0.75f, 0.52f, 0.20f, 0x9FBCD8); pop();   /* half untucked */
    part(HB_BOX, 0, 0.10f, 0, 1.68f, 0.26f, 1.18f, 0x1D1B1E);
    bit(HB_BOX, 0.22f, 0.10f, 0.62f, 0.32f, 0.24f, 0.10f, 0xCFA84A);
    part(HB_BOX, 0.90f, 0.05f, 0.05f, 0.30f, 0.62f, 0.40f, 0x24262C); bit(HB_BOX, 0.96f, 0.55f, -0.05f, 0.07f, 0.62f, 0.07f, 0x24262C);   /* the radio */
    part(HB_CYL, -0.92f, -0.12f, 0.05f, 0.24f, 0.78f, 0.24f, 0x2F3138); lit(HB_CYL, -0.92f, -0.53f, 0.05f, 0.26f, 0.06f, 0.26f, 0xFFF3C4);
    for (i = 0; i < 3; i++) bit(HB_BOX, -0.55f + 0.10f * (float)i, -0.22f - 0.05f * (float)i, 0.62f, 0.07f, 0.34f, 0.05f, 0xC9B26A);   /* keys. So many keys */
    bit(HB_BOX, 0, 1.45f, 0.66f, 0.07f, 1.35f, 0.05f, 0x7D97B2);
    for (i = -1; i <= 1; i += 2) { bit(HB_BOX, (float)i * 0.46f, 1.62f, 0.64f, 0.44f, 0.40f, 0.06f, 0x8FACC9); push(); at((float)i * 0.24f, 2.18f, 0.56f); rz((float)i * 34.0f); bit(HB_BOX, 0, 0, 0, 0.42f, 0.20f, 0.12f, 0xB7CDE2); pop(); }
    push(); at(0.46f, 1.94f, 0.70f); bit(HB_TAPER, 0, 0, 0, 0.34f, -0.40f, -0.06f, 0xD8B04A); pop();  /* a badge. Nobody has told him */
    bit(HB_BOX, -0.46f, 1.92f, 0.68f, 0.44f, 0.13f, 0.05f, 0xF4F4F0);
    for (i = -1; i <= 1; i += 2) { push(); at((float)i * 0.22f, 1.75f, 0.64f); rz((float)i * -11.0f); bit(HB_BOX, 0, 0, 0, 0.07f, 0.95f, 0.05f, TEAM); pop(); }
    bit(HB_BOX, 0, 1.12f, 0.72f, 0.30f, 0.40f, 0.05f, 0xF4F4F0);
    for (i = 0; i < 5; i++) bit(HB_BOX, 1.17f, 1.68f + 0.075f * (float)i, 0, 0.06f, 0.08f, 0.46f - 0.07f * fabsf((float)i - 1.0f), arc[4 - i]);   /* the property, on a patch */
}
static void gary_head(void) {
    int i;
    part(HB_CYL, 0, 0.06f, 0, 0.56f, 0.34f, 0.56f, 0xD9A27E);
    part(HB_BOX, 0, 0.60f, 0.02f, 1.0f, 1.0f, 1.0f, 0xD9A27E);
    part(HB_BOX, 0, 0.62f, -0.32f, 1.06f, 0.70f, 0.50f, 0x6E5A48);
    eyes(0.72f, 0.53f, 0.23f, 0.22f, 0.13f, 0xF3EBE4, 0x3E6FA8);
    for (i = -1; i <= 1; i += 2) { bit(HB_BOX, (float)i * 0.23f, 0.80f, 0.55f, 0.27f, 0.07f, 0.06f, 0xC48E6C); bit(HB_BOX, (float)i * 0.23f, 0.60f, 0.53f, 0.25f, 0.08f, 0.05f, 0x9A6F66); part(HB_BOX, (float)i * 0.54f, 0.60f, 0.02f, 0.12f, 0.28f, 0.22f, 0xCB9270); }   /* the lids, and the bags */
    part(HB_BOX, 0, 0.52f, 0.58f, 0.22f, 0.30f, 0.20f, 0xCB9270);
    part(HB_BOX, 0, 0.32f, 0.56f, 0.66f, 0.17f, 0.16f, 0x6E5A48);                                    /* the moustache does the talking */
    bit(HB_BOX, 0, 0.18f, 0.53f, 0.30f, 0.05f, 0.04f, 0x8A4B42);
    part(HB_CYL, 0, 1.06f, -0.02f, 1.16f, 0.24f, 1.18f, 0x1F2C48);                                   /* the cap */
    part(HB_CYL, 0, 1.30f, -0.05f, 1.34f, 0.34f, 1.34f, 0x263659);
    part(HB_CYL, 0, 1.05f, -0.02f, 1.20f, 0.12f, 1.22f, TEAM);
    push(); at(0, 0.98f, 0.66f); rx(14.0f); part(HB_BOX, 0, 0, 0, 0.90f, 0.08f, 0.46f, 0x14161C); pop();
    push(); at(0, 1.28f, 0.64f); bit(HB_BOX, 0, 0, 0, 0.30f, 0.26f, 0.06f, 0xD8B04A); pop();
    push(); at(0.56f, 0.76f, 0.12f); rz(-8.0f); rx(82.0f); bit(HB_CYL, 0, 0, 0, 0.10f, 0.58f, 0.10f, 0xE8C24A); pop();   /* a pencil, behind the ear */
}
static void gary_left(void) {                                                                         /* the clipboard */
    int i;
    push(); at(0.04f, -0.28f, 0.10f); rx(-76.0f); ry(-6.0f);
    part(HB_BOX, 0, 0.42f, 0, 0.98f, 1.32f, 0.08f, 0x8A5E38); bit(HB_BOX, 0, 0.38f, 0.06f, 0.84f, 1.14f, 0.04f, 0xF8F7F0); bit(HB_BOX, 0, 1.02f, 0.08f, 0.42f, 0.14f, 0.10f, 0xB9BECB);
    for (i = 0; i < 5; i++) bit(HB_BOX, -0.06f * (float)(i & 1), 0.74f - 0.18f * (float)i, 0.09f, 0.58f - 0.10f * (float)(i % 3), 0.05f, 0.02f, i == 3 ? 0xB3261E : 0x5A5F6B);
    pop();
}
static void gary_right(void) {
    if (P->armed) return;
    push(); at(0, -0.22f, 0.05f); rx(90.0f - 14.0f);                                                  /* a long rifle, carried low */
    part(HB_BOX, 0, 0.05f, -0.6f, 0.20f, 0.34f, 1.5f, 0x6B4A2E); part(HB_BOX, 0, 0.12f, 0.5f, 0.18f, 0.24f, 1.3f, 0x2A2D35); part(HB_CYL, 0, 0.14f, 1.0f, 0.1f, 0.1f, 0.1f, 0x2A2D35);
    push(); at(0, 0.16f, 2.1f); rx(90.0f); part(HB_CYL, 0, 0, 0, 0.13f, 2.4f, 0.13f, 0x2A2D35); pop(); push(); at(0, 0.42f, 0.3f); rx(90.0f); part(HB_CYL, 0, 0, 0, 0.24f, 0.95f, 0.24f, 0x17181D); pop(); lit(HB_BALL, 0, 0.42f, 0.8f, 0.18f, 0.18f, 0.06f, TEAM);
    pop();
}
static const Rig k_gary = { 3.0f, 0.68f, 0.56f, 1.55f, 1.78f, 1.12f, 2.25f, 1.12f, 0.50f, 1.15f, 1.1f, 5, 26, 3, 1.4f, { { 30, 4, 62 }, { 6, 8, 12 } },
    0x26324D, 0x222D45, 0x1B1A1C, 0x9FBCD8, 0xA9C4DD, 0xA9C4DD, 0xD9A27E, 0xD9A27E, 0, gary_dress, gary_head, gary_left, gary_right, 1 };

/* ==== 14. BELETH, THE DETONATION. 2.22 Hz: the heart in the cracked cuirass beats at exactly that, and so do the three points behind
 * her. Every love triangle in the record traces back to her. "Hope is a terror I leash with song." ==== */
#define B_CRIM 0x8E1430
#define B_DARK 0x2A0A18
#define B_HOT 0xFF5C8A
static float beat(void) { float q = fmodf(K.t * 2.22f, 1.0f); return K.still * (q < 0.18f ? q / 0.18f : expf(-(q - 0.18f) * 4.5f)); }
static void beleth_under(void) {
    int i;
    for (i = 0; i < 6; i++) { float a = -150.0f + 60.0f * (float)i; push(); ry(a); rx(-7.0f - 10.0f * K.pace * (fabsf(a) > 100 ? 1.0f : 0.2f)); part(HB_TAPER, 0, -1.35f, 0.44f, 0.86f, 2.9f, 0.18f, i & 1 ? B_CRIM : 0x6E0F28); bit(HB_BOX, 0, -2.66f, 0.46f, 0.92f, 0.16f, 0.22f, 0xE7B34C); pop(); }
}
static void beleth_dress(void) {
    int i; float b = beat(), big = P->act == HB_ACT_SLAM || P->act == HB_ACT_POINT ? K.act : 0.0f;
    static const float cr[7][4] = { { 0.38f, 1.70f, 28, 0.7f }, { -0.36f, 1.86f, -32, 0.6f }, { 0.30f, 1.02f, -40, 0.6f }, { -0.42f, 1.12f, 34, 0.75f }, { 0.10f, 0.66f, 12, 0.5f }, { -0.66f, 1.52f, 72, 0.4f }, { 0.66f, 1.38f, -66, 0.4f } };
    part(HB_TAPER, 0, 0.42f, 0, 1.26f, 0.36f, 1.02f, 0xE7B34C);
    for (i = 0; i < 7; i++) { push(); at(cr[i][0], cr[i][1], 0.53f); rz(cr[i][2]); lit(HB_BOX, 0, 0, 0, 0.07f + 0.05f * b, cr[i][3], 0.08f, B_HOT); pop(); }   /* cracks */
    push(); at(0, 1.45f, 0.56f); for (i = -1; i <= 1; i += 2) { push(); rz((float)i * 45.0f); lit(HB_BOX, 0, 0.09f, 0, 0.30f + 0.12f * b, 0.48f + 0.16f * b, 0.18f + 0.1f * b, 0xFFD3DF); pop(); } pop();   /* the heart */
    part(HB_BOX, 0, 0.95f, 0.56f, 0.20f, 0.1f, 0.05f, TEAM);
    push(); at(0, 1.28f, 0); rz(-36.0f); part(HB_BOX, 0, 0, 0, 0.36f, 2.35f, 1.02f, TEAM); pop();    /* a sash */
    for (i = -1; i <= 1; i += 2) { push(); at((float)i * 0.42f, 2.38f, -0.34f); rz((float)i * -14.0f); rx(-14.0f); part(HB_TAPER, 0, 0.48f, 0, 0.72f, 1.35f, 0.14f, B_CRIM); bit(HB_BOX, 0, 0.55f, 0.09f, 0.42f, 1.05f, 0.04f, 0xE7B34C); pop();   /* a collar like a stage */
        push(); at((float)i * 1.0f, 2.22f, 0); rz((float)i * -30.0f); part(HB_SPIKE, 0, 0.30f, 0, 0.56f, 0.95f, 0.62f, B_DARK); pop(); }
    push(); at(0, 2.05f, -1.15f - 0.4f * big); rz(K.t * 26.0f * K.still + 200.0f * big);              /* three points: the triangle */
    for (i = 0; i < 3; i++) {
        push(); rz(120.0f * (float)i); at(0, 1.75f + 0.16f * b + 1.3f * big, 0); part(HB_SPIKE, 0, 0.32f, 0, 0.40f, 1.10f, 0.32f, 0xC22A56); part(HB_SPIKE, 0, -0.42f, 0, 0.40f, -0.42f, -0.32f, 0xC22A56); lit(HB_BOX, 0, 0, 0.12f, 0.16f + 0.1f * b, 0.5f, 0.16f, 0xFFC2D2); pop();
        push(); rz(120.0f * (float)i + 60.0f); lit(HB_BOX, 0, 0.90f + 0.08f * b + 0.65f * big, 0, 2.6f + 2.2f * big, 0.05f + 0.05f * b, 0.05f, B_HOT); pop();
    }
    pop();
}
static void beleth_head(void) {
    int i; float b = beat();
    part(HB_CYL, 0, 0.08f, 0, 0.40f, 0.36f, 0.40f, 0xD9A58C);
    part(HB_TAPER, 0, 0.66f, 0.02f, 0.80f, -1.0f, -0.88f, 0xD9A58C);
    part(HB_BOX, 0, 1.10f, -0.10f, 1.02f, 0.46f, 1.06f, B_DARK);                                      /* a hard bob, longer on one side */
    part(HB_BOX, 0, 0.62f, -0.44f, 1.02f, 1.25f, 0.42f, B_DARK);
    part(HB_BOX, 0.47f, 0.52f, 0.05f, 0.22f, 1.40f, 0.86f, B_DARK); part(HB_BOX, -0.47f, 0.72f, 0.02f, 0.22f, 0.92f, 0.80f, B_DARK);
    push(); at(0.16f, 1.08f, 0.46f); rz(-18.0f); part(HB_BOX, 0, 0, 0, 0.78f, 0.24f, 0.14f, B_DARK); pop();
    eyes(0.72f, 0.45f, 0.20f, 0.21f, 0.15f, 0xFFF1E6, 0xD31E50);
    for (i = -1; i <= 1; i += 2) { push(); at((float)i * 0.21f, 0.86f, 0.46f); rz((float)i * 16.0f); bit(HB_BOX, 0, 0, 0, 0.26f, 0.06f, 0.05f, B_DARK); pop(); }
    lit(HB_BOX, 0.24f, 0.50f, 0.445f, 0.05f, 0.34f, 0.03f, B_HOT);                                    /* one crack got as far as her face */
    bit(HB_BOX, 0, 0.57f, 0.49f, 0.12f, 0.24f, 0.12f, 0xCB937A); bit(HB_BOX, 0, 0.35f, 0.45f, 0.28f, 0.09f, 0.06f, 0xB01238);
    part(HB_CYL, 0, 1.36f, -0.06f, 1.02f, 0.16f, 1.04f, 0xE7B34C);                                   /* she was a king in the old book. She kept the crown */
    for (i = 0; i < 5; i++) { push(); at(0, 1.40f, -0.06f); ry(72.0f * (float)i); at(0, 0, 0.44f); part(HB_SPIKE, 0, 0.32f, 0, 0.24f, 0.62f, 0.12f, 0xE7B34C); if (!i) lit(HB_BALL, 0, 0.16f, 0.08f, 0.16f + 0.05f * b, 0.16f + 0.05f * b, 0.12f, B_HOT); pop(); }
}
static void beleth_left(void) {                                                                        /* the leash: a ribbon of sound around the wrist */
    int i;
    for (i = 0; i < 9; i++) { float a = K.t * 3.0f + (float)i * 0.75f, r = 0.42f + 0.05f * (float)i; push(); at(sinf(a) * r, 0.55f - 0.22f * (float)i, cosf(a) * r); lit(HB_BOX, 0, 0, 0, 0.13f, 0.17f, 0.13f, i & 1 ? B_HOT : 0xFFD3DF); pop(); }
}
static const Rig k_beleth = { 3.4f, 0.58f, 0.46f, 1.10f, 1.45f, 0.92f, 2.35f, 0.95f, 0.42f, 1.18f, 1.12f, -1, 28, 2, 1.0f, { { 26, 20, 50 }, { 8, 20, 22 } },
    B_DARK, 0x3A0F20, 0x1A0710, B_CRIM, 0x7A1029, B_DARK, 0xE7B34C, 0xD9A58C, beleth_under, beleth_dress, beleth_head, beleth_left, 0, 1 };

/* ==== 124. MICHAEL, THE RECAST VICTORY. "Still the last second, every time." Everybody else breathes when they stand; he does not: the
 * sword is up, the cape is caught mid-turn, only the fire moves. ==== */
#define V_GOLD 0xE9B949
#define V_IVORY 0xF6F1E2
static void michael_under(void) {
    int i;
    for (i = 0; i < 5; i++) { push(); ry(-90.0f + 45.0f * (float)i); part(HB_TAPER, 0, -0.62f, 0.52f, 0.52f, 1.45f, 0.18f, i & 1 ? V_GOLD : 0xF6F1E2); pop(); }
}
static void michael_dress(void) {
    int i, j; float beatw = P->airborne && !P->dead ? 26.0f * wave(2.2f, 0) : 0.0f, open = P->act == HB_ACT_RAISE ? K.act : 0.0f;
    part(HB_TAPER, 0, 1.70f, 0.10f, 1.78f, -1.15f, -1.12f, V_GOLD);
    push(); at(0, 1.74f, 0.66f); rz(45.0f); bit(HB_BOX, 0, 0, 0, 0.52f, 0.52f, 0.12f, V_IVORY); lit(HB_BOX, 0, 0, 0.06f, 0.26f, 0.26f, 0.06f, 0xFFEFA6); pop();
    part(HB_BOX, 0, 0.34f, 0, 1.36f, 0.30f, 1.08f, 0x7A4E1E); part(HB_BOX, 0, -0.55f, 0.62f, 0.62f, 1.75f, 0.12f, TEAM);          /* tabard */
    for (i = -1; i <= 1; i += 2) {
        push(); at((float)i * 1.16f, 2.18f, 0); rz((float)i * -16.0f); part(HB_BALL, 0, 0.05f, 0, 1.02f, 0.86f, 1.06f, V_GOLD);
        if (i > 0) { at(0, 0.34f, 0.18f); part(HB_BOX, 0, 0, 0.22f, 0.44f, 0.34f, 0.72f, 0x3F6B3A); for (j = -1; j <= 1; j += 2) { bit(HB_SPIKE, 0.13f * (float)j, 0.26f, -0.08f, 0.12f, 0.34f, 0.12f, 0xC9C29A); lit(HB_BOX, 0.17f * (float)j, 0.08f, 0.46f, 0.08f, 0.07f, 0.10f, 0xF2D544); } }   /* what is left of the dragon he wears */
        pop();
        push(); at((float)i * 0.40f, 2.0f, -0.62f); ry((float)i * -24.0f); rz((float)i * (34.0f + beatw + 14.0f * open));                /* the wings */
        part(HB_BOX, (float)i * 0.95f, 0.18f, 0, 2.0f, 0.42f, 0.24f, V_IVORY); part(HB_BALL, (float)i * 1.9f, 0.18f, 0, 0.62f, 0.62f, 0.36f, V_IVORY);
        for (j = 0; j < 7; j++) {
            float f = (float)j / 6.0f; push(); at((float)i * (0.45f + 1.55f * f), 0.10f, -0.03f * (float)j); rz((float)i * mix(-20.0f, 26.0f, f) * 1.0f);
            part(HB_TAPER, 0, -(1.0f + 1.05f * f), 0, 0.44f, -(1.9f + 2.0f * f), -0.12f, j & 1 ? 0xE9E1CB : V_IVORY); bit(HB_TAPER, 0, -(1.95f + 2.0f * f), 0.01f, 0.32f, -0.34f, -0.13f, V_GOLD); pop();
        }
        pop();
    }
    push(); at(0, 2.2f, -0.58f); rx(14.0f); rz(-9.0f);                                                 /* a cape in a wind that stopped */
    for (i = 0; i < 4; i++) { rx(i == 2 ? 16.0f : 4.0f + 6.0f * K.pace); part(HB_BOX, 0, -0.5f, 0, 1.25f + 0.12f * (float)i, 1.06f, 0.12f, i & 1 ? TEAM_DARK : TEAM); at(0, -1.0f, 0); }
    pop();
}
static void michael_head(void) {
    int i;
    part(HB_CYL, 0, 0.08f, 0, 0.46f, 0.36f, 0.46f, 0xE3B590);
    part(HB_TAPER, 0, 0.64f, 0.02f, 0.86f, -1.0f, -0.92f, 0xE3B590);
    part(HB_BOX, 0, 1.10f, -0.06f, 1.02f, 0.38f, 1.04f, 0xD8A23C);
    part(HB_BOX, 0, 0.66f, -0.44f, 1.0f, 0.95f, 0.38f, 0xC9922E);
    for (i = -1; i <= 1; i += 2) part(HB_BOX, (float)i * 0.47f, 0.82f, -0.06f, 0.18f, 0.62f, 0.72f, 0xD8A23C);
    for (i = 0; i < 4; i++) { push(); at(-0.33f + 0.22f * (float)i, 1.24f, 0.42f); rx(-30.0f); rz(12.0f * (float)(i - 1)); bit(HB_SPIKE, 0, 0.1f, 0, 0.26f, 0.42f, 0.2f, 0xE8B850); pop(); }
    if (P->dead) eyes(0.70f, 0.48f, 0.21f, 0.2f, 0.14f, 0, 0);
    else for (i = -1; i <= 1; i += 2) { bit(HB_BOX, (float)i * 0.21f, 0.70f, 0.48f, 0.21f, 0.15f, 0.05f, 0xFFFFFF); lit(HB_BOX, (float)i * 0.21f, 0.70f, 0.51f, 0.11f, 0.13f, 0.04f, 0x6FC4FF); push(); at((float)i * 0.21f, 0.85f, 0.49f); rz((float)i * 13.0f); bit(HB_BOX, 0, 0, 0, 0.26f, 0.07f, 0.06f, 0xB07C22); pop(); }
    part(HB_BOX, 0, 0.55f, 0.52f, 0.15f, 0.28f, 0.15f, 0xD6A580); bit(HB_BOX, 0, 0.30f, 0.47f, 0.28f, 0.05f, 0.05f, 0xA8604E);
    if (!P->dead) for (i = 0; i < 12; i++) { push(); at(0, 1.10f, -0.62f); rz(30.0f * (float)i); lit(HB_BOX, 0, 0.98f, 0, 0.52f, 0.09f, 0.07f, 0xFFEFA6); if (!(i & 1)) lit(HB_SPIKE, 0, 1.22f, 0, 0.10f, 0.40f, 0.06f, 0xFFEFA6); pop(); }
}
static void flaming_sword(void) {
    int i;
    part(HB_CYL, 0, 0, 0, 0.18f, 0.80f, 0.18f, 0x5A3522); part(HB_BALL, 0, -0.46f, 0, 0.28f, 0.28f, 0.28f, V_GOLD); part(HB_BOX, 0, 0.46f, 0, 1.12f, 0.18f, 0.24f, V_GOLD);
    part(HB_BOX, 0, 1.75f, 0, 0.36f, 2.5f, 0.11f, 0xF4F6FA); part(HB_SPIKE, 0, 3.27f, 0, 0.36f, 0.55f, 0.11f, 0xF4F6FA);
    if (!P->dead) for (i = 0; i < 9; i++) { float q = fmodf(K.t * 1.7f + (float)i * 0.111f, 1.0f), y = 0.7f + 2.6f * (float)i / 9.0f; push(); at(0.20f * wave(1.3f, (float)i * 0.37f), y + 0.7f * q, 0.14f * wave(1.1f, (float)i * 0.53f)); ry(40.0f * (float)i); lit(HB_SPIKE, 0, 0, 0, 0.44f * (1.0f - 0.7f * q), 0.95f, 0.44f * (1.0f - 0.7f * q), q < 0.35f ? 0xFFE27A : q < 0.7f ? 0xFF9A2E : 0xE8481C); pop(); }
}
static void michael_left(void) { if (P->armed && !P->head_only) { push(); at(0, -0.20f, 0.04f); rx(200.0f); flaming_sword(); pop(); } }
static void michael_right(void) { if (!P->armed && !P->head_only) { push(); at(0, -0.20f, 0.04f); rx(200.0f); flaming_sword(); pop(); } }
static const Rig k_michael_armed = { 3.35f, 0.66f, 0.56f, 1.22f, 1.68f, 1.0f, 2.35f, 1.08f, 0.50f, 1.15f, 1.12f, 0, 32, 1, 0.0f, { { 148, -20, 14 }, { 10, 10, 20 } },
    V_IVORY, V_GOLD, 0xC9922E, 0xC98F2B, V_IVORY, V_IVORY, V_GOLD, 0xE3B590, michael_under, michael_dress, michael_head, michael_left, michael_right, 1 };
static const Rig k_michael = { 3.35f, 0.66f, 0.56f, 1.22f, 1.68f, 1.0f, 2.35f, 1.08f, 0.50f, 1.15f, 1.12f, 0, 32, 1, 0.0f, { { 12, 12, 24 }, { 148, -20, 14 } },
    V_IVORY, V_GOLD, 0xC9922E, 0xC98F2B, V_IVORY, V_IVORY, V_GOLD, 0xE3B590, michael_under, michael_dress, michael_head, michael_left, michael_right, 1 };

/* ==== 30. GUNNR, WHO ARGUED WITH A RAVEN. No magic of her own: mail, wool, a good axe. Four notches on the shield, for the times she was
 * right. The raven is on her shoulder and will not look at her. ==== */
#define N_MAIL 0x8C93A1
#define N_WOOL 0x3E5470
#define N_HAIR 0xE3BE6C
static void gunnr_under(void) {
    int i;
    for (i = 0; i < 6; i++) { push(); ry(-150.0f + 60.0f * (float)i); part(HB_TAPER, 0, -0.60f, 0.46f, 0.90f, 1.5f, 0.18f, i & 1 ? N_MAIL : 0x7B8290); bit(HB_BOX, 0, -1.34f, 0.50f, 0.95f, 0.14f, 0.16f, 0xB08A4A); pop(); }
}
static void gunnr_dress(void) {
    int i, j;
    for (j = 0; j < 4; j++) bit(HB_BOX, 0, 0.75f + 0.30f * (float)j, 0.52f + 0.02f * (float)j, 1.05f, 0.08f, 0.10f, 0x6E7482);
    part(HB_BOX, 0, 0.32f, 0, 1.50f, 0.32f, 1.10f, 0x5A3B22); part(HB_CYL, 0, 0.32f, 0.56f, 0.1f, 0.1f, 0.1f, 0xB08A4A); bit(HB_BOX, 0, 0.32f, 0.58f, 0.36f, 0.36f, 0.08f, 0xB08A4A);
    for (i = 0; i < 9; i++) { push(); at(0, 2.26f, -0.02f); ry(40.0f * (float)i); at(0, 0, 0.74f); rx(20.0f + 9.0f * (float)(i & 1)); part(HB_TAPER, 0, 0, 0, 0.72f, 0.52f, 0.40f, i & 1 ? 0x8A6B4C : 0x6E543B); pop(); }   /* a wolf, once */
    cloak(4, 2.15f, -0.62f, 1.55f, 2.1f, 3.6f, TEAM_DARK, TEAM_DARK);
    push(); at(-0.95f, 2.56f, -0.02f); ry(-128.0f); crow(1.05f, P->airborne ? 1.0f : 0.0f, 0x16151C, 0x33323C, 6.0f * wave(0.13f, 0)); pop();   /* he has nothing to say to her */
    push(); at(0.05f, 0.72f, -0.92f); rz(42.0f); part(HB_CYL, 0, 0.1f, 0, 0.13f, 3.2f, 0.13f, 0x6B4A2E); if (P->armed) { part(HB_TAPER, 0.34f, 1.42f, 0, 0.70f, 0.72f, 0.12f, 0xC4CAD6); bit(HB_BOX, 0.72f, 1.42f, 0, 0.10f, 0.92f, 0.08f, 0xEEF1F6); } pop();
}
static void gunnr_head(void) {
    int i, j;
    part(HB_CYL, 0, 0.06f, 0, 0.46f, 0.34f, 0.46f, 0xE6B99C);
    part(HB_TAPER, 0, 0.64f, 0.02f, 0.88f, -1.0f, -0.92f, 0xE6B99C);
    for (i = -1; i <= 1; i += 2) for (j = 0; j < 5; j++) part(HB_BALL, (float)i * (0.52f + 0.03f * (float)j), 0.42f - 0.36f * (float)j, 0.16f + 0.10f * (float)j, 0.34f - 0.02f * (float)j, 0.44f, 0.34f - 0.02f * (float)j, j == 4 ? 0xB08A4A : N_HAIR);   /* braids */
    part(HB_BOX, 0, 0.62f, -0.40f, 0.98f, 1.0f, 0.44f, N_HAIR);
    part(HB_BALL, 0, 1.02f, -0.02f, 1.30f, 1.24f, 1.34f, N_MAIL);                                    /* a plain helm. No wings: that is the other ones */
    part(HB_CYL, 0, 0.98f, -0.02f, 1.34f, 0.16f, 1.38f, 0x6E7482); part(HB_BOX, 0, 0.76f, 0.63f, 0.13f, 0.52f, 0.10f, 0x6E7482);
    part(HB_CONE, 0, 1.70f, -0.02f, 0.24f, 0.24f, 0.24f, 0x6E7482);
    for (i = -1; i <= 1; i += 2) { part(HB_BOX, (float)i * 0.53f, 0.60f, 0.10f, 0.08f, 0.70f, 0.52f, N_MAIL); push(); at((float)i * 0.22f, 0.87f, 0.49f); rz((float)i * 10.0f); bit(HB_BOX, 0, 0, 0, 0.24f, 0.06f, 0.05f, 0xB98F42); pop(); bit(HB_BOX, (float)i * 0.25f, 0.52f, 0.475f, 0.26f, 0.09f, 0.03f, TEAM); }
    eyes(0.72f, 0.49f, 0.22f, 0.20f, 0.15f, 0xF8F4EE, 0x3E7A8E);
    bit(HB_BOX, 0, 0.28f, 0.47f, 0.28f, 0.05f, 0.05f, 0x9A5048);
}
static void gunnr_left(void) {                                                                        /* the shield, on the forearm */
    int i;
    push(); at(0.34f, 0.45f, 0.05f); rz(90.0f);
    part(HB_CYL, 0, 0.0f, 0, 2.65f, 0.20f, 2.65f, 0x5E4128); part(HB_CYL, 0, -0.10f, 0, 2.36f, 0.12f, 2.36f, TEAM);
    part(HB_BALL, 0, -0.16f, 0, 0.78f, 0.52f, 0.78f, N_MAIL);
    for (i = 0; i < 8; i++) { push(); ry(45.0f * (float)i); bit(HB_BALL, 0, -0.14f, 1.24f, 0.16f, 0.14f, 0.16f, 0xB08A4A); if (i < 4) bit(HB_BOX, 0, -0.165f, 0.76f, 0.07f, 0.03f, 0.62f, TEAM_DARK); pop(); }
    for (i = 0; i < 4; i++) bit(HB_BOX, 0.72f, -0.17f, -0.36f + 0.20f * (float)i, 0.46f, 0.05f, 0.08f, 0xF4F1E6);   /* one, two, three, four */
    pop();
}
static void gunnr_right(void) {
    if (P->armed) return;
    push(); at(0, -0.22f, 0.05f); rx(-96.0f); part(HB_CYL, 0, 0.6f, 0, 0.14f, 3.1f, 0.14f, 0x6B4A2E); part(HB_TAPER, 0, 1.82f, 0.36f, 0.12f, 0.72f, 0.72f, 0xC4CAD6); part(HB_BOX, 0, 1.82f, 0.74f, 0.08f, 0.98f, 0.10f, 0xEEF1F6); pop();
}
static const Rig k_gunnr = { 3.15f, 0.62f, 0.54f, 1.32f, 1.66f, 1.02f, 2.3f, 1.04f, 0.48f, 1.15f, 1.12f, 3, 32, 3, 1.1f, { { 38, 14, 66 }, { 22, 12, 42 } },
    N_WOOL, 0x6E543B, 0x3B2A1C, N_MAIL, N_MAIL, N_WOOL, 0x5A3B22, 0xE6B99C, gunnr_under, gunnr_dress, gunnr_head, gunnr_left, gunnr_right, 1 };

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
