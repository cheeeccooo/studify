# Frattura di Voronoi per i modelli di Studify (da eseguire in Blender, sull'oggetto chiuso da rompere).
#
# La statua si divide in celle di Voronoi intorno a dei punti scelti dentro il suo volume (più fitti nelle parti sottili):
# ogni cella è la statua tagliata dai piani a metà strada tra il suo punto e quelli vicini; le facce di taglio sono
# l'interno (pietra grezza). Una cella fatta di parti separate si divide. Per ogni frammento: volume e baricentro (la
# massa), e i legami con i frammenti che tocca, con l'area di contatto (la resistenza); quelli sul pavimento sono
# ancorati. Il risultato va in assets/models/<nome>.frac, letto dal gioco (src/ui/preview3d.cpp).
#
# Formato (testo, metri, z in alto):
#   chunk <i> <cx> <cy> <cz> <volume>                 il frammento, il suo baricentro
#   t <r> <g> <b> <interno> poi 3 vertici: x y z nx ny nz   (rispetto al baricentro)
#   bond <i> <j> <area>                               due frammenti che si toccano
#   anchor <i> <area>                                 un frammento appoggiato al pavimento
import math
import random

import bmesh
import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree

INNER = (128, 122, 118)  # la pietra grezza dentro


def inside(tree, p):
    """Dentro il volume chiuso: quante volte un raggio attraversa la superficie (dispari: dentro)"""
    n, o, d = 0, p.copy(), Vector((0.5773, 0.5774, 0.5773))
    for _ in range(64):
        hit = tree.ray_cast(o, d)
        if hit[0] is None:
            break
        n += 1
        o = hit[0] + d * 1e-4
    return n % 2 == 1


def seeds_for(obj, extra, count, base_z, rng):
    tree = BVHTree.FromObject(obj, bpy.context.evaluated_depsgraph_get())
    lo = Vector(obj.bound_box[0]); hi = Vector(obj.bound_box[6])
    pts = [Vector(p) for p in extra if inside(tree, Vector(p))]
    while len(pts) < count:
        p = Vector((rng.uniform(lo.x, hi.x), rng.uniform(lo.y, hi.y), rng.uniform(lo.z, hi.z)))
        if p.z < base_z and rng.random() > 0.22:
            continue  # nel basamento, pieno e semplice, i pezzi sono più grandi
        if inside(tree, p):
            pts.append(p)
    return pts


def volume_centroid(faces):
    vol, c = 0.0, Vector()
    for f in faces:
        vs = [l.vert.co for l in f.loops]
        for k in range(1, len(vs) - 1):
            a, b, d = vs[0], vs[k], vs[k + 1]
            v = a.dot(b.cross(d)) / 6.0
            vol += v
            c += (a + b + d) * (v / 4.0)
    return vol, (c / vol if abs(vol) > 1e-12 else Vector())


def fracture(obj_name, out_path, extra_seeds, count=80, base_z=0.66, k_near=28, seed=11):
    rng = random.Random(seed)
    obj = bpy.data.objects[obj_name]
    pts = seeds_for(obj, extra_seeds, count, base_z, rng)
    base = bmesh.new()
    base.from_mesh(obj.data)
    bmesh.ops.triangulate(base, faces=base.faces)
    base.normal_update()
    col = base.loops.layers.color.get("Col")
    nx, ny, nz = (base.verts.layers.float.new(n) for n in ("nx", "ny", "nz"))
    for v in base.verts:
        v[nx], v[ny], v[nz] = v.normal
    tag = base.faces.layers.int.new("nb")
    for f in base.faces:
        f[tag] = -1
    chunks = []  # (cell, faces data, volume, centroid, {cell vicina: area})
    for i, si in enumerate(pts):
        bm = base.copy()
        tg = bm.faces.layers.int.get("nb")
        near = sorted(range(len(pts)), key=lambda j: (pts[j] - si).length)[1:k_near + 1]
        empty = False
        for j in near:
            nrm = (pts[j] - si).normalized()
            mid = (pts[j] + si) / 2
            res = bmesh.ops.bisect_plane(bm, geom=bm.verts[:] + bm.edges[:] + bm.faces[:], plane_co=mid, plane_no=nrm, clear_outer=True)
            if not bm.faces:
                empty = True
                break
            cut = [e for e in res['geom_cut'] if isinstance(e, bmesh.types.BMEdge)]
            if cut:
                filled = bmesh.ops.triangle_fill(bm, use_beauty=True, use_dissolve=False, edges=cut, normal=nrm)
                for f in filled['geom']:
                    if isinstance(f, bmesh.types.BMFace):
                        f[tg] = j
        if empty or not bm.faces:
            bm.free()
            continue
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        bmesh.ops.triangulate(bm, faces=bm.faces)
        # le parti separate della cella: frammenti diversi
        seen = set()
        for f0 in bm.faces:
            if f0.index in seen:
                continue
            island, stack = [], [f0]
            seen.add(f0.index)
            while stack:
                f = stack.pop()
                island.append(f)
                for e in f.edges:
                    for g in e.link_faces:
                        if g.index not in seen:
                            seen.add(g.index)
                            stack.append(g)
            vol, cen = volume_centroid(island)
            if vol < 2e-5:
                continue  # schegge di nulla
            data, areas = [], {}
            for f in island:
                interior = f[tg] >= 0
                if interior:
                    areas[f[tg]] = areas.get(f[tg], 0.0) + f.calc_area()
                tri = []
                for l in f.loops:
                    if interior:
                        n = f.normal
                        c = INNER
                    else:
                        n = Vector((l.vert[bm.verts.layers.float.get("nx")], l.vert[bm.verts.layers.float.get("ny")], l.vert[bm.verts.layers.float.get("nz")]))
                        if n.length < 0.5:
                            n = f.normal
                        cc = l[bm.loops.layers.color.get("Col")] if col else (0.5, 0.5, 0.5, 1)
                        c = tuple(int(round(255 * x)) for x in cc[:3])  # bmesh dà già i valori sRGB
                    tri.append((l.vert.co - cen, n.normalized(), c, interior))
                data.append(tri)
            zmin = min(l.vert.co.z for f in island for l in f.loops)
            ground = sum(f.calc_area() for f in island if f.normal.z < -0.9 and max(l.vert.co.z for l in f.loops) < 0.01) if zmin < 0.01 else 0.0
            chunks.append({"cell": i, "tris": data, "vol": vol, "c": cen, "areas": areas, "ground": ground,
                           "cut_centers": {jj: [] for jj in areas}})
            for f in island:
                if f[tg] >= 0:
                    chunks[-1]["cut_centers"][f[tg]].append(f.calc_center_median())
        bm.free()
    base.free()
    # i legami: per ogni taglio di un frammento verso la cella j, il frammento di j con il taglio verso di lui più vicino
    by_cell = {}
    for k, ch in enumerate(chunks):
        by_cell.setdefault(ch["cell"], []).append(k)
    bonds = {}
    for a, ch in enumerate(chunks):
        for j, area in ch["areas"].items():
            cands = [b for b in by_cell.get(j, []) if ch["cell"] in chunks[b]["areas"]]
            if not cands:
                continue
            ca = sum(ch["cut_centers"][j], Vector()) / len(ch["cut_centers"][j])

            def dist(b):
                cc = chunks[b]["cut_centers"][ch["cell"]]
                return (sum(cc, Vector()) / len(cc) - ca).length
            b = min(cands, key=dist)
            key = (min(a, b), max(a, b))
            bonds[key] = max(bonds.get(key, 0.0), area)
    with open(out_path, "w", encoding="utf-8", newline="\n") as fo:
        fo.write("# Studify: %s in %d frammenti (tools/models/fracture.py)\n" % (obj_name, len(chunks)))
        for k, ch in enumerate(chunks):
            c = ch["c"]
            fo.write("chunk %d %.4f %.4f %.4f %.6f\n" % (k, c.x, c.y, c.z, ch["vol"]))
            for tri in ch["tris"]:
                c0 = tri[0][2]
                fo.write("t %d %d %d %d" % (c0[0], c0[1], c0[2], 1 if tri[0][3] else 0))
                for p, n, _, _ in tri:
                    fo.write(" %.4f %.4f %.4f %.3f %.3f %.3f" % (p.x, p.y, p.z, n.x, n.y, n.z))
                fo.write("\n")
        for (a, b), area in sorted(bonds.items()):
            fo.write("bond %d %d %.5f\n" % (a, b, area))
        for k, ch in enumerate(chunks):
            if ch["ground"] > 0:
                fo.write("anchor %d %.5f\n" % (k, ch["ground"]))
    return len(chunks), len(bonds), sum(1 for ch in chunks if ch["ground"] > 0)
