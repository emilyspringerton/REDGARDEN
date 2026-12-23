/* hero_bodies.h -- the heroes' character models: shapes, joints, walk, aim and cast poses. No GL, no globals a caller can see.
 *
 * Founder 2026-12-23: "hero looks do a full treatment clone down REDGARDEN and work on those models and then port them over to
 * shankpit using the skins system check TYLER hero bible for the lore". Who they are: TYLER/multiverse_heroes.md (the number
 * after each name) and TYLER/just_a_duck.md.
 *
 * ONE FILE, TWO GAMES. packages/render/hero_bodies.{h,c} is byte for byte the same in REDGARDEN (its home: change it here) and
 * in SHANKPIT (scripts/sync_hero_bodies.sh copies it). A body is a list of simple shapes, each with a matrix and a colour, handed
 * to the host's own draw function: REDGARDEN draws them through its cel shader, SHANKPIT through its skins switch.
 *
 * Body space: feet at the origin, y up, facing +z, the body's left hand is +x, about 7 units tall (a SHANKPIT hitbox). */
#ifndef HERO_BODIES_H
#define HERO_BODIES_H

enum { HB_UNICORN = 0, HB_DUCK, HB_DOC_WHEEL, HB_MORRIGAN, HB_GARY, HB_BELETH, HB_MICHAEL, HB_GUNNR, HB_COUNT };

/* unit shapes, -0.5 .. 0.5 on every axis: a TAPER is a box with a narrower top, a SPIKE comes to a point, a CARD is a flat
 * square facing +z, to be seen from both sides */
enum { HB_BOX = 0, HB_TAPER, HB_SPIKE, HB_CYL, HB_CONE, HB_BALL, HB_CARD, HB_SHAPES };
#define HERO_TRIS 400   /* ultra low poly: a hero standing there is never more than this */

/* what the arms are doing: a shot, a charge, a yank, something thrown down on the ground, something held up to heaven */
enum { HB_ACT_NONE = 0, HB_ACT_POINT, HB_ACT_LUNGE, HB_ACT_PULL, HB_ACT_SLAM, HB_ACT_RAISE };

/* the legs remember where they were: the host keeps one per body, zeroed to start */
typedef struct { float x, z, phase, pace; unsigned ms; } HeroWalk;

typedef struct {
    int id;                 /* whose body: keeps two of the same hero out of step */
    unsigned now_ms;
    HeroWalk *walk;         /* NULL: it stands */
    float x, z;             /* where it is, in BODY units: the feet keep up with the ground it covers */
    float pitch;            /* aim, degrees, up is positive */
    float recoil;           /* 0..1 */
    int airborne, dead;
    int armed;              /* the host puts a gun in the right hand: the hero's own weapon goes to the back or the left */
    int act; float act_t;   /* HB_ACT_*, 0..1 through it */
    float team[3];          /* whose side: a sash, a pocket square, a shield's face */
    int plain;              /* 1: leave the small things out (far away, or a phone) */
    int head_only;          /* 1: a portrait, from the shoulders up */
} HeroPose;

/* m: column-major, unit shape -> body space. glow: it gives its own light */
typedef void (*HeroDrawFn)(void *ctx, int shape, const float m[16], const float rgb[3], int glow);

const char *hero_body_name(int hero);
/* the pose for one of its three abilities, slot 0..2: the same three, in the same order, in both games */
int hero_body_act(int hero, int slot);
/* step the legs (once a frame), then draw as often as you like */
void hero_body_walk(int hero, const HeroPose *p);
/* grow > 0: the same body, that much fatter and without the small things, for a rim behind it. hand (may be NULL): the gun hand's
 * matrix, +z along the barrel */
void hero_body_draw(int hero, const HeroPose *p, float grow, HeroDrawFn draw, void *ctx, float hand[16]);
/* a unit shape's triangles (24 at most): x y z nx ny nz per vertex, flat shaded, counter-clockwise from outside. Returns the vertex count */
int hero_body_shape(int shape, const float **verts);
/* where a portrait should look: the middle of the face and its radius, body space */
void hero_body_face(int hero, float *y, float *z, float *r);
#endif
