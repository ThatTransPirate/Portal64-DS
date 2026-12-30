// Portal64 DS: Nintendo DS port of the Portal64 test chambers.
// Level layout comes from the Portal64 source; renderer and physics are written for the DS.
#include <nds.h>
#include <stdio.h>
#include <math.h>
#include "level.h"

#define EYE      0.5f          // eye height above body centre
#define HALF     0.6f          // feet below body centre
#define RAD      0.3f
#define PW       0.42f         // portal half width / height
#define PH       0.70f
#define GRAV     (-600.0f / 64.0f)
#define SPEED    (150.0f / 64.0f)
#define JUMP     3.6f
#define MAXSPEED 14.0f
#define TANY     0.63707f      // tan(65deg / 2)
#define TANX     (TANY * 4.0f / 3.0f)
#define ZN       0.05f         // view units are metres / 2
#define ZF       40.0f

// ---------------------------------------------------------------- maths
static inline V3 v3(float x, float y, float z) { V3 r = {x, y, z}; return r; }
static inline V3 add(V3 a, V3 b) { return v3(a.x+b.x, a.y+b.y, a.z+b.z); }
static inline V3 sub(V3 a, V3 b) { return v3(a.x-b.x, a.y-b.y, a.z-b.z); }
static inline V3 mul(V3 a, float s) { return v3(a.x*s, a.y*s, a.z*s); }
static inline float dot(V3 a, V3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
static inline V3 cross(V3 a, V3 b) { return v3(a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x); }
static inline V3 norm(V3 a) { float l = sqrtf(dot(a,a)); return l > 1e-6f ? mul(a, 1.0f/l) : v3(0,0,0); }

// ---------------------------------------------------------------- state
typedef struct { bool open; V3 p, r, u, n; } Portal;
typedef struct { V3 p, v; bool alive; } Cube;

static const Level *lv;
static int level;
static Portal portal[2];
static bool viewValid[2];
static V3 pos, vel;
static float yaw, pitch;
static bool grounded;
static V3 camE, camR, camU, camF;
static Cube cube[6];
static int ncube, held = -1;
static int sigv[24], sigknown[24];
static float doorOpen[8];
static int elevLock = -1;
static int funnelOn = 1;
static float minY;

#define MAXNEAR 48
static const Coll *nearc[MAXNEAR];
static int nnear;
static Coll dyn[40];           // doors and elevator floors
static int ndyn;

// ---------------------------------------------------------------- collision
static void gather(V3 c, float range)
{
    nnear = 0;
    for (int i = 0; i < lv->nc + ndyn && nnear < MAXNEAR; i++) {
        const Coll *q = i < lv->nc ? &lv->c[i] : &dyn[i - lv->nc];
        V3 d = sub(c, q->o);
        float dn = dot(d, q->n);
        if (dn > range || dn < -range) continue;
        float a = dot(d, q->u), b = dot(d, q->w);
        if (a < -range || a > q->lu + range || b < -range || b > q->lw + range) continue;
        nearc[nnear++] = q;
    }
}

// Is point s inside the opening of a linked portal that lies on quad q?
static bool through_portal(const Coll *q, V3 s)
{
    if (!portal[0].open || !portal[1].open) return false;
    for (int i = 0; i < 2; i++) {
        const Portal *p = &portal[i];
        if (dot(q->n, p->n) < 0.9f || fabsf(dot(sub(p->p, q->o), q->n)) > 0.1f) continue;
        V3 d = sub(s, p->p);
        if (fabsf(dot(d, p->r)) < PW - 0.06f && fabsf(dot(d, p->u)) < PH - 0.04f && fabsf(dot(d, p->n)) < 1.0f)
            return true;
    }
    return false;
}

static void sphere(V3 *c, float off, float r, V3 *v, bool *ground)
{
    for (int i = 0; i < nnear; i++) {
        const Coll *q = nearc[i];
        V3 s = v3(c->x, c->y + off, c->z);
        V3 d = sub(s, q->o);
        float dn = dot(d, q->n);
        if (dn > r || dn < -0.2f) continue;
        float a = dot(d, q->u), b = dot(d, q->w);
        float ca = a < 0 ? 0 : a > q->lu ? q->lu : a;
        float cb = b < 0 ? 0 : b > q->lw ? q->lw : b;
        V3 push;
        float depth;
        if (dn >= 0) {
            float ea = a - ca, eb = b - cb;
            float d2 = ea*ea + eb*eb + dn*dn;
            if (d2 >= r*r || d2 < 1e-8f) continue;
            float l = sqrtf(d2);
            push = mul(add(add(mul(q->u, ea), mul(q->w, eb)), mul(q->n, dn)), 1.0f / l);
            depth = r - l;
        } else {
            if (a != ca || b != cb) continue;
            push = q->n; depth = r - dn;
        }
        if (through_portal(q, s)) continue;
        *c = add(*c, mul(push, depth));
        float vn = dot(*v, push);
        if (vn < 0) *v = sub(*v, mul(push, vn));
        if (ground && push.y > 0.7f) *ground = true;
    }
}

// ---------------------------------------------------------------- portals
static V3 xform_dir(const Portal *a, const Portal *b, V3 d)
{
    float x = -dot(d, a->r), y = dot(d, a->u), z = -dot(d, a->n);
    return add(add(mul(b->r, x), mul(b->u, y)), mul(b->n, z));
}
static V3 xform_point(const Portal *a, const Portal *b, V3 p) { return add(b->p, xform_dir(a, b, sub(p, a->p))); }

// returns the entry portal index if the segment old->now went into a portal
static int crossed(V3 old, V3 now)
{
    if (!portal[0].open || !portal[1].open) return -1;
    for (int i = 0; i < 2; i++) {
        const Portal *p = &portal[i];
        float d0 = dot(sub(old, p->p), p->n), d1 = dot(sub(now, p->p), p->n);
        if (!(d0 >= 0 && d1 < 0)) continue;
        V3 d = sub(now, p->p);
        if (fabsf(dot(d, p->r)) < PW && fabsf(dot(d, p->u)) < PH + 0.05f) return i;
    }
    return -1;
}

static void teleport_body(int i, V3 *p, V3 *v, float clearance)
{
    const Portal *a = &portal[i], *b = &portal[i ^ 1];
    *p = xform_point(a, b, *p);
    *v = xform_dir(a, b, *v);
    float out = dot(*v, b->n);
    float want = b->n.y > 0.7f ? 4.0f : 1.0f;             // do not fall straight back in
    if (out < want) *v = add(*v, mul(b->n, want - out));
    float d = dot(sub(*p, b->p), b->n);
    float need = fabsf(b->n.y) > 0.7f ? clearance : 0.05f;
    if (d < need) *p = add(*p, mul(b->n, need - d));
}

static bool raycast(V3 o, V3 dir, float *tout, V3 *nout)
{
    float best = 60.0f;
    bool hit = false;
    for (int i = 0; i < lv->nc + ndyn; i++) {
        const Coll *q = i < lv->nc ? &lv->c[i] : &dyn[i - lv->nc];
        float dn = dot(dir, q->n);
        if (dn > -1e-4f) continue;
        float t = dot(sub(q->o, o), q->n) / dn;
        if (t < 0 || t >= best) continue;
        V3 d = sub(add(o, mul(dir, t)), q->o);
        float a = dot(d, q->u), b = dot(d, q->w);
        if (a < 0 || a > q->lu || b < 0 || b > q->lw) continue;
        best = t; *nout = q->n; hit = true;
    }
    *tout = best;
    return hit;
}

static bool in_tri(const Tri *t, V3 p)
{
    V3 e0 = sub(t->b, t->a), e1 = sub(t->c, t->a), e2 = sub(p, t->a);
    float a = dot(e0,e0), b = dot(e0,e1), c = dot(e1,e1), d = dot(e2,e0), e = dot(e2,e1);
    float den = a*c - b*b;
    if (den < 1e-7f) return false;
    float v = (c*d - b*e) / den, w = (a*e - b*d) / den;
    return v >= -0.01f && w >= -0.01f && v + w <= 1.01f;
}

static void shoot(int which)
{
    float t; V3 n;
    if (!raycast(camE, camF, &t, &n)) return;
    V3 hit = add(camE, mul(camF, t));
    static const Tri *cand[64];
    int nc = 0;
    for (int i = 0; i < lv->np && nc < 64; i++) {
        const Tri *tr = &lv->p[i];
        if (dot(tr->n, n) < 0.95f || fabsf(dot(sub(hit, tr->a), tr->n)) > 0.1f) continue;
        V3 m = mul(add(add(tr->a, tr->b), tr->c), 1.0f/3);
        V3 d = sub(m, hit);
        if (dot(d,d) > 16.0f) continue;
        cand[nc++] = tr;
    }
    if (!nc) return;
    Portal np;
    np.open = true; np.n = n;
    V3 up = fabsf(n.y) > 0.7f ? v3(camF.x, 0, camF.z) : v3(0, 1, 0);
    up = norm(sub(up, mul(n, dot(up, n))));
    if (dot(up,up) < 0.5f) up = v3(0, 0, -1);
    np.u = up; np.r = cross(up, n);
    static const signed char off[][2] = {{0,0},{0,1},{0,-1},{1,0},{-1,0},{0,2},{0,-2},{2,0},{-2,0},{1,1},{-1,1},{1,-1},{-1,-1},
                                         {0,3},{0,-3},{3,0},{-3,0},{2,2},{-2,2},{2,-2},{-2,-2},{0,4},{0,-4}};
    const Portal *other = &portal[which ^ 1];
    for (unsigned k = 0; k < sizeof(off)/sizeof(off[0]); k++) {
        V3 c = add(hit, add(mul(np.r, off[k][0]*0.18f), mul(np.u, off[k][1]*0.18f)));
        bool ok = true;
        for (int s = 0; s < 5 && ok; s++) {
            V3 p = c;
            if (s == 1) p = add(c, mul(np.r,  PW*0.92f));
            if (s == 2) p = add(c, mul(np.r, -PW*0.92f));
            if (s == 3) p = add(c, mul(np.u,  PH*0.92f));
            if (s == 4) p = add(c, mul(np.u, -PH*0.92f));
            ok = false;
            for (int j = 0; j < nc && !ok; j++) ok = in_tri(cand[j], p);
        }
        if (!ok) continue;
        if (other->open && dot(other->n, n) > 0.9f) {
            V3 d = sub(c, other->p);
            if (fabsf(dot(d, n)) < 0.1f && fabsf(dot(d, np.r)) < PW*2 && fabsf(dot(d, np.u)) < PH*2) continue;
        }
        np.p = c;
        portal[which] = np;
        viewValid[0] = viewValid[1] = false;
        return;
    }
}

// ---------------------------------------------------------------- level logic
static void add_coll(V3 o, V3 u, V3 w, float lu, float lw)
{
    if (ndyn >= 40) return;
    Coll q = { o, u, w, cross(u, w), lu, lw };
    dyn[ndyn++] = q;
}

static void build_dynamic(void)
{
    ndyn = 0;
    int door = 0;
    for (int i = 0; i < lv->ne; i++) {
        const Ent *e = &lv->e[i];
        if (e->type == E_ELEVATOR)    // floor, facing up
            add_coll(v3(e->pos.x - 1.4f, e->pos.y, e->pos.z - 1.4f), v3(0,0,1), v3(1,0,0), 2.8f, 2.8f);
        if (e->type == E_DOOR) {
            if (doorOpen[door++ & 7] < 0.5f) {
                V3 a = norm(e->axis), up = v3(0,1,0);
                add_coll(sub(e->pos, a), a, up, 2, 2);
                add_coll(add(e->pos, a), mul(a, -1), up, 2, 2);
            }
        }
    }
}

static void spawn_cube(V3 p) { if (ncube < 6) { cube[ncube].p = p; cube[ncube].v = v3(0,0,0); cube[ncube].alive = true; ncube++; } }
static V3 cubeHome[6];

static void respawn_player(void)
{
    pos = v3(0,1,0); vel = v3(0,0,0);
    for (int i = 0; i < lv->ne; i++)
        if (lv->e[i].type == E_START) pos = add(lv->e[i].pos, v3(0, HALF + 0.1f, 0));
    // the start marker may sit inside an elevator: do not trigger it immediately
    elevLock = -1;
    for (int i = 0; i < lv->ne; i++)
        if (lv->e[i].type == E_ELEVATOR) {
            V3 d = sub(pos, lv->e[i].pos);
            if (d.x*d.x + d.z*d.z < 2.0f && fabsf(d.y) < 2.0f) elevLock = i;
        }
}

static void load_level(int n);
static void update_dl(void);

static void load_level(int n)
{
    level = (n + NUM_LEVELS) % NUM_LEVELS;
    lv = &gLevels[level];
    portal[0].open = portal[1].open = false;
    viewValid[0] = viewValid[1] = false;
    ncube = 0; held = -1; yaw = 0; pitch = 0;
    for (int i = 0; i < 8; i++) doorOpen[i] = 0;
    for (int i = 0; i < 24; i++) sigv[i] = 0;
    minY = 1000;
    for (int i = 0; i < lv->nc; i++) if (lv->c[i].o.y < minY) minY = lv->c[i].o.y;
    for (int i = 0; i < lv->ne; i++)
        if (lv->e[i].type == E_CUBE || lv->e[i].type == E_DROPPER) {
            if (ncube < 6) cubeHome[ncube] = lv->e[i].pos;
            spawn_cube(lv->e[i].pos);
        }
    build_dynamic();
    respawn_player();
    // face the longest open direction
    float best = -1;
    for (int k = 0; k < 4; k++) {
        static const V3 dirs[4] = {{0,0,-1},{1,0,0},{0,0,1},{-1,0,0}};
        float t; V3 nn;
        if (raycast(add(pos, v3(0,EYE,0)), dirs[k], &t, &nn) && t > best) { best = t; yaw = k * (float)M_PI / 2; }
    }
    update_dl();
}

static void logic_signals(void)
{
    int count[24] = {0};
    for (int i = 0; i < lv->nsig && i < 24; i++) sigknown[i] = 0;
    for (int i = 0; i < lv->ne; i++) {
        const Ent *e = &lv->e[i];
        if (e->type != E_BUTTON || e->sig < 0) continue;
        sigknown[e->sig] = 1;
        V3 d = sub(sub(pos, v3(0,HALF,0)), e->pos);
        if (d.x*d.x + d.z*d.z < 0.8f && d.y > -0.3f && d.y < 0.7f) count[e->sig]++;
        for (int c = 0; c < ncube; c++) {
            if (c == held) continue;
            V3 cd = sub(sub(cube[c].p, v3(0,RAD,0)), e->pos);
            if (cd.x*cd.x + cd.z*cd.z < 0.8f && cd.y > -0.3f && cd.y < 0.7f) count[e->sig]++;
        }
    }
    for (int i = 0; i < lv->nsig && i < 24; i++) sigv[i] = count[i] > 0;
    for (int pass = 0; pass < 3; pass++)
        for (int i = 0; i < lv->no; i++) {
            const Op *o = &lv->o[i];
            int ak = o->a >= 0 && sigknown[o->a], bk = o->b >= 0 && sigknown[o->b];
            if (o->out < 0) continue;
            if (o->op == OP_NOT) { if (ak) { sigv[o->out] = !sigv[o->a]; sigknown[o->out] = 1; } }
            else if (ak || bk) {   // inputs driven by unported triggers are ignored
                int a = ak ? sigv[o->a] : (o->op == OP_AND), b = bk ? sigv[o->b] : (o->op == OP_AND);
                sigv[o->out] = o->op == OP_AND ? (a && b) : (a || b);
                sigknown[o->out] = 1;
            }
        }
}

static void toggle_hold(void)
{
    if (held >= 0) { cube[held].v = mul(vel, 1.0f); held = -1; return; }
    for (int i = 0; i < ncube; i++) {
        V3 d = sub(cube[i].p, camE);
        if (dot(d,d) < 3.2f && dot(norm(d), camF) > 0.6f) { held = i; return; }
    }
}

static void reset_cube(int i) { cube[i].p = cubeHome[i]; cube[i].v = v3(0,0,0); if (held == i) held = -1; }

static void update_cubes(float dt)
{
    for (int i = 0; i < ncube; i++) {
        Cube *c = &cube[i];
        V3 old = c->p;
        if (i == held) {
            V3 target = add(camE, mul(camF, 1.0f));
            V3 d = sub(target, c->p);
            if (dot(d,d) > 9.0f) { held = -1; continue; }
            c->v = mul(d, 12.0f);
        } else {
            c->v.y += GRAV * dt;
            if (c->v.y < -MAXSPEED) c->v.y = -MAXSPEED;
        }
        gather(c->p, 1.2f);
        for (int s = 0; s < 3; s++) {
            V3 prev = c->p;
            c->p = add(c->p, mul(c->v, dt / 3));
            int in = crossed(prev, c->p);
            if (in >= 0) { teleport_body(in, &c->p, &c->v, 0.35f); if (held == i) held = -1; gather(c->p, 1.2f); }
            bool g = false;
            sphere(&c->p, 0, RAD, &c->v, &g);
            if (g && i != held) { c->v.x *= 0.7f; c->v.z *= 0.7f; }
        }
        (void)old;
        if (c->p.y < minY - 3) reset_cube(i);
    }
}

static void update_player(float dt, int mx, int mz, bool jump)
{
    V3 fwd = v3(sinf(yaw), 0, -cosf(yaw)), right = v3(cosf(yaw), 0, sinf(yaw));
    V3 wish = add(mul(fwd, mz), mul(right, mx));
    wish = mul(norm(wish), SPEED);
    if (grounded) {
        float k = dt * 12; if (k > 1) k = 1;
        vel.x += (wish.x - vel.x) * k; vel.z += (wish.z - vel.z) * k;
        if (jump) vel.y = JUMP;
    } else if (mx || mz) {       // limited air control, keeps portal momentum
        float along = dot(vel, norm(wish));
        if (along < SPEED) { vel.x += wish.x * dt * 2; vel.z += wish.z * dt * 2; }
    }
    if (funnelOn && !grounded && vel.y < -4.0f && !mx && !mz)
        for (int i = 0; i < 2; i++) {
            V3 d = sub(portal[i].p, pos);
            if (portal[0].open && portal[1].open && portal[i].n.y > 0.7f && d.y < 0 && d.x*d.x + d.z*d.z < 1.5f) {
                vel.x += (d.x * 4 - vel.x) * dt * 4;
                vel.z += (d.z * 4 - vel.z) * dt * 4;
            }
        }
    vel.y += GRAV * dt;
    float sp = dot(vel, vel);
    if (sp > MAXSPEED*MAXSPEED) vel = mul(vel, MAXSPEED / sqrtf(sp));
    grounded = false;
    int steps = 1 + (int)(sqrtf(dot(vel,vel)) * dt / 0.14f);
    if (steps > 8) steps = 8;
    gather(pos, 1.9f);
    for (int s = 0; s < steps; s++) {
        V3 prev = pos;
        pos = add(pos, mul(vel, dt / steps));
        int in = crossed(prev, pos);
        if (in >= 0) {
            const Portal *a = &portal[in], *b = &portal[in ^ 1];
            V3 look = v3(cosf(pitch)*sinf(yaw), sinf(pitch), -cosf(pitch)*cosf(yaw));
            look = xform_dir(a, b, look);
            teleport_body(in, &pos, &vel, 0.75f);
            if (fabsf(look.y) < 0.98f) yaw = atan2f(look.x, -look.z);
            else yaw = atan2f(vel.x, -vel.z);
            pitch = asinf(look.y > 1 ? 1 : look.y < -1 ? -1 : look.y);
            if (pitch > 1.2f) pitch = 1.2f;
            if (pitch < -1.2f) pitch = -1.2f;
            gather(pos, 1.9f);
            continue;
        }
        sphere(&pos, -HALF + RAD, RAD, &vel, &grounded);
        sphere(&pos, 0.3f, RAD, &vel, &grounded);
    }
    // stand on / push against cubes
    for (int i = 0; i < ncube; i++) {
        if (i == held) continue;
        V3 d = sub(pos, cube[i].p);
        float ox = 0.55f - fabsf(d.x), oz = 0.55f - fabsf(d.z), oy = HALF + RAD - fabsf(d.y);
        if (ox <= 0 || oz <= 0 || oy <= 0) continue;
        if (d.y > 0 && oy < 0.3f) { pos.y += oy; if (vel.y < 0) vel.y = 0; grounded = true; }
        else if (ox < oz) pos.x += d.x > 0 ? ox : -ox;
        else pos.z += d.z > 0 ? oz : -oz;
    }
}

static void update_world(float dt)
{
    logic_signals();
    int door = 0; bool dirty = false;
    for (int i = 0; i < lv->ne; i++) {
        const Ent *e = &lv->e[i];
        V3 d = sub(pos, e->pos);
        if (e->type == E_DOOR) {
            int k = door++ & 7;
            bool open;
            if (e->sig >= 0 && sigknown[e->sig]) open = sigv[e->sig];
            else open = d.x*d.x + d.z*d.z < 6.0f && fabsf(d.y) < 2.5f;
            float before = doorOpen[k];
            doorOpen[k] += open ? dt * 2.5f : -dt * 2.5f;
            if (doorOpen[k] > 1) doorOpen[k] = 1;
            if (doorOpen[k] < 0) doorOpen[k] = 0;
            if ((before < 0.5f) != (doorOpen[k] < 0.5f)) dirty = true;
        } else if (e->type == E_FIZZLER) {
            V3 a = norm(e->axis), n = cross(a, v3(0,1,0));
            if (fabsf(dot(d,n)) < 0.3f && fabsf(dot(d,a)) < 1.0f && fabsf(d.y) < 1.3f) {
                portal[0].open = portal[1].open = false;
                if (held >= 0) reset_cube(held);
            }
        } else if (e->type == E_ELEVATOR) {
            bool inside = d.x*d.x + d.z*d.z < 0.8f && d.y > 0 && d.y < 1.6f;
            if (!inside) { if (elevLock == i && d.x*d.x + d.z*d.z > 2.0f) elevLock = -1; continue; }
            if (elevLock == i) continue;
            if (e->sig == 100) { load_level(level + 1); return; }
            if (e->sig >= 0) {
                for (int j = 0; j < lv->ne; j++)
                    if (lv->e[j].type == E_ELEVATOR && lv->e[j].id == e->sig) {
                        pos = add(lv->e[j].pos, v3(0, HALF + 0.05f, 0));
                        vel = v3(0,0,0); elevLock = j; held = -1;
                        portal[0].open = portal[1].open = false;
                        return;
                    }
            }
        }
    }
    if (dirty) build_dynamic();
    if (pos.y < minY - 4) respawn_player();
}

// ---------------------------------------------------------------- rendering
#define NTEX 8
static u32 *dl;                        // display list for the level
static u32 dlBuf[48000] __attribute__((aligned(32)));
static u32 glassBuf[3000] __attribute__((aligned(32)));
static const u32 TEXFMT = (3 << 20) | (3 << 23) | (7 << 26) | (1 << 16) | (1 << 17);
#define TEXPARAM(m) (TEXFMT | (((m) * 64 * 64 * 2) >> 3))

static int fullBright = 0, hudFps = -1;

static void emit(u32 *buf, int *n, int max, const Quad *q)
{
    if (*n + 24 >= max) return;
    for (int k = 0; k < q->n; k++) {
        const QV *v = &q->v[k];
        buf[(*n)++] = FIFO_COMMAND_PACK(FIFO_COLOR, FIFO_TEX_COORD, FIFO_VERTEX16, FIFO_NOP);
        buf[(*n)++] = fullBright ? 0x7FFF : v->c;
        buf[(*n)++] = TEXTURE_PACK(v->u, v->v);
        buf[(*n)++] = VERTEX_PACK(v->x, v->y);
        buf[(*n)++] = VERTEX_PACK(v->z, 0);
    }
}

static void update_dl(void)
{
    int n = 1, ng = 1;
    dl = dlBuf;
    for (int mat = 0; mat < 7; mat++) {
        for (int sides = 4; sides >= 3; sides--) {
            u32 *buf = mat == 5 ? glassBuf : dlBuf;
            int *pn = mat == 5 ? &ng : &n;
            int max = mat == 5 ? 3000 : 48000;
            bool started = false;
            for (int i = 0; i < lv->nq; i++) {
                const Quad *q = &lv->q[i];
                if (q->mat != mat || q->n != sides) continue;
                if (!started && *pn + 8 < max) {
                    buf[(*pn)++] = FIFO_COMMAND_PACK(FIFO_TEX_FORMAT, FIFO_BEGIN, FIFO_NOP, FIFO_NOP);
                    buf[(*pn)++] = TEXPARAM(mat);
                    buf[(*pn)++] = sides == 4 ? GL_QUADS : GL_TRIANGLES;
                    started = true;
                }
                emit(buf, pn, max, q);
            }
        }
    }
    dlBuf[0] = n - 1; glassBuf[0] = ng - 1;
}

static void load_textures(void)
{
    static u16 t[64*64];
    vramSetBankA(VRAM_A_LCD);
    unsigned seed = 1234;
    for (int m = 0; m < NTEX; m++) {
        for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) {
            seed = seed * 1103515245 + 12345;
            int no = (seed >> 16) & 3, r, g, b;
            switch (m) {
            case 0: r = g = b = 27 + (no > 2); if ((x & 63) < 1 || (y & 63) < 1) r = g = b = 19; if (y == 32) r = g = b = 23; break;
            case 1: r = g = b = 19 + (no > 1); if ((x & 31) < 1 || (y & 31) < 1) r = g = b = 12; break;
            case 2: r = g = b = 24 + (no > 2); if ((x & 31) < 1 || (y & 31) < 1) r = g = b = 17; break;
            case 3: r = 10; g = 11; b = 13; if ((y & 7) == 0) r = g = b = 8; r += no & 1; g += no & 1; b += no & 1; if ((x & 31) == 0) r = g = b = 6; break;
            case 4: r = 14 + no; g = 13 + no; b = 11 + no; if ((x & 63) == 0 || (y & 63) == 0) r = g = b = 9; break;
            case 5: r = 18; g = 24; b = 27; if (x < 3 || y < 3 || x > 60 || y > 60) r = g = b = 9; if (x == y && x < 20) r = g = b = 29; break;
            case 6: r = 8 + no; g = 13 + no; b = 2; break;
            default: r = g = b = 31; break;
            }
            t[y*64 + x] = r | g << 5 | b << 10 | BIT(15);
        }
        DC_FlushRange(t, sizeof(t));
        dmaCopy(t, (u16 *)VRAM_A + m * 64 * 64, sizeof(t));
    }
    vramSetBankA(VRAM_A_TEXTURE_SLOT0);
}

static void load_matrix(GL_MATRIX_MODE_ENUM mode, const float *f)
{
    m4x4 m;
    for (int i = 0; i < 16; i++) m.m[i] = (int)(f[i] * 4096.0f);
    glMatrixMode(mode);
    glLoadMatrix4x4(&m);
}

// view units are metres / 2; vertex units are metres / 8
static void set_camera(V3 e, V3 r, V3 u, V3 f, const Portal *clip)
{
    float P[16] = {0};
    P[0] = 1.0f / TANX; P[5] = 1.0f / TANY;
    P[10] = -(ZF + ZN) / (ZF - ZN); P[11] = -1; P[14] = -2 * ZF * ZN / (ZF - ZN);
    if (clip) {                      // oblique near plane on the exit portal
        float cx = dot(r, clip->n), cy = dot(u, clip->n), cz = -dot(f, clip->n);
        float cw = dot(sub(e, clip->p), clip->n) * 0.5f;
        if (cw > -0.03f) cw = -0.03f;
        float qx = (cx > 0 ? 1 : cx < 0 ? -1 : 0) / P[0], qy = (cy > 0 ? 1 : cy < 0 ? -1 : 0) / P[5];
        float qz = -1, qw = (1 + P[10]) / P[14];
        float k = 2.0f / (cx*qx + cy*qy + cz*qz + cw*qw);
        P[2] = cx*k; P[6] = cy*k; P[10] = cz*k + 1; P[14] = cw*k;
    }
    float M[16] = {
        4*r.x, 4*u.x, -4*f.x, 0,
        4*r.y, 4*u.y, -4*f.y, 0,
        4*r.z, 4*u.z, -4*f.z, 0,
        -dot(r,e)*0.5f, -dot(u,e)*0.5f, dot(f,e)*0.5f, 1 };
    load_matrix(GL_PROJECTION, P);
    load_matrix(GL_MODELVIEW, M);
}

static inline void vtx(V3 p) { glVertex3v16((int)(p.x * 512.0f), (int)(p.y * 512.0f), (int)(p.z * 512.0f)); }

static void attr(int alpha, int id) { glPolyFmt(POLY_ALPHA(alpha) | POLY_CULL_NONE | POLY_ID(id) | (1 << 12)); }

// box from centre and three half axes (original placeholder props)
static void box(V3 c, V3 a, V3 b, V3 d, int r, int g, int bl)
{
    V3 p[8];
    for (int i = 0; i < 8; i++)
        p[i] = add(c, add(add(mul(a, i&1 ? 1 : -1), mul(b, i&2 ? 1 : -1)), mul(d, i&4 ? 1 : -1)));
    static const unsigned char f[6][4] = {{0,1,3,2},{5,4,6,7},{4,0,2,6},{1,5,7,3},{2,3,7,6},{4,5,1,0}};
    static const int sh[6] = {23, 23, 19, 19, 31, 15};
    glBegin(GL_QUADS);
    for (int i = 0; i < 6; i++) {
        if (fullBright) glColor3b(r, g, bl);
        else glColor3b(r * sh[i] / 31, g * sh[i] / 31, bl * sh[i] / 31);
        for (int k = 0; k < 4; k++) vtx(p[f[i][k]]);
    }
}

static void draw_entities(void)
{
    GFX_TEX_FORMAT = 0;
    attr(31, 1);
    int door = 0;
    for (int i = 0; i < lv->ne; i++) {
        const Ent *e = &lv->e[i];
        if (e->type == E_BUTTON) {
            bool on = e->sig >= 0 && sigv[e->sig];
            box(add(e->pos, v3(0,0.04f,0)), v3(0.85f,0,0), v3(0,0.05f,0), v3(0,0,0.85f), 90, 90, 100);
            box(add(e->pos, v3(0,on ? 0.09f : 0.14f,0)), v3(0.55f,0,0), v3(0,0.05f,0), v3(0,0,0.55f), on ? 60 : 230, on ? 220 : 60, 50);
        } else if (e->type == E_DOOR) {
            V3 a = norm(e->axis), n = cross(a, v3(0,1,0));
            float o = doorOpen[door++ & 7] * 0.85f;
            for (int s = -1; s <= 1; s += 2)
                box(add(add(e->pos, v3(0,1,0)), mul(a, s * (0.5f + o))), mul(a, 0.5f - o * 0.2f), v3(0,1,0), mul(n, 0.07f), 120, 130, 150);
        } else if (e->type == E_ELEVATOR) {
            box(add(e->pos, v3(0,-0.06f,0)), v3(1.4f,0,0), v3(0,0.05f,0), v3(0,0,1.4f), e->sig == 100 ? 110 : 90, e->sig == 100 ? 190 : 100, 120);
            for (int k = 0; k < 4; k++)
                box(add(e->pos, v3(k&1 ? 1.3f : -1.3f, 1.2f, k&2 ? 1.3f : -1.3f)), v3(0.07f,0,0), v3(0,1.2f,0), v3(0,0,0.07f), 170, 180, 200);
        } else if (e->type == E_DROPPER) {
            box(add(e->pos, v3(0,0.9f,0)), v3(0.6f,0,0), v3(0,0.15f,0), v3(0,0,0.6f), 80, 80, 90);
        }
    }
    for (int i = 0; i < ncube; i++) {
        box(cube[i].p, v3(0.3f,0,0), v3(0,0.3f,0), v3(0,0,0.3f), 210, 160, 70);   // plain placeholder crate
    }
}

static const float CS[13] = {1, .866f, .5f, 0, -.5f, -.866f, -1, -.866f, -.5f, 0, .5f, .866f, 1};
static const float SN[13] = {0, .5f, .866f, 1, .866f, .5f, 0, -.5f, -.866f, -1, -.866f, -.5f, 0};

static V3 oval(const Portal *p, int i, float s, float lift)
{
    return add(add(p->p, mul(p->n, lift)), add(mul(p->r, CS[i] * PW * s), mul(p->u, SN[i] * PH * s)));
}

// Portal surface: centre + two rings, each point transformed only once.
// UVs are the projected screen position inside the 128x128 view capture.
typedef struct { V3 w, v; int uv; } PV;

static void pv_make(PV *p, V3 w)
{
    V3 d = sub(w, camE);
    p->w = w;
    p->v = v3(dot(d,camR), dot(d,camU), dot(d,camF));
    if (p->v.z < 0.12f) return;
    float iz = 1.0f / p->v.z;
    float u = 1024.0f + p->v.x * iz * (1024.0f / TANX), t = 1024.0f - p->v.y * iz * (1024.0f / TANY);
    u = u < -16000 ? -16000 : u > 16000 ? 16000 : u;
    t = t < -16000 ? -16000 : t > 16000 ? 16000 : t;
    p->uv = TEXTURE_PACK((int)u, (int)t);
}

static void view_tri(const PV *a, const PV *b, const PV *c)
{
    const PV *in[3] = {a, b, c};
    if (a->v.z >= 0.12f && b->v.z >= 0.12f && c->v.z >= 0.12f) {
        for (int i = 0; i < 3; i++) { GFX_TEX_COORD = in[i]->uv; vtx(in[i]->w); }
        return;
    }
    PV out[4]; int n = 0;                  // clip against the near plane
    for (int i = 0; i < 3; i++) {
        const PV *p = in[i], *q = in[(i+1)%3];
        if (p->v.z >= 0.12f) out[n++] = *p;
        if ((p->v.z >= 0.12f) != (q->v.z >= 0.12f)) {
            float k = (0.1201f - p->v.z) / (q->v.z - p->v.z);
            pv_make(&out[n++], add(p->w, mul(sub(q->w, p->w), k)));
        }
    }
    for (int t = 1; t + 1 < n; t++) {
        const PV *tri[3] = {&out[0], &out[t], &out[t+1]};
        for (int i = 0; i < 3; i++) { GFX_TEX_COORD = tri[i]->uv; vtx(tri[i]->w); }
    }
}

static void draw_portals(bool textured, int skip)
{
    for (int k = 0; k < 2; k++) {
        const Portal *p = &portal[k];
        if (!p->open || k == skip) continue;
        int cr = k ? 255 : 30, cg = k ? 140 : 130, cb = k ? 20 : 255;
        V3 c = add(p->p, mul(p->n, 0.02f)), in[12], out[12];
        for (int i = 0; i < 12; i++) { in[i] = oval(p, i, 0.55f, 0.02f); out[i] = oval(p, i, 1.0f, 0.02f); }
        GFX_TEX_FORMAT = 0;
        attr(31, 2 + k);
        glColor3b(cr, cg, cb);
        glBegin(GL_QUADS);
        V3 rim = oval(p, 0, 1.14f, 0.022f);
        for (int i = 0; i < 12; i++) {
            V3 next = oval(p, i+1, 1.14f, 0.022f);
            vtx(out[i]); vtx(rim); vtx(next); vtx(out[(i+1)%12]);
            rim = next;
        }
        if (textured && portal[k^1].open && viewValid[k]) {
            GFX_TEX_FORMAT = (4 << 20) | (4 << 23) | (7 << 26) | ((0x20000 + k * 0x8000) >> 3);
            glColor3b(255, 255, 255);
            PV pc, pi[12], po[12];
            pv_make(&pc, c);
            for (int i = 0; i < 12; i++) { pv_make(&pi[i], in[i]); pv_make(&po[i], out[i]); }
            glBegin(GL_TRIANGLES);
            for (int i = 0; i < 12; i++) {
                int j = (i+1) % 12;
                view_tri(&pc, &pi[i], &pi[j]);
                view_tri(&pi[i], &po[i], &po[j]);
                view_tri(&pi[i], &po[j], &pi[j]);
            }
        } else {
            glColor3b(cr/3, cg/3, cb/3);
            glBegin(GL_TRIANGLES);
            for (int i = 0; i < 12; i++) { vtx(c); vtx(out[i]); vtx(out[(i+1)%12]); }
        }
    }
}

static void draw_glass(void)
{
    attr(14, 5);
    if (glassBuf[0]) glCallList(glassBuf);
    GFX_TEX_FORMAT = 0;
    attr(9, 6);
    glColor3b(90, 190, 255);
    for (int i = 0; i < lv->ne; i++) {
        const Ent *e = &lv->e[i];
        if (e->type != E_FIZZLER) continue;
        V3 a = norm(e->axis);
        glBegin(GL_QUADS);
        vtx(add(e->pos, v3(-a.x, -1, -a.z))); vtx(add(e->pos, v3(a.x, -1, a.z)));
        vtx(add(e->pos, v3(a.x, 1, a.z)));    vtx(add(e->pos, v3(-a.x, 1, -a.z)));
    }
}

static void draw_world(void)
{
    glPolyFmt(POLY_ALPHA(31) | POLY_CULL_BACK | POLY_ID(0) | (1 << 12));
    if (dlBuf[0]) glCallList(dlBuf);
    draw_entities();
}

static void draw_crosshair(void)
{
    float I[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    load_matrix(GL_PROJECTION, I);
    load_matrix(GL_MODELVIEW, I);
    GFX_TEX_FORMAT = 0;
    attr(31, 10);
    for (int k = 0; k < 2; k++) {
        if (k == 0) glColor3b(40, 150, 255); else glColor3b(255, 150, 30);
        int x0 = k ? 40 : -100, x1 = k ? 100 : -40, h = portal[k].open ? 150 : 50;
        glBegin(GL_QUADS);
        // screen units 4.12: about 32 per pixel horizontally
        glVertex3v16(x0, -h, -4000); glVertex3v16(x1, -h, -4000); glVertex3v16(x1, h, -4000); glVertex3v16(x0, h, -4000);
    }
}

// virtual camera looking out of the other portal
static void render_portal_view(int k)
{
    const Portal *a = &portal[k], *b = &portal[k ^ 1];
    V3 e = xform_point(a, b, camE), r = xform_dir(a, b, camR), u = xform_dir(a, b, camU), f = xform_dir(a, b, camF);
    glViewport(0, 64, 127, 191);
    set_camera(e, r, u, f, b);
    draw_world();
    // player is not modelled; other portal shown as a flat oval
    draw_portals(false, k ^ 1);
    draw_glass();
    glFlush(0);
}

static bool portal_visible(int k)
{
    if (!portal[0].open || !portal[1].open) return false;
    const Portal *p = &portal[k];
    if (dot(sub(camE, p->p), p->n) < 0.02f) return false;
    int left = 0, right = 0, top = 0, bot = 0, behind = 0;
    for (int i = 0; i < 12; i += 2) {
        V3 d = sub(oval(p, i, 1.0f, 0), camE);
        float x = dot(d,camR), y = dot(d,camU), z = dot(d,camF);
        behind += z < 0.05f; left += x < -z*TANX; right += x > z*TANX; bot += y < -z*TANY; top += y > z*TANY;
    }
    return behind < 6 && left < 6 && right < 6 && top < 6 && bot < 6;
}

#include "menu.h"

static void render_main(void)
{
    glViewport(0, 0, 255, 191);
    set_camera(camE, camR, camU, camF, NULL);
    draw_world();
    draw_portals(opt.depth > 0 && !opt.perf, -1);
    draw_glass();
    if (state == S_PLAY) { draw_crosshair(); draw_hud(hudFps); }
    else draw_menu(level);
    glFlush(GL_TRANS_MANUALSORT);      // glass first, then the gun / menu on top
}

// ---------------------------------------------------------------- video
static volatile u32 frames;
static void on_vblank(void) { frames++; }
static int back = 3;                   // VRAM bank receiving the next capture (C=2, D=3)
static bool captured = false;

static void flip(void)
{
    if (!captured) return;
    while (REG_DISPCAPCNT & DCAP_ENABLE);
    REG_DISPCNT = (REG_DISPCNT & ~0x000F0000) | 0x00020000 | (back << 18);
    back ^= 1;
    captured = false;
}

static void start_capture_screen(void)
{
    if (back == 2) vramSetBankC(VRAM_C_LCD); else vramSetBankD(VRAM_D_LCD);
    REG_DISPCAPCNT = DCAP_ENABLE | DCAP_SIZE(3) | DCAP_BANK(back) | BIT(24);
    captured = true;
}

int main(void)
{
    powerOn(POWER_ALL);
    lcdMainOnTop();
    videoSetMode(MODE_0_3D);
    vramSetBankB(VRAM_B_LCD);
    vramSetBankC(VRAM_C_LCD);
    vramSetBankD(VRAM_D_LCD);
    dmaFillWords(0, VRAM_C, 128*1024);
    dmaFillWords(0, VRAM_D, 128*1024);


    glInit();
    glEnable(GL_TEXTURE_2D);
    glEnable(GL_BLEND);
    glEnable(GL_ANTIALIAS);
    glClearColor(2, 2, 3, 31);
    glClearPolyID(63);
    glClearDepth(GL_MAX_DEPTH);
    load_textures();
    vramSetBankB(VRAM_B_TEXTURE_SLOT1);
    REG_DISPCNT = (REG_DISPCNT & ~0x000F0000) | 0x00020000 | (2 << 18);
    irqSet(IRQ_VBLANK, on_vblank);
    irqEnable(IRQ_VBLANK);
    keysSetRepeat(20, 5);

    load_font();
    load_gun();
    init_bottom();
    default_options();
    load_level(0);

    touchPosition t, last = {0};
    bool touching = false, lookLatch = false;
    int tapTimer = 0, phase = 0, perfOn = 0;
    float held_look = 0;
    u32 lastFrames = frames, fpsFrames = frames;
    int drawn = 0, fps = 30;

    while (1) {
        u32 now = frames;
        int el = now - lastFrames; lastFrames = now;
        float dt = (el < 1 ? 1 : el > 4 ? 4 : el) / 60.0f;

        scanKeys();
        int kh = keysHeld(), kd = keysDown(), rep = keysDownRepeat();

        if (state == S_PLAY) {
            bool jump = false;
            if (kh & KEY_TOUCH) {
                touchRead(&t);
                if (!touching) {
                    if (tapTimer > 0) jump = true;
                    tapTimer = 18;                // in vblanks
                } else {
                    int dx = t.px - last.px, dy = t.py - last.py;
                    if ((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy) >= opt.dead) {
                        float k = (opt.sens + 1) * 0.25f;
                        yaw += dx * 0.018f * k;
                        pitch -= dy * 0.015f * k * (opt.invert ? -1 : 1);
                    }
                }
                last = t; touching = true;
            } else touching = false;
            tapTimer = tapTimer > el ? tapTimer - el : 0;

            // ignore face buttons until the one that closed the menu is released
            if (lookLatch && !(kh & (KEY_A | KEY_B | KEY_X | KEY_Y))) lookLatch = false;
            int look = lookLatch ? 0 : kh & (KEY_A | KEY_B | KEY_X | KEY_Y);
            held_look = look ? (held_look + dt > 1 ? 1 : held_look + dt) : 0;
            float rate = (opt.sens + 1) * 0.25f * (1 + opt.accel * 0.25f * held_look) * dt;
            if (look & KEY_A) yaw += 2.4f * rate;
            if (look & KEY_Y) yaw -= 2.4f * rate;
            float up = ((look & KEY_X) ? 1.8f : 0) - ((look & KEY_B) ? 1.8f : 0);
            pitch += up * rate * (opt.invert ? -1 : 1);
            int mx = !!(kh & KEY_RIGHT) - !!(kh & KEY_LEFT);
            if (opt.tank) { yaw += mx * 2.4f * (opt.sens + 1) * 0.25f * dt; mx = 0; }
            if (pitch > 1.45f) pitch = 1.45f;
            if (pitch < -1.45f) pitch = -1.45f;

            camE = add(pos, v3(0, EYE, 0));
            camF = v3(cosf(pitch)*sinf(yaw), sinf(pitch), -cosf(pitch)*cosf(yaw));
            camR = v3(cosf(yaw), 0, sinf(yaw));
            camU = cross(camR, camF);

            if (kd & KEY_L) shoot(0);
            if (kd & KEY_R) shoot(1);
            if (kd & KEY_SELECT) {          // use a crate if aiming at one, else jump
                int before = held;
                toggle_hold();
                if (before < 0 && held < 0) jump = true;
            }

            funnelOn = opt.funnel;
            update_player(dt, mx, !!(kh & KEY_UP) - !!(kh & KEY_DOWN), jump);
            update_cubes(dt);
            update_world(dt);

            camE = add(pos, v3(0, EYE, 0));
            if (kd & KEY_START) { state = S_PAUSE; sel = 0; }
        } else {
            int old = state;
            int count = state == S_TITLE ? 3 : state == S_PAUSE ? 5 : state == S_LOAD ? NUM_LEVELS : tabRows[tab];
            if (rep & KEY_UP) sel = (sel + count - 1) % count;
            if (rep & KEY_DOWN) sel = (sel + 1) % count;
            if (state == S_TITLE && (kd & KEY_A)) {
                if (sel == 0) { load_level(0); state = S_PLAY; }
                else { menuFrom = S_TITLE; state = sel == 1 ? S_LOAD : S_OPTIONS; sel = 0; tab = 0; }
            } else if (state == S_PAUSE) {
                if (kd & (KEY_START | KEY_B)) state = S_PLAY;
                else if (kd & KEY_A) {
                    if (sel == 0) state = S_PLAY;
                    else if (sel == 1) { load_level(level); state = S_PLAY; }
                    else if (sel == 4) { load_level(0); state = S_TITLE; sel = 0; }
                    else { menuFrom = S_PAUSE; state = sel == 2 ? S_LOAD : S_OPTIONS; sel = 0; tab = 0; }
                }
            } else if (state == S_LOAD) {
                if (kd & KEY_A) { load_level(sel); state = S_PLAY; }
                else if (kd & KEY_B) { state = menuFrom; sel = 0; }
            } else if (state == S_OPTIONS) {
                if (kd & (KEY_B | KEY_START)) { state = menuFrom; sel = 0; }
                if (kd & KEY_R) { tab = (tab + 1) % 5; sel = 0; }
                if (kd & KEY_L) { tab = (tab + 4) % 5; sel = 0; }
                int step = !!(rep & KEY_RIGHT) - !!(rep & KEY_LEFT);
                bool a = kd & KEY_A;
                if (tab == 0 && a) default_options();
                if (tab == 1) {
                    if (sel == 0 && a) opt.invert ^= 1;
                    if (sel == 1 && a) opt.tank ^= 1;
                    int *v = sel == 2 ? &opt.sens : sel == 3 ? &opt.accel : sel == 4 ? &opt.dead : NULL;
                    if (v) { *v += step; if (*v < 0) *v = 0; if (*v > 8) *v = 8; }
                }
                if (tab == 3) {
                    if (sel == 0 && a) opt.perf ^= 1;
                    if (sel == 1 && a) opt.smooth ^= 1;
                    if (sel == 2 && a) opt.showfps ^= 1;
                }
                if (tab == 4) {
                    if (sel == 1 && a) opt.funnel ^= 1;
                    if (sel == 2 && step && !opt.perf) opt.depth = step > 0;
                }
            }
            if (state == S_PLAY && old != S_PLAY) { lookLatch = true; touching = false; }
        }

        if (state == S_TITLE || (menuFrom == S_TITLE && (state == S_LOAD || state == S_OPTIONS))) {
            // fixed shot of the first chamber's glass room, like the N64 title screen
            camE = v3(8.6f, 3.3f, -8.4f);
            camF = norm(sub(v3(6.3f, 1.4f, -4.6f), camE));
        } else {
            camE = add(pos, v3(0, EYE, 0));
            camF = v3(cosf(pitch)*sinf(yaw), sinf(pitch), -cosf(pitch)*cosf(yaw));
        }
        camR = norm(cross(camF, v3(0, 1, 0)));
        camU = cross(camR, camF);

        if (opt.smooth) glEnable(GL_ANTIALIAS); else glDisable(GL_ANTIALIAS);
        if (opt.perf != perfOn) {
            perfOn = fullBright = opt.perf;
            update_dl();
            while (REG_DISPCAPCNT & DCAP_ENABLE);
            captured = false;
            viewValid[0] = viewValid[1] = false;
            // performance mode shows the 3D engine directly; no capture pass
            if (perfOn) REG_DISPCNT = (REG_DISPCNT & ~0x000F0000) | 0x00010000;
        }
        hudFps = opt.showfps ? fps : -1;
        // which bottom-screen art goes with this screen
        int art = state == S_PLAY ? 1 : (state == S_PAUSE || (state != S_TITLE && menuFrom == S_PAUSE)) ? 2 : 0;

        // one portal view per frame; with two on screen they take turns
        int pick = -1;
        if (state == S_PLAY && opt.depth && !opt.perf) {
            bool v0 = portal_visible(0), v1 = portal_visible(1);
            if (v0 && v1) pick = (phase ^= 1); else if (v0) pick = 0; else if (v1) pick = 1;
        }

        if (perfOn) {
            render_main();
            swiWaitForVBlank();                 // up to 60 fps
            show_bottom(art);
        } else if (pick >= 0) {
            render_portal_view(pick);
            swiWaitForVBlank();                 // portal scene starts drawing
            flip();
            show_bottom(art);
            vramSetBankB(VRAM_B_LCD);
            REG_DISPCAPCNT = DCAP_ENABLE | DCAP_SIZE(0) | DCAP_BANK(1) | DCAP_OFFSET(pick) | BIT(24);
            viewValid[pick] = true;
            render_main();
            swiWaitForVBlank();                 // main scene starts drawing
            while (REG_DISPCAPCNT & DCAP_ENABLE);
            vramSetBankB(VRAM_B_TEXTURE_SLOT1);
            start_capture_screen();
        } else {
            swiWaitForVBlank();                 // hold a steady 30 fps
            flip();
            show_bottom(art);
            render_main();
            swiWaitForVBlank();
            start_capture_screen();
        }

        drawn++;
        if (frames - fpsFrames >= 60) {
            fps = drawn * 60 / (int)(frames - fpsFrames);
            fpsFrames = frames; drawn = 0;
        }
    }
    return 0;
}
