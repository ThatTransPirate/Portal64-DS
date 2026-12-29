#pragma once
typedef struct { float x, y, z; } V3;
typedef struct { short x, y, z, u, v; unsigned short c; } QV;
typedef struct { QV v[4]; unsigned char n, mat; } Quad;
typedef struct { V3 o, u, w, n; float lu, lw; } Coll;
typedef struct { V3 a, b, c, n; } Tri;
enum { E_START, E_BUTTON, E_DOOR, E_FIZZLER, E_DROPPER, E_CUBE, E_ELEVATOR };
typedef struct { int type; V3 pos, axis; int sig, id; } Ent;
enum { OP_NOT, OP_AND, OP_OR };
typedef struct { int op, out, a, b; } Op;
typedef struct { const Quad *q; int nq; const Coll *c; int nc; const Tri *p; int np; const Ent *e; int ne; const Op *o; int no, nsig; } Level;
#define NUM_LEVELS 10
extern const Level gLevels[];
