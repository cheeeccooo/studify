# Gli item di Studify in 3D (da eseguire in Blender), dalle loro icone ma più dettagliati: lo stile dipinto (i colori
# dell'icona, il riflesso morbido) con più forma e più particolari. Usa gli attrezzi di pickups.py (materiali, lastre,
# dischi, sagome gonfiate, tubi, confronto ed esportazione) e ci aggiunge i suoi modelli.
#   import items; items.pk.build("clessidra"); items.pk.compare(...); items.pk.export(...)
import importlib.util
import math
import os

import bmesh
import bpy
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else r"c:/Users/FC/Table/Cpp/Studify/studify/tools/models"
_spec = importlib.util.spec_from_file_location("pickups", os.path.join(HERE, "pickups.py"))
pk = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(pk)
P, material, slab, disk, link, torus, tube_path, rivet, cylinder_between, box_between, rounded_rect_outline = (
    pk.P, pk.material, pk.slab, pk.disk, pk.link, pk.torus, pk.tube_path, pk.rivet, pk.cylinder_between, pk.box_between, pk.rounded_rect_outline)

INK = (30, 24, 26)
PAPER = (236, 224, 196)
WOOD = (122, 78, 44)
WOOD_DARK = (84, 52, 30)
GOLD = (244, 192, 64)
RED = (208, 52, 52)
STEEL = (150, 156, 166)
STEEL_DARK = (92, 98, 110)


def lathe(col, name, profile, mat, seg=48, axis_z=True, center=(0, 0, 0)):
    """Un solido di rivoluzione: il profilo (raggio, altezza) dal basso in alto, girato intorno all'asse verticale"""
    verts, faces = [], []
    n = len(profile)
    for i in range(seg):
        a = 2 * math.pi * i / seg
        for r, z in profile:
            verts.append((center[0] + math.cos(a) * r, center[1] + math.sin(a) * r, center[2] + z))
    for i in range(seg):
        for j in range(n - 1):
            a0, a1 = i * n + j, ((i + 1) % seg) * n + j
            faces.append((a0, a1, a1 + 1, a0 + 1))
    if profile[0][0] > 1e-5:
        faces.append(tuple(reversed([i * n for i in range(seg)])))
    if profile[-1][0] > 1e-5:
        faces.append(tuple(i * n + n - 1 for i in range(seg)))
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    bm = bmesh.new()
    bm.from_mesh(me)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-6)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return link(col, name, bm, mat)


def rounded_box(col, name, half, radius, mat, segs=4, center=(0, 0, 0)):
    """Una scatola con gli spigoli arrotondati"""
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1)
    bmesh.ops.scale(bm, vec=(2 * half[0], 2 * half[1], 2 * half[2]), verts=bm.verts)
    bmesh.ops.bevel(bm, geom=bm.edges[:] + bm.verts[:], offset=radius, segments=segs, affect='EDGES', profile=0.5)
    bmesh.ops.translate(bm, vec=center, verts=bm.verts)
    return link(col, name, bm, mat)


def sphere(col, name, center, radius, mat, scale=(1, 1, 1), seg=(24, 12)):
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=seg[0], v_segments=seg[1], radius=radius)
    bmesh.ops.scale(bm, vec=scale, verts=bm.verts)
    bmesh.ops.translate(bm, vec=center, verts=bm.verts)
    return link(col, name, bm, mat)


def surface_tree(objs):
    from mathutils.bvhtree import BVHTree
    bpy.context.view_layer.update()
    dg = bpy.context.evaluated_depsgraph_get()
    bm = bmesh.new()
    for o in objs:
        bm.from_object(o, dg)
        bmesh.ops.transform(bm, verts=bm.verts[-len(o.data.vertices):], matrix=Matrix.Identity(4))
    tree = BVHTree.FromBMesh(bm)
    bm.free()
    return tree


def paint_stroke(col, name, tree, pts_uv, width, mat, lift=0.0025, step=0.006, from_dir=Vector((0, 1, 0))):
    """Un tratto dipinto: un nastro piatto posato sulla superficie (trovata coi raggi da from_dir), lungo la spezzata
    (u, v) dell'icona, campionato fitto così segue le pieghe"""
    samples = []
    for i in range(len(pts_uv) - 1):
        a, b = Vector(pts_uv[i]), Vector(pts_uv[i + 1])
        n = max(2, int((b - a).length / step))
        for k in range(n + (1 if i == len(pts_uv) - 2 else 0)):
            samples.append(a.lerp(b, k / n))
    hits = []
    for q in samples:
        o = Vector((q.x, 0, -q.y)) - from_dir * 2
        h = tree.ray_cast(o, from_dir, 4)
        if h[0] is not None:
            nrm = h[1] if h[1].dot(from_dir) < 0 else -h[1]
            hits.append((h[0], nrm.normalized()))
    if len(hits) < 2:
        return None
    verts, faces = [], []
    for i, (p, nrm) in enumerate(hits):
        t = (hits[min(i + 1, len(hits) - 1)][0] - hits[max(i - 1, 0)][0]).normalized()
        side = nrm.cross(t).normalized() * (width / 2)
        verts += [tuple(p + nrm * lift + side), tuple(p + nrm * lift - side)]
    for i in range(len(hits) - 1):
        faces.append((2 * i, 2 * i + 1, 2 * i + 3, 2 * i + 2))
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    bm = bmesh.new()
    bm.from_mesh(me)
    # il davanti verso chi guarda
    for f in bm.faces:
        f.normal_update()
        if f.normal.dot(from_dir) > 0:
            f.normal_flip()
    return link(col, name, bm, mat)


def ribbon_on(col, name, surf_fn, pts_uv, width, mat, lift=0.003, step=0.004):
    """Un tratto dipinto su una superficie data come funzione (u, v) -> punto, senza raggi: il punto, la normale dalle
    differenze vicine (girata verso chi guarda, -y), il nastro largo width lungo la spezzata"""
    samples = []
    for i in range(len(pts_uv) - 1):
        a, b = Vector(pts_uv[i]), Vector(pts_uv[i + 1])
        n = max(2, int((b - a).length / step))
        for k in range(n + (1 if i == len(pts_uv) - 2 else 0)):
            samples.append(a.lerp(b, k / n))
    e = 0.002
    verts, faces = [], []
    for i, q in enumerate(samples):
        p = surf_fn(q.x, q.y)
        du = surf_fn(q.x + e, q.y) - surf_fn(q.x - e, q.y)
        dv = surf_fn(q.x, q.y + e) - surf_fn(q.x, q.y - e)
        nrm = du.cross(dv).normalized()
        if nrm.y > 0:
            nrm = -nrm
        t = (surf_fn(*samples[min(i + 1, len(samples) - 1)]) - surf_fn(*samples[max(i - 1, 0)])).normalized()
        side = nrm.cross(t).normalized() * (width / 2)
        verts += [tuple(p + nrm * lift + side), tuple(p + nrm * lift - side)]
    for i in range(len(samples) - 1):
        faces.append((2 * i, 2 * i + 1, 2 * i + 3, 2 * i + 2))
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    bm = bmesh.new()
    bm.from_mesh(me)
    for f in bm.faces:
        f.normal_update()
        if f.normal.y > 0:
            f.normal_flip()
    return link(col, name, bm, mat)


# ---------------------------------------------------------------- i modelli

def build_clessidra(col):
    """La clessidra: le due basi di legno tornito, tre colonnine, le ampolle di vetro con la sabbia dorata dentro (il cono
    che scende sopra, il mucchio sotto, il filo che cade)"""
    wood = material("legno", WOOD, gloss=0.2, rough=0.4)
    wood_d = material("legno_scuro", WOOD_DARK, gloss=0.15, rough=0.45)
    glass = material("vetro", (215, 235, 245), gloss=0.7, rough=0.08, rim=0.95, alpha=0.05)
    for zc, sgn in ((0.38, 1), (-0.38, -1)):  # le basi: un disco con il bordo tornito
        prof = [(0.0, -0.04), (0.27, -0.04), (0.29, -0.025), (0.29, 0.015), (0.26, 0.03), (0.24, 0.04), (0.0, 0.04)]
        o = lathe(col, f"base{sgn}", [(r, z * sgn) for r, z in prof][::sgn], wood, center=(0, 0, zc))
    for k in range(3):  # le colonnine tornite
        a = 2 * math.pi * k / 3 + math.pi / 2
        x, y = math.cos(a) * 0.23, math.sin(a) * 0.23
        prof = [(0.0, -0.34), (0.025, -0.34), (0.03, -0.3), (0.018, -0.24), (0.022, -0.12), (0.016, 0.0), (0.022, 0.12), (0.018, 0.24), (0.03, 0.3),
                (0.025, 0.34), (0.0, 0.34)]
        lathe(col, f"colonna{k}", prof, wood_d, seg=16, center=(x, y, 0))
    # le ampolle: due bulbi uniti dal collo stretto, un contenitore chiuso a parete sottile, vuoto (nel gioco ci scorre la
    # sabbia vera: il profilo interno va in assets/models/clessidra.profile)
    def radius(z):
        t = abs(z) / 0.34
        return max(0.022, 0.02 + 0.19 * math.sin(min(1.0, t * 1.08) * math.pi * 0.5) ** 0.9 * (1 - max(0.0, t - 0.88) * 3))
    outer = [(0.0, -0.34)] + [(radius(-0.34 + 0.68 * i / 40), -0.34 + 0.68 * i / 40) for i in range(1, 40)] + [(0.0, 0.34)]
    o = lathe(col, "ampolle", outer, glass, seg=48)
    wall = 0.008
    inner = [(max(0.0, r - wall), z) for r, z in outer]
    inner = [(0.0, -0.34 + wall)] + [(r, z) for r, z in inner[1:-1] if -0.34 + wall < z < 0.34 - wall] + [(0.0, 0.34 - wall)]
    o2 = lathe(col, "ampolle_dentro", inner, glass, seg=48)
    bm = bmesh.new()
    bm.from_mesh(o2.data)
    bmesh.ops.reverse_faces(bm, faces=bm.faces)  # la parete di dentro guarda verso l'interno
    bm.to_mesh(o2.data)
    bm.free()
    path = os.path.join(os.path.dirname(HERE), "..", "assets", "models", "clessidra.profile")
    with open(os.path.normpath(path), "w", encoding="utf-8", newline=chr(10)) as f:
        f.write("# Studify: l'interno delle ampolle della clessidra (tools/models/items.py): raggio e altezza, dal basso" + chr(10))
        for r, z in inner:
            f.write("%.4f %.4f" % (r, z) + chr(10))


def build_dado(col):
    """Il dado: bianco smaltato con gli spigoli arrotondati, i puntini incavati su tutte le facce (le opposte fanno 7);
    davanti la faccia dell'icona (1)"""
    white = material("bianco", (250, 248, 242), gloss=0.5, rough=0.2, rim=0.75)
    ink = material("inchiostro", INK, gloss=0.2, rough=0.4, rim=0.9)
    h = 0.32
    rounded_box(col, "cubo", (h, h, h), 0.085, white, segs=5)
    pips = {1: [(0, 0)], 2: [(-1, -1), (1, 1)], 3: [(-1, -1), (0, 0), (1, 1)], 4: [(-1, -1), (1, 1), (1, -1), (-1, 1)],
            5: [(-1, -1), (1, 1), (1, -1), (-1, 1), (0, 0)], 6: [(-1, -1), (1, 1), (1, -1), (-1, 1), (-1, 0), (1, 0)]}
    # le facce: davanti (-y) 1, dietro 6, sopra 2, sotto 5, destra 3, sinistra 4
    faces = {1: (Vector((0, -1, 0)), Vector((1, 0, 0)), Vector((0, 0, 1))), 6: (Vector((0, 1, 0)), Vector((-1, 0, 0)), Vector((0, 0, 1))),
             2: (Vector((0, 0, 1)), Vector((1, 0, 0)), Vector((0, 1, 0))), 5: (Vector((0, 0, -1)), Vector((1, 0, 0)), Vector((0, -1, 0))),
             3: (Vector((1, 0, 0)), Vector((0, 1, 0)), Vector((0, 0, 1))), 4: (Vector((-1, 0, 0)), Vector((0, -1, 0)), Vector((0, 0, 1)))}
    for n, (nrm, ax_u, ax_v) in faces.items():
        for k, (pu, pv) in enumerate(pips[n]):
            c = nrm * (h - 0.012) + ax_u * (pu * 0.18) + ax_v * (pv * 0.18)
            # l'incavo: una calotta scura appena dentro la faccia
            bm = bmesh.new()
            bmesh.ops.create_uvsphere(bm, u_segments=20, v_segments=10, radius=0.068)
            bmesh.ops.scale(bm, vec=(1, 1, 0.35), verts=bm.verts)
            rot = nrm.to_track_quat('Z', 'Y').to_matrix().to_4x4()
            bmesh.ops.transform(bm, verts=bm.verts, matrix=Matrix.Translation(c) @ rot)
            link(col, f"punto{n}_{k}", bm, ink)


def build_orologio(col):
    """L'orologio da taschino rotto: la cassa d'acciaio bombata, la corona e l'anello in cima, il quadrante di carta con le
    tacche delle ore, le lancette, il vetro bombato con le crepe rosse"""
    case = material("acciaio_scuro", STEEL_DARK, gloss=0.55, rough=0.22)
    bright = material("acciaio", STEEL, gloss=0.6, rough=0.2)
    paper = material("carta", PAPER, gloss=0.1, rough=0.5, rim=0.8)
    ink = material("inchiostro", INK, gloss=0.25, rough=0.35, rim=0.9)
    glass = material("vetro", (210, 230, 240), gloss=0.7, rough=0.08, rim=0.9, alpha=0.12)
    crack = material("crepa_vetro", (250, 252, 255), gloss=0.7, rough=0.12, rim=1.0)
    # la cassa: di profilo bombata, il bordo largo davanti
    prof = [(0.0, -0.09), (0.25, -0.085), (0.36, -0.06), (0.4, -0.02), (0.4, 0.03), (0.37, 0.05), (0.33, 0.05), (0.33, 0.02), (0.0, 0.02)]
    o = lathe(col, "cassa", prof, case, seg=64)
    o.data.transform(Matrix.Rotation(math.pi / 2, 4, 'X'))  # il davanti (z del profilo) verso -y, il fondo dietro
    # le ammaccature: qualche botta sulla cassa, che spinge dentro la superficie (morbida intorno)
    import random as _r
    rd = _r.Random(9)
    dents = []
    for _ in range(5):
        a = rd.uniform(0, 2 * math.pi)
        dents.append((Vector((math.cos(a) * 0.39, rd.uniform(-0.02, 0.06), math.sin(a) * 0.39)), rd.uniform(0.05, 0.08), rd.uniform(0.012, 0.02)))
    for _ in range(2):  # e sul fondo
        dents.append((Vector((rd.uniform(-0.2, 0.2), 0.085, rd.uniform(-0.2, 0.2))), rd.uniform(0.06, 0.09), 0.012))
    bmd = bmesh.new()
    bmd.from_mesh(o.data)
    bmesh.ops.subdivide_edges(bmd, edges=bmd.edges[:], cuts=1, use_grid_fill=True)
    bmd.normal_update()
    for v in bmd.verts:
        for c0, r, depth in dents:
            d = (v.co - c0).length
            if d < r:
                v.co -= v.normal * depth * (1 - (d / r) ** 2) ** 2
    bmd.to_mesh(o.data)
    bmd.free()
    for p in o.data.polygons:
        p.use_smooth = True
    disk(col, "quadrante", 0, 0, 0.33, paper, -0.035, 0.03, bevel=0.0)
    for k in range(12):  # le tacche delle ore
        a = 2 * math.pi * k / 12
        r0, r1 = (0.25, 0.3) if k % 3 else (0.22, 0.3)
        box_between(col, f"tacca{k}", P(math.cos(a) * r0, math.sin(a) * r0, -0.04), P(math.cos(a) * r1, math.sin(a) * r1, -0.04), 0.018 if k % 3 else 0.028, 0.006,
                    ink, bevel=0.002)
    box_between(col, "ore", P(0, 0, -0.046), P(0, -0.2, -0.046), 0.04, 0.008, ink, bevel=0.003)
    box_between(col, "minuti", P(0, 0, -0.054), P(0.16, 0.06, -0.054), 0.03, 0.008, ink, bevel=0.003)
    disk(col, "perno", 0, 0, 0.03, bright, -0.066, 0.02, bevel=0.006)
    # la corona e l'anello in cima
    cylinder_between(col, "collo", P(0, -0.39, 0), P(0, -0.46, 0), 0.04, bright, seg=20)
    cylinder_between(col, "corona", P(0, -0.46, 0), P(0, -0.52, 0), 0.055, case, seg=24)
    torus(col, "anello", P(0, -0.62, 0), (0, 1, 0), 0.08, 0.08, 0.018, bright)
    # il vetro bombato e incrinato: spaccato in schegge intorno al punto d'impatto (a spicchi e ad anelli), ogni scheggia
    # appena inclinata a modo suo, così la luce si rompe lungo le crepe; le crepe sono linee chiare sulla curva del vetro
    import random
    rng = random.Random(4)
    hit = Vector((-0.08, -0.02))  # il punto d'impatto (u, -v)
    spokes = sorted(rng.uniform(0, 2 * math.pi) for _ in range(9))
    rings = [0.07, 0.17]

    def shard(x, z):
        d = Vector((x, z)) - hit
        a = math.atan2(d.y, d.x) % (2 * math.pi)
        si = sum(1 for sp in spokes if sp < a) % len(spokes)
        ri = sum(1 for r in rings if d.length > r)
        return si * 3 + ri
    tilts = {}
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=96, v_segments=32, radius=1)
    for v in list(bm.verts):
        if v.co.y > 0.0:
            v.co.y = 0.0
    bmesh.ops.scale(bm, vec=(0.335, 0.06, 0.335), verts=bm.verts)
    bmesh.ops.translate(bm, vec=(0, -0.045, 0), verts=bm.verts)
    # le facce si staccano per scheggia: ogni scheggia ha i suoi vertici, spostati e inclinati di poco
    bm.verts.ensure_lookup_table()
    groups = {}
    for f in bm.faces:
        c = f.calc_center_median()
        groups.setdefault(shard(c.x, c.z), []).append([v.index for v in f.verts])
    coords = [v.co.copy() for v in bm.verts]
    bm.free()
    bm = bmesh.new()
    for sid, faces in groups.items():
        idx = sorted({i for f in faces for i in f})
        cen = sum((coords[i] for i in idx), Vector()) / len(idx)
        ax = Vector((rng.uniform(-1, 1), 0, rng.uniform(-1, 1))).normalized()
        R = Matrix.Rotation(rng.uniform(0.015, 0.05), 3, ax)
        dy = -rng.uniform(0, 0.002)
        nv = {i: bm.verts.new(cen + R @ (coords[i] - cen) + Vector((0, dy, 0))) for i in idx}
        for f in faces:
            try:
                bm.faces.new([nv[i] for i in f])
            except ValueError:
                pass
    me = bpy.data.meshes.new("vetro")
    bm.to_mesh(me)
    bm.free()
    ob = bpy.data.objects.new("vetro", me)
    col.objects.link(ob)
    me.materials.append(glass)
    for p in me.polygons:
        p.use_smooth = True
    # le crepe: dal punto d'impatto lungo gli spicchi, e gli archi degli anelli
    tree = surface_tree([ob])
    for k, a in enumerate(spokes):
        end = 0.36
        pts = [(hit.x + math.cos(a) * r, -(hit.y + math.sin(a) * r)) for r in [0.005 + end * i / 24 for i in range(25)]]
        pts = [p for p in pts if p[0] ** 2 + p[1] ** 2 < 0.325 ** 2]
        if len(pts) > 1:
            paint_stroke(col, f"crepa{k}", tree, pts, 0.011, crack, lift=0.003)
    for j, r in enumerate(rings):
        for k in range(len(spokes)):
            a0, a1 = spokes[k], spokes[(k + 1) % len(spokes)] + (2 * math.pi if k == len(spokes) - 1 else 0)
            if rng.random() < 0.35:
                continue  # non tutti gli archi
            pts = []
            for i in range(9):
                a = a0 + (a1 - a0) * i / 8
                rr = r * (1 + rng.uniform(-0.12, 0.12))
                pts.append((hit.x + math.cos(a) * rr, -(hit.y + math.sin(a) * rr)))
            pts = [p for p in pts if p[0] ** 2 + p[1] ** 2 < 0.325 ** 2]
            if len(pts) > 1:
                paint_stroke(col, f"arco{j}_{k}", tree, pts, 0.009, crack, lift=0.003)


def build_mappa(col):
    """La mappa: una pergamena piegata in tre (a fisarmonica), il sentiero tratteggiato e la X rossa dipinti sopra, i bordi
    un po' arricciati"""
    paper = material("carta", PAPER, gloss=0.08, rough=0.55, rim=0.75)
    paper_d = material("carta_ombra", (214, 200, 170), gloss=0.08, rough=0.55, rim=0.75)
    ink = material("inchiostro_seppia", WOOD_DARK, gloss=0.1, rough=0.5, rim=0.85)
    red = material("x_rossa", RED, gloss=0.2, rough=0.4, rim=0.85)
    # i tre pannelli, come nell'icona: i bordi in alto e in basso inclinati; le pieghe a fisarmonica in profondità. La
    # superficie davanti è una funzione (u, v) -> punto, la stessa per il foglio e per i segni dipinti sopra
    panels = [((-0.4, -0.3), (-0.13, -0.22), (-0.13, 0.34), (-0.4, 0.26), 0.0, -0.07, paper),
              ((-0.13, -0.22), (0.13, -0.3), (0.13, 0.26), (-0.13, 0.34), -0.07, 0.0, paper_d),
              ((0.13, -0.3), (0.4, -0.22), (0.4, 0.34), (0.13, 0.26), 0.0, -0.07, paper)]

    def panel_point(k, uu, vv):
        a, b, c, d, y0, y1, _ = panels[k]
        top = Vector(a).lerp(Vector(b), uu)
        bot = Vector(d).lerp(Vector(c), uu)
        q = top.lerp(bot, vv)
        curl = 0.0
        if k == 0:
            curl = 0.05 * (1 - uu) ** 3 * (abs(vv - 0.5) * 2) ** 2
        if k == 2:
            curl = 0.05 * uu ** 3 * (abs(vv - 0.5) * 2) ** 2
        return Vector((q.x, y0 + (y1 - y0) * uu - curl, -q.y))

    def surface(u, v):  # il punto del foglio davanti alle coordinate (u, v) dell'icona
        k = 0 if u < -0.13 else (1 if u < 0.13 else 2)
        a, b = panels[k][0], panels[k][1]
        uu = (u - a[0]) / (b[0] - a[0])
        top_v = a[1] + (b[1] - a[1]) * uu
        d, c = panels[k][3], panels[k][2]
        bot_v = d[1] + (c[1] - d[1]) * uu
        vv = (v - top_v) / (bot_v - top_v)
        return panel_point(k, uu, vv)
    N = 10
    for k in range(3):
        m = panels[k][6]
        verts, faces = [], []
        for j in range(N + 1):
            for i in range(N + 1):
                verts.append(tuple(panel_point(k, i / N, j / N)))
        for j in range(N):
            for i in range(N):
                a0 = j * (N + 1) + i
                faces.append((a0, a0 + 1, a0 + N + 2, a0 + N + 1))
        me = bpy.data.meshes.new(f"pannello{k}")
        me.from_pydata(verts, [], faces)
        o = bpy.data.objects.new(f"pannello{k}", me)
        col.objects.link(o)
        so = o.modifiers.new("s", 'SOLIDIFY')
        so.thickness = 0.012
        so.offset = 1
        bpy.context.view_layer.update()
        me2 = bpy.data.meshes.new_from_object(o.evaluated_get(bpy.context.evaluated_depsgraph_get()))
        o.modifiers.clear()
        o.data = me2
        me2.materials.append(m)
        for p in me2.polygons:
            p.use_smooth = True
    # i segni dipinti: nastri d'inchiostro sulla superficie del foglio, che seguono le pieghe
    for k in range(4):
        a = (-0.3 + 0.13 * k, 0.16 - 0.08 * k)
        b = (-0.24 + 0.13 * k, 0.12 - 0.08 * k)
        ribbon_on(col, f"tratto{k}", surface, [a, b], 0.035, ink)
    ribbon_on(col, "x0", surface, [(0.2, -0.16), (0.32, -0.04)], 0.05, red, lift=0.003)
    ribbon_on(col, "x1", surface, [(0.32, -0.16), (0.2, -0.04)], 0.05, red, lift=0.0036)


pk.BUILDERS.update({"clessidra": build_clessidra, "dado": build_dado, "orologio": build_orologio, "mappa": build_mappa})
