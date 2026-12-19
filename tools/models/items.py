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


def lathe(col, name, profile, mat, seg=48, axis_z=True, center=(0, 0, 0), caps=True):
    """Un solido di rivoluzione: il profilo (raggio, altezza) dal basso in alto, girato intorno all'asse verticale (caps:
    chiuso sopra e sotto; senza, un anello aperto come una fascia dipinta)"""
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
    if caps and profile[0][0] > 1e-5:
        faces.append(tuple(reversed([i * n for i in range(seg)])))
    if caps and profile[-1][0] > 1e-5:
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


def bend(objs, k):
    """Curva gli oggetti come uno scudo: i lati vanno indietro (y += k * x^2). I lati lunghi si dividono prima, così si
    curvano davvero invece di restare dritti tra due punti"""
    for o in objs:
        bm = bmesh.new()
        bm.from_mesh(o.data)
        # le facce grandi (le lastre hanno davanti e dietro un poligono solo, coi vertici solo sul bordo): triangolate e
        # divise finché nessun lato è più lungo di 4 cm, così anche l'interno si curva
        bmesh.ops.triangulate(bm, faces=bm.faces[:])
        for _ in range(8):
            long = [e for e in bm.edges if e.calc_length() > 0.04]
            if not long:
                break
            bmesh.ops.subdivide_edges(bm, edges=long, cuts=1, use_grid_fill=False)
            bmesh.ops.triangulate(bm, faces=bm.faces[:])
        bm.to_mesh(o.data)
        bm.free()
    for o in objs:
        for v in o.data.vertices:
            v.co.y += k * v.co.x ** 2
        o.data.update()


def build_scudo(col):
    """Lo scudo a mandorla, curvo: il bordo d'acciaio coi chiodi, il campo blu smaltato, la croce in rilievo; dietro le
    cinghie di cuoio e l'impugnatura"""
    steel = material("acciaio", STEEL, gloss=0.6, rough=0.2)
    blue = material("blu", (84, 150, 220), gloss=0.5, rough=0.2, rim=0.7)
    cross = material("bianco_croce", (236, 228, 206), gloss=0.4, rough=0.25, rim=0.8)
    leather = material("cuoio", (96, 58, 34), gloss=0.15, rough=0.45)
    steel_d = material("acciaio_scuro", STEEL_DARK, gloss=0.55, rough=0.22)
    outline = pk.union_outline([], [rounded_rect_outline(-0.32, -0.38, 0.64, 0.4, 0.2, 6), [(-0.32, 0.0), (0, 0.42), (0.32, 0.0)]], (0, 0), n=300)
    inner = pk.union_outline([], [rounded_rect_outline(-0.24, -0.3, 0.48, 0.3, 0.15, 6), [(-0.24, -0.02), (0, 0.3), (0.24, -0.02)]], (0, 0), n=300)
    parts = [slab(col, "corpo", outline, steel, 0.06, -0.03, bevel=0.015, segs=3),
             slab(col, "campo", inner, blue, 0.02, -0.045, bevel=0.006),
             slab(col, "croce_v", rounded_rect_outline(-0.04, -0.26, 0.08, 0.44, 0.2), cross, 0.02, -0.06, bevel=0.005),
             slab(col, "croce_o", rounded_rect_outline(-0.18, -0.12, 0.36, 0.08, 0.2), cross, 0.02, -0.06, bevel=0.005)]
    # i chiodi lungo il bordo
    for k, (u, v) in enumerate([(-0.28, -0.34), (0.28, -0.34), (0.0, -0.345), (-0.29, -0.15), (0.29, -0.15), (-0.27, 0.02), (0.27, 0.02),
                                (-0.15, 0.2), (0.15, 0.2), (0.0, 0.37)]):
        parts.append(rivet(col, f"chiodo{k}", P(u, v, -0.032), (0, -1, 0), 0.026, steel_d))
    # dietro: due cinghie di cuoio e l'impugnatura
    for k, v in enumerate((-0.18, 0.02)):
        parts.append(box_between(col, f"cinghia{k}", P(-0.2, v, 0.039), P(0.2, v, 0.039), 0.06, 0.018, leather, bevel=0.004))
    pts = [tuple(P(u, -0.08, 0.045 + 0.08 * math.sin(math.pi * (u + 0.1) / 0.2))) for u in [-0.1 + 0.2 * i / 12 for i in range(13)]]
    parts.append(tube_path(col, "impugnatura", pts, 0.022, leather))
    bend(parts, 0.9)


def build_salvadanaio(col):
    """Il salvadanaio: un maialino di ceramica lucida, dritto e simmetrico, che guarda chi lo guarda; il muso con le narici,
    gli occhi, le orecchie, le quattro zampe, la codina dietro, la fessura sul dorso con una moneta mezza dentro"""
    pink = material("rosa", (240, 150, 170), gloss=0.55, rough=0.18, rim=0.7)
    snout_m = material("rosa_muso", (250, 180, 196), gloss=0.55, rough=0.18, rim=0.75)
    ink = material("inchiostro", INK, gloss=0.4, rough=0.2, rim=0.9)
    C = Vector((0, 0.08, 0.0))
    RX, RY, RZ = 0.27, 0.36, 0.26
    sphere(col, "corpo", C, 1.0, pink, scale=(RX, RY, RZ), seg=(48, 24))

    def front_y(x, z):  # il davanti del corpo, a (x, z)
        q = 1 - (x / RX) ** 2 - ((z - C.z) / RZ) ** 2
        return C.y - RY * math.sqrt(max(q, 0.0))
    # il muso: un cilindro tondo al centro davanti, con le narici
    o = pk.disk(col, "muso", 0.0, 0.0, 0.11, snout_m, -0.07, 0.1, bevel=0.035)
    o.data.transform(Matrix.Translation((0, front_y(0, 0.0) + 0.045, -0.0)))
    for sx in (-1, 1):
        sphere(col, f"narice{sx}", Vector((sx * 0.035, front_y(0, 0) - 0.03, 0.0)), 0.024, ink, scale=(1, 0.6, 1.3))
        sphere(col, f"occhio{sx}", Vector((sx * 0.1, front_y(0.1, 0.1) - 0.004, 0.1)), 0.03, ink)
        # le orecchie: triangoli gonfi in alto, un po' piegati in avanti
        ear = pk.pillow(col, f"orecchio{sx}", [(sx * 0.07, -0.2), (sx * 0.22, -0.17), (sx * 0.19, -0.36)], pink, thickness=0.025, falloff=0.03, spacing=0.008)
        for v in ear.data.vertices:
            v.co.y += -0.05 - 0.06 * max(0.0, (v.co.z - 0.2) / 0.16)
        ear.data.update()
        # le zampe
        for y in (-0.1, 0.24):
            lathe(col, f"zampa{sx}{y}", [(0.0, -0.33), (0.05, -0.33), (0.058, -0.31), (0.06, -0.24), (0.06, -0.15), (0.0, -0.15)], pink, seg=24,
                  center=(sx * 0.15, y, 0))
    # la codina a ricciolo, dietro al centro
    pts = []
    for i in range(30):
        t = i / 29
        a = t * 3.6 * math.pi
        r = 0.045 * (1 - 0.5 * t)
        pts.append((r * math.sin(a), C.y + RY - 0.01 + 0.04 * t + r * 0.3 * math.cos(a), 0.06 + t * 0.05 + r * math.cos(a)))
    tube_path(col, "coda", pts, 0.013, pink)
    # la fessura sul dorso, di traverso, e la moneta mezza dentro (di fronte a chi guarda)
    rounded_box(col, "fessura", (0.1, 0.02, 0.012), 0.008, ink, segs=2, center=(0, 0.1, C.z + RZ - 0.008))
    coins = pk.coin_mats()
    tmp = bpy.data.collections.new("tmp")
    bpy.context.scene.collection.children.link(tmp)
    pk.coin_at(tmp, "moneta", 0, 0, 0.09, 0, coins)
    for ob in list(tmp.objects):
        ob.location = (0, 0.1, C.z + RZ + 0.03)
        tmp.objects.unlink(ob)
        col.objects.link(ob)
    bpy.data.collections.remove(tmp)


def card(col, w, h, rnd, plastic, stripe_mat, hole=None):
    """Una tessera di plastica con gli angoli arrotondati (centrata), il foro passante, la banda magnetica dietro"""
    out = rounded_rect_outline(-w / 2, -h / 2, w, h, rnd)
    bm = bmesh.new()
    vs = [bm.verts.new((u, -0.02, -v)) for u, v in out]
    f = bm.faces.new(vs)
    if hole:
        hv = [bm.verts.new((hole[0] + math.cos(a) * hole[2], -0.02, -(hole[1] + math.sin(a) * hole[2]))) for a in [2 * math.pi * k / 24 for k in range(24)]]
    me = bpy.data.meshes.new("tessera")
    # col foro: la sagoma meno il cerchio, triangolata
    from mathutils.geometry import delaunay_2d_cdt
    pts = [(u, v) for u, v in out]
    loops = [list(range(len(out)))]
    if hole:
        start = len(pts)
        pts += [(hole[0] + math.cos(a) * hole[2], hole[1] + math.sin(a) * hole[2]) for a in [2 * math.pi * k / 24 for k in range(24)]]
        loops.append(list(range(start, start + 24)))
    bm.free()
    vco, _, faces, _, _, _ = delaunay_2d_cdt(pts, [], loops, 2, 1e-6)
    bm = bmesh.new()
    vv = [bm.verts.new((c[0], -0.02, -c[1])) for c in vco]
    for fc in faces:
        try:
            bm.faces.new([vv[i] for i in fc])
        except ValueError:
            pass
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    ext = bmesh.ops.extrude_face_region(bm, geom=bm.faces[:])
    bmesh.ops.translate(bm, vec=(0, 0.04, 0), verts=[e for e in ext['geom'] if isinstance(e, bmesh.types.BMVert)])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    rim = [e for e in bm.edges if len(e.link_faces) == 2 and abs(e.link_faces[0].normal.y - e.link_faces[1].normal.y) > 0.5]
    bmesh.ops.bevel(bm, geom=rim, offset=0.008, segments=3, affect='EDGES', clamp_overlap=True)
    o = link(col, "tessera", bm, plastic)
    for p in o.data.polygons:
        p.use_smooth = abs(p.normal.y) < 0.95
    # il contorno nero, come la bomba: un guscio appena più grande, girato al contrario, che si vede solo sul bordo (segue
    # anche il foro, che resta passante)
    outline = bpy.data.materials.get("contorno") or material("contorno", INK, gloss=0.0, rough=0.5, rim=1.0)
    outline.use_backface_culling = True
    shell = o.data.copy()
    shell.name = "contorno"
    bmc = bmesh.new()
    bmc.from_mesh(shell)
    bmc.normal_update()
    for v in bmc.verts:
        v.co += v.normal * 0.014
    bmesh.ops.reverse_faces(bmc, faces=bmc.faces)
    bmc.to_mesh(shell)
    bmc.free()
    shell.materials.clear()
    shell.materials.append(outline)
    so = bpy.data.objects.new("contorno", shell)
    col.objects.link(so)
    # dietro: la banda magnetica e lo spazio per la firma
    slab(col, "banda", [(-w / 2, -h / 2 + 0.08), (w / 2, -h / 2 + 0.08), (w / 2, -h / 2 + 0.17), (-w / 2, -h / 2 + 0.17)], stripe_mat, 0.004, 0.02, bevel=0.0)
    return o


def build_sconto(col):
    """La tessera sconto: plastica verde, il foro passante, il % in rilievo; dietro la banda e la firma"""
    green = material("plastica_verde", (96, 196, 112), gloss=0.45, rough=0.2, rim=0.7)
    ink = material("inchiostro", INK, gloss=0.3, rough=0.3, rim=0.9)
    paper = material("carta", PAPER, gloss=0.1, rough=0.5, rim=0.8)
    card(col, 0.72, 0.52, 0.2, green, ink, hole=(-0.26, -0.16, 0.045))
    pk.glyph(col, "percento", "%", (-0.139, 0.137, -0.123, 0.135), ink, -0.036, 0.02)
    slab(col, "firma", [(-0.3, 0.02), (0.1, 0.02), (0.1, 0.1), (-0.3, 0.1)], paper, 0.003, 0.02, bevel=0.0)
    for k in range(3):  # una firma a ghirigoro
        pts = [(-0.27 + 0.33 * i / 20, 0.07 + 0.015 * math.sin(i * 1.3 + k) - 0.006 * k) for i in range(21)]
        tube_path(col, f"firma{k}", [tuple(P(u, v, 0.0245)) for u, v in pts], 0.0035, ink, seg=6)


def build_bar(col):
    """Il bar: una tazza di caffè di ceramica bianca, vuota (nel gioco ci sarà il liquido vero, col suo vapore: il profilo
    interno va in assets/models/tazza.profile), sul piattino col cucchiaino; il manico a destra come nell'icona"""
    white = material("bianco", (250, 248, 242), gloss=0.55, rough=0.15, rim=0.8)
    steel = material("acciaio", STEEL, gloss=0.6, rough=0.2)
    # la tazza: il profilo dall'esterno (il fondo stretto, la pancia, il bordo arrotondato) e dentro, per essere cava
    outer = [(0.0, -0.16), (0.1, -0.16), (0.13, -0.13), (0.16, -0.05), (0.19, 0.06), (0.205, 0.14)]
    inner = [(0.19, 0.145), (0.175, 0.06), (0.145, -0.05), (0.11, -0.12), (0.0, -0.125)]
    lathe(col, "tazza", outer + [(0.2, 0.152)] + inner, white, seg=64)
    path = os.path.normpath(os.path.join(os.path.dirname(HERE), "..", "assets", "models", "tazza.profile"))
    with open(path, "w", encoding="utf-8", newline=chr(10)) as f:
        f.write("# Studify: l'interno della tazza del bar (tools/models/items.py): raggio e altezza, dal basso" + chr(10))
        for r, z in reversed(inner):
            f.write("%.4f %.4f" % (r, z) + chr(10))
    # il manico: un orecchio a destra, dal bordo alla pancia
    def r_out(z):  # il raggio esterno della tazza a quell'altezza
        for (r0, z0), (r1, z1) in zip(outer, outer[1:]):
            if z0 <= z <= z1:
                return r0 + (r1 - r0) * (z - z0) / max(z1 - z0, 1e-6)
        return outer[-1][0]
    pts = []
    z_top, z_bot = 0.08, -0.06
    for i in range(25):
        t = math.pi * i / 24
        z = z_top + (z_bot - z_top) * (1 - math.cos(t)) / 2 - 0.02 * math.sin(t)
        pts.append((r_out(z) - 0.012 + 0.11 * math.sin(t), 0, z))
    tube_path(col, "manico", pts, 0.025, white)
    # il logo davanti: una parodia, LAVACAZZA, stampata sulla ceramica e incurvata intorno alla tazza
    blue = material("blu_logo", (34, 52, 118), gloss=0.5, rough=0.2, rim=0.85)
    g = pk.glyph(col, "logo", "LAVACAZZA", (-0.15, 0.15, -0.075, -0.025), blue, -0.3, 0.004)
    ys = [v.co.y for v in g.data.vertices]
    yf, yb = min(ys), max(ys)
    for v in g.data.vertices:
        x, y, z = v.co
        r = r_out(z) + 0.0015 + (yb - y)  # la faccia davanti delle lettere sporge di 4 mm
        a = x / (r_out(z) + 0.002)
        v.co = Vector((math.sin(a) * r, -math.cos(a) * r, z))
    g.data.update()
    # il piattino col bordo rialzato e il cucchiaino
    lathe(col, "piattino", [(0.0, -0.2), (0.14, -0.2), (0.3, -0.175), (0.34, -0.15), (0.335, -0.14), (0.29, -0.16), (0.14, -0.175), (0.0, -0.175)], white, seg=64)
    pts = [(-0.03, -0.22, -0.165), (0.1, -0.24, -0.155), (0.2, -0.26, -0.148)]
    tube_path(col, "cucchiaino_manico", pts, 0.008, steel, seg=8)
    sphere(col, "cucchiaino", Vector((-0.07, -0.21, -0.166)), 0.04, steel, scale=(1.3, 0.9, 0.25))


def sweep(col, name, pts, half_w, half_d, mat, round_=0.3, rseg=4):
    """Una sbarra a sezione rettangolare arrotondata (half_w nel piano della curva, half_d in profondità y) lungo la
    spezzata, con la sezione che scorre senza girare; chiusa ai due capi"""
    prof = rounded_rect_outline(-half_w, -half_d, 2 * half_w, 2 * half_d, round_, rseg)
    verts, faces = [], []
    n = len(pts)
    m = len(prof)
    for i, c in enumerate(pts):
        c = Vector(c)
        t = (Vector(pts[min(i + 1, n - 1)]) - Vector(pts[max(i - 1, 0)])).normalized()
        e2 = Vector((0, 1, 0))
        e1 = e2.cross(t).normalized()
        for a, b in prof:
            verts.append(tuple(c + e1 * a + e2 * b))
    for i in range(n - 1):
        for j in range(m):
            faces.append((i * m + j, i * m + (j + 1) % m, (i + 1) * m + (j + 1) % m, (i + 1) * m + j))
    faces.append(tuple(reversed(range(m))))
    faces.append(tuple(range((n - 1) * m, n * m)))
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    bm = bmesh.new()
    bm.from_mesh(me)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    o = link(col, name, bm, mat)
    return o


def build_espresso(col):
    """Il tè (l'item del doppio espresso): una tazza dritta di ceramica, vuota (nel gioco il tè vero col suo vapore:
    assets/models/espresso.profile), il filo della bustina con l'etichetta, sul piattino col cucchiaino e una fetta di limone"""
    white = material("bianco", (250, 248, 242), gloss=0.55, rough=0.15, rim=0.8)
    steel = material("acciaio", STEEL, gloss=0.6, rough=0.2)
    paper = material("carta", PAPER, gloss=0.1, rough=0.5, rim=0.8)
    red = material("rosso_bustina", RED, gloss=0.2, rough=0.4, rim=0.85)
    # una tazza dritta e alta come nell'icona (non la tazza bombata del bar), le pareti spesse
    outer = [(0.0, -0.2), (0.13, -0.2), (0.15, -0.185), (0.155, -0.15), (0.155, 0.1), (0.153, 0.12)]
    inner = [(0.135, 0.125), (0.135, 0.0), (0.133, -0.12), (0.12, -0.155), (0.0, -0.16)]
    lathe(col, "tazzina", outer + [(0.145, 0.13)] + inner, white, seg=64)
    path = os.path.normpath(os.path.join(os.path.dirname(HERE), "..", "assets", "models", "espresso.profile"))
    with open(path, "w", encoding="utf-8", newline=chr(10)) as f:
        f.write("# Studify: l'interno della tazzina del doppio espresso (tools/models/items.py): raggio e altezza, dal basso" + chr(10))
        for r, z in reversed(inner):
            f.write("%.4f %.4f" % (r, z) + chr(10))

    def r_out(z):
        for (r0, z0), (r1, z1) in zip(outer, outer[1:]):
            if z0 <= z <= z1:
                return r0 + (r1 - r0) * (z - z0) / max(z1 - z0, 1e-6)
        return outer[-1][0]
    pts = []
    for i in range(25):  # il manico ad anello, grande come nell'icona
        t = math.pi * i / 24
        z = 0.07 + (-0.11 - 0.07) * (1 - math.cos(t)) / 2
        pts.append((r_out(z) - 0.01 + 0.12 * math.sin(t), 0, z))
    tube_path(col, "manico", pts, 0.026, white)
    lathe(col, "piattino", [(0.0, -0.24), (0.1, -0.24), (0.24, -0.22), (0.27, -0.2), (0.265, -0.19), (0.23, -0.205), (0.1, -0.215), (0.0, -0.215)], white, seg=64)
    tube_path(col, "cucchiaino_manico", [(-0.02, -0.17, -0.205), (0.08, -0.19, -0.196), (0.17, -0.21, -0.19)], 0.007, steel, seg=8)
    sphere(col, "cucchiaino", Vector((-0.06, -0.16, -0.206)), 0.032, steel, scale=(1.3, 0.9, 0.25))
    # il tè: il filo della bustina che esce dalla tazza e scende fuori, con l'etichetta di carta (una foglia stampata)
    thread = material("filo", (236, 232, 220), gloss=0.05, rough=0.6, rim=0.9)
    tag_m = material("etichetta", (236, 224, 196), gloss=0.1, rough=0.5, rim=0.8)
    leaf = material("foglia", (80, 150, 70), gloss=0.2, rough=0.4, rim=0.85)
    rim_pt = Vector((-0.06, -0.135, 0.128))
    pts = [(-0.04, -0.06, -0.05), (-0.055, -0.11, 0.06), tuple(rim_pt), (-0.065, -0.162, 0.115), (-0.07, -0.168, 0.06), (-0.072, -0.17, 0.02)]
    tube_path(col, "filo", pts, 0.0035, thread, seg=6)
    o = rounded_box(col, "etichetta", (0.035, 0.003, 0.045), 0.004, tag_m, segs=2, center=(-0.072, -0.172, -0.025))
    # la foglia stampata: una mandorla a punta, inclinata, con la nervatura chiara
    pts = []
    for k in range(32):
        t = 2 * math.pi * k / 32
        x, y = math.cos(t) * 0.022, math.sin(t) * 0.012 * (1 - 0.35 * math.cos(t))
        a = 0.6
        pts.append((-0.072 + x * math.cos(a) - y * math.sin(a), 0.025 - (x * math.sin(a) + y * math.cos(a))))
    slab(col, "foglia_stampa", pts, leaf, 0.002, -0.1765, bevel=0.0)
    box_between(col, "nervatura", P(-0.072 - 0.016 * math.cos(0.6), 0.025 + 0.016 * math.sin(0.6), -0.177),
                P(-0.072 + 0.016 * math.cos(0.6), 0.025 - 0.016 * math.sin(0.6), -0.177), 0.002, 0.001, tag_m, bevel=0.0)
    # la fetta di limone sul piattino
    lemon = material("limone_buccia", (240, 210, 60), gloss=0.3, rough=0.3, rim=0.7)
    pulp = material("limone_polpa", (250, 236, 150), gloss=0.35, rough=0.25, rim=0.8)
    o = pk.disk(col, "limone", 0, 0, 0.07, lemon, -0.01, 0.02, bevel=0.004)
    o.data.transform(Matrix.Translation((0.17, 0.1, -0.205)) @ Matrix.Rotation(math.pi / 2, 4, 'X'))
    o = pk.disk(col, "limone_polpa", 0, 0, 0.062, pulp, -0.011, 0.022, bevel=0.002)
    o.data.transform(Matrix.Translation((0.17, 0.1, -0.204)) @ Matrix.Rotation(math.pi / 2, 4, 'X'))
    for k in range(8):  # gli spicchi
        a = 2 * math.pi * k / 8
        box_between(col, f"spicchio{k}", Vector((0.17, 0.1, -0.191)), Vector((0.17 + math.cos(a) * 0.058, 0.1 + math.sin(a) * 0.058, -0.191)), 0.004, 0.002,
                    lemon, bevel=0.0005)


def build_amaca(col):
    """L'amaca: due pali di legno sulle loro basi, il telo a strisce arancio e oro che si incurva (e si alza sui lati), le
    corde dal telo ai pali"""
    wood = material("legno", WOOD, gloss=0.15, rough=0.45)
    wood_d = material("legno_scuro", WOOD_DARK, gloss=0.12, rough=0.5)
    orange = material("tela_arancio", (236, 140, 50), gloss=0.1, rough=0.55, rim=0.7)
    gold = material("tela_oro", GOLD, gloss=0.1, rough=0.55, rim=0.7)
    rope = material("corda", (226, 210, 176), gloss=0.12, rough=0.5, rim=0.6)
    for sx in (-1, 1):
        x = sx * 0.385
        lathe(col, f"palo{sx}", [(0.0, -0.4), (0.04, -0.4), (0.042, -0.3), (0.038, 0.0), (0.036, 0.34), (0.03, 0.38), (0.0, 0.39)], wood, seg=16, center=(x, 0, 0))
        lathe(col, f"base{sx}", [(0.0, -0.42), (0.09, -0.42), (0.1, -0.4), (0.08, -0.38), (0.0, -0.38)], wood_d, seg=24, center=(x, 0, 0))
    # il telo: dal centro curvo in giù (come nell'icona), largo in profondità, i lati che si alzano; 9 strisce
    NX, NY = 9 * 6, 12

    def sag(u):
        return -0.2 + 0.36 * (1 - (u / 0.36) ** 2)  # v dell'icona (giù positivo)
    for k in range(9):
        verts, faces = [], []
        for i in range(7):
            u = -0.36 + 0.08 * k + 0.08 * i / 6
            for j in range(NY + 1):
                w = -0.16 + 0.32 * j / NY
                lift = 0.09 * (w / 0.16) ** 2 * max(0.0, 1 - (u / 0.36) ** 2) ** 0.5
                verts.append((u, w, -sag(u) + lift))
        for i in range(6):
            for j in range(NY):
                a0 = i * (NY + 1) + j
                faces.append((a0, a0 + NY + 1, a0 + NY + 2, a0 + 1))
        me = bpy.data.meshes.new(f"striscia{k}")
        me.from_pydata(verts, [], faces)
        o = bpy.data.objects.new(f"striscia{k}", me)
        col.objects.link(o)
        so = o.modifiers.new("s", 'SOLIDIFY')
        so.thickness = 0.012
        so.offset = 0
        bpy.context.view_layer.update()
        me2 = bpy.data.meshes.new_from_object(o.evaluated_get(bpy.context.evaluated_depsgraph_get()))
        o.modifiers.clear()
        o.data = me2
        me2.materials.append(orange if k % 2 else gold)
        for p in me2.polygons:
            p.use_smooth = True
    # le corde: dai capi del telo (a ventaglio) al palo, poco sotto la cima
    for sx in (-1, 1):
        u = sx * 0.36
        top = Vector((sx * 0.37, 0, 0.3))
        for j in range(5):
            w = -0.15 + 0.3 * j / 4
            a = Vector((u, w, -sag(u) + 0.09 * (w / 0.16) ** 2 * 0.0))
            mid = a.lerp(top, 0.5) + Vector((0, 0, -0.02))
            tube_path(col, f"corda{sx}{j}", [tuple(a), tuple(mid), tuple(top)], 0.006, rope, seg=6)
        torus(col, f"nodo{sx}", top, (0, 0, 1), 0.045, 0.045, 0.012, rope)


def build_calamita(col):
    """La calamita a ferro di cavallo: rossa, a sezione squadrata arrotondata, i poli d'acciaio con N e S incise"""
    red = material("rosso", (208, 52, 52), gloss=0.5, rough=0.2, rim=0.7)
    steel = material("acciaio", (220, 224, 230), gloss=0.6, rough=0.18)
    ink = material("inchiostro", INK, gloss=0.2, rough=0.4, rim=0.9)
    # il percorso: la gamba sinistra in su, l'arco sotto (verso il basso dell'icona), la gamba destra
    r = 0.26
    pts = []
    for i in range(10):
        pts.append((-r, 0, 0.3 - (0.3 - 0.02) * i / 9))
    for i in range(1, 32):
        a = math.pi + math.pi * i / 32
        pts.append((math.cos(a) * r, 0, -0.02 + math.sin(a) * r))
    for i in range(10):
        pts.append((r, 0, -0.02 + (0.3 + 0.02) * i / 9))
    sweep(col, "ferro", pts, 0.1, 0.1, red, round_=0.35)
    for sx, letter in ((-1, "N"), (1, "S")):
        o = rounded_box(col, f"polo{sx}", (0.1, 0.1, 0.06), 0.02, steel, segs=3, center=(sx * r, 0, 0.34))
        g = pk.glyph(col, f"lettera{sx}", letter, (sx * r - 0.04, sx * r + 0.04, -0.37, -0.31), ink, -0.106, 0.008)


def build_pane(col):
    """La pagnotta: la crosta dorata (più scura sotto), tre tagli che si aprono sulla mollica chiara, la farina sopra"""
    import random
    crust = material("crosta", (206, 150, 84), gloss=0.25, rough=0.35, rim=0.65)
    crust_d = material("crosta_scura", (150, 96, 50), gloss=0.2, rough=0.4, rim=0.6)
    crumb = material("mollica", (240, 214, 166), gloss=0.05, rough=0.6, rim=0.8)
    flour = material("farina", (246, 240, 228), gloss=0.0, rough=0.7, rim=0.95)
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=96, v_segments=48, radius=1)
    cuts = [((k * 0.16 - 0.04, 0.0), (k * 0.16 + 0.04, 0.0)) for k in (-1, 0, 1)]  # x da a b (in alto)
    rng = random.Random(3)
    for v in bm.verts:
        x, y, z = v.co
        z = z if z > 0 else z * 0.55  # il fondo schiacciato
        v.co = Vector((x * 0.4, y * 0.28, z * 0.24 + 0.02))
    # i tagli: solchi obliqui sulla cima; la superficie si abbassa e si apre
    bm.normal_update()
    in_cut = set()
    for v in bm.verts:
        if v.co.z < 0.08:
            continue
        for k in (-1, 0, 1):
            # la linea del taglio: obliqua, da (x0, y -0.18) a (x1, y 0.18)
            x0, x1 = k * 0.16 - 0.04, k * 0.16 + 0.05
            t = (v.co.y + 0.2) / 0.4
            if not 0 <= t <= 1:
                continue
            xc = x0 + (x1 - x0) * t
            d = abs(v.co.x - xc)
            if d < 0.035:
                depth = 0.03 * (1 - d / 0.035) ** 1.5 * math.sin(math.pi * t) ** 0.5
                v.co.z -= depth
                if d < 0.022:
                    in_cut.add(v.index)
    bm.verts.ensure_lookup_table()
    me = bpy.data.meshes.new("pagnotta")
    bm.to_mesh(me)
    bm.free()
    for m in (crust, crust_d, crumb):
        me.materials.append(m)
    for p in me.polygons:
        p.use_smooth = True
        c = p.center
        if sum(1 for i in p.vertices if i in in_cut) >= 3:
            p.material_index = 2
        elif c.z < -0.02:
            p.material_index = 1
    o = bpy.data.objects.new("pagnotta", me)
    col.objects.link(o)
    # la farina: puntini bianchi sulla cima
    from mathutils.bvhtree import BVHTree
    tree = surface_tree([o])
    for k in range(70):
        x, y = rng.uniform(-0.3, 0.3), rng.uniform(-0.18, 0.18)
        if (x / 0.36) ** 2 + (y / 0.24) ** 2 > 1:
            continue
        hit = tree.ray_cast(Vector((x, y, 1)), Vector((0, 0, -1)), 2)
        if hit[0] is None:
            continue
        sphere(col, f"farina{k}", hit[0] + hit[1] * 0.002, rng.uniform(0.006, 0.012), flour, scale=(1, 1, 0.3), seg=(8, 4))


def build_zaino(col):
    """Lo zaino di stoffa verde imbottita: il corpo gonfio, l'anello in cima, la cerniera col tiretto, due tasche con la
    patta e la fibbia; dietro gli spallacci imbottiti"""
    green = material("stoffa_verde", (70, 110, 70), gloss=0.1, rough=0.55, rim=0.6)
    green_d = material("stoffa_verde_scura", (56, 90, 56), gloss=0.1, rough=0.55, rim=0.6)
    strap = material("cinghia_verde", (50, 80, 50), gloss=0.12, rough=0.5, rim=0.6)
    metal = material("acciaio", STEEL, gloss=0.6, rough=0.2)
    zip_m = material("cerniera", (36, 40, 36), gloss=0.3, rough=0.3, rim=0.85)
    body = pk.pillow(col, "corpo", rounded_rect_outline(-0.3, -0.3, 0.6, 0.7, 0.3, 8), green, thickness=0.2, falloff=0.16, spacing=0.012)
    tree = surface_tree([body])

    def on_front(u, v, lift=0.0):
        h = tree.ray_cast(Vector((u, -1, -v)), Vector((0, 1, 0)), 2)
        return (h[0] if h[0] is not None else Vector((u, -0.2, -v))) + Vector((0, -lift, 0))
    # le tasche: cuscinetti davanti, con la patta e la fibbia
    for k, u0 in enumerate((-0.22, 0.02)):
        pocket = pk.pillow(col, f"tasca{k}", rounded_rect_outline(u0, 0.06, 0.2, 0.22, 0.2, 6), green_d, thickness=0.05, falloff=0.05, spacing=0.01)
        for v in pocket.data.vertices:
            base = on_front(v.co.x, -v.co.z)
            v.co.y = base.y + v.co.y * 1.0 - 0.02 if v.co.y < 0 else base.y + 0.01
        pocket.data.update()
        flap = slab(col, f"patta{k}", rounded_rect_outline(u0 - 0.005, 0.05, 0.21, 0.08, 0.35, 6), green_d, 0.02, 0, bevel=0.006)
        for v in flap.data.vertices:
            v.co.y += on_front(v.co.x, -v.co.z).y - 0.055
        flap.data.update()
        fb = on_front(u0 + 0.1, 0.115, 0.08)
        rounded_box(col, f"fibbia{k}", (0.025, 0.008, 0.018), 0.004, metal, segs=2, center=tuple(fb))
    # la cerniera: una riga scura sul corpo, col tiretto
    tube_path(col, "cerniera", [tuple(on_front(-0.28 + 0.56 * i / 30, -0.08, 0.004)) for i in range(31)], 0.008, zip_m, seg=6)
    tp = on_front(0.18, -0.08, 0.012)
    rounded_box(col, "tiretto", (0.012, 0.004, 0.03), 0.003, metal, segs=2, center=(tp.x, tp.y, tp.z - 0.03))
    # l'anello in cima
    tube_path(col, "anello", [(math.cos(math.pi * i / 20) * 0.1, 0, 0.28 + math.sin(math.pi * i / 20) * 0.09) for i in range(21)], 0.024, strap)
    # dietro: gli spallacci, dal bordo alto al basso, imbottiti
    for sx in (-1, 1):
        pts = []
        for i in range(21):
            t = i / 20
            u = sx * (0.12 + 0.06 * math.sin(t * math.pi))
            v = -0.28 + 0.62 * t
            h = tree.ray_cast(Vector((u, 1, -v)), Vector((0, -1, 0)), 2)
            back = h[0].y if h[0] is not None else 0.1
            pts.append((u, back + 0.03 + 0.04 * math.sin(t * math.pi), -v))
        sweep(col, f"spallaccio{sx}", pts, 0.035, 0.018, strap, round_=0.5)


def build_bussola(col):
    """La bussola da tasca d'ottone: la cassa con l'anello, il quadrante di carta con le tacche e N E S O, l'ago a rombo
    (rosso il nord), il perno, il vetro"""
    brass = material("oro_ottone", (190, 140, 70), gloss=0.55, rough=0.22, rim=0.6)
    brass_d = material("oro_ottone_scuro", (150, 110, 60), gloss=0.5, rough=0.25, rim=0.6)
    paper = material("carta", PAPER, gloss=0.1, rough=0.5, rim=0.8)
    ink = material("inchiostro", INK, gloss=0.25, rough=0.35, rim=0.9)
    red = material("rosso", RED, gloss=0.5, rough=0.2, rim=0.8)
    glass = material("vetro", (215, 235, 245), gloss=0.7, rough=0.08, rim=0.95, alpha=0.05)
    prof = [(0.0, -0.07), (0.3, -0.065), (0.38, -0.045), (0.4, -0.01), (0.4, 0.03), (0.37, 0.05), (0.33, 0.05), (0.33, 0.02), (0.0, 0.02)]
    o = lathe(col, "cassa", prof, brass_d, seg=72)
    o.data.transform(Matrix.Rotation(math.pi / 2, 4, 'X'))
    torus(col, "cornice", P(0, 0, -0.05), (0, 1, 0), 0.365, 0.365, 0.02, brass)
    disk(col, "quadrante", 0, 0, 0.33, paper, -0.03, 0.025, bevel=0.0)
    for k in range(32):
        a = 2 * math.pi * k / 32
        r0 = 0.27 if k % 8 else 0.24
        box_between(col, f"tacca{k}", P(math.sin(a) * r0, -math.cos(a) * r0, -0.032), P(math.sin(a) * 0.3, -math.cos(a) * 0.3, -0.032), 0.012 if k % 8 else 0.02, 0.004, ink,
                    bevel=0.001)
    for letter, (u, v) in (("N", (0, -0.19)), ("E", (0.19, 0)), ("S", (0, 0.19)), ("O", (-0.19, 0))):
        pk.glyph(col, f"punto_{letter}", letter, (u - 0.03, u + 0.03, v - 0.035, v + 0.035), red if letter == "N" else ink, -0.036, 0.004)
    # l'ago: due mezzi rombi, il nord rosso in su
    a = 0.25  # appena girato, come nell'icona che oscilla
    for name, sgn, m in (("ago_nord", -1, red), ("ago_sud", 1, material("acciaio_scuro", STEEL_DARK, gloss=0.55, rough=0.22))):
        tip = (math.sin(a) * 0.25 * -sgn, sgn * math.cos(a) * 0.25)
        side = (math.cos(a) * 0.04, math.sin(a) * 0.04)
        pts = [(0 + side[0], 0 + side[1]), tip, (0 - side[0], 0 - side[1])]
        pk.pillow(col, name, pts, m, thickness=0.012, falloff=0.02, spacing=0.006)
        o = col.objects[name]
        for v in o.data.vertices:
            v.co.y += -0.05
        o.data.update()
    sphere(col, "perno", Vector((0, -0.064, 0)), 0.028, brass, scale=(1, 0.6, 1))
    # l'anello in cima
    cylinder_between(col, "collo", P(0, -0.39, 0), P(0, -0.45, 0), 0.04, brass_d, seg=20)
    torus(col, "anello", P(0, -0.54, 0), (0, 1, 0), 0.08, 0.08, 0.018, brass)
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=48, v_segments=16, radius=1)
    for v in list(bm.verts):
        if v.co.y > 0.0:
            v.co.y = 0.0
    bmesh.ops.scale(bm, vec=(0.335, 0.05, 0.335), verts=bm.verts)
    bmesh.ops.translate(bm, vec=(0, -0.045, 0), verts=bm.verts)
    link(col, "vetro", bm, glass)


def build_gomma(col):
    """La gomma: rosa e blu, il lato rosa consumato (arrotondato e smussato in obliquo), qualche briciola accanto"""
    pink = material("gomma_rosa", (240, 150, 170), gloss=0.15, rough=0.45, rim=0.7)
    blue = material("gomma_blu", (84, 150, 220), gloss=0.15, rough=0.45, rim=0.7)
    pink_o = rounded_box(col, "rosa", (0.18, 0.11, 0.15), 0.03, pink, segs=4, center=(-0.18, 0, -0.01))
    rounded_box(col, "blu", (0.18, 0.11, 0.15), 0.03, blue, segs=4, center=(0.18, 0, -0.01))
    # consumata: l'angolo in basso a sinistra mangiato in obliquo, morbido
    for v in pink_o.data.vertices:
        d = (v.co.x + 0.36) * 0.7 + (-v.co.z - 0.16) * -0.7  # verso l'angolo in basso a sinistra
        cut = -0.12 * 0.0
        depth = max(0.0, 0.06 - ((v.co.x + 0.36) + (v.co.z + 0.16)) * 0.5)
        if depth > 0:
            v.co.x += depth * 0.5
            v.co.z += depth * 0.5
    pink_o.data.update()
    import random
    rng = random.Random(5)
    for k in range(6):  # le briciole
        x = -0.44 + 0.05 * k + rng.uniform(-0.02, 0.02)
        sphere(col, f"briciola{k}", Vector((x, rng.uniform(-0.06, 0.06), -0.2 + rng.uniform(0, 0.02))), rng.uniform(0.012, 0.022), pink,
               scale=(1.6, 0.8, 0.6), seg=(10, 6))


def build_piede_porco(col):
    """Il piede di porco: una barra d'acciaio verniciata di rosso, il collo a uncino con la punta a forchetta da un lato, la
    punta piatta piegata dall'altro, d'acciaio nudo dove la vernice è consumata"""
    red = material("rosso_vernice", RED, gloss=0.45, rough=0.25, rim=0.7)
    steel = material("acciaio", STEEL, gloss=0.6, rough=0.2)
    a, b = Vector((-0.3, 0.36)), Vector((0.2, -0.3))
    pts = []
    # l'uncino in basso: un ricciolo che parte dall'asta
    d = (b - a).normalized()
    nrm = Vector((-d.y, d.x))
    for i in range(16):
        t = math.pi * 1.15 * i / 15
        c = a + nrm * 0.06
        q = c - nrm * math.cos(t) * 0.06 - d * math.sin(t) * 0.06
        pts.append(q)
    pts = list(reversed(pts))
    for i in range(1, 21):
        pts.append(a.lerp(b, i / 20))
    # la piega in alto verso la punta piatta
    for i in range(1, 7):
        t = i / 6
        pts.append(b.lerp(Vector((0.33, -0.26)), t))
    path = [(p.x, 0, -p.y) for p in pts]
    tube_path(col, "barra", path, 0.034, red, seg=12)
    # la punta piatta (d'acciaio), che continua la barra schiacciata
    end, prev = pts[-1], pts[-2]
    dd = (end - prev).normalized()
    box_between(col, "punta", Vector((end.x, 0, -end.y)), Vector((end.x + dd.x * 0.07, 0, -(end.y + dd.y * 0.07))), 0.07, 0.022, steel, bevel=0.006)
    # la forchetta dell'uncino: due denti d'acciaio che continuano la curva, un po' divaricati
    tip, before = pts[0], pts[1]
    td = (tip - before).normalized()
    for sy in (-0.02, 0.02):
        a = Vector((tip.x, sy, -tip.y))
        b = Vector((tip.x + td.x * 0.06, sy * 1.6, -(tip.y + td.y * 0.06)))
        box_between(col, f"dente{sy}", a, b, 0.03, 0.02, steel, bevel=0.005)


def build_campanello(col):
    """Il campanello del banco: la base tonda di legno tornito con la scanalatura, il piatto d'acciaio, la cupola d'oro
    lucido col bordino, il collarino, lo stelo e il pulsante a fungo"""
    wood = material("legno_campanello", WOOD, gloss=0.25, rough=0.35, rim=0.65)
    wood_d = material("legno_scuro", WOOD_DARK, gloss=0.2, rough=0.4, rim=0.7)
    gold = material("oro_campana", GOLD, gloss=0.75, rough=0.12, rim=0.55)
    steel_d = material("acciaio_scuro", STEEL_DARK, gloss=0.6, rough=0.2, rim=0.6)
    steel = material("acciaio", STEEL, gloss=0.65, rough=0.18)
    felt = material("feltro", (60, 40, 34), gloss=0.05, rough=0.7, rim=0.85)
    # la base: un disco tornito, gli spigoli arrotondati, una scanalatura scura a metà fianco
    lathe(col, "base", [(0.0, -0.32), (0.33, -0.32), (0.355, -0.312), (0.362, -0.295), (0.362, -0.245), (0.355, -0.228), (0.335, -0.22), (0.0, -0.22)], wood, seg=72)
    torus(col, "scanalatura", Vector((0, 0, -0.27)), (0, 0, 1), 0.362, 0.362, 0.006, wood_d, seg=72, rseg=6)
    for k in range(3):  # i piedini di feltro
        a = 2 * math.pi * k / 3 + math.pi / 2
        o = lathe(col, f"piedino{k}", [(0.0, -0.335), (0.04, -0.335), (0.045, -0.32), (0.0, -0.32)], felt, seg=16)
        o.data.transform(Matrix.Translation((math.cos(a) * 0.24, math.sin(a) * 0.24, 0)))
    # il piatto d'acciaio su cui poggia la cupola
    lathe(col, "piatto", [(0.0, -0.222), (0.315, -0.222), (0.32, -0.214), (0.312, -0.208), (0.0, -0.208)], steel_d, seg=72)
    # la cupola: mezza sfera col bordino rivoltato
    prof = [(0.0, -0.21), (0.31, -0.21), (0.312, -0.2), (0.304, -0.192)]
    for i in range(1, 25):
        t = (math.pi / 2) * i / 24
        prof.append((0.295 * math.cos(t), -0.195 + 0.295 * math.sin(t)))
    lathe(col, "cupola", prof, gold, seg=96)
    # il collarino in cima, lo stelo e il pulsante a fungo
    lathe(col, "collarino", [(0.0, 0.09), (0.05, 0.09), (0.055, 0.1), (0.045, 0.115), (0.0, 0.115)], gold, seg=32)
    cylinder_between(col, "stelo", Vector((0, 0, 0.11)), Vector((0, 0, 0.22)), 0.026, steel, seg=24)
    lathe(col, "pulsante", [(0.0, 0.205), (0.03, 0.205), (0.055, 0.215), (0.062, 0.235), (0.055, 0.258), (0.035, 0.27), (0.0, 0.274)], steel_d, seg=40)


def build_cuffie(col):
    """Le cuffie antirumore: l'archetto di plastica scura con l'imbottitura sotto, i cursori d'acciaio con le tacche, le
    forcelle, i padiglioni rossi smaltati col tondo d'acciaio fuori e i cuscinetti di pelle dentro, il cavo col jack"""
    band_m = material("plastica_scura", (60, 60, 70), gloss=0.35, rough=0.3, rim=0.7)
    pad = material("tela", (44, 44, 52), gloss=0.08, rough=0.6, rim=0.85)
    leather = material("pelle", (52, 50, 58), gloss=0.3, rough=0.3, rim=0.8)
    red = material("rosso", (220, 60, 70), gloss=0.55, rough=0.18, rim=0.7)
    steel = material("acciaio", STEEL, gloss=0.65, rough=0.18)
    steel_d = material("acciaio_scuro", STEEL_DARK, gloss=0.6, rough=0.2, rim=0.6)
    cz, R = -0.06, 0.315  # il centro e il raggio dell'archetto (l'anello dell'icona)
    a_end = math.asin((0.07 - cz) / R)  # l'archetto finisce dove cominciano i cursori, sopra i padiglioni
    arc = [(math.cos(t) * R, 0, cz + math.sin(t) * R) for t in [a_end + (math.pi - 2 * a_end) * i / 40 for i in range(41)]]
    sweep(col, "archetto", arc, 0.034, 0.045, band_m, round_=0.6)
    # l'imbottitura sotto l'archetto, gonfia
    pad_pts = [(math.cos(t) * (R - 0.05), 0, cz + math.sin(t) * (R - 0.05)) for t in [0.75 + (math.pi - 1.5) * i / 30 for i in range(31)]]
    sweep(col, "imbottitura", pad_pts, 0.022, 0.04, pad, round_=0.9)
    cup_z = -0.13
    for sx in (-1, 1):
        x0 = sx * 0.34
        # il cursore: dall'archetto giù fino alla forcella, con le tacche della misura
        e = Vector((math.cos(a_end) * R * sx, 0, cz + math.sin(a_end) * R))
        top = Vector((x0, 0, cup_z + 0.19))
        box_between(col, f"cursore{sx}", e + Vector((0, 0, 0.01)), top, 0.03, 0.022, steel, bevel=0.006)
        for k in range(3):
            q = e.lerp(top, 0.25 + 0.22 * k)
            box_between(col, f"tacca{sx}{k}", q + Vector((-0.017, -0.012, 0)), q + Vector((0.017, -0.012, 0)), 0.005, 0.003, steel_d, bevel=0.001)
        # la forcella: un arco intorno al padiglione, dal davanti al dietro passando sopra
        fork = [(x0, math.cos(t) * 0.175, cup_z + math.sin(t) * 0.175) for t in [math.pi * i / 30 for i in range(31)]]
        tube_path(col, f"forcella{sx}", fork, 0.014, band_m, seg=10)
        for sy in (-1, 1):
            o = lathe(col, f"vite{sx}{sy}", [(0.0, 0.0), (0.022, 0.0), (0.024, 0.01), (0.0, 0.016)], steel, seg=16)
            o.data.transform(Matrix.Translation((x0, sy * 0.175, cup_z)) @ Matrix.Rotation(-sy * math.pi / 2, 4, 'X'))
        # il padiglione: un guscio tondo coll'asse lungo x, il bordo arrotondato
        shell = [(0.0, 0.42), (0.11, 0.42), (0.14, 0.412), (0.153, 0.395), (0.156, 0.36), (0.153, 0.31), (0.145, 0.295), (0.0, 0.295)]
        o = lathe(col, f"padiglione{sx}", shell, red, seg=64)
        o.data.transform(Matrix.Translation((0, 0, cup_z)) @ Matrix.Rotation(sx * math.pi / 2, 4, 'Y'))
        # fuori: il tondo d'acciaio incassato
        o = lathe(col, f"tondo{sx}", [(0.0, 0.418), (0.06, 0.418), (0.066, 0.423), (0.06, 0.428), (0.0, 0.428)], steel, seg=40)
        o.data.transform(Matrix.Translation((0, 0, cup_z)) @ Matrix.Rotation(sx * math.pi / 2, 4, 'Y'))
        # dentro: il cuscinetto di pelle (un anello gonfio) e la tela al centro
        torus(col, f"cuscinetto{sx}", Vector((sx * 0.272, 0, cup_z)), (1, 0, 0), 0.105, 0.105, 0.042, leather, seg=48, rseg=12)
        o = lathe(col, f"tela{sx}", [(0.0, 0.282), (0.1, 0.282), (0.1, 0.29), (0.0, 0.29)], pad, seg=40)
        o.data.transform(Matrix.Translation((0, 0, cup_z)) @ Matrix.Rotation(sx * math.pi / 2, 4, 'Y'))
    # il cavo dal padiglione sinistro, che scende e si arriccia, col jack d'acciaio
    cable = [(-0.34, 0.0, cup_z - 0.15), (-0.34, 0.0, cup_z - 0.2), (-0.31, 0.02, -0.38), (-0.24, 0.03, -0.41), (-0.17, 0.0, -0.39), (-0.15, -0.03, -0.35),
             (-0.19, -0.04, -0.33), (-0.22, -0.02, -0.36), (-0.18, 0.02, -0.4), (-0.08, 0.03, -0.42), (0.02, 0.02, -0.41)]
    from mathutils.geometry import interpolate_bezier
    smooth = []
    for i in range(len(cable) - 1):  # una curva morbida per i punti
        a, b = Vector(cable[i]), Vector(cable[i + 1])
        pa = Vector(cable[max(i - 1, 0)])
        pb = Vector(cable[min(i + 2, len(cable) - 1)])
        h1 = a + (b - pa) / 6
        h2 = b - (pb - a) / 6
        smooth += interpolate_bezier(a, h1, h2, b, 8)[:-1]
    smooth.append(Vector(cable[-1]))
    tube_path(col, "cavo", [tuple(v) for v in smooth], 0.009, band_m, seg=8)
    cylinder_between(col, "spina", Vector((0.02, 0.02, -0.41)), Vector((0.07, 0.02, -0.41)), 0.016, band_m, seg=16)
    cylinder_between(col, "jack", Vector((0.07, 0.02, -0.41)), Vector((0.13, 0.02, -0.41)), 0.008, steel, seg=12)
    sphere(col, "jack_punta", Vector((0.133, 0.02, -0.41)), 0.009, steel, seg=(10, 6))


def build_camomilla(col):
    """La camomilla: una tazza di ceramica bianca, vuota (nel gioco la camomilla vera col suo vapore:
    assets/models/camomilla.profile), con la fascia gialla dipinta, e un rametto di camomilla che ne esce: il fiore coi
    petali bianchi ripiegati, il bottone giallo puntinato, un bocciolo e le foglioline"""
    white = material("bianco", (250, 248, 242), gloss=0.55, rough=0.15, rim=0.8)
    band = material("giallo_camomilla", (230, 200, 90), gloss=0.5, rough=0.18, rim=0.75)
    petal = material("petalo", (252, 252, 248), gloss=0.25, rough=0.35, rim=0.85)
    yellow = material("bottone", (244, 196, 64), gloss=0.3, rough=0.35, rim=0.7)
    yellow_d = material("bottone_scuro", (220, 160, 40), gloss=0.25, rough=0.4, rim=0.7)
    green = material("stelo", (96, 150, 70), gloss=0.2, rough=0.4, rim=0.8)
    cx = -0.04
    outer = [(0.0, -0.32), (0.19, -0.32), (0.212, -0.31), (0.22, -0.29), (0.222, 0.03), (0.22, 0.055)]
    inner = [(0.2, 0.058), (0.2, -0.24), (0.19, -0.275), (0.16, -0.288), (0.0, -0.29)]
    lathe(col, "tazza", outer + [(0.211, 0.066)] + inner, white, seg=72, center=(cx, 0, 0))
    path = os.path.normpath(os.path.join(os.path.dirname(HERE), "..", "assets", "models", "camomilla.profile"))
    with open(path, "w", encoding="utf-8", newline=chr(10)) as f:
        f.write("# Studify: l'interno della tazza della camomilla (tools/models/items.py): raggio e altezza, dal basso" + chr(10))
        for r, z in reversed(inner):
            f.write("%.4f %.4f" % (r, z) + chr(10))
    # la fascia gialla dipinta intorno (dov'era la camomilla nell'icona) e un filo d'oro sotto
    lathe(col, "fascia", [(0.2235, -0.06), (0.2245, -0.055), (0.2245, 0.015), (0.2235, 0.02)], band, seg=72, center=(cx, 0, 0), caps=False)
    lathe(col, "filo_oro", [(0.2235, -0.086), (0.2242, -0.083), (0.2242, -0.077), (0.2235, -0.074)], material("oro_filo", GOLD, gloss=0.7, rough=0.15), seg=72,
          center=(cx, 0, 0), caps=False)
    # il manico ad anello
    pts = []
    for i in range(25):
        t = math.pi * i / 24
        z = -0.01 + (-0.19 + 0.01) * (1 - math.cos(t)) / 2
        pts.append((cx + 0.21 + 0.14 * math.sin(t), 0, z))
    tube_path(col, "manico", pts, 0.024, white)
    # il rametto: dal fondo della tazza sale e si piega in avanti fino al fiore
    head = Vector((-0.04, -0.03, 0.26))
    stem = [(0.04, 0.08, -0.26), (0.03, 0.07, -0.05), (0.0, 0.04, 0.1), (-0.03, 0.01, 0.2), tuple(head + Vector((0, 0.03, -0.01)))]
    tube_path(col, "stelo", stem, 0.011, green, seg=8)
    # il bottone giallo, a cupola, coi puntini
    sphere(col, "bottone", head, 0.06, yellow, scale=(1, 0.75, 1), seg=(28, 14))
    import random
    rng = random.Random(3)
    for k in range(34):
        a = rng.uniform(0, 2 * math.pi)
        r = 0.052 * math.sqrt(rng.uniform(0.0, 1.0))
        x, z = math.cos(a) * r, math.sin(a) * r
        y = -0.045 * math.sqrt(max(0.0, 1 - (r / 0.06) ** 2))
        sphere(col, f"puntino{k}", head + Vector((x, y - 0.002, z)), 0.007, yellow_d, scale=(1, 0.6, 1), seg=(8, 4))
    # i petali: 14 linguette bianche intorno, appena ripiegate all'indietro
    for k in range(14):
        a = 2 * math.pi * k / 14 + 0.1
        d = Vector((math.cos(a), 0, math.sin(a)))
        pts = []
        for i in range(9):
            t = i / 8
            q = head + d * (0.05 + 0.12 * t) + Vector((0, 0.012 + 0.05 * t * t, 0))
            pts.append(q)
        w = [0.018, 0.026, 0.03, 0.031, 0.03, 0.027, 0.022, 0.015, 0.004]
        verts, faces = [], []
        side = Vector((0, 1, 0)).cross(d).normalized()
        for q, ww in zip(pts, w):
            for sgn in (-1, 1):
                verts.append(tuple(q + side * ww * sgn))
        for i in range(len(pts) - 1):
            faces.append((2 * i, 2 * i + 2, 2 * i + 3, 2 * i + 1))
        me = bpy.data.meshes.new(f"petalo{k}")
        me.from_pydata(verts, [], faces)
        bm = bmesh.new()
        bm.from_mesh(me)
        bmesh.ops.solidify(bm, geom=bm.faces[:], thickness=0.006)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        link(col, f"petalo{k}", bm, petal)
    # il bocciolo su un rametto laterale, con le foglioline
    bud = Vector((0.11, 0.05, 0.12))
    tube_path(col, "rametto", [(0.015, 0.06, -0.02), (0.06, 0.06, 0.06), tuple(bud)], 0.007, green, seg=6)
    sphere(col, "bocciolo", bud, 0.026, yellow, scale=(1, 1, 0.85), seg=(14, 8))
    for k in range(5):
        a = 2 * math.pi * k / 5
        sphere(col, f"sepalo{k}", bud + Vector((math.cos(a) * 0.022, math.sin(a) * 0.022, -0.012)), 0.012, petal, scale=(1, 1, 0.6), seg=(8, 4))
    for k, (base, tip) in enumerate((((0.02, 0.055, 0.05), (-0.07, 0.02, 0.1)), ((-0.012, 0.03, 0.15), (0.06, 0.0, 0.21)))):
        a, b = Vector(base), Vector(tip)
        mid = a.lerp(b, 0.5) + Vector((0, 0, 0.02))
        tube_path(col, f"foglia{k}", [tuple(a), tuple(mid), tuple(b)], 0.006, green, seg=6)
        for j in range(1, 4):  # le foglioline sottili, come ciuffi
            q = a.lerp(b, j / 4)
            nrm = Vector((-(b - a).z, 0, (b - a).x)).normalized()
            for sgn in (-1, 1):
                tube_path(col, f"ciuffo{k}{j}{sgn}", [tuple(q), tuple(q + nrm * 0.03 * sgn + (b - a).normalized() * 0.02)], 0.004, green, seg=5)


def build_cuscino(col):
    """Il cuscino: una federa lilla chiarissima ben gonfia, un po' spiegazzata, il cordoncino lungo la cucitura, la piega
    al centro dove si appoggia la testa (la riga dell'icona, cucita), la z blu ricamata e l'etichetta che spunta dal lato"""
    cloth = material("tela", (240, 236, 250), gloss=0.12, rough=0.55, rim=0.6)
    seam = material("cordoncino", (220, 214, 240), gloss=0.15, rough=0.5, rim=0.65)
    stitch = material("cucitura", (200, 196, 220), gloss=0.1, rough=0.55, rim=0.8)
    blue = material("blu_ricamo", (80, 140, 230), gloss=0.25, rough=0.4, rim=0.8)
    outline = rounded_rect_outline(-0.38, -0.2, 0.76, 0.42, 0.6, 10)
    o = pk.pillow(col, "cuscino", outline, cloth, thickness=0.3, falloff=0.2, spacing=0.01)
    # la piega al centro e qualche grinza morbida
    for v in o.data.vertices:
        u, w = v.co.x, -v.co.z
        f = math.exp(-((w - 0.0) / 0.045) ** 2) * max(0.0, 1 - (abs(u) / 0.3) ** 4)
        wr = 1 + 0.02 * math.sin(u * 17 + w * 5) * math.sin(w * 13 - u * 4)
        v.co.y *= (1 - 0.32 * f) * wr
    o.data.update()
    # il cordoncino lungo la cucitura del bordo
    loop = [(u, 0, -v) for u, v in outline]
    loop.append(loop[0])
    tube_path(col, "cordoncino", loop, 0.012, seam, seg=8)
    tree = surface_tree([o])
    # la riga cucita nella piega
    paint_stroke(col, "piega", tree, [(-0.2, 0.0), (0.2, 0.0)], 0.014, stitch, lift=0.002)
    for k in range(9):  # i punti della cucitura
        u = -0.18 + 0.045 * k
        paint_stroke(col, f"punto{k}", tree, [(u - 0.012, 0.012), (u + 0.012, -0.012)], 0.006, stitch, lift=0.004)
    # la z ricamata, sopra la piega
    paint_stroke(col, "zeta", tree, [(-0.055, -0.135), (0.055, -0.135), (-0.055, -0.045), (0.055, -0.045)], 0.022, blue, lift=0.003, step=0.004)
    # e due z più piccole che salgono di lato
    paint_stroke(col, "zeta2", tree, [(0.11, -0.12), (0.16, -0.12), (0.11, -0.075), (0.16, -0.075)], 0.014, blue, lift=0.003, step=0.004)
    paint_stroke(col, "zeta3", tree, [(0.19, -0.155), (0.22, -0.155), (0.19, -0.125), (0.22, -0.125)], 0.01, blue, lift=0.003, step=0.004)
    # l'etichetta che spunta dalla cucitura a destra
    rounded_box(col, "etichetta", (0.03, 0.002, 0.022), 0.003, material("etichetta", (250, 250, 250), gloss=0.15, rough=0.4, rim=0.8), segs=2, center=(0.405, 0, 0.08))


def build_lente(col):
    """La lente d'ingrandimento: la cornice di legno tornito, il bordino d'ottone che tiene la lente biconvessa di vetro
    (trasparente, il riflesso è quello vero), la ghiera d'ottone e il manico tornito con gli anelli"""
    wood = material("legno_lente", WOOD, gloss=0.3, rough=0.3, rim=0.65)
    wood_d = material("legno_scuro", WOOD_DARK, gloss=0.25, rough=0.35, rim=0.7)
    brass = material("oro_ottone", (200, 150, 70), gloss=0.65, rough=0.18, rim=0.6)
    glass = material("vetro", (190, 225, 240), gloss=0.8, rough=0.05, rim=0.95, alpha=0.12)
    c = Vector((-0.08, 0, 0.08))
    face_y = Matrix.Translation(c) @ Matrix.Rotation(math.pi / 2, 4, 'X')
    # la cornice: un anello a sezione arrotondata (il profilo chiuso, girato intorno all'asse della lente)
    ring = [(0.2, -0.026), (0.25, -0.032), (0.268, -0.022), (0.274, 0.0), (0.268, 0.022), (0.25, 0.032), (0.2, 0.026), (0.196, 0.0), (0.2, -0.026)]
    lathe(col, "cornice", ring, wood, seg=72, caps=False).data.transform(face_y)
    lathe(col, "filetto", [(0.235, -0.0335), (0.24, -0.034), (0.24, -0.031), (0.235, -0.0305), (0.235, -0.0335)], wood_d, seg=72, caps=False).data.transform(face_y)
    lathe(col, "bordino", [(0.192, -0.022), (0.206, -0.022), (0.206, 0.022), (0.192, 0.022), (0.192, -0.022)], brass, seg=72, caps=False).data.transform(face_y)
    lens = [(0.0, -0.024), (0.1, -0.02), (0.165, -0.012), (0.2, -0.004), (0.2, 0.004), (0.165, 0.012), (0.1, 0.02), (0.0, 0.024)]
    lathe(col, "lente", lens, glass, seg=72).data.transform(face_y)
    # il manico lungo la diagonale, dalla cornice in giù a destra
    d = Vector((1, 0, -1)).normalized()
    to_d = Matrix.Translation(c) @ Matrix.Rotation(math.radians(135), 4, 'Y')
    lathe(col, "codolo", [(0.0, 0.25), (0.026, 0.25), (0.026, 0.3), (0.0, 0.3)], wood, seg=24).data.transform(to_d)
    lathe(col, "ghiera", [(0.0, 0.285), (0.036, 0.285), (0.04, 0.292), (0.04, 0.328), (0.036, 0.335), (0.0, 0.335)], brass, seg=32).data.transform(to_d)
    handle = [(0.0, 0.33), (0.034, 0.33), (0.038, 0.35), (0.033, 0.37), (0.04, 0.39), (0.046, 0.44), (0.05, 0.5), (0.05, 0.56), (0.047, 0.6), (0.04, 0.625),
              (0.044, 0.635), (0.044, 0.645), (0.036, 0.66), (0.02, 0.668), (0.0, 0.67)]
    lathe(col, "manico", handle, wood, seg=36).data.transform(to_d)
    for k, sz in enumerate((0.39, 0.6)):  # gli anelli scuri torniti
        lathe(col, f"anello{k}", [(0.0405 if k == 0 else 0.0475, sz - 0.004), (0.043 if k == 0 else 0.05, sz), (0.0405 if k == 0 else 0.0475, sz + 0.004),
                                   (0.0405 if k == 0 else 0.0475, sz - 0.004)], wood_d, seg=36, caps=False).data.transform(to_d)
    # il foro per appenderla in fondo al manico
    torus(col, "foro", c + d * 0.69, (0, 1, 0), 0.022, 0.022, 0.006, brass, seg=24, rseg=6)


def build_mazzo_chiavi(col):
    """Il mazzo di chiavi: l'anello spaccato d'acciaio (due giri), tre chiavi appese con un anellino ciascuna (gli anelli
    si incatenano davvero: ognuno è di traverso al precedente), le teste forate, la battuta, la scanalatura sul gambo e
    i denti del pettine; quella in mezzo d'ottone, con la testa a trifoglio"""
    steel = material("acciaio", STEEL, gloss=0.65, rough=0.18)
    steel_d = material("acciaio_scuro", STEEL_DARK, gloss=0.6, rough=0.2, rim=0.6)
    gold = material("oro_chiave", GOLD, gloss=0.7, rough=0.15)
    gold_d = material("oro_scuro", (190, 140, 40), gloss=0.6, rough=0.2)
    rc, rr = Vector((0, 0, 0.24)), 0.12
    for k, dy in enumerate((-0.007, 0.007)):  # l'anello spaccato: due giri accostati
        torus(col, f"anello{k}", rc + Vector((0, dy, 0)), (0, 1, 0), rr, rr, 0.011, steel, seg=64, rseg=8)
    for k, a in enumerate((-0.5, 0.0, 0.5)):
        m, md = (gold, gold_d) if k == 1 else (steel, steel_d)
        phi = a * 0.6
        out = Vector((math.sin(phi), 0, -math.cos(phi)))
        p = rc + out * rr
        tang = Vector((math.cos(phi), 0, math.sin(phi)))
        # l'anellino: di traverso all'anello grande, lo abbraccia sopra e passa nel foro della chiave sotto
        torus(col, f"anellino{k}", p + out * 0.024, tang, 0.034, 0.034, 0.0065, steel, seg=28, rseg=6)
        hole = p + out * 0.05
        dirk = Vector((math.sin(a), 0, -math.cos(a)))
        side = Vector((math.cos(a), 0, math.sin(a)))

        def Q(s_, w_):
            q = hole + dirk * s_ + side * w_
            return (q.x, -q.z)
        # la testa: un anello piatto intorno al foro (o un trifoglio per quella d'ottone)
        head_c = hole + dirk * 0.012
        torus(col, f"testa{k}", head_c, (0, 1, 0), 0.04, 0.042, 0.02, m, seg=32, rseg=8)
        if k == 1:
            for j, aa in enumerate((-1.1, 1.1)):
                o = sphere(col, f"lobo{j}", head_c + side * math.sin(aa) * 0.055 - dirk * math.cos(aa) * 0.03, 0.03, m, scale=(1, 0.45, 1), seg=(16, 8))
        # la battuta e il gambo
        box_between(col, f"battuta{k}", hole + dirk * 0.06 - side * 0.036, hole + dirk * 0.06 + side * 0.036, 0.022, 0.022, m, bevel=0.005)
        tip = hole + dirk * 0.3
        box_between(col, f"gambo{k}", hole + dirk * 0.06, tip, 0.042, 0.018, m, bevel=0.005)
        box_between(col, f"scanalatura{k}", hole + dirk * 0.09 - Vector((0, 0.0095, 0)), tip - dirk * 0.02 - Vector((0, 0.0095, 0)), 0.008, 0.002, md, bevel=0.0)
        # il pettine: un lato del gambo coi denti, verso destra come nell'icona
        teeth = [(0.14, 0.02), (0.14, 0.05), (0.165, 0.065), (0.19, 0.04), (0.21, 0.06), (0.235, 0.035), (0.255, 0.055), (0.28, 0.035), (0.3, 0.02)]
        slab(col, f"pettine{k}", [Q(s_, w_) for s_, w_ in teeth], m, 0.018, -0.009, bevel=0.003, segs=2)
        # la punta arrotondata
        sphere(col, f"punta{k}", tip, 0.021, m, scale=(1, 0.43, 1), seg=(12, 6))


def build_abaco(col):
    """L'abaco: la cornice di legno a quattro listelli con gli angoli d'ottone, il fondo scuro, tre aste d'acciaio e le
    palline a lenticchia (rosse e gialle, forate) infilate, la fila di mezzo spostata come nell'icona; due piedini"""
    wood = material("legno_abaco", WOOD, gloss=0.3, rough=0.3, rim=0.65)
    dark = material("legno_fondo", (60, 40, 30), gloss=0.15, rough=0.45, rim=0.8)
    steel = material("acciaio", STEEL, gloss=0.65, rough=0.18)
    brass = material("oro_ottone", (200, 150, 70), gloss=0.65, rough=0.18, rim=0.6)
    red = material("rosso", RED, gloss=0.55, rough=0.18, rim=0.7)
    yellow = material("giallo_pallina", (244, 192, 64), gloss=0.55, rough=0.18, rim=0.7)
    rounded_box(col, "listello_su", (0.4, 0.045, 0.032), 0.014, wood, segs=3, center=(0, 0, 0.288))
    rounded_box(col, "listello_giu", (0.4, 0.045, 0.032), 0.014, wood, segs=3, center=(0, 0, -0.288))
    for sx in (-1, 1):
        rounded_box(col, f"montante{sx}", (0.032, 0.045, 0.27), 0.014, wood, segs=3, center=(sx * 0.368, 0, 0))
        # il piedino sotto
        rounded_box(col, f"piede{sx}", (0.07, 0.11, 0.018), 0.012, wood, segs=3, center=(sx * 0.3, 0, -0.335))
    rounded_box(col, "fondo", (0.345, 0.006, 0.265), 0.003, dark, segs=1, center=(0, 0.05, 0))
    # gli angoli d'ottone, coi chiodini
    for sx in (-1, 1):
        for sz in (-1, 1):
            cx, cz = sx * 0.37, sz * 0.29
            pts = [(cx, -cz), (cx - sx * 0.07, -cz), (cx - sx * 0.07, -cz + sz * 0.02), (cx - sx * 0.02, -cz + sz * 0.02), (cx - sx * 0.02, -cz + sz * 0.07),
                   (cx, -cz + sz * 0.07)]
            pts = [(u + sx * 0.022, v - sz * 0.022) for u, v in pts]
            if sx * sz < 0:
                pts.reverse()
            slab(col, f"angolo{sx}{sz}", pts, brass, 0.006, -0.051, bevel=0.002, segs=1)
            sphere(col, f"chiodino{sx}{sz}", Vector((cx + sx * 0.012, -0.057, cz + sz * 0.012)), 0.007, brass, scale=(1, 0.5, 1), seg=(8, 4))
    # le aste e le palline
    bead = [(0.011, -0.035), (0.026, -0.033), (0.038, -0.02), (0.043, 0.0), (0.038, 0.02), (0.026, 0.033), (0.011, 0.035), (0.011, -0.035)]
    to_x = Matrix.Rotation(math.pi / 2, 4, 'Y')
    for row in range(3):
        z = 0.16 - 0.16 * row
        cylinder_between(col, f"asta{row}", Vector((-0.37, 0, z)), Vector((0.37, 0, z)), 0.008, steel, seg=12)
        for k in range(4):
            x = -0.26 + 0.09 * k + (0.2 if row == 1 else 0)
            o = lathe(col, f"pallina{row}{k}", bead, red if k % 2 else yellow, seg=32, caps=False)
            o.data.transform(Matrix.Translation((x, 0, z)) @ to_x)


def build_caricabatterie(col):
    """Il caricabatterie: il corpo di plastica scura arrotondato, la spina europea (lo zoccolo e i due spinotti tondi con
    la guaina isolante), il fulmine dorato stampato davanti, la spia verde accesa, le feritoie di lato, il cavo col
    pressacavo che finisce nel connettore"""
    body_m = material("plastica_scura", (70, 70, 80), gloss=0.4, rough=0.25, rim=0.7)
    dark = material("plastica_nera", (40, 40, 46), gloss=0.35, rough=0.3, rim=0.75)
    steel = material("acciaio", STEEL, gloss=0.65, rough=0.18)
    gold = material("oro_fulmine", GOLD, gloss=0.6, rough=0.2)
    led = material("verde", (90, 230, 120), gloss=0.6, rough=0.15, rim=0.6)
    rounded_box(col, "corpo", (0.18, 0.1, 0.22), 0.055, body_m, segs=5, center=(-0.06, 0, -0.1))
    # lo zoccolo della spina sopra
    rounded_box(col, "zoccolo", (0.13, 0.065, 0.014), 0.012, dark, segs=3, center=(-0.06, 0, 0.122))
    for x in (-0.14, 0.02):
        cylinder_between(col, f"guaina{x}", Vector((x, 0, 0.13)), Vector((x, 0, 0.2)), 0.021, dark, seg=20)
        cylinder_between(col, f"spinotto{x}", Vector((x, 0, 0.2)), Vector((x, 0, 0.285)), 0.02, steel, seg=20)
        sphere(col, f"punta{x}", Vector((x, 0, 0.285)), 0.02, steel, scale=(1, 1, 0.8), seg=(16, 8))
    # il fulmine stampato davanti
    bolt = [(-0.02, -0.05), (-0.14, 0.12), (-0.05, 0.10), (-0.075, 0.26), (0.055, 0.075), (-0.025, 0.09)]
    slab(col, "fulmine", bolt, gold, 0.006, -0.104, bevel=0.002, segs=1)
    # la spia verde in alto a destra
    sphere(col, "spia", Vector((0.06, -0.098, 0.06)), 0.014, led, scale=(1, 0.5, 1), seg=(12, 6))
    # le feritoie sul fianco destro
    for k in range(5):
        z = -0.02 - 0.04 * k
        box_between(col, f"feritoia{k}", Vector((0.121, -0.05, z)), Vector((0.121, 0.05, z)), 0.01, 0.004, dark, bevel=0.0)
    # il pressacavo, il cavo e il connettore
    cylinder_between(col, "pressacavo", Vector((0.1, 0, -0.2)), Vector((0.17, 0, -0.226)), 0.024, dark, seg=16)
    cable = [(0.16, 0, -0.222), (0.24, 0, -0.255), (0.3, -0.01, -0.28), (0.36, -0.02, -0.3), (0.4, -0.02, -0.33), (0.41, -0.01, -0.37)]
    tube_path(col, "cavo", cable, 0.013, body_m, seg=8)
    rounded_box(col, "connettore", (0.022, 0.012, 0.036), 0.008, dark, segs=2, center=(0.41, -0.01, -0.4))
    rounded_box(col, "connettore_punta", (0.015, 0.006, 0.018), 0.004, steel, segs=2, center=(0.41, -0.01, -0.448))


def taper_tube(col, name, pts, radii, mat, seg=10):
    """Un tubo che si assottiglia: un raggio per punto, la sezione che scorre senza girare (trasporto parallelo)"""
    pts = [Vector(p) for p in pts]
    n = len(pts)
    tans = [(pts[min(i + 1, n - 1)] - pts[max(i - 1, 0)]).normalized() for i in range(n)]
    ref = Vector((0, 1, 0)) if abs(tans[0].y) < 0.9 else Vector((1, 0, 0))
    e1 = tans[0].cross(ref).normalized()
    verts, faces = [], []
    for i in range(n):
        if i:
            e1 = (e1 - tans[i] * e1.dot(tans[i])).normalized()
        e2 = tans[i].cross(e1)
        for j in range(seg):
            a = 2 * math.pi * j / seg
            verts.append(tuple(pts[i] + (e1 * math.cos(a) + e2 * math.sin(a)) * radii[i]))
    for i in range(n - 1):
        for j in range(seg):
            faces.append((i * seg + j, i * seg + (j + 1) % seg, (i + 1) * seg + (j + 1) % seg, (i + 1) * seg + j))
    faces.append(tuple(reversed(range(seg))))
    faces.append(tuple(range((n - 1) * seg, n * seg)))
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    bm = bmesh.new()
    bm.from_mesh(me)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    o = link(col, name, bm, mat)
    for poly in o.data.polygons:
        poly.use_smooth = True
    return o


def grid_surface(col, name, fn, nu, nv, mat, thickness=0.0, skip=None, face_viewer=True):
    """Una superficie da una funzione (a, b) in [0, 1]^2 -> punto, a griglia nu x nv; skip(a, b) toglie una cella (le
    fessure della piuma); con thickness diventa una lastra sottile"""
    verts, faces = [], []
    for i in range(nu + 1):
        for j in range(nv + 1):
            verts.append(tuple(fn(i / nu, j / nv)))
    for i in range(nu):
        for j in range(nv):
            if skip and skip((i + 0.5) / nu, (j + 0.5) / nv):
                continue
            a = i * (nv + 1) + j
            faces.append((a, a + nv + 1, a + nv + 2, a + 1))
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    bm = bmesh.new()
    bm.from_mesh(me)
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context='VERTS')
    if face_viewer:  # le superfici quasi piatte guardano chi guarda; le altre (avvolte) restano coerenti
        for f in bm.faces:
            f.normal_update()
            if f.normal.y > 0:
                f.normal_flip()
    if thickness > 0:
        bmesh.ops.solidify(bm, geom=bm.faces[:], thickness=thickness)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    o = link(col, name, bm, mat)
    for poly in o.data.polygons:
        poly.use_smooth = True
    return o


def build_rosario(col):
    """Il rosario: quattordici grani di legno (appena ovali, lungo il filo) infilati su una catenella d'ottone, la
    medaglietta in fondo e il crocifisso d'oro con le estremità a bottone"""
    wood = material("legno_grano", (150, 100, 60), gloss=0.35, rough=0.28, rim=0.65)
    brass = material("oro_catenella", (210, 165, 80), gloss=0.65, rough=0.18, rim=0.6)
    gold = material("oro_croce", GOLD, gloss=0.75, rough=0.12, rim=0.55)
    gold_d = material("oro_scuro", (190, 140, 40), gloss=0.6, rough=0.2)
    cz = 0.08

    def E(a):
        return Vector((math.cos(a) * 0.26, 0, cz - math.sin(a) * 0.22))
    # la catenella intorno, un poco dietro ai grani
    tube_path(col, "catenella", [tuple(E(2 * math.pi * i / 96) + Vector((0, 0.004, 0))) for i in range(97)], 0.006, brass, seg=6)
    for k in range(14):
        a = k / 14 * 2 * math.pi
        if abs(math.sin(a) - 1) < 1e-6:
            continue
        p = E(a)
        t = (E(a + 0.01) - E(a - 0.01)).normalized()
        o = sphere(col, f"grano{k}", Vector((0, 0, 0)), 0.042, wood, scale=(1.12, 1, 1), seg=(20, 10))
        ang = math.atan2(-t.z, t.x)
        o.data.transform(Matrix.Translation(p) @ Matrix.Rotation(ang, 4, 'Y'))
        for j in (-1, 1):  # i cappellini d'ottone ai due lati del grano
            q = p + t * j * 0.047
            sphere(col, f"capp{k}{j}", q, 0.011, brass, seg=(10, 6))
    # la medaglietta in fondo
    bot = E(math.pi / 2)
    mo = lathe(col, "medaglia", [(0.0, -0.008), (0.032, -0.008), (0.036, 0.0), (0.032, 0.008), (0.0, 0.008)], gold, seg=32)
    mo.data.transform(Matrix.Translation(bot + Vector((0, 0, -0.02))) @ Matrix.Rotation(math.pi / 2, 4, 'X') @ Matrix.Scale(1, 4, (1, 0, 0)))
    for o in [mo]:
        for v in o.data.vertices:
            v.co.z = bot.z - 0.02 + (v.co.z - (bot.z - 0.02)) * 1.3
        o.data.update()
    sphere(col, "medaglia_stella", bot + Vector((0, -0.01, -0.02)), 0.013, gold_d, scale=(1, 0.4, 1), seg=(10, 6))
    torus(col, "anellino", bot + Vector((0, 0, -0.068)), (1, 0, 0), 0.016, 0.016, 0.005, brass, seg=16, rseg=6)
    # il crocifisso
    top, botc, zc = Vector((0, 0, -0.225)), Vector((0, 0, -0.45)), -0.29
    box_between(col, "croce_v", top, botc, 0.032, 0.02, gold, bevel=0.006)
    box_between(col, "croce_h", Vector((-0.075, 0, zc)), Vector((0.075, 0, zc)), 0.032, 0.02, gold, bevel=0.006)
    for q in (top, botc, Vector((-0.075, 0, zc)), Vector((0.075, 0, zc))):
        sphere(col, "bottone", q, 0.022, gold, scale=(1, 0.75, 1), seg=(14, 8))
    # il centro della croce: un tondo inciso
    lathe(col, "tondo", [(0.0, -0.004), (0.022, -0.004), (0.024, 0.0), (0.0, 0.002)], gold_d, seg=24).data.transform(
        Matrix.Translation((0, -0.011, -0.29)) @ Matrix.Rotation(math.pi / 2, 4, 'X'))


def build_aureola(col):
    """L'aureola: un anello d'oro a sezione appiattita, inclinato verso chi guarda come nell'icona, con i due cordoncini
    sui bordi e dodici stelline in rilievo sopra"""
    gold = material("oro_aureola", GOLD, gloss=0.8, rough=0.1, rim=0.5)
    gold_l = material("oro_chiaro", (255, 222, 120), gloss=0.8, rough=0.1, rim=0.5)
    tilt = math.radians(24)
    R = Matrix.Rotation(-tilt, 4, 'X')  # il davanti (verso -y) si abbassa: si vede da sopra
    # la fascia: una sezione ellittica larga e sottile girata intorno all'asse verticale
    prof = []
    for k in range(24):
        a = 2 * math.pi * k / 24
        prof.append((0.305 + math.cos(a) * 0.056, math.sin(a) * 0.024))
    prof.append(prof[0])
    lathe(col, "fascia", prof, gold, seg=96, caps=False).data.transform(R)
    for r in (0.25, 0.36):
        o = torus(col, f"cordoncino{r}", Vector((0, 0, 0.012)), (0, 0, 1), r, r, 0.009, gold_l, seg=96, rseg=8)
        o.data.transform(R)
    for k in range(12):
        a = 2 * math.pi * k / 12
        o = sphere(col, f"stella{k}", Vector((math.cos(a) * 0.305, math.sin(a) * 0.305, 0.022)), 0.017, gold_l, scale=(1, 1, 0.5), seg=(4, 4))
        o.data.transform(R)


def build_piuma(col):
    """La piuma: il rachide scuro che si assottiglia (il calamo più chiaro in fondo), i due vessilli diversi come in una
    penna remigante (a destra largo e bianco, a sinistra stretto e grigio), incurvati e con le barbe che puntano verso la
    cima, le righe delle barbe e un ciuffo di piumino alla base"""
    white = material("piuma_bianca", (252, 252, 252), gloss=0.2, rough=0.45, rim=0.75)
    grey = material("piuma_grigia", (220, 224, 232), gloss=0.2, rough=0.45, rim=0.75)
    line_w = material("barbe_bianche", (226, 228, 236), gloss=0.15, rough=0.5, rim=0.8)
    line_g = material("barbe_grigie", (196, 200, 212), gloss=0.15, rough=0.5, rim=0.8)
    shaft_m = material("rachide", STEEL_DARK, gloss=0.4, rough=0.3, rim=0.7)
    calamus = material("calamo", (176, 172, 160), gloss=0.5, rough=0.2, rim=0.7)
    base, tip = Vector((-0.3, 0, -0.44)), Vector((0.2, 0, 0.36))
    d = (tip - base).normalized()
    L = (tip - base).length
    right = Vector((d.z, 0, -d.x))  # a destra e in basso nel piano dell'icona

    def shaft(s):
        return base + d * (L * s) + Vector((0, -0.03 * math.sin(math.pi * s), 0)) + right * (0.02 * math.sin(math.pi * s))
    s0 = 0.12

    def width(x, a, b, wmax):
        if x <= 0 or x >= 1:
            return 0.0
        peak = (a / (a + b)) ** a * (b / (a + b)) ** b
        return wmax * (x ** a) * ((1 - x) ** b) / peak

    def vane(sign, a, b, wmax):
        def fn(sa, ta):
            ss = s0 + (1.0 - s0) * sa
            x = (ss - s0) / (1.0 - s0)
            w = width(x, a, b, wmax) * ta
            q = shaft(ss) + right * (sign * (0.006 + w)) + d * (0.35 * w)
            return q + Vector((0, 0.03 * ta * ta + 0.004 * ta, 0))
        return fn
    vr = vane(1, 0.5, 0.9, 0.2)
    vl = vane(-1, 0.8, 0.85, 0.11)
    splits_r, splits_l = (), ()
    grid_surface(col, "vessillo_destro", vr, 100, 12, white, thickness=0.004)
    grid_surface(col, "vessillo_sinistro", vl, 100, 10, grey, thickness=0.004)
    # le righe delle barbe, dipinte un filo davanti
    for k in range(11):
        sa = 0.06 + 0.085 * k
        if any(abs(sa - sp) < 0.03 for sp in splits_r):
            continue
        ribbon_on(col, f"barba_d{k}", lambda u, v, f=vr: f(u, v), [(sa, 0.08), (sa, 0.92)], 0.004, line_w, lift=0.0035)
    for k in range(9):
        sa = 0.1 + 0.09 * k
        if any(abs(sa - sp) < 0.03 for sp in splits_l):
            continue
        ribbon_on(col, f"barba_s{k}", lambda u, v, f=vl: f(u, v), [(sa, 0.08), (sa, 0.92)], 0.004, line_g, lift=0.0035)
    # il rachide: dal calamo chiaro alla punta sottile
    ss = [i / 30 for i in range(31)]
    taper_tube(col, "rachide", [shaft(x) + Vector((0, -0.004, 0)) for x in ss if x >= s0 - 0.01],
               [0.011 * (1 - 0.8 * x) + 0.002 for x in ss if x >= s0 - 0.01], shaft_m)
    cal = [base + d * (L * x) - right * 0.0 for x in (-0.06, 0.0, 0.05, s0)]
    taper_tube(col, "calamo", [tuple(c) for c in cal], [0.01, 0.013, 0.013, 0.012], calamus)
    # il piumino alla base: fili morbidi e arricciati
    import random
    rng = random.Random(7)
    for k in range(5):
        side = 1 if k % 2 else -1
        st = rng.uniform(s0 - 0.01, s0 + 0.05)
        p0 = shaft(st)
        ang = rng.uniform(0.3, 1.1)
        pts = []
        for i in range(7):
            t = i / 6
            q = p0 + right * (side * 0.06 * t) - d * (0.03 * t * ang) + Vector((0, 0.006 * math.sin(t * 4 + k), 0.008 * math.sin(t * 5 + k)))
            pts.append(tuple(q))
        taper_tube(col, f"piumino{k}", pts, [0.012 * (1 - 0.75 * i / 6) for i in range(7)], grey if side < 0 else white, seg=8)


def build_pace_eterna(col):
    """Pace eterna: la colomba bianca in volo col ramo d'ulivo nel becco; il corpo morbido (petto, dorso, collo e testa
    fusi), l'occhio, il becco d'oro con la cera, le due ali alzate con le remiganti a ventaglio, la coda a ventaglio, il
    ramoscello con le foglie strette argentate e due olive"""
    white = material("bianco_piuma", (252, 252, 250), gloss=0.2, rough=0.45, rim=0.75)
    wing = material("ala", (226, 230, 238), gloss=0.2, rough=0.45, rim=0.75)
    wing_d = material("ala_scura", (206, 212, 224), gloss=0.2, rough=0.45, rim=0.8)
    gold = material("oro_becco", GOLD, gloss=0.55, rough=0.2, rim=0.6)
    cere = material("cera", (246, 236, 220), gloss=0.2, rough=0.45, rim=0.75)
    eye_m = material("occhio", INK, gloss=0.8, rough=0.05, rim=0.9)
    stem_m = material("ramo", (60, 120, 60), gloss=0.25, rough=0.35, rim=0.8)
    leaf_m = material("foglia_ulivo", (90, 160, 80), gloss=0.35, rough=0.3, rim=0.75)
    olive_m = material("oliva", (70, 100, 40), gloss=0.6, rough=0.15, rim=0.7)
    # il corpo: petto, dorso, collo, testa e attacco della coda, ellissoidi fusi in una pelle sola (rifusi coi voxel e lisciati)
    bm = bmesh.new()
    for c, r in (((0.0, 0, -0.06), (0.25, 0.12, 0.13)), ((0.1, 0, -0.07), (0.13, 0.12, 0.12)), ((0.18, 0, 0.0), (0.075, 0.07, 0.09)),
                 ((0.22, 0, 0.04), (0.09, 0.08, 0.085)), ((-0.22, 0, -0.04), (0.11, 0.05, 0.04))):
        g = bmesh.ops.create_uvsphere(bm, u_segments=32, v_segments=16, radius=1)
        vs = [v for v in g['verts']]
        bmesh.ops.scale(bm, vec=r, verts=vs)
        bmesh.ops.translate(bm, vec=c, verts=vs)
    tmp = link(col, "corpo_pezzi", bm, white)
    rm = tmp.modifiers.new("fondi", 'REMESH')
    rm.mode = 'VOXEL'
    rm.voxel_size = 0.007
    sm = tmp.modifiers.new("liscia", 'SMOOTH')
    sm.factor, sm.iterations = 0.9, 8
    bpy.context.view_layer.update()
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(tmp.evaluated_get(dg))
    bpy.data.objects.remove(tmp)
    body = bpy.data.objects.new("corpo", me)
    col.objects.link(body)
    me.materials.clear()
    me.materials.append(white)
    for poly in me.polygons:
        poly.use_smooth = True
    # l'occhio (dai due lati), il becco con la cera
    for sy in (-1, 1):
        sphere(col, f"occhio{sy}", Vector((0.245, sy * 0.068, 0.058)), 0.016, eye_m, seg=(12, 6))
    beak = [(0.0, 0.0), (0.026, 0.0), (0.022, 0.04), (0.012, 0.075), (0.0, 0.09)]
    lathe(col, "becco", beak, gold, seg=20).data.transform(Matrix.Translation((0.295, 0, 0.022)) @ Matrix.Rotation(math.pi / 2, 4, 'Y') @
                                                              Matrix.Scale(0.8, 4, (0, 1, 0)))
    sphere(col, "cera", Vector((0.302, 0, 0.036)), 0.02, cere, scale=(1.2, 0.8, 0.6), seg=(12, 6))

    # le ali: la sagoma con le remiganti a ventaglio sul bordo di dietro, alzate e aperte a V
    def wing_outline():
        pts = [(0.08, 0.0), (0.0, -0.06), (-0.08, -0.2), (-0.16, -0.36)]
        # il bordo di dietro: dal vertice in giù, con le punte delle penne
        tipp, root = Vector((-0.16, -0.36)), Vector((-0.11, 0.0))
        for k in range(1, 8):
            a = tipp.lerp(root, k / 8)
            b_ = tipp.lerp(root, (k + 0.5) / 8)
            pts.append((a.x - 0.035, a.y + 0.012))
            pts.append((b_.x, b_.y))
        pts.append((-0.11, 0.0))
        return pts
    for sy, tiltw in ((1, math.radians(28)), (-1, math.radians(-14))):
        m = wing_d if sy > 0 else wing
        o = pk.pillow(col, f"ala{sy}", wing_outline(), m, thickness=0.035, falloff=0.04, spacing=0.008)
        o.data.transform(Matrix.Translation((0, sy * 0.02, -0.0)) @ Matrix.Rotation(tiltw, 4, 'X'))
        if sy < 0:
            for k in range(5):  # le righe delle penne sull'ala davanti
                a = Vector((-0.16, -0.36)).lerp(Vector((-0.11, 0.0)), (k + 0.7) / 6.2)
                b_ = a.lerp(Vector((0.03, -0.05)), 0.55)
                pa, pb = Vector((a.x, 0, -a.y)), Vector((b_.x, 0, -b_.y))
                q = [pa.lerp(pb, i / 6) for i in range(7)]
                rot = Matrix.Rotation(tiltw, 4, 'X')
                tube_path(col, f"penna{k}", [tuple(rot @ (v + Vector((0, -0.02 - 0.012, 0)))) for v in q], 0.003, wing_d, seg=5)
    # la coda a ventaglio, dietro
    tail = [(-0.22, 0.02), (-0.42, -0.08), (-0.425, -0.02), (-0.44, 0.04), (-0.425, 0.1), (-0.41, 0.17), (-0.22, 0.09)]
    pk.pillow(col, "coda", tail, white, thickness=0.03, falloff=0.04, spacing=0.008)
    for k in range(3):
        v = -0.04 + 0.07 * k
        tube_path(col, f"riga_coda{k}", [(-0.25, -0.017, -(0.05 + v * 0.3)), (-0.4, -0.012, -(v * 1.0 + 0.02))], 0.0025, wing_d, seg=5)
    # il ramoscello d'ulivo nel becco
    stem = [(0.33, -0.004, 0.025), (0.29, -0.02, -0.04), (0.24, -0.035, -0.12), (0.18, -0.04, -0.2)]
    tube_path(col, "ramoscello", stem, 0.007, stem_m, seg=6)
    for k, (t, ang, side) in enumerate(((0.2, 0.6, 1), (0.35, -0.5, -1), (0.55, 0.7, 1), (0.72, -0.6, -1), (0.92, 0.2, 1))):
        i = min(int(t * 3), 2)
        a, b_ = Vector(stem[i]), Vector(stem[i + 1])
        q = a.lerp(b_, t * 3 - i)
        dd = (b_ - a).normalized()
        out = Vector((dd.z, 0, -dd.x)) * side
        leaf_dir = (out + dd * 0.6).normalized()
        o = sphere(col, f"foglia{k}", Vector((0, 0, 0)), 0.05, leaf_m, scale=(1, 0.12, 0.28), seg=(16, 8))
        o.data.transform(Matrix.Translation(q + leaf_dir * 0.045 + Vector((0, -0.006, 0))) @ Matrix.Rotation(math.atan2(-leaf_dir.z, leaf_dir.x), 4, 'Y'))
    for k, q in enumerate(((0.215, -0.045, -0.16), (0.255, -0.05, -0.1))):
        sphere(col, f"oliva{k}", Vector(q), 0.024, olive_m, scale=(1, 1, 1.25), seg=(14, 8))


def build_holy_mantle(col):
    """Holy mantle: un mantello col cappuccio, vuoto, fatto di luce: la stoffa color avorio con le pieghe che si allargano
    in basso, aperto davanti dove si vede la luce che c'è dentro, i bordi d'oro lungo
    l'apertura e l'orlo d'oro in fondo"""
    cloth = material("tela", (250, 246, 230), gloss=0.15, rough=0.5, rim=0.6)
    light = material("luce", (255, 244, 190), gloss=0.0, rough=1.0, rim=0.0)
    gold = material("oro_mantello", GOLD, gloss=0.7, rough=0.15)
    z_top, z_bot = 0.372, -0.4

    def rad(z):  # il raggio del mantello a ogni altezza: il cappuccio tondo, il collo stretto, la gonna che si allarga
        if z > 0.18:
            t = (z - 0.28) / 0.1
            return max(0.0, 0.105 * math.sqrt(max(0.0, 1 - t * t))) if t > 0 else 0.105 - 0.03 * ((0.28 - z) / 0.1) ** 2
        t = (0.18 - z) / (0.18 - z_bot)
        return 0.075 + 0.245 * t ** 0.85

    def edge_angle(z):  # mezza apertura davanti (dal davanti, -y): stretta sotto il collo, larga in fondo
        if z > 0.16:
            return 0.0
        t = (0.16 - z) / (0.16 - z_bot)
        x_edge = 0.11 + 0.15 * t
        return math.acos(max(-1.0, min(1.0, x_edge / max(rad(z), 1e-3))))

    def fold(th, z):
        t = max(0.0, (0.15 - z) / (0.15 - z_bot))
        return 1 + 0.07 * t * math.sin(7 * th + 0.6) + 0.03 * t * math.sin(13 * th)

    def P_(a, b):  # a: intorno (da un bordo dell'apertura all'altro, passando dietro), b: dall'alto in basso
        z = z_top - (z_top - z_bot) * b
        e = edge_angle(z)
        # th = 0 è il davanti (-y); da e a 2pi - e
        th = e + (2 * math.pi - 2 * e) * a
        r = rad(z) * fold(th, z)
        return Vector((math.sin(th) * r, -math.cos(th) * r * 0.75, z))
    o = grid_surface(col, "mantello", P_, 96, 60, cloth, thickness=0.012, face_viewer=False)
    sphere(col, "cima", Vector((0, 0, 0.366)), 0.04, cloth, scale=(1, 0.75, 0.5), seg=(16, 8))
    # dentro: la luce (un cono un po' più stretto, che si vede dall'apertura)
    prof = [(0.0, -0.38)] + [(rad(z) * 0.82, z) for z in [-0.38 + 0.6 * i / 20 for i in range(21)]] + [(0.0, 0.22)]
    o = lathe(col, "luce_dentro", prof, light, seg=48)
    for v in o.data.vertices:
        v.co.y *= 0.75
    o.data.update()
    # i bordi d'oro lungo l'apertura e l'orlo in fondo
    for sgn in (-1, 1):
        pts = []
        for i in range(31):
            z = 0.16 - (0.16 - z_bot) * i / 30
            th = edge_angle(z) if sgn > 0 else 2 * math.pi - edge_angle(z)
            r = rad(z) * fold(th, z)
            pts.append((math.sin(th) * r, -math.cos(th) * r * 0.75 - 0.004, z))
        tube_path(col, f"bordo{sgn}", pts, 0.016, gold, seg=8)
    hem = []
    e = edge_angle(z_bot)
    for i in range(97):
        th = e + (2 * math.pi - 2 * e) * i / 96
        r = rad(z_bot) * fold(th, z_bot)
        hem.append((math.sin(th) * r, -math.cos(th) * r * 0.75, z_bot))
    tube_path(col, "orlo", hem, 0.014, gold, seg=8)
    # il fermaglio d'oro sotto il collo
    sphere(col, "fermaglio", Vector((0, -0.07, 0.165)), 0.026, gold, scale=(1, 0.6, 1), seg=(14, 8))


def build_eucarestia(col):
    """L'eucarestia: l'ostia (sottile, con la croce e il cerchio in rilievo) nella lunetta d'oro, dietro la raggiera
    dell'ostensorio: dodici raggi dritti con la stellina in punta e, in mezzo, dodici raggi più corti mossi come fiamme"""
    host = material("ostia", (250, 244, 222), gloss=0.15, rough=0.45, rim=0.7)
    relief = material("ostia_rilievo", (210, 190, 140), gloss=0.15, rough=0.45, rim=0.8)
    gold = material("oro_raggi", GOLD, gloss=0.75, rough=0.12)
    gold_d = material("oro_scuro", (200, 150, 50), gloss=0.65, rough=0.18)
    face = Matrix.Rotation(math.pi / 2, 4, 'X')
    lathe(col, "ostia", [(0.0, -0.012), (0.25, -0.012), (0.258, -0.006), (0.258, 0.006), (0.25, 0.012), (0.0, 0.012)], host, seg=72).data.transform(face)
    lathe(col, "cerchio", [(0.215, -0.0125), (0.218, -0.016), (0.226, -0.016), (0.229, -0.0125), (0.215, -0.0125)], relief, seg=72, caps=False).data.transform(face)
    box_between(col, "croce_v", P(0, -0.15, -0.017), P(0, 0.15, -0.017), 0.04, 0.01, relief, bevel=0.003)
    box_between(col, "croce_h", P(-0.1, -0.05, -0.017), P(0.1, -0.05, -0.017), 0.04, 0.01, relief, bevel=0.003)
    # la lunetta: l'anello d'oro che tiene l'ostia, con le perline
    torus(col, "lunetta", Vector((0, 0, 0)), (0, 1, 0), 0.27, 0.27, 0.017, gold, seg=96, rseg=10)
    for k in range(36):
        a = 2 * math.pi * k / 36
        sphere(col, f"perlina{k}", Vector((math.cos(a) * 0.295, 0.004, math.sin(a) * 0.295)), 0.009, gold_d, seg=(8, 4))
    # la raggiera dietro
    for k in range(12):
        a = k * math.pi / 6
        d = Vector((math.cos(a), 0, math.sin(a)))
        n = Vector((-math.sin(a), 0, math.cos(a)))
        base = d * 0.3 + Vector((0, 0.012, 0))
        tip = d * 0.44 + Vector((0, 0.012, 0))
        pts = [base - n * 0.022, tip - n * 0.008, tip + d * 0.012, tip + n * 0.008, base + n * 0.022]
        slab(col, f"raggio{k}", [(q.x, -q.z) for q in pts], gold, 0.014, 0.005, bevel=0.003, segs=1)
        sphere(col, f"stellina{k}", tip + d * 0.02, 0.016, gold, scale=(1, 0.6, 1), seg=(4, 4))
        # il raggio a fiamma, a metà tra due dritti, ondeggiante
        a2 = a + math.pi / 12
        d2 = Vector((math.cos(a2), 0, math.sin(a2)))
        n2 = Vector((-math.sin(a2), 0, math.cos(a2)))
        left, right = [], []
        for i in range(13):
            t = i / 12
            c = d2 * (0.3 + 0.09 * t) + n2 * (0.012 * math.sin(t * math.pi * 2))
            w = 0.016 * (1 - t) + 0.002
            left.append(c - n2 * w)
            right.append(c + n2 * w)
        pts = left + list(reversed(right))
        slab(col, f"fiamma{k}", [(q.x, -q.z) for q in pts], gold_d, 0.01, 0.012, bevel=0.002, segs=1)


def build_golden_requiem(col):
    """Golden requiem: una freccia d'oro; la punta sfaccettata con le alette, l'asta con gli anelli, il rubino tagliato
    nella sua montatura a metà, le penne d'oro più scuro in coda e la cocca"""
    gold = material("oro_freccia", GOLD, gloss=0.75, rough=0.12)
    gold_d = material("oro_penne", (200, 160, 40), gloss=0.6, rough=0.2)
    ruby = material("rubino", (220, 40, 60), gloss=0.9, rough=0.05, rim=0.6)
    d = Vector((1, 0, 1)).normalized()
    n = Vector((-1, 0, 1)).normalized()
    tail, head0 = Vector((-0.34, 0, -0.34)), Vector((0.22, 0, 0.22))
    cylinder_between(col, "asta", tail, head0, 0.032, gold, seg=20)
    for k, t in enumerate((0.08, 0.13, 0.86, 0.91)):  # gli anelli
        q = tail.lerp(head0, t)
        cylinder_between(col, f"anello{k}", q - d * 0.01, q + d * 0.01, 0.041, gold_d, seg=20)
    # la punta: un rombo sfaccettato (le alette all'indietro), col filo davanti e dietro
    T = Vector((0.36, 0, 0.36))
    B1, B2 = Vector((0.12, 0, 0.28)), Vector((0.28, 0, 0.12))
    N = Vector((0.22, 0, 0.22))
    F, K = (T + N) / 2 + Vector((0, -0.045, 0)), (T + N) / 2 + Vector((0, 0.045, 0))
    bm = bmesh.new()
    vt, v1, vn, v2, vf, vk = [bm.verts.new(tuple(p)) for p in (T, B1, N, B2, F, K)]
    for a, b in ((vt, v1), (v1, vn), (vn, v2), (v2, vt)):
        bm.faces.new((a, b, vf))
        bm.faces.new((b, a, vk))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    link(col, "punta", bm, gold)
    # le penne: due ai lati nel piano e una dietro, a forma di foglia, con la nervatura
    for k, side in enumerate((n, -n, Vector((0, 1, 0)))):
        sc = 1.0 if k < 2 else 0.8
        pts = [tail + d * 0.24 + side * 0.03, tail + d * 0.1 + side * (0.03 + 0.07 * sc), tail + d * -0.02 + side * (0.03 + 0.085 * sc),
               tail + d * 0.0 + side * 0.03]
        bm = bmesh.new()
        vs = [bm.verts.new(tuple(p)) for p in pts]
        bm.faces.new(vs)
        bmesh.ops.solidify(bm, geom=bm.faces[:], thickness=0.012)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        link(col, f"penna{k}", bm, gold_d)
        off = Vector((0, -0.007, 0)) if k < 2 else Vector((0.0, 0, 0))
        for j in range(3):  # le barbe incise
            a = tail + d * (0.05 + 0.06 * j) + side * 0.035
            b = a + side * (0.05 * sc) - d * 0.03
            box_between(col, f"barba{k}{j}", a + off, b + off, 0.005, 0.003, gold, bevel=0.0)
    # la cocca in fondo
    cylinder_between(col, "cocca", tail - d * 0.05, tail, 0.036, gold_d, seg=16)
    for sgn in (-1, 1):
        box_between(col, f"cocca{sgn}", tail - d * 0.05 + n * sgn * 0.022, tail - d * 0.09 + n * sgn * 0.026, 0.018, 0.03, gold_d, bevel=0.004)
    # il rubino: la montatura d'oro a corona e la pietra tagliata (tavola, corona, padiglione) che guarda chi guarda
    c = Vector((-0.02, 0, -0.02))
    face = Matrix.Translation(c) @ Matrix.Rotation(math.pi / 2, 4, 'X')
    lathe(col, "castone", [(0.0, -0.03), (0.07, -0.03), (0.088, -0.01), (0.088, 0.02), (0.075, 0.03), (0.0, 0.03)], gold, seg=32).data.transform(face)
    for k in range(6):  # le griffe
        a = 2 * math.pi * k / 6
        q = c + Vector((math.cos(a) * 0.072, -0.045, math.sin(a) * 0.072))
        sphere(col, f"griffa{k}", q, 0.014, gold, scale=(1, 1.3, 1), seg=(8, 4))
    gem = [(0.0, -0.02), (0.07, -0.035), (0.072, -0.04), (0.05, -0.065), (0.0, -0.07)]
    lathe(col, "rubino", [(r, -z) for r, z in gem][::-1], ruby, seg=8).data.transform(face)


def build_redenzione(col):
    """Redenzione: la clessidra d'oro, vuota (nel gioco la sabbia vera: assets/models/redenzione.profile), le basi
    d'oro sbalzate, quattro colonnine tortili, le ampolle di vetro, e l'aureola sopra, inclinata, su tre perni"""
    gold = material("oro_redenzione", GOLD, gloss=0.75, rough=0.12)
    gold_d = material("oro_scuro", (200, 150, 50), gloss=0.65, rough=0.18)
    glass = material("vetro", (215, 235, 245), gloss=0.7, rough=0.08, rim=0.95, alpha=0.05)
    for zc, sgn in ((0.36, 1), (-0.36, -1)):  # le basi: dischi coi bordi rigonfi
        prof = [(0.0, -0.03), (0.23, -0.03), (0.245, -0.02), (0.248, 0.0), (0.245, 0.02), (0.23, 0.03), (0.0, 0.03)]
        lathe(col, f"base{sgn}", [(r, z * sgn) for r, z in prof][::sgn], gold, seg=72, center=(0, 0, zc))
        torus(col, f"cordone{sgn}", Vector((0, 0, zc)), (0, 0, 1), 0.248, 0.248, 0.01, gold_d, seg=72, rseg=8)
    for k in range(4):  # le colonnine tortili
        a = 2 * math.pi * k / 4 + math.pi / 4
        x, y = math.cos(a) * 0.2, math.sin(a) * 0.2
        for j in range(2):
            pts = []
            for i in range(41):
                z = -0.33 + 0.66 * i / 40
                w = z * 28 + j * math.pi
                pts.append((x + math.cos(w) * 0.008, y + math.sin(w) * 0.008, z))
            tube_path(col, f"colonna{k}{j}", pts, 0.011, gold, seg=8)
        for z in (-0.32, 0.32):
            sphere(col, f"pomo{k}{z}", Vector((x, y, z)), 0.02, gold_d, seg=(12, 6))

    def radius(z):
        t = abs(z) / 0.33
        return max(0.022, 0.02 + 0.16 * math.sin(min(1.0, t * 1.08) * math.pi * 0.5) ** 0.9 * (1 - max(0.0, t - 0.88) * 3))
    outer = [(0.0, -0.33)] + [(radius(-0.33 + 0.66 * i / 40), -0.33 + 0.66 * i / 40) for i in range(1, 40)] + [(0.0, 0.33)]
    lathe(col, "ampolle", outer, glass, seg=48)
    wall = 0.008
    inner = [(max(0.0, r - wall), z) for r, z in outer]
    inner = [(0.0, -0.33 + wall)] + [(r, z) for r, z in inner[1:-1] if -0.33 + wall < z < 0.33 - wall] + [(0.0, 0.33 - wall)]
    o2 = lathe(col, "ampolle_dentro", inner, glass, seg=48)
    bm = bmesh.new()
    bm.from_mesh(o2.data)
    bmesh.ops.reverse_faces(bm, faces=bm.faces)
    bm.to_mesh(o2.data)
    bm.free()
    path = os.path.normpath(os.path.join(os.path.dirname(HERE), "..", "assets", "models", "redenzione.profile"))
    with open(path, "w", encoding="utf-8", newline=chr(10)) as f:
        f.write("# Studify: l'interno delle ampolle della clessidra di Redenzione (tools/models/items.py): raggio e altezza, dal basso" + chr(10))
        for r, z in inner:
            f.write("%.4f %.4f" % (r, z) + chr(10))
    # l'aureola sopra, inclinata verso chi guarda, su tre perni di altezza diversa
    tilt = math.radians(15)
    hc = Vector((0, 0, 0.46))
    R = Matrix.Translation(hc) @ Matrix.Rotation(-tilt, 4, 'X')
    o = torus(col, "aureola", Vector((0, 0, 0)), (0, 0, 1), 0.19, 0.19, 0.022, gold, seg=72, rseg=10)
    o.data.transform(R)
    for k in range(3):
        a = 2 * math.pi * k / 3 + math.pi / 2
        q = R @ Vector((math.cos(a) * 0.19, math.sin(a) * 0.19, 0))
        cylinder_between(col, f"perno{k}", Vector((q.x, q.y, 0.385)), q, 0.009, gold_d, seg=10)


def build_d6(col):
    """Il D6: un dado rosso smaltato e lucido con gli spigoli molto arrotondati, i puntini bianchi incassati su tutte le
    facce (le opposte fanno 7), davanti il 6 dell'icona; dietro l'1 è un grande puntino d'oro"""
    red = material("rosso", (200, 40, 50), gloss=0.65, rough=0.12, rim=0.7)
    white = material("bianco", (250, 250, 248), gloss=0.5, rough=0.2, rim=0.75)
    gold = material("oro_puntino", GOLD, gloss=0.75, rough=0.12)
    h = 0.3
    rounded_box(col, "cubo", (h, h, h), 0.075, red, segs=6)
    pips = {2: [(-1, -1), (1, 1)], 3: [(-1, -1), (0, 0), (1, 1)], 4: [(-1, -1), (1, 1), (1, -1), (-1, 1)],
            5: [(-1, -1), (1, 1), (1, -1), (-1, 1), (0, 0)], 6: [(-1, -1), (-1, 0), (-1, 1), (1, -1), (1, 0), (1, 1)]}
    # le facce: davanti (-y) 6 (due colonne come nell'icona), dietro 1, sopra 2, sotto 5, destra 3, sinistra 4
    faces = {6: (Vector((0, -1, 0)), Vector((1, 0, 0)), Vector((0, 0, 1))), 2: (Vector((0, 0, 1)), Vector((1, 0, 0)), Vector((0, 1, 0))),
             5: (Vector((0, 0, -1)), Vector((1, 0, 0)), Vector((0, -1, 0))), 3: (Vector((1, 0, 0)), Vector((0, 1, 0)), Vector((0, 0, 1))),
             4: (Vector((-1, 0, 0)), Vector((0, -1, 0)), Vector((0, 0, 1)))}
    for n, (nrm, ax_u, ax_v) in faces.items():
        for k, (pu, pv) in enumerate(pips[n]):
            su, sv = (0.13, 0.15) if n == 6 else (0.15, 0.15)
            c = nrm * h + ax_u * (pu * su) + ax_v * (pv * sv)
            rot = nrm.to_track_quat('Z', 'Y').to_matrix().to_4x4()
            o = lathe(col, f"punto{n}_{k}", [(0.0, -0.012), (0.054, -0.012), (0.056, 0.0), (0.054, 0.0012), (0.0, 0.0008)], white, seg=24)
            o.data.transform(Matrix.Translation(c) @ rot)
    c = Vector((0, h, 0))
    o = lathe(col, "punto_oro", [(0.0, -0.012), (0.1, -0.012), (0.108, 0.0), (0.104, 0.003), (0.0, 0.002)], gold, seg=40)
    o.data.transform(Matrix.Translation(c) @ Vector((0, 1, 0)).to_track_quat('Z', 'Y').to_matrix().to_4x4())


def build_quadrifoglio(col):
    """Il quadrifoglio: quattro foglie a cuore (la punta al centro, i lobi fuori) un po' a coppa, coi due verdi
    dell'icona, la V chiara dipinta e la nervatura; il gambo che si assottiglia e si piega, il bottone al centro"""
    g1 = material("foglia_chiara", (96, 196, 112), gloss=0.3, rough=0.35, rim=0.75)
    g2 = material("foglia_scura", (70, 170, 84), gloss=0.3, rough=0.35, rim=0.75)
    stem_m = material("gambo", (60, 140, 70), gloss=0.25, rough=0.4, rim=0.8)
    pale = material("foglia_segno", (176, 226, 170), gloss=0.2, rough=0.4, rim=0.8)
    vein = material("nervatura", (56, 130, 66), gloss=0.2, rough=0.4, rim=0.8)
    cu, cv = 0.0, -0.06
    leaves = []
    for k in range(4):
        a = k * math.pi / 2 + math.pi / 4
        du, dv = math.cos(a), math.sin(a)
        pu, pv = -dv, du

        def to_uv(s_, w_, du=du, dv=dv, pu=pu, pv=pv):
            return (cu + du * s_ + pu * w_, cv + dv * s_ + pv * w_)
        heart = []
        for i in range(64):
            t = 2 * math.pi * i / 64
            x = 16 * math.sin(t) ** 3
            y = 13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)
            heart.append(to_uv((y + 17) / 29 * 0.34 + 0.01, x / 16 * 0.17))
        o = pk.pillow(col, f"foglia{k}", heart, g1 if k % 2 == 0 else g2, thickness=0.028, falloff=0.03, spacing=0.008)
        for v in o.data.vertices:  # a coppa: i lobi fuori vengono un po' avanti
            su = (v.co.x - cu) * du + (-v.co.z - cv) * dv
            v.co.y -= 0.12 * max(0.0, su) ** 2 + 0.02 * math.sin(su * 20 + k)
        o.data.update()
        leaves.append((o, to_uv))
    tree = surface_tree([o for o, _ in leaves])
    for k, (o, to_uv) in enumerate(leaves):
        paint_stroke(col, f"segno{k}", tree, [to_uv(0.16 + 0.08 * t * t, 0.095 * t) for t in [i / 8 - 1 for i in range(17)]], 0.018, pale,
                     lift=0.003)
        paint_stroke(col, f"nervatura{k}", tree, [to_uv(0.03, 0.0), to_uv(0.29, 0.0)], 0.008, vein, lift=0.004)
    sphere(col, "bottone", Vector((cu, -0.04, -cv)), 0.05, stem_m, scale=(1, 0.6, 1), seg=(16, 8))
    pts = [(0.0, 0.0, 0.06), (0.02, 0.02, -0.06), (0.06, 0.02, -0.2), (0.1, 0.0, -0.32), (0.14, -0.02, -0.42)]
    from mathutils.geometry import interpolate_bezier
    sm = []
    for i in range(len(pts) - 1):
        a, b = Vector(pts[i]), Vector(pts[i + 1])
        pa, pb = Vector(pts[max(i - 1, 0)]), Vector(pts[min(i + 2, len(pts) - 1)])
        sm += interpolate_bezier(a, a + (b - pa) / 6, b - (pb - a) / 6, b, 6)[:-1]
    sm.append(Vector(pts[-1]))
    taper_tube(col, "gambo", sm, [0.026 - 0.01 * i / (len(sm) - 1) for i in range(len(sm))], stem_m)


def build_more_options(col):
    """More options: tre carte a ventaglio (blu dietro, viola in mezzo più alta, verde davanti), ognuna con l'etichetta
    chiara in alto, le righe di testo e il rombo al centro; davanti il + bianco"""
    cols = [("blu_carta", (84, 150, 220)), ("viola_carta", (168, 104, 220)), ("carta_verde", (96, 196, 112))]
    ink = material("inchiostro", INK, gloss=0.2, rough=0.4, rim=0.9)
    white = material("bianco", (250, 250, 248), gloss=0.5, rough=0.2, rim=0.75)
    for k, (nm, rgb) in enumerate(cols):
        m = material(nm, rgb, gloss=0.45, rough=0.2, rim=0.7)
        pale = material(nm + "_chiaro", tuple(int(c + (255 - c) * 0.6) for c in rgb), gloss=0.3, rough=0.3, rim=0.8)
        u = -0.18 + 0.18 * k
        top = -0.3 + abs(k - 1) * 0.06
        y0 = 0.04 - 0.04 * k
        ang = math.radians((1 - k) * 6)
        piv = Matrix.Translation((u, 0, -(top + 0.5))) @ Matrix.Rotation(ang, 4, 'Y') @ Matrix.Translation((-u, 0, top + 0.5))
        parts = [slab(col, f"carta{k}", rounded_rect_outline(u - 0.13, top, 0.26, 0.5, 0.15, 6), m, 0.014, y0, bevel=0.004, segs=2),
                 slab(col, f"etichetta{k}", rounded_rect_outline(u - 0.09, top + 0.06, 0.18, 0.08, 0.3, 4), pale, 0.003, y0 - 0.002, bevel=0.0),
                 slab(col, f"rombo{k}", [(u, top + 0.2), (u + 0.05, top + 0.28), (u, top + 0.36), (u - 0.05, top + 0.28)], pale, 0.003, y0 - 0.002, bevel=0.0)]
        for j in range(2):  # le righe di testo sull'etichetta
            parts.append(box_between(col, f"riga{k}{j}", P(u - 0.06, top + 0.085 + 0.03 * j, y0 - 0.004), P(u + 0.06 - 0.03 * j, top + 0.085 + 0.03 * j, y0 - 0.004),
                                     0.01, 0.002, m, bevel=0.0))
        for o in parts:
            o.data.transform(piv)
    # il + bianco davanti
    for name, (w, d, y, m) in (("piu", (0.05, 0.03, -0.08, white)),):
        box_between(col, name + "_v", P(0, 0.17 - (w - 0.045), y), P(0, 0.33 + (w - 0.045), y), w, d, m, bevel=0.008)
        box_between(col, name + "_h", P(-0.08 - (w - 0.045), 0.25, y), P(0.08 + (w - 0.045), 0.25, y), w, d, m, bevel=0.008)


def build_void(col):
    """Void: il buco nero; la sfera nera dell'orizzonte, l'anello di luce lilla intorno, tre bracci del disco che
    spiraleggiano verso il centro (viola sempre più scuri e sottili, a profondità diverse) e qualche detrito risucchiato"""
    black = material("nero", (6, 4, 10), gloss=0.1, rough=0.6, rim=0.0)
    ring = material("viola_anello", (220, 180, 255), gloss=0.5, rough=0.2, rim=0.5)
    arms = [material("viola_disco", (150, 90, 220), gloss=0.4, rough=0.25, rim=0.6), material("viola_scuro", (110, 70, 170), gloss=0.4, rough=0.25, rim=0.65),
            material("viola_profondo", (80, 55, 120), gloss=0.4, rough=0.25, rim=0.7)]
    sphere(col, "orizzonte", Vector((0, 0, 0)), 0.18, black, seg=(40, 20))
    torus(col, "anello", Vector((0, -0.02, 0)), (0, 1, 0), 0.19, 0.19, 0.014, ring, seg=72, rseg=10)
    for k in range(3):
        r_in, w0 = 0.22 + 0.07 * k, 0.04
        th0 = math.radians(-20 + 120 * k)
        span = math.radians(210)

        def fn(a, b, r_in=r_in, th0=th0, span=span, w0=w0, k=k):
            th = th0 + span * a
            taper = math.sin(math.pi * min(1.0, a * 1.1)) ** 0.6
            r = r_in + 0.06 * (1 - a) + w0 * (b - 0.5) * taper
            return Vector((math.cos(th) * r, 0.01 + 0.025 * k + 0.01 * math.sin(a * math.pi), math.sin(th) * r))
        grid_surface(col, f"braccio{k}", fn, 60, 3, arms[k], thickness=0.012)
    import random
    rng = random.Random(11)
    for k in range(10):
        a = rng.uniform(0, 2 * math.pi)
        r = rng.uniform(0.24, 0.44)
        sphere(col, f"detrito{k}", Vector((math.cos(a) * r, rng.uniform(-0.02, 0.04), math.sin(a) * r)), rng.uniform(0.008, 0.016), arms[rng.randrange(3)],
               scale=(1.4, 1, 0.8), seg=(6, 4))


def glyph_mesh(col, name, text, box, mat, front, depth):
    """Una scritta come la glifo dell'icona, ma già mesh (per piegarla su una superficie)"""
    g = pk.glyph(col, name + "_curva", text, box, mat, front, depth)
    bpy.context.view_layer.update()
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(g.evaluated_get(dg))
    me.transform(g.matrix_world)
    bpy.data.objects.remove(g)
    o = bpy.data.objects.new(name, me)
    col.objects.link(o)
    me.materials.clear()
    me.materials.append(mat)
    return o


def build_esc_key(col):
    """Il tasto ESC: un copritasto chiaro scolpito (più largo alla base, la parete davanti inclinata, la cima incavata a
    culla), la scritta ESC stampata che segue l'incavo, sotto lo switch e un pezzo di piastra scura della tastiera"""
    cap = material("plastica_chiara", (230, 230, 236), gloss=0.3, rough=0.3, rim=0.7)
    dark = material("plastica_scura", (60, 60, 70), gloss=0.3, rough=0.3, rim=0.7)
    ink = material("inchiostro", INK, gloss=0.2, rough=0.4, rim=0.9)
    # la piastra con lo switch
    rounded_box(col, "piastra", (0.345, 0.03, 0.29), 0.04, dark, segs=4, center=(0, 0.15, -0.02))
    rounded_box(col, "switch", (0.2, 0.04, 0.2), 0.02, material("switch", (40, 40, 46), gloss=0.3, rough=0.3, rim=0.7), segs=2, center=(0, 0.1, -0.02))
    # il copritasto: una scatola arrotondata suddivisa, poi stretta verso la cima e incavata
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1)
    bmesh.ops.scale(bm, vec=(0.64, 0.2, 0.56), verts=bm.verts)
    bmesh.ops.bevel(bm, geom=bm.edges[:], offset=0.06, segments=5, affect='EDGES', profile=0.5)
    for k in range(-6, 7):
        geom = bm.verts[:] + bm.edges[:] + bm.faces[:]
        bmesh.ops.bisect_plane(bm, geom=geom, plane_co=(k * 0.045, 0, 0), plane_no=(1, 0, 0))
        geom = bm.verts[:] + bm.edges[:] + bm.faces[:]
        bmesh.ops.bisect_plane(bm, geom=geom, plane_co=(0, 0, k * 0.04), plane_no=(0, 0, 1))

    def top_y(x, z):  # la cima: alla y -0.1, incavata a culla lungo x
        return -0.1 + 0.016 * (1 - min(1.0, (x / 0.3) ** 2))
    for v in bm.verts:
        t = (0.1 - v.co.y) / 0.2  # 0 in fondo (dietro), 1 in cima (davanti)
        sx = 1.0 - 0.06 * t
        v.co.x *= sx
        # la base più bassa: il fondo (t=0) va da z -0.28 a 0.28; la cima da -0.2 a 0.3
        z0 = v.co.z
        v.co.z = z0 * (1 - 0.1 * t) + 0.04 * t
        if v.co.y < -0.07:
            v.co.y = top_y(v.co.x, v.co.z) + (v.co.y + 0.1) * 0.3
    bmesh.ops.translate(bm, vec=(0, 0.0, -0.02), verts=bm.verts)
    o = link(col, "copritasto", bm, cap)
    for poly in o.data.polygons:
        poly.use_smooth = True
    # la scritta ESC, piegata sulla culla
    g = glyph_mesh(col, "scritta", "ESC", (-0.17, 0.17, -0.13, 0.04), ink, -0.2, 0.004)
    for v in g.data.vertices:
        off = v.co.y + 0.2
        v.co.y = top_y(v.co.x, v.co.z) - 0.0035 + off


def build_patto_sangue(col):
    """Il patto di sangue: una pergamena srotolata appena ondulata tra i due rotoli (la carta avvolta a spirale sui fianchi,
    i pomelli di legno), tre righe scritte a mano, la goccia di sangue lucida e l'impronta del pollice in sangue"""
    paper = material("pergamena", (234, 222, 190), gloss=0.1, rough=0.5, rim=0.8)
    roll = material("pergamena_rotolo", (214, 200, 170), gloss=0.12, rough=0.5, rim=0.8)
    roll_d = material("pergamena_bordo", (170, 150, 110), gloss=0.1, rough=0.5, rim=0.85)
    ink = material("inchiostro", (80, 84, 96), gloss=0.2, rough=0.4, rim=0.9)
    wood = material("legno_pomello", WOOD_DARK, gloss=0.3, rough=0.3, rim=0.7)
    blood = material("sangue", (200, 30, 40), gloss=0.85, rough=0.06, rim=0.6)
    blood_d = material("sangue_secco", (150, 30, 36), gloss=0.3, rough=0.35, rim=0.8)

    def surf(u, v):
        return Vector((u, 0.012 * math.sin(v * 9 + 0.5) + 0.006 * math.sin(u * 7), -v))
    grid_surface(col, "foglio", lambda a, b: surf(-0.3 + 0.6 * a, -0.33 + 0.66 * b), 30, 40, paper, thickness=0.006)
    for zc in (0.37, -0.37):
        y0 = surf(0, -zc).y + 0.05 * (1 if zc > 0 else 1)
        c = Vector((0, y0 - 0.05, zc))
        cylinder_between(col, f"rotolo{zc}", c + Vector((-0.34, 0, 0)), c + Vector((0.34, 0, 0)), 0.05, roll, seg=32)
        for sx in (-1, 1):  # la spirale della carta sui fianchi e il pomello
            pts = [c + Vector((sx * 0.341, math.cos(t) * (0.012 + 0.036 * t / 12), math.sin(t) * (0.012 + 0.036 * t / 12))) for t in [i * 0.25 for i in range(49)]]
            tube_path(col, f"spirale{zc}{sx}", [tuple(p) for p in pts], 0.003, roll_d, seg=5)
            cylinder_between(col, f"perno{zc}{sx}", c + Vector((sx * 0.33, 0, 0)), c + Vector((sx * 0.38, 0, 0)), 0.018, wood, seg=14)
            sphere(col, f"pomello{zc}{sx}", c + Vector((sx * 0.39, 0, 0)), 0.026, wood, seg=(14, 8))
    # le righe scritte a mano: un tratto che ondeggia
    for k in range(3):
        v = -0.24 + 0.11 * k + 0.0175
        u0, u1 = -0.2, 0.2 - 0.08 * k
        pts = [(u0 + (u1 - u0) * i / 60, v + 0.006 * math.sin(i * 1.7 + k) + 0.004 * math.sin(i * 0.4)) for i in range(61)]
        ribbon_on(col, f"riga{k}", surf, pts, 0.022, ink, lift=0.0045)
    # la goccia di sangue, coricata sulla carta con la punta in su
    drop = [(0.0, -0.07)] + [(0.07 * math.sin(t), -0.07 * math.cos(t)) for t in [math.pi * i / 16 for i in range(1, 9)]]
    drop += [(0.07 * (1 - i / 8) ** 1.4, 0.14 * i / 8) for i in range(1, 9)]
    o = lathe(col, "goccia", drop, blood, seg=32)
    for v in o.data.vertices:  # solo la metà davanti, schiacciata: una goccia posata sulla carta
        v.co.y = min(0.0, v.co.y) * 0.4
    o.data.transform(Matrix.Translation((0.1, surf(0.1, 0.14).y - 0.003, -0.14)))
    # l'impronta del pollice: anelli ovali di sangue secco
    for k in range(5):
        r = 0.012 + 0.014 * k
        pts = [(-0.14 + math.cos(t) * r * 0.75, 0.2 + math.sin(t) * r) for t in [2 * math.pi * i / 40 + k for i in range(37)]]
        ribbon_on(col, f"impronta{k}", surf, pts, 0.007, blood_d, lift=0.004)


def build_corno(col):
    """Il corno dell'abbondanza: un corno intrecciato a fasce arancio e marroni (ognuna un po' gonfia), che si arriccia
    in punta e si apre verso chi guarda; la bocca col bordo e il buio dentro, le monete dentro e quelle che cadono"""
    orange = material("vimini", (236, 140, 50), gloss=0.25, rough=0.4, rim=0.7)
    brown = material("vimini_scuro", (180, 110, 50), gloss=0.25, rough=0.4, rim=0.75)
    inside = material("interno", (70, 40, 20), gloss=0.1, rough=0.6, rim=0.9)

    def path(q):
        a = 0.5 + q * 2.2
        return Vector((-0.1 + math.cos(a) * 0.26, 0.12 * q, -(0.08 - math.sin(a) * 0.26 + q * 0.1)))

    def rad(q):
        return 0.19 * (1 - q * 0.75)
    nb = 8
    for k in range(nb):
        q0, q1 = k / nb, (k + 1) / nb
        qs = [q0 + (q1 - q0) * i / 8 for i in range(9)]
        taper_tube(col, f"fascia{k}", [path(q) for q in qs], [rad(q) * (1 + 0.07 * math.sin(math.pi * (q - q0) / (q1 - q0))) for q in qs],
                   orange if k % 2 == 0 else brown, seg=28)
    # la punta arricciata
    d_end = (path(1.0) - path(0.97)).normalized()
    tip = [path(1.0) + d_end * (0.012 * i) + Vector((0, 0, -0.004 * i * i)) for i in range(5)]
    taper_tube(col, "punta", tip, [rad(1.0) * (1 - 0.5 * i / 4) for i in range(5)], orange, seg=16)
    sphere(col, "pallina", tip[-1] + d_end * 0.012, rad(1.0) * 0.62, brown, seg=(16, 8))
    # la bocca: il bordo arrotolato e il buio dentro
    m0, t0 = path(0.0), (path(0.0) - path(0.02)).normalized()
    torus(col, "bordo", m0, t0, rad(0.0) * 1.02, rad(0.0) * 1.02, 0.022, brown, seg=48, rseg=10)
    o = lathe(col, "buio", [(0.0, -0.002), (rad(0.0) * 0.96, -0.002), (rad(0.0) * 0.96, 0.002), (0.0, 0.002)], inside, seg=40)
    o.data.transform(Matrix.Translation(m0 - t0 * 0.01) @ t0.to_track_quat('Z', 'Y').to_matrix().to_4x4())
    # le monete: tre che cadono come nell'icona (un po' girate) e due che spuntano dalla bocca
    mats = pk.coin_mats()
    for k, (u, v, r, rx, rz) in enumerate(((0.26, 0.14, 0.1, 0.3, 0.2), (0.1, 0.28, 0.09, -0.4, -0.3), (0.32, 0.32, 0.08, 0.2, 0.6),
                                          (0.16, 0.0, 0.08, 1.0, 0.4), (0.06, -0.08, 0.075, 0.8, -0.5))):
        before = set(col.objects)
        y0 = -0.09 if k < 3 else m0.y - 0.02
        pk.coin_at(col, f"moneta{k}", u, v, r, y0, mats)
        c = Vector((u, y0, -v))
        R = Matrix.Translation(c) @ Matrix.Rotation(rz, 4, 'Z') @ Matrix.Rotation(rx, 4, 'X') @ Matrix.Translation(-c)
        for o in set(col.objects) - before:
            o.data.transform(R)


def build_occhio_diavolo(col):
    """L'occhio del diavolo: il bulbo color avorio a mandorla con le venuzze rosse, la palpebra scura che lo orla, l'iride
    rossa a cupola con le striature, la pupilla a fessura da serpente; dietro il nervo"""
    sclera = material("sclera", PAPER, gloss=0.45, rough=0.2, rim=0.7)
    vein = material("venuzze", (200, 70, 70), gloss=0.3, rough=0.3, rim=0.8)
    iris = material("rosso", RED, gloss=0.7, rough=0.08, rim=0.6)
    iris_d = material("iride_scura", (150, 30, 30), gloss=0.5, rough=0.15, rim=0.7)
    pupil = material("pupilla", INK, gloss=0.9, rough=0.05, rim=0.9)
    lid = material("palpebra", (80, 26, 30), gloss=0.3, rough=0.35, rim=0.75)
    A, B, C = 0.42, 0.17, 0.26
    sphere(col, "bulbo", Vector((0, 0, 0)), 1.0, sclera, scale=(A, B, C), seg=(64, 32))

    def on_ball(u, v, lift=0.0):
        x, z = u, -v
        q = max(0.0, 1 - (x / A) ** 2 - (z / C) ** 2)
        return Vector((x, -B * math.sqrt(q) - lift, z))

    def iris_s(u, v):  # l'iride: una cupola appena davanti al bulbo
        r = math.hypot(u, v) / 0.2
        return on_ball(u, v, 0.004 + 0.025 * max(0.0, 1 - r * r))
    grid_surface(col, "iride", lambda a, b: iris_s(0.2 * a * math.cos(2 * math.pi * b), 0.2 * a * math.sin(2 * math.pi * b)), 16, 48, iris)
    for k in range(24):  # le striature
        t = 2 * math.pi * k / 24
        ribbon_on(col, f"striatura{k}", iris_s, [(math.cos(t) * 0.07, math.sin(t) * 0.07), (math.cos(t + 0.15) * 0.19, math.sin(t + 0.15) * 0.19)], 0.006, iris_d,
                  lift=0.002)
    # la pupilla a fessura
    grid_surface(col, "pupilla", lambda a, b: iris_s(0.05 * a * math.cos(2 * math.pi * b), 0.17 * a * math.sin(2 * math.pi * b)) + Vector((0, -0.004, 0)), 8, 40,
                 pupil)
    # le venuzze, dal bordo verso l'iride, ramificate
    import random
    rng = random.Random(4)
    for k in range(9):
        side = 1 if k % 2 else -1
        v0 = rng.uniform(-0.12, 0.12)
        pts = [(side * 0.4, v0)]
        u, v = side * 0.4, v0
        for i in range(12):
            u -= side * 0.014
            v += rng.uniform(-0.012, 0.012)
            pts.append((u, v))
        ribbon_on(col, f"vena{k}", on_ball, pts, 0.005, vein, lift=0.002)
        bu, bv = pts[6]
        br = [(bu, bv)] + [(bu - side * 0.012 * i, bv + (0.01 if k % 3 else -0.01) * i) for i in range(1, 6)]
        ribbon_on(col, f"ramo{k}", on_ball, br, 0.0035, vein, lift=0.002)
    # la palpebra: un bordo scuro a mandorla tutto intorno
    rim = [(math.cos(t) * A * 1.01, 0.0, math.sin(t) * C * 1.01) for t in [2 * math.pi * i / 96 for i in range(97)]]
    tube_path(col, "palpebra", rim, 0.03, lid, seg=10)
    # dietro: il nervo
    taper_tube(col, "nervo", [Vector((0, 0.15, 0)), Vector((0.02, 0.22, -0.01)), Vector((0.06, 0.28, -0.04))], [0.05, 0.04, 0.03], material("nervo", (200, 120, 120),
               gloss=0.4, rough=0.25, rim=0.75))


def write_profile(name, what, inner):
    path = os.path.normpath(os.path.join(os.path.dirname(HERE), "..", "assets", "models", name + ".profile"))
    with open(path, "w", encoding="utf-8", newline=chr(10)) as f:
        f.write("# Studify: " + what + " (tools/models/items.py): raggio e altezza, dal basso" + chr(10))
        for r, z in sorted(inner, key=lambda p: p[1]):
            f.write("%.4f %.4f" % (r, z) + chr(10))


def hollow_glass(col, name, outer, wall, glass):
    """Un recipiente chiuso di vetro a parete sottile (il profilo esterno dal basso in alto): la parete fuori e quella
    dentro girata verso l'interno; ritorna il profilo interno"""
    lathe(col, name, outer, glass, seg=48)
    z0, z1 = outer[0][1], outer[-1][1]
    inner = [(max(0.0, r - wall), z) for r, z in outer]
    inner = [(0.0, z0 + wall)] + [(r, z) for r, z in inner[1:-1] if z0 + wall < z < z1 - wall] + [(0.0, z1 - wall)]
    o2 = lathe(col, name + "_dentro", inner, glass, seg=48)
    bm = bmesh.new()
    bm.from_mesh(o2.data)
    bmesh.ops.reverse_faces(bm, faces=bm.faces)
    bm.to_mesh(o2.data)
    bm.free()
    return inner


def build_sigillo(col):
    """Il sigillo: una colata di ceralacca rosso scuro dal bordo irregolare, gonfia, col tondo stampato al centro: l'anello
    e il pentacolo in rilievo, rossi e lucidi"""
    wax = material("ceralacca", (70, 14, 16), gloss=0.5, rough=0.18, rim=0.7)
    wax_d = material("ceralacca_scura", (50, 10, 12), gloss=0.4, rough=0.25, rim=0.8)
    red = material("rosso", (214, 52, 56), gloss=0.65, rough=0.12, rim=0.6)
    outline = [(math.cos(a) * 0.42 * (1 + 0.025 * math.sin(7 * a + 1) + 0.018 * math.sin(13 * a)), math.sin(a) * 0.42 * (1 + 0.025 * math.sin(7 * a + 1) + 0.018 * math.sin(13 * a)))
               for a in [2 * math.pi * k / 120 for k in range(120)]]
    o = pk.pillow(col, "colata", outline, wax, thickness=0.12, falloff=0.08, spacing=0.012)
    for v in o.data.vertices:  # schiacciata davanti dove è stata premuta: il tondo piano
        r = math.hypot(v.co.x, v.co.z)
        if v.co.y < 0:
            f = max(0.0, min(1.0, (0.4 - r) / 0.08))
            f = f * f * (3 - 2 * f)
            v.co.y = v.co.y * (1 - f) + max(v.co.y, -0.04) * f
    o.data.update()
    torus(col, "anello", Vector((0, -0.045, 0)), (0, 1, 0), 0.31, 0.31, 0.018, red, seg=96, rseg=10)
    for k in range(5):
        a1 = k * 2 * math.pi / 5 - math.pi / 2
        a2 = ((k + 2) % 5) * 2 * math.pi / 5 - math.pi / 2
        p1 = Vector((math.cos(a1) * 0.29, -0.047, -math.sin(a1) * 0.29))
        p2 = Vector((math.cos(a2) * 0.29, -0.047, -math.sin(a2) * 0.29))
        box_between(col, f"punta{k}", p1, p2, 0.03, 0.016, red, bevel=0.006)


def build_zoccolo(col):
    """Lo zoccolo del diavolo: la zampa di pelo bruno (con le ciocche dipinte) chiusa in cima da una fascia d'oro, la
    frangia di pelo che ricade sull'unghia, l'unghia nera e lucida divisa in due, coi due speroni dietro"""
    fur = material("pelo", (120, 96, 80), gloss=0.12, rough=0.5, rim=0.7)
    fur_d = material("pelo_scuro", (92, 70, 58), gloss=0.1, rough=0.55, rim=0.8)
    fur_l = material("pelo_chiaro", (146, 120, 100), gloss=0.12, rough=0.5, rim=0.7)
    hoof = material("unghia", (30, 24, 26), gloss=0.7, rough=0.1, rim=0.85)
    gold = material("oro_fascia", GOLD, gloss=0.75, rough=0.12)
    # la zampa
    taper_tube(col, "zampa", [Vector((0, 0, 0.42)), Vector((0, 0, 0.25)), Vector((0, 0, 0.1)), Vector((0, 0, 0.0))], [0.15, 0.145, 0.14, 0.15], fur, seg=32)
    lathe(col, "fascia", [(0.0, 0.39), (0.158, 0.39), (0.165, 0.4), (0.165, 0.44), (0.158, 0.45), (0.0, 0.45)], gold, seg=40)
    for k in range(10):  # le ciocche dipinte lungo la zampa
        a = -math.pi / 2 + (k - 4.5) * 0.28
        pts = [(math.cos(a + 0.05 * math.sin(i)) * 0.152, math.sin(a + 0.05 * math.sin(i)) * 0.152 * 1.0, 0.37 - 0.03 * i) for i in range(10)]
        tube_path(col, f"ciocca{k}", pts, 0.005, fur_d, seg=5)
    # la frangia di pelo che ricade sull'unghia
    for k in range(36):
        a = 2 * math.pi * k / 36
        out = Vector((math.cos(a), math.sin(a), 0))
        p0 = out * 0.14 + Vector((0, 0, 0.1))
        pts = [p0, p0 + out * 0.035 + Vector((0, 0, -0.035)), p0 + out * 0.05 + Vector((0, 0, -0.08 - 0.015 * (k % 3)))]
        taper_tube(col, f"frangia{k}", pts, [0.022, 0.014, 0.003], (fur_l, fur, fur_d)[k % 3], seg=6)
    # l'unghia: due dita tonde, il dentro piatto contro lo spacco, la suola piatta, più larghe in basso
    for sx in (-1, 1):
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1)
        bmesh.ops.scale(bm, vec=(0.27, 0.42, 0.44), verts=bm.verts)
        bmesh.ops.bevel(bm, geom=bm.edges[:], offset=0.07, segments=6, affect='EDGES', profile=0.55)
        for k in range(-4, 5):
            bmesh.ops.bisect_plane(bm, geom=bm.verts[:] + bm.edges[:] + bm.faces[:], plane_co=(0, 0, k * 0.05), plane_no=(0, 0, 1))
        for v in bm.verts:
            t = (0.22 - v.co.z) / 0.44  # 0 in cima, 1 in fondo
            v.co.x *= 0.62 + 0.45 * t
            v.co.y *= 0.7 + 0.32 * t
            if v.co.y < 0:
                v.co.y += 0.07 * (1 - t)  # la parete davanti inclinata
        bmesh.ops.translate(bm, vec=(sx * 0.15, 0.0, -0.16), verts=bm.verts)
        for v in bm.verts:
            if sx * v.co.x < 0.012:
                v.co.x = sx * 0.012
        o = link(col, f"dito{sx}", bm, hoof)
        for poly in o.data.polygons:
            poly.use_smooth = True
        # lo sperone dietro
        cylinder_between(col, f"sperone{sx}", Vector((sx * 0.07, 0.15, 0.0)), Vector((sx * 0.08, 0.21, -0.05)), 0.025, hoof, seg=10)
        sphere(col, f"sperone_punta{sx}", Vector((sx * 0.08, 0.21, -0.05)), 0.025, hoof, seg=(10, 6))
    # nello spacco, la pelle
    box_between(col, "spacco", Vector((0, -0.04, 0.04)), Vector((0, -0.06, -0.36)), 0.026, 0.2, fur_d, bevel=0.01)


def build_blood_thirst(col):
    """Blood thirst: una coppa da martini di vetro, vuota (nel gioco il sangue vero: assets/models/blood_thirst.profile),
    con una colatura di sangue secco giù dal bordo e i denti da vampiro di plastica che mordono il bordo"""
    glass = material("vetro", (200, 200, 210), gloss=0.75, rough=0.06, rim=0.95, alpha=0.3)
    blood = material("sangue", (150, 16, 30), gloss=0.85, rough=0.06, rim=0.6)
    white = material("bianco", (250, 250, 248), gloss=0.6, rough=0.15, rim=0.75)
    gum = material("gengiva", (180, 40, 60), gloss=0.5, rough=0.2, rim=0.7)
    # la coppa: il cono fuori e dentro (vuota), lo stelo, il piede
    outer = [(0.0, -0.09), (0.03, -0.08), (0.285, 0.3), (0.29, 0.305)]
    inner = [(0.0, -0.065), (0.27, 0.3), (0.275, 0.305)]
    lathe(col, "coppa", outer[:-1] + [(0.29, 0.305), (0.278, 0.307)] + list(reversed(inner[:-1])), glass, seg=64)
    write_profile("blood_thirst", "l'interno della coppa di Blood thirst", inner[:-1])
    lathe(col, "stelo", [(0.0, -0.33), (0.022, -0.33), (0.02, -0.2), (0.022, -0.1), (0.032, -0.085), (0.0, -0.085)], glass, seg=24)
    lathe(col, "piede", [(0.0, -0.38), (0.15, -0.38), (0.16, -0.372), (0.155, -0.362), (0.04, -0.34), (0.022, -0.33), (0.0, -0.33)], glass, seg=48)
    # la colatura sul fianco davanti, dal bordo
    pts = []
    for i in range(16):
        t = i / 15
        z = 0.303 - 0.12 * t
        r = 0.29 * (z + 0.09) / 0.395 + 0.004
        a = -math.pi / 2 + 0.45
        pts.append((math.cos(a) * r, math.sin(a) * r, z))
    taper_tube(col, "colatura", pts, [0.008 + 0.003 * math.sin(math.pi * i / 15) for i in range(16)], blood, seg=8)
    sphere(col, "goccia", Vector(pts[-1]) + Vector((0, -0.003, -0.008)), 0.015, blood, scale=(1, 0.7, 1.3), seg=(12, 6))
    # i denti da vampiro che mordono il bordo davanti: la gengiva sopra il bordo, i canini che pendono fuori dal vetro
    gp = []
    for i in range(13):
        a = -math.pi / 2 + (i / 12 - 0.5) * 0.9
        gp.append((math.cos(a) * 0.29, math.sin(a) * 0.29, 0.318))
    tube_path(col, "gengiva", gp, 0.018, gum, seg=10)
    for k, a in enumerate((-math.pi / 2 - 0.3, -math.pi / 2 + 0.3)):
        base = Vector((math.cos(a) * 0.3, math.sin(a) * 0.3 - 0.008, 0.31))
        o = lathe(col, f"dente{k}", [(0.0, -0.11), (0.01, -0.09), (0.026, -0.03), (0.03, 0.0), (0.0, 0.0)], white, seg=20)
        o.data.transform(Matrix.Translation(base) @ Matrix.Scale(0.7, 4, (0, 1, 0)))


def build_false_redemption(col):
    """False redemption: la clessidra nera, vuota (nel gioco la sabbia rossa che risale: assets/models/false_redemption.profile),
    il vetro scuro tinto di rosso, le basi d'ossidiana con le borchie rosse, tre colonnine spinose e due cornetti in cima"""
    black = material("ossidiana", (40, 20, 30), gloss=0.6, rough=0.12, rim=0.75)
    black_d = material("ossidiana_scura", (26, 12, 18), gloss=0.5, rough=0.18, rim=0.8)
    red = material("rosso", RED, gloss=0.65, rough=0.12, rim=0.6)
    glass = material("vetro_scuro", (160, 60, 80), gloss=0.7, rough=0.08, rim=0.9, alpha=0.25)
    for zc, sgn in ((0.365, 1), (-0.365, -1)):
        prof = [(0.0, -0.035), (0.24, -0.035), (0.262, -0.02), (0.262, 0.02), (0.24, 0.035), (0.0, 0.035)]
        lathe(col, f"base{sgn}", [(r, z * sgn) for r, z in prof][::sgn], black, seg=6 * 8, center=(0, 0, zc))
        for k in range(6):
            a = 2 * math.pi * k / 6 + math.pi / 6
            sphere(col, f"borchia{sgn}{k}", Vector((math.cos(a) * 0.262, math.sin(a) * 0.262, zc)), 0.022, red, scale=(1, 1, 0.8), seg=(10, 6))
    for k in range(3):
        a = 2 * math.pi * k / 3 + math.pi / 2
        x, y = math.cos(a) * 0.21, math.sin(a) * 0.21
        cylinder_between(col, f"colonna{k}", Vector((x, y, -0.33)), Vector((x, y, 0.33)), 0.016, black_d, seg=10)
        for j in range(5):  # le spine
            z = -0.24 + 0.12 * j
            b = a + (j % 2 - 0.5) * 1.6
            d = Vector((math.cos(b), math.sin(b), 0.25)).normalized()
            p0 = Vector((x, y, z))
            lathe(col, f"spina{k}{j}", [(0.0, 0.0), (0.012, 0.0), (0.0, 0.05)], black_d, seg=8).data.transform(
                Matrix.Translation(p0) @ d.to_track_quat('Z', 'Y').to_matrix().to_4x4())
    def radius(z):
        t = abs(z) / 0.33
        return max(0.022, 0.02 + 0.17 * math.sin(min(1.0, t * 1.08) * math.pi * 0.5) ** 0.9 * (1 - max(0.0, t - 0.88) * 3))
    outer = [(0.0, -0.33)] + [(radius(-0.33 + 0.66 * i / 40), -0.33 + 0.66 * i / 40) for i in range(1, 40)] + [(0.0, 0.33)]
    inner = hollow_glass(col, "ampolle", outer, 0.008, glass)
    write_profile("false_redemption", "l'interno delle ampolle della clessidra di False redemption", inner)
    # i cornetti in cima
    for sx in (-1, 1):
        pts = [Vector((sx * 0.14, 0, 0.395)), Vector((sx * 0.17, 0, 0.44)), Vector((sx * 0.2, 0, 0.47)), Vector((sx * 0.24, 0, 0.48))]
        taper_tube(col, f"corno{sx}", pts, [0.03, 0.022, 0.012, 0.003], black, seg=12)


def fused(col, name, blobs, mat, voxel=0.007, smooth=8):
    """Ellissoidi (centro, raggi) fusi in una pelle sola: rifusi coi voxel e lisciati"""
    bm = bmesh.new()
    for c, r in blobs:
        g = bmesh.ops.create_uvsphere(bm, u_segments=32, v_segments=16, radius=1)
        bmesh.ops.scale(bm, vec=r, verts=g['verts'])
        bmesh.ops.translate(bm, vec=c, verts=g['verts'])
    tmp = link(col, name + "_pezzi", bm, mat)
    rm = tmp.modifiers.new("fondi", 'REMESH')
    rm.mode, rm.voxel_size = 'VOXEL', voxel
    sm = tmp.modifiers.new("liscia", 'SMOOTH')
    sm.factor, sm.iterations = 0.9, smooth
    bpy.context.view_layer.update()
    dg = bpy.context.evaluated_depsgraph_get()
    me = bpy.data.meshes.new_from_object(tmp.evaluated_get(dg))
    bpy.data.objects.remove(tmp)
    o = bpy.data.objects.new(name, me)
    col.objects.link(o)
    me.materials.clear()
    me.materials.append(mat)
    for poly in me.polygons:
        poly.use_smooth = True
    return o


def build_king_crimson(col):
    """King crimson: la testa cremisi liscia e lucida, gli occhi bianchi a fessura, la bocca dritta scura; la corona d'oro
    tutta intorno, a punte (quella davanti più alta) con le palline in cima e i rubini sulla fascia"""
    crimson = material("rosso_cremisi", (170, 20, 50), gloss=0.55, rough=0.15, rim=0.7)
    white = material("bianco", (250, 250, 248), gloss=0.5, rough=0.2, rim=0.75)
    ink = material("inchiostro", INK, gloss=0.2, rough=0.4, rim=0.9)
    gold = material("oro_corona", GOLD, gloss=0.75, rough=0.12)
    ruby = material("rubino", (220, 30, 60), gloss=0.9, rough=0.05, rim=0.6)
    C, R, SY = Vector((0, 0, -0.06)), 0.3, 0.85
    sphere(col, "testa", C, R, crimson, scale=(1, SY, 1), seg=(48, 24))

    def face(u, v):
        x, z = u, -v
        q = max(0.0, R * R - (x - C.x) ** 2 - (z - C.z) ** 2)
        return Vector((x, -SY * math.sqrt(q), z))
    for sx in (-1, 1):
        ribbon_on(col, f"occhio{sx}", face, [(sx * 0.06, 0.025), (sx * 0.16, 0.025)], 0.05, white, lift=0.004)
    ribbon_on(col, "bocca", face, [(-0.12, 0.2), (0.12, 0.2)], 0.03, ink, lift=0.004)
    # la corona: la fascia e le punte tutto intorno
    Rc, z0, z1 = 0.26, 0.14, 0.2
    lathe(col, "fascia", [(Rc - 0.012, z0), (Rc + 0.012, z0), (Rc + 0.016, z0 + 0.01), (Rc + 0.016, z1 - 0.01), (Rc + 0.012, z1), (Rc - 0.012, z1),
                          (Rc - 0.012, z0)], gold, seg=72, caps=False)
    n_sp = 7
    for k in range(n_sp):
        phi = 2 * math.pi * k / n_sp
        rad_ = Vector((math.sin(phi), -math.cos(phi), 0))
        tan = Vector((math.cos(phi), math.sin(phi), 0))
        h = 0.27 if k == 0 else 0.23
        w = 0.1
        base = rad_ * Rc + Vector((0, 0, z1 - 0.005))
        bm = bmesh.new()
        ring = []
        for off in (-0.011, 0.011):
            o_ = rad_ * off
            ring.append([bm.verts.new(tuple(base - tan * w + o_)), bm.verts.new(tuple(base + tan * w + o_)), bm.verts.new(tuple(base + Vector((0, 0, h)) + o_))])
        bm.faces.new(ring[0][::-1])
        bm.faces.new(ring[1])
        for i in range(3):
            j = (i + 1) % 3
            bm.faces.new((ring[0][i], ring[0][j], ring[1][j], ring[1][i]))
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        link(col, f"punta{k}", bm, gold)
        sphere(col, f"pallina{k}", base + Vector((0, 0, h + 0.012)), 0.018, gold, seg=(10, 6))
        # i rubini sulla fascia, tra una punta e l'altra
        phi2 = phi + math.pi / n_sp
        sphere(col, f"rubino{k}", Vector((math.sin(phi2) * (Rc + 0.016), -math.cos(phi2) * (Rc + 0.016), (z0 + z1) / 2)), 0.017, ruby, scale=(1, 1, 1), seg=(10, 6))


def build_teschio_oro(col):
    """Il teschio d'oro: cranio, zigomi e mascella fusi in un pezzo, le orbite scure con un rubino in fondo, il naso a
    cuore rovesciato, i denti divisi dalle righe come nell'icona"""
    gold = material("oro_teschio", GOLD, gloss=0.75, rough=0.12)
    gold_d = material("oro_scuro", (170, 130, 30), gloss=0.5, rough=0.25, rim=0.7)
    dark = material("orbita", (34, 26, 28), gloss=0.2, rough=0.5, rim=0.95)
    ruby = material("rubino", (220, 30, 60), gloss=0.9, rough=0.05, rim=0.6)
    body = fused(col, "teschio", [((0, 0.03, 0.08), (0.29, 0.31, 0.28)), ((0, -0.06, -0.04), (0.24, 0.2, 0.17)), ((-0.15, -0.1, -0.02), (0.08, 0.07, 0.07)),
                                  ((0.15, -0.1, -0.02), (0.08, 0.07, 0.07)), ((0, -0.05, -0.23), (0.16, 0.15, 0.11)), ((0, -0.08, -0.15), (0.13, 0.14, 0.08))], gold)
    tree = surface_tree([body])

    def front(u, v):
        h = tree.ray_cast(Vector((u, -2, -v)), Vector((0, 1, 0)), 4)
        return h[0] if h[0] is not None else Vector((u, -0.2, -v))
    for sx in (-1, 1):  # le orbite: una conca scura e il rubino in fondo
        p = front(sx * 0.11, -0.06)
        sphere(col, f"orbita{sx}", p + Vector((0, 0.03, 0)), 0.082, dark, scale=(1, 0.5, 1.05), seg=(24, 12))
        sphere(col, f"rubino{sx}", p + Vector((0, 0.0, -0.005)), 0.02, ruby, seg=(10, 6))
    # il naso: un triangolo scuro
    nose = [(0.0, -0.02), (0.04, 0.1), (-0.04, 0.1)]
    o = slab(col, "naso", nose, dark, 0.02, 0.0, bevel=0.004, segs=1)
    for v in o.data.vertices:
        v.co.y += front(v.co.x, -v.co.z).y - 0.012
    o.data.update()
    # i denti: le righe scure che li dividono e la riga del morso
    for x in (-0.08, 0.0, 0.08):
        paint_stroke(col, f"dente{x}", tree, [(x, 0.2), (x, 0.32)], 0.016, gold_d, lift=0.002)
    paint_stroke(col, "morso", tree, [(-0.13, 0.24), (-0.06, 0.245), (0.0, 0.247), (0.06, 0.245), (0.13, 0.24)], 0.012, gold_d, lift=0.002)
    # la sutura sul cranio
    paint_stroke(col, "sutura", tree, [(0.0, -0.36), (0.02, -0.33), (-0.01, -0.3), (0.015, -0.27), (-0.005, -0.24)], 0.008, gold_d, lift=0.002)


def build_anello_patto(col):
    """L'anello del patto: il gambo d'oro più spesso sulle spalle e sottile sotto, la riga incisa tutto intorno, il
    castone a coppa con quattro griffe e il rubino a cabochon"""
    gold = material("oro_anello", GOLD, gloss=0.75, rough=0.12)
    gold_d = material("oro_scuro", (190, 140, 40), gloss=0.6, rough=0.2)
    ruby = material("rubino", (210, 40, 50), gloss=0.95, rough=0.04, rim=0.6)
    c, R = Vector((0, 0, -0.08)), 0.2
    pts, radii = [], []
    for i in range(97):
        a = 2 * math.pi * i / 96
        pts.append(c + Vector((math.sin(a) * R, 0, math.cos(a) * R)))  # a = 0 in cima
        radii.append(0.03 + 0.018 * max(0.0, math.cos(a)) ** 2)
    o = taper_tube(col, "gambo", pts, radii, gold, seg=20)
    for k, ry in enumerate((-1, 1)):  # la riga incisa sui due lati
        torus(col, f"riga{k}", c + Vector((0, ry * 0.028, 0)), (0, 1, 0), R, R, 0.004, gold_d, seg=96, rseg=6)
    # il castone e le griffe
    top = c + Vector((0, 0, R + 0.03))
    lathe(col, "castone", [(0.0, 0.0), (0.04, 0.0), (0.085, 0.05), (0.09, 0.07), (0.08, 0.075), (0.0, 0.06)], gold, seg=40, center=tuple(top))
    for k in range(4):
        a = 2 * math.pi * k / 4 + math.pi / 4
        p0 = top + Vector((math.cos(a) * 0.085, math.sin(a) * 0.085, 0.06))
        p1 = top + Vector((math.cos(a) * 0.07, math.sin(a) * 0.07, 0.13))
        tube_path(col, f"griffa{k}", [tuple(p0), tuple(p1)], 0.012, gold, seg=8)
        sphere(col, f"griffa_punta{k}", p1, 0.013, gold, seg=(8, 4))
    sphere(col, "rubino", top + Vector((0, 0, 0.1)), 0.095, ruby, scale=(1, 1, 0.85), seg=(32, 16))


def build_fiamma_eterna(col):
    """La fiamma eterna: tre fiamme viola una dentro l'altra (fuori scura, in mezzo chiara, il cuore bianco), appena mosse
    e girate, che ardono in un braciere di ferro nero su tre piedi, con le braci"""
    outer = material("fiamma_viola", (90, 60, 200), gloss=0.2, rough=0.4, rim=0.4)
    mid = material("fiamma_lilla", (150, 110, 255), gloss=0.2, rough=0.4, rim=0.4)
    core = material("fiamma_cuore", (255, 255, 255), gloss=0.1, rough=0.5, rim=0.2)
    iron = material("ferro", (50, 46, 54), gloss=0.45, rough=0.25, rim=0.75)
    ember = material("brace", (120, 70, 220), gloss=0.5, rough=0.2, rim=0.5)

    def flame(name, mat, rmax, z_tip, y_front, depth, phase):
        prof = []
        zb = -0.38
        for i in range(31):
            t = i / 30
            r = rmax * math.sin(min(1.0, t * 3.0) * math.pi / 2) ** 0.7 * (1 - t) ** 0.85
            prof.append((max(r, 0.0), zb + (z_tip - zb) * t))
        prof[0] = (0.0, zb)
        prof[-1] = (0.0, z_tip)
        o = lathe(col, name, prof, mat, seg=40)
        for v in o.data.vertices:
            t = (v.co.z - zb) / (z_tip - zb)
            v.co.y = v.co.y * depth + y_front
            v.co.x += 0.03 * math.sin(t * 7 + phase) * t
        o.data.update()
        for poly in o.data.polygons:
            poly.use_smooth = True
        return o
    flame("fiamma", outer, 0.24, 0.42, 0.0, 0.55, 0.0)
    flame("fiamma_mezzo", mid, 0.16, 0.2, -0.05, 0.6, 1.2)
    flame("fiamma_dentro", core, 0.07, 0.04, -0.14, 0.6, 2.4)
    # il braciere: la coppa di ferro col bordo, sui tre piedi, le braci
    lathe(col, "braciere", [(0.0, -0.46), (0.12, -0.46), (0.22, -0.4), (0.27, -0.34), (0.285, -0.33), (0.28, -0.32), (0.25, -0.33), (0.2, -0.37), (0.0, -0.4)],
          iron, seg=48)
    for k in range(3):
        a = 2 * math.pi * k / 3 + math.pi / 2
        p0 = Vector((math.cos(a) * 0.14, math.sin(a) * 0.14, -0.44))
        p1 = Vector((math.cos(a) * 0.22, math.sin(a) * 0.22, -0.52))
        taper_tube(col, f"piede{k}", [p0, (p0 + p1) / 2 + Vector((0, 0, 0.01)), p1], [0.018, 0.015, 0.02], iron, seg=8)
    import random
    rng = random.Random(9)
    for k in range(9):
        a = rng.uniform(0, 2 * math.pi)
        r = rng.uniform(0.12, 0.22)
        sphere(col, f"brace{k}", Vector((math.cos(a) * r, math.sin(a) * r, -0.365)), rng.uniform(0.02, 0.032), ember, scale=(1.2, 1, 0.7), seg=(8, 5))


pk.BUILDERS.update({"clessidra": build_clessidra, "dado": build_dado, "orologio": build_orologio, "mappa": build_mappa, "scudo": build_scudo,
                    "salvadanaio": build_salvadanaio, "sconto": build_sconto, "bar": build_bar, "espresso": build_espresso, "amaca": build_amaca,
                    "calamita": build_calamita, "pane": build_pane, "zaino": build_zaino, "bussola": build_bussola, "gomma": build_gomma,
                    "piede_porco": build_piede_porco, "campanello": build_campanello, "cuffie": build_cuffie, "camomilla": build_camomilla,
                    "cuscino": build_cuscino, "lente": build_lente, "mazzo_chiavi": build_mazzo_chiavi, "abaco": build_abaco,
                    "caricabatterie": build_caricabatterie, "rosario": build_rosario, "aureola": build_aureola, "piuma": build_piuma,
                    "pace_eterna": build_pace_eterna, "holy_mantle": build_holy_mantle, "eucarestia": build_eucarestia,
                    "golden_requiem": build_golden_requiem, "redenzione": build_redenzione, "d6": build_d6, "quadrifoglio": build_quadrifoglio,
                    "more_options": build_more_options, "void": build_void, "esc_key": build_esc_key, "patto_sangue": build_patto_sangue,
                    "corno": build_corno, "occhio_diavolo": build_occhio_diavolo, "sigillo": build_sigillo, "zoccolo": build_zoccolo,
                    "blood_thirst": build_blood_thirst, "false_redemption": build_false_redemption, "king_crimson": build_king_crimson,
                    "teschio_oro": build_teschio_oro, "anello_patto": build_anello_patto, "fiamma_eterna": build_fiamma_eterna})
