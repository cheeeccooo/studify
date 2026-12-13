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


# ---------------------------------------------------------------- i modelli

def build_clessidra(col):
    """La clessidra: le due basi di legno tornito, tre colonnine, le ampolle di vetro con la sabbia dorata dentro (il cono
    che scende sopra, il mucchio sotto, il filo che cade)"""
    wood = material("legno", WOOD, gloss=0.2, rough=0.4)
    wood_d = material("legno_scuro", WOOD_DARK, gloss=0.15, rough=0.45)
    sand = material("oro_sabbia", GOLD, gloss=0.3, rough=0.4, rim=0.7)
    glass = material("vetro", (190, 225, 240), gloss=0.7, rough=0.1, rim=0.9, alpha=0.18)
    for zc, sgn in ((0.38, 1), (-0.38, -1)):  # le basi: un disco con il bordo tornito
        prof = [(0.0, -0.04), (0.27, -0.04), (0.29, -0.025), (0.29, 0.015), (0.26, 0.03), (0.24, 0.04), (0.0, 0.04)]
        o = lathe(col, f"base{sgn}", [(r, z * sgn) for r, z in prof][::sgn], wood, center=(0, 0, zc))
    for k in range(3):  # le colonnine tornite
        a = 2 * math.pi * k / 3 + math.pi / 2
        x, y = math.cos(a) * 0.23, math.sin(a) * 0.23
        prof = [(0.0, -0.34), (0.025, -0.34), (0.03, -0.3), (0.018, -0.24), (0.022, -0.12), (0.016, 0.0), (0.022, 0.12), (0.018, 0.24), (0.03, 0.3),
                (0.025, 0.34), (0.0, 0.34)]
        lathe(col, f"colonna{k}", prof, wood_d, seg=16, center=(x, y, 0))
    # le ampolle: due bulbi uniti dal collo stretto
    prof = [(0.0, -0.34)]
    for i in range(1, 31):
        z = -0.34 + 0.68 * i / 30
        t = abs(z) / 0.34
        r = 0.02 + 0.19 * math.sin(min(1.0, t * 1.08) * math.pi * 0.5) ** 0.9 * (1 - max(0.0, t - 0.88) * 3)
        prof.append((max(r, 0.02), z))
    prof.append((0.0, 0.34))
    # la sabbia: sopra un cono che si svuota verso il collo, sotto un mucchio; il filo che cade
    lathe(col, "sabbia_sopra", [(0.0, 0.03), (0.1, 0.12), (0.15, 0.2), (0.0, 0.2)], sand, seg=40)
    lathe(col, "sabbia_sotto", [(0.0, -0.33), (0.17, -0.33), (0.13, -0.27), (0.05, -0.2), (0.0, -0.18)], sand, seg=40)
    cylinder_between(col, "filo", Vector((0, 0, 0.03)), Vector((0, 0, -0.19)), 0.006, sand, seg=8)
    lathe(col, "ampolle", prof, glass, seg=48)  # per ultimo: il vetro si disegna sopra la sabbia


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
    red = material("crepa", RED, gloss=0.3, rough=0.3, rim=0.85)
    glass = material("vetro", (210, 230, 240), gloss=0.7, rough=0.08, rim=0.9, alpha=0.12)
    # la cassa: di profilo bombata, il bordo largo davanti
    prof = [(0.0, -0.09), (0.25, -0.085), (0.36, -0.06), (0.4, -0.02), (0.4, 0.03), (0.37, 0.05), (0.33, 0.05), (0.33, 0.02), (0.0, 0.02)]
    o = lathe(col, "cassa", prof, case, seg=64)
    o.data.transform(Matrix.Rotation(math.pi / 2, 4, 'X'))  # il davanti (z del profilo) verso -y, il fondo dietro
    disk(col, "quadrante", 0, 0, 0.33, paper, -0.035, 0.03, bevel=0.0)
    for k in range(12):  # le tacche delle ore
        a = 2 * math.pi * k / 12
        r0, r1 = (0.25, 0.3) if k % 3 else (0.22, 0.3)
        box_between(col, f"tacca{k}", P(math.cos(a) * r0, math.sin(a) * r0, -0.04), P(math.cos(a) * r1, math.sin(a) * r1, -0.04), 0.018 if k % 3 else 0.028, 0.006,
                    ink, bevel=0.002)
    box_between(col, "ore", P(0, 0, -0.046), P(0, -0.2, -0.046), 0.04, 0.008, ink, bevel=0.003)
    box_between(col, "minuti", P(0, 0, -0.054), P(0.16, 0.06, -0.054), 0.03, 0.008, ink, bevel=0.003)
    disk(col, "perno", 0, 0, 0.03, bright, -0.066, 0.02, bevel=0.006)
    for k, (a, b) in enumerate([((-0.3, -0.12), (-0.08, 0.02)), ((-0.08, 0.02), (-0.2, 0.2)), ((-0.08, 0.02), (0.06, 0.28)), ((-0.08, 0.02), (0.1, -0.12))]):
        box_between(col, f"crepa{k}", P(a[0], a[1], -0.085), P(b[0], b[1], -0.085), 0.014, 0.004, red, bevel=0.001)
    # la corona e l'anello in cima
    cylinder_between(col, "collo", P(0, -0.39, 0), P(0, -0.46, 0), 0.04, bright, seg=20)
    cylinder_between(col, "corona", P(0, -0.46, 0), P(0, -0.52, 0), 0.055, case, seg=24)
    torus(col, "anello", P(0, -0.62, 0), (0, 1, 0), 0.08, 0.08, 0.018, bright)
    # il vetro bombato, per ultimo (si disegna sopra)
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=48, v_segments=16, radius=1)
    for v in list(bm.verts):
        if v.co.y > 0.0:
            v.co.y = 0.0
    bmesh.ops.scale(bm, vec=(0.335, 0.06, 0.335), verts=bm.verts)
    bmesh.ops.translate(bm, vec=(0, -0.045, 0), verts=bm.verts)
    link(col, "vetro", bm, glass)


def build_mappa(col):
    """La mappa: una pergamena piegata in tre (a fisarmonica), il sentiero tratteggiato e la X rossa dipinti sopra, i bordi
    un po' arricciati"""
    paper = material("carta", PAPER, gloss=0.08, rough=0.55, rim=0.75)
    paper_d = material("carta_ombra", (214, 200, 170), gloss=0.08, rough=0.55, rim=0.75)
    ink = material("inchiostro_seppia", WOOD_DARK, gloss=0.1, rough=0.5, rim=0.85)
    red = material("x_rossa", RED, gloss=0.2, rough=0.4, rim=0.85)
    # i tre pannelli, come nell'icona: i bordi in alto e in basso inclinati; le pieghe a fisarmonica in profondità
    panels = [((-0.4, -0.3), (-0.13, -0.22), (-0.13, 0.34), (-0.4, 0.26), 0.0, -0.07, paper),
              ((-0.13, -0.22), (0.13, -0.3), (0.13, 0.26), (-0.13, 0.34), -0.07, 0.0, paper_d),
              ((0.13, -0.3), (0.4, -0.22), (0.4, 0.34), (0.13, 0.26), 0.0, -0.07, paper)]
    surf = []
    N = 10
    for k, (a, b, c, d, y0, y1, m) in enumerate(panels):
        # un pannello: griglia N x N, la profondità lineare da una piega all'altra, gli angoli liberi un po' arricciati
        verts, faces = [], []
        for j in range(N + 1):
            for i in range(N + 1):
                u, v = i / N, j / N
                top = Vector(a).lerp(Vector(b), u)
                bot = Vector(d).lerp(Vector(c), u)
                q = top.lerp(bot, v)
                y = y0 + (y1 - y0) * u
                curl = 0.0
                if k == 0:
                    curl = 0.05 * (1 - u) ** 3 * (abs(v - 0.5) * 2) ** 2
                if k == 2:
                    curl = 0.05 * u ** 3 * (abs(v - 0.5) * 2) ** 2
                verts.append((q.x, y - curl, -q.y))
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
        surf.append(o)
    # i segni dipinti: appoggiati alla carta (un raggio trova la superficie davanti)
    from mathutils.bvhtree import BVHTree
    bpy.context.view_layer.update()
    dg = bpy.context.evaluated_depsgraph_get()
    bm = bmesh.new()
    for o in surf:
        bm.from_object(o, dg)
    tree = BVHTree.FromBMesh(bm)
    bm.free()

    def on(u, v):
        hit = tree.ray_cast(Vector((u, -1, -v)), Vector((0, 1, 0)), 2)
        return (hit[0] if hit[0] is not None else Vector((u, -0.05, -v))) + Vector((0, -0.004, 0))
    for k in range(4):
        a = (-0.3 + 0.13 * k, 0.16 - 0.08 * k)
        b = (-0.24 + 0.13 * k, 0.12 - 0.08 * k)
        pts = [tuple(on(a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)) for t in (0, 0.33, 0.66, 1)]
        tube_path(col, f"tratto{k}", pts, 0.013, ink, seg=8)
    for k, (a, b) in enumerate([((0.2, -0.16), (0.32, -0.04)), ((0.32, -0.16), (0.2, -0.04))]):
        pts = [tuple(on(a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)) for t in (0, 0.25, 0.5, 0.75, 1)]
        tube_path(col, f"x{k}", pts, 0.02, red, seg=8)


pk.BUILDERS.update({"clessidra": build_clessidra, "dado": build_dado, "orologio": build_orologio, "mappa": build_mappa})
