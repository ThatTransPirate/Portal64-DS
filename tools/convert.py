import bpy, sys, os, re, math
from mathutils import Vector
SRC = sys.argv[sys.argv.index('--') + 1]; OUT = sys.argv[sys.argv.index('--') + 2]
def conv(v): return (v.x, v.z, -v.y)          # Blender Z-up -> Y-up
def cv(t): return '{%s}' % ','.join('%.3ff' % a for a in t)
def mat_id(n):
    n = n.lower()
    if 'ceiling001a' in n: return 2
    if 'floor001a' in n: return 1
    if 'concrete_modular_wall001d' in n: return 0
    if 'glass' in n or 'window' in n: return 5
    if any(k in n for k in ('nukage','toxic','water','goo','slime')): return 6
    if 'concrete' in n: return 4
    return 3                                   # metal / everything else
PORTALABLE = ('concrete_modular_wall001d','concrete_modular_ceiling001a','concrete_modular_floor001a')
levels = []
for num in range(10):
    name = 'test_chamber_%02d' % num
    path = os.path.join(SRC, 'assets/test_chambers', name, name)
    bpy.ops.wm.open_mainfile(filepath=path + '.blend')
    dg = bpy.context.evaluated_depsgraph_get()
    objs = [o for o in bpy.context.scene.objects if o.name.startswith('@')]
    lights = [conv(o.matrix_world.translation) for o in objs if o.name.startswith('@point_light')]
    def shade(p, n):
        lit = 0.56 + 0.12 * n[1] + 0.05 * abs(n[0])
        for l in lights:
            d = Vector(l) - Vector(p); dist = d.length
            if 0.01 < dist < 9: lit += max(0, Vector(n).dot(d / dist)) * (1 - dist / 9) * 0.45
        c = max(6, min(31, int(lit * 31)))
        return c | c << 5 | c << 10 | 1 << 15
    polys, colls, ents, signals = [], [], [], {}
    def sig(s):
        if not s: return -1
        if s not in signals: signals[s] = len(signals)
        return signals[s]
    for o in sorted(objs, key=lambda o: o.name):
        parts = o.name.split(); kind = parts[0].split('.')[0]; args = [re.sub(r'\.\d+$', '', a) for a in parts[1:]]
        M = o.matrix_world
        pos = conv(M.translation)
        if kind in ('@static', '@collision') and o.type == 'MESH':
            ev = o.evaluated_get(dg); me = ev.to_mesh()
            NM = M.to_3x3().inverted_safe().transposed()
            flip = M.to_3x3().determinant() < 0
            for f in me.polygons:
                vs = [Vector(conv(M @ me.vertices[i].co)) for i in f.vertices]
                if flip: vs.reverse()
                n = Vector(conv((NM @ f.normal))).normalized()
                if kind == '@collision':
                    # oriented rectangle: origin + two unit axes
                    u = (vs[1] - vs[0]).normalized(); w = n.cross(u).normalized()
                    us = [(v - vs[0]).dot(u) for v in vs]; ws = [(v - vs[0]).dot(w) for v in vs]
                    org = vs[0] + u * min(us) + w * min(ws)
                    colls.append((tuple(org), tuple(u), tuple(w), tuple(n), max(us) - min(us), max(ws) - min(ws)))
                else:
                    slot = o.material_slots
                    mn = slot[f.material_index].material.name if len(slot) and slot[f.material_index].material else ''
                    portal = mn in PORTALABLE and 'no_portals' not in args
                    tris = [[vs[0], vs[i], vs[i+1]] for i in range(1, len(vs)-1)] if len(vs) != 4 else [vs]
                    for t in tris: polys.append((t, n, mat_id(mn), portal))
            ev.to_mesh_clear()
            continue
        rot = M.to_quaternion()
        ax = conv(rot @ Vector((1,0,0))); 
        dims = o.dimensions
        if kind == '@location' and args and args[0] == 'start': ents.append(('E_START', pos, ax, -1, -1))
        elif kind == '@button': ents.append(('E_BUTTON', pos, ax, sig(args[0]), -1))
        elif kind == '@door': ents.append(('E_DOOR', pos, ax, sig(args[0]), -1))
        elif kind == '@fizzler': ents.append(('E_FIZZLER', pos, ax, -1, -1))
        elif kind == '@box_dropper': ents.append(('E_DROPPER', pos, ax, sig(args[0] if args else ''), -1))
        elif kind == '@decor' and args and args[0] == 'CUBE': ents.append(('E_CUBE', pos, ax, -1, -1))
        elif kind == '@elevator': ents.append(('ELEV', pos, ax, args))
    elevs = [e for e in ents if e[0] == 'ELEV']
    out = [e for e in ents if e[0] != 'ELEV']
    for i, e in enumerate(elevs):
        args = e[3]; target = -1
        if len(args) > 1:
            if args[1] == 'next_level': target = 100
            else:
                for j, f in enumerate(elevs):
                    if f[3] and f[3][0] == args[1]: target = j
        out.append(('E_ELEVATOR', e[1], e[2], target, i))
    # signal operators from the chamber's yaml
    ops = []
    txt = open(path + '.yaml').read()
    m = re.search(r'^operators:(.*?)(^\S|\Z)', txt, re.S | re.M)
    for line in (m.group(1).splitlines() if m else []):
        mm = re.match(r'\s*-\s*(\w+)\s*=\s*(?:(not)\s+(\w+)|(\w+)\s+(and|or)\s+(\w+))', line)
        if not mm: continue
        o_, nt, a1, a, op, b = mm.groups()
        ops.append(('OP_NOT', sig(o_), sig(a1), -1) if nt else ('OP_AND' if op == 'and' else 'OP_OR', sig(o_), sig(a), sig(b)))
    levels.append((polys, colls, out, ops, len(signals), shade))
    # subdivide into small quads so lighting and clipping behave
    def lerp(a, b, t): return a + (b - a) * t
    for tile in (2.05, 3.05, 4.05):     # coarser tiles for big chambers (DS polygon limit)
        quads = []
        for vs, n, mat, portal in polys:
            if len(vs) == 4:
                nu = max(1, math.ceil((vs[1]-vs[0]).length / tile)); nv = max(1, math.ceil((vs[3]-vs[0]).length / tile))
                P = lambda i, j: lerp(lerp(vs[0], vs[1], i/nu), lerp(vs[3], vs[2], i/nu), j/nv)
                for i in range(nu):
                    for j in range(nv): quads.append(([P(i,j), P(i+1,j), P(i+1,j+1), P(i,j+1)], n, mat))
            else: quads.append((vs, n, mat))
        if len(quads) <= 1500: break
    rq = []
    for vs, n, mat in sorted(quads, key=lambda q: (len(q[0]), q[2])):
        a = max(range(3), key=lambda k: abs(n[k]))
        uv = [((v.z if a == 0 else v.x), (v.z if a == 1 else -v.y)) for v in vs]
        bu = math.floor(min(u for u, _ in uv)); bv = math.floor(min(v for _, v in uv))
        verts = []
        for v, (u, w) in zip(vs, uv):
            verts.append('{%d,%d,%d,%d,%d,%du}' % (*[max(-32767, min(32767, round(c / 8 * 4096))) for c in v], max(-32767, min(32767, round((u-bu)*32*16))), max(-32767, min(32767, round((w-bv)*32*16))), shade(tuple(v), tuple(n))))
        if len(verts) == 3: verts.append(verts[2])
        rq.append('{{%s},%d,%d}' % (','.join(verts), len(vs), mat))
    levels[-1] = (rq, colls, out, ops, len(signals), polys)
with open(OUT, 'w') as f:
    f.write('// Generated by tools/convert.py from the Portal64 chamber files\n#include "level.h"\n')
    for i, (rq, colls, ents, ops, ns, polys) in enumerate(levels):
        f.write('static const Quad q%d[]={%s};\n' % (i, ',\n'.join(rq)))
        f.write('static const Coll c%d[]={%s};\n' % (i, ',\n'.join('{%s,%s,%s,%s,%.3ff,%.3ff}' % (cv(a),cv(b),cv(c),cv(d),e,g) for a,b,c,d,e,g in colls)))
        ptris = []
        for vs, n, mat, portal in polys:
            if portal:
                for k in range(1, len(vs)-1): ptris.append('{%s,%s,%s,%s}' % (cv(vs[0]), cv(vs[k]), cv(vs[k+1]), cv(n)))
        f.write('static const Tri p%d[]={%s};\n' % (i, ',\n'.join(ptris)))
        f.write('static const Ent e%d[]={%s};\n' % (i, ',\n'.join('{%s,%s,%s,%d,%d}' % (t, cv(p), cv(a), s, x) for t,p,a,s,x in ents)))
        f.write('static const Op o%d[]={%s};\n' % (i, ','.join('{%s,%d,%d,%d}' % o for o in ops) or '{0,0,0,0}'))
        print(i, 'quads', len(rq), 'coll', len(colls), 'portal tris', len(ptris), 'ents', [e[0][2:] for e in ents], 'signals', ns)
    f.write('const Level gLevels[]={%s};\n' % ','.join('{q%d,sizeof(q%d)/sizeof(Quad),c%d,sizeof(c%d)/sizeof(Coll),p%d,sizeof(p%d)/sizeof(Tri),e%d,sizeof(e%d)/sizeof(Ent),o%d,%d,%d}' % (i,i,i,i,i,i,i,i,i,len(l[3]),l[4]) for i,l in enumerate(levels)))
