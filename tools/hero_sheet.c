/* hero_sheet.c -- the heroes on paper: draws packages/render/hero_bodies.c with a small software renderer, no GL, no window.
 *   hero_sheet <out.ppm> [armed 0|1] [act 0..5] [act_t] [pace 0..1] [size] [ms] [yaw,yaw,..]      one row per yaw, one column per hero */
#include "../packages/render/hero_bodies.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int w, h, x0, y0, sz; float yaw, cy, scale, *z; unsigned char *px; int rim; float rc[3]; long lit; } View;
static void put(View *v, const float a[3], const float b[3], const float c[3], const float rgb[3]) {
    float area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
    int x, y, x1 = (int)floorf(fminf(a[0], fminf(b[0], c[0]))), x2 = (int)ceilf(fmaxf(a[0], fmaxf(b[0], c[0]))), y1 = (int)floorf(fminf(a[1], fminf(b[1], c[1]))), y2 = (int)ceilf(fmaxf(a[1], fmaxf(b[1], c[1])));
    if (fabsf(area) < 1e-6f) return;
    if (x1 < v->x0) x1 = v->x0;
    if (y1 < v->y0) y1 = v->y0;
    if (x2 >= v->x0 + v->sz) x2 = v->x0 + v->sz - 1;
    if (y2 >= v->y0 + v->sz) y2 = v->y0 + v->sz - 1;
    for (y = y1; y <= y2; y++) for (x = x1; x <= x2; x++) {
        float px = (float)x + 0.5f, py = (float)y + 0.5f, u = ((b[0] - px) * (c[1] - py) - (b[1] - py) * (c[0] - px)) / area, w = ((c[0] - px) * (a[1] - py) - (c[1] - py) * (a[0] - px)) / area, t = 1 - u - w, z;
        int i, k = y * v->w + x;
        if (u < 0 || w < 0 || t < 0) continue;
        z = u * a[2] + w * b[2] + t * c[2];
        if (v->rim ? v->z[k] > -1e8f : z <= v->z[k]) continue;
        if (!v->rim) v->z[k] = z;
        for (i = 0; i < 3; i++) { float q = rgb[i] * 255.0f; v->px[k * 3 + i] = (unsigned char)(q > 255 ? 255 : q); }
        v->lit++;
    }
}
static void shape(void *ctx, int s, const float m[16], const float rgb[3], int glow) {
    View *v = ctx; const float *g; int n = hero_body_shape(s, &g), i, k; float cs = cosf(v->yaw), sn = sinf(v->yaw), tilt = 0.12f;
    for (i = 0; i + 2 < n; i += 3) {
        float q[3][3], nn[3], l = 0, e1[3], e2[3], d, c[3];
        for (k = 0; k < 3; k++) {
            const float *p = g + (i + k) * 6; float x = m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12], y = m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13], z = m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14];
            float X = cs * x + sn * z, Z = -sn * x + cs * z, Y = y - v->cy;
            q[k][0] = X; q[k][1] = Y * cosf(tilt) - Z * sinf(tilt); q[k][2] = Y * sinf(tilt) + Z * cosf(tilt);
        }
        for (k = 0; k < 3; k++) { e1[k] = q[1][k] - q[0][k]; e2[k] = q[2][k] - q[0][k]; }
        nn[0] = e1[1] * e2[2] - e1[2] * e2[1]; nn[1] = e1[2] * e2[0] - e1[0] * e2[2]; nn[2] = e1[0] * e2[1] - e1[1] * e2[0];
        l = sqrtf(nn[0] * nn[0] + nn[1] * nn[1] + nn[2] * nn[2]); if (l < 1e-9f) continue;
        if (nn[2] <= 0) continue;                                    /* its back is to us */
        d = (nn[0] * -0.42f + nn[1] * 0.68f + nn[2] * 0.60f) / l; d = 0.52f + 0.55f * (d > 0 ? d : 0);
        for (k = 0; k < 3; k++) c[k] = v->rim ? v->rc[k] : glow ? rgb[k] : rgb[k] * d;
        for (k = 0; k < 3; k++) { q[k][0] = (float)v->x0 + (float)v->sz * 0.5f + q[k][0] * v->scale; q[k][1] = (float)v->y0 + (float)v->sz * 0.5f - q[k][1] * v->scale; }
        put(v, q[0], q[1], q[2], c);
    }
}
int main(int argc, char **argv) {
    int armed = argc > 2 ? atoi(argv[2]) : 0, act = argc > 3 ? atoi(argv[3]) : 0, sz = argc > 6 ? atoi(argv[6]) : 300, rows = 0, r, h, i; float yaws[8];
    float act_t = argc > 4 ? (float)atof(argv[4]) : 0, pace = argc > 5 ? (float)atof(argv[5]) : 0; unsigned ms = argc > 7 ? (unsigned)atoi(argv[7]) : 1000u; View v; FILE *f; int head = getenv("HEAD") != NULL, dead = getenv("DEAD") != NULL;
    char *y = argc > 8 ? argv[8] : (char *)"-25,35,180";
    while (*y && rows < 8) { yaws[rows++] = (float)strtod(y, &y); if (*y == ',') y++; }
    if (argc < 2) { fprintf(stderr, "hero_sheet <out.ppm> [armed] [act] [act_t] [pace] [size] [ms] [yaws]\n"); return 2; }
    memset(&v, 0, sizeof v); v.w = sz * HB_COUNT; v.h = sz * rows; v.sz = sz;
    v.px = malloc((size_t)(v.w * v.h * 3)); v.z = malloc(sizeof(float) * (size_t)(v.w * v.h));
    if (!v.px || !v.z) return 1;
    for (i = 0; i < v.w * v.h; i++) { v.z[i] = -1e9f; v.px[i * 3] = 70; v.px[i * 3 + 1] = 74; v.px[i * 3 + 2] = 84; }
    for (r = 0; r < rows; r++) for (h = 0; h < HB_COUNT; h++) {
        HeroPose p; HeroWalk w; float fy, fz, fr;
        memset(&p, 0, sizeof p); memset(&w, 0, sizeof w);
        w.phase = 0.9f; w.pace = pace; p.walk = &w; p.now_ms = ms; p.armed = armed; p.act = act; p.act_t = act_t; p.team[0] = 0.15f; p.team[1] = 0.62f; p.team[2] = 0.95f; p.head_only = head; p.dead = dead;
        hero_body_face(h, &fy, &fz, &fr);
        v.x0 = h * sz; v.y0 = r * sz; v.yaw = yaws[r] * 0.0174533f; v.cy = head ? fy : 4.1f; v.scale = head ? (float)sz * 0.40f / fr : (float)sz / 10.4f;
        v.rim = 0; hero_body_draw(h, &p, 0.0f, shape, &v, NULL);
        v.rim = 1; v.rc[0] = 0.05f; v.rc[1] = 0.05f; v.rc[2] = 0.08f; hero_body_draw(h, &p, 0.09f, shape, &v, NULL);
    }
    f = fopen(argv[1], "wb"); if (!f) return 1;
    fprintf(f, "P6\n%d %d\n255\n", v.w, v.h); fwrite(v.px, 1, (size_t)(v.w * v.h * 3), f); fclose(f);
    free(v.px); free(v.z);
    return 0;
}
