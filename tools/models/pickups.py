# I pickup di Studify in 3D, rifatti dalle loro icone (da eseguire in Blender): di fronte uguali all'icona, girati oggetti
# veri. Come la bomba: il colore dell'icona, più scuro solo sul bordo della sagoma, e il riflesso vero di una lampada.
# L'icona è larga 1: u a destra, v in basso (come nel codice delle icone, src/ui/icons.cpp); nel modello x = u, z = -v, la
# profondità lungo y (davanti = -y).
#   build(name)                  costruisce il modello nella collezione "Pickup"
#   compare(name, icon_png, out) l'icona accanto al modello di fronte, e il modello girato, in PNG
import math
import os

import bmesh
import bpy
from mathutils import Matrix, Vector

LIGHT_DIR = Vector((-0.6274, -0.4613, 0.6274))  # la lampada: in alto a sinistra, davanti (come per la bomba)


def srgb(c):
    f = lambda v: (v / 255) / 12.92 if v / 255 <= 0.04045 else (((v / 255) + 0.055) / 1.055) ** 2.4
    return (f(c[0]), f(c[1]), f(c[2]), 1)


def reset():
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o)
    for c in (bpy.data.meshes, bpy.data.materials, bpy.data.cameras, bpy.data.lights, bpy.data.images, bpy.data.curves):
        for x in list(c):
            c.remove(x)
    for c in list(bpy.data.collections):
        bpy.data.collections.remove(c)
    sc = bpy.context.scene
    try:
        sc.view_settings.view_transform = 'Standard'
    except TypeError:
        pass
    sc.view_settings.look = 'None'
    sc.render.film_transparent = True
    sc.eevee.taa_render_samples = 64
    w = sc.world or bpy.data.worlds.new("mondo")
    sc.world = w
    w.use_nodes = True
    bg = next(n for n in w.node_tree.nodes if n.type == 'BACKGROUND')
    bg.inputs['Color'].default_value = (0.009, 0.006, 0.007, 1)
    ld = bpy.data.lights.new("lampada", 'AREA')
    ld.shape = 'DISK'
    ld.size = 1.3
    ld.energy = 9
    ld.diffuse_factor = 0.0
    ld.use_shadow = False
    lo = bpy.data.objects.new("lampada", ld)
    sc.collection.objects.link(lo)
    lo.location = LIGHT_DIR * 2.2
    lo.rotation_euler = (-LIGHT_DIR).to_track_quat('-Z', 'Y').to_euler()
    col = bpy.data.collections.new("Pickup")
    sc.collection.children.link(col)
    return col


def material(name, rgb, gloss=0.35, rough=0.3, rim=0.55):
    """Il colore dell'icona, piatto di fronte e più scuro solo sul bordo, più il riflesso della lampada (gloss: quanto)"""
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    em = nt.nodes.new('ShaderNodeEmission')
    lw = nt.nodes.new('ShaderNodeLayerWeight')
    lw.inputs['Blend'].default_value = 0.5
    ramp = nt.nodes.new('ShaderNodeValToRGB')
    ramp.color_ramp.elements[0].position = 0.85
    ramp.color_ramp.elements[0].color = (1, 1, 1, 1)
    ramp.color_ramp.elements[1].color = (rim, rim, rim, 1)
    mul = nt.nodes.new('ShaderNodeMix')
    mul.data_type = 'RGBA'
    mul.blend_type = 'MULTIPLY'
    mul.inputs[0].default_value = 1.0
    mul.inputs[6].default_value = srgb(rgb)
    nt.links.new(lw.outputs['Facing'], ramp.inputs['Fac'])
    nt.links.new(ramp.outputs['Color'], mul.inputs[7])
    nt.links.new(mul.outputs[2], em.inputs['Color'])
    add = nt.nodes.new('ShaderNodeAddShader')
    nt.links.new(em.outputs[0], add.inputs[0])
    if gloss > 0:
        gl = nt.nodes.new('ShaderNodeBsdfGlossy')
        gl.inputs['Roughness'].default_value = rough
        g = gloss
        gl.inputs['Color'].default_value = (g, g, g, 1)
        nt.links.new(gl.outputs[0], add.inputs[1])
    nt.links.new(add.outputs[0], out.inputs['Surface'])
    m['icon_color'] = list(rgb)
    m['gloss'] = gloss
    return m


def P(u, v, d=0.0):
    return Vector((u, d, -v))


def link(col, name, bm, mat, smooth=True):
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    me.materials.append(mat)
    for p in me.polygons:
        p.use_smooth = smooth
    o = bpy.data.objects.new(name, me)
    col.objects.link(o)
    return o


def cylinder_between(col, name, a, b, r, mat, seg=24, smooth_side=True):
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, segments=seg, radius1=r, radius2=r, depth=1)
    d = b - a
    rot = d.normalized().to_track_quat('Z', 'Y').to_matrix().to_4x4()
    bmesh.ops.transform(bm, verts=bm.verts, matrix=Matrix.Translation((a + b) / 2) @ rot @ Matrix.Diagonal((1, 1, d.length, 1)))
    o = link(col, name, bm, mat)
    for p in o.data.polygons:
        p.use_smooth = smooth_side and abs(p.normal.dot(d.normalized())) < 0.5
    return o


def box_between(col, name, a, b, w, depth, mat, bevel=0.012):
    """Una sbarra a sezione rettangolare da a ad b (le linee di DrawLineEx: estremi dritti), larga w, profonda depth"""
    d = b - a
    L = d.length
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1)
    bmesh.ops.scale(bm, vec=(w, depth, L), verts=bm.verts)
    bmesh.ops.bevel(bm, geom=bm.edges[:], offset=bevel, segments=3, affect='EDGES')
    # l'asse z del cubo lungo d, la profondità (y) verso chi guarda
    z = d.normalized()
    y = Vector((0, 1, 0))
    x = y.cross(z).normalized()
    y = z.cross(x)
    M = Matrix((x, y, z)).transposed().to_4x4()
    bmesh.ops.transform(bm, verts=bm.verts, matrix=Matrix.Translation((a + b) / 2) @ M)
    return link(col, name, bm, mat)


# ---------------------------------------------------------------- i modelli

def build_chiave(col):
    """La chiave: l'anello (b.ring(-0.2,-0.2, r 0.15, spessore 0.08)), l'asta e i due denti, d'oro"""
    gold = material("oro", (244, 192, 64), gloss=0.55, rough=0.22, rim=0.6)
    bm = bmesh.new()
    bmesh.ops.create_circle(bm, segments=48, radius=1)
    tor = bpy.data.meshes.new("anello")
    # il toro: anello di raggio 0.15, sezione ellittica (0.04 nel piano dell'icona, 0.045 in profondità)
    verts, faces = [], []
    A, B = 64, 20
    for i in range(A):
        t = 2 * math.pi * i / A
        for j in range(B):
            p = 2 * math.pi * j / B
            rr = 0.15 + 0.04 * math.cos(p)
            verts.append((-0.2 + rr * math.cos(t), 0.045 * math.sin(p), 0.2 + rr * math.sin(t)))
    for i in range(A):
        for j in range(B):
            a = i * B + j
            b = ((i + 1) % A) * B + j
            c = ((i + 1) % A) * B + (j + 1) % B
            d = i * B + (j + 1) % B
            faces.append((a, b, c, d))
    bm.free()
    tor.from_pydata(verts, [], faces)
    tor.materials.append(gold)
    for p in tor.polygons:
        p.use_smooth = True
    o = bpy.data.objects.new("anello", tor)
    col.objects.link(o)
    box_between(col, "asta", P(-0.1, -0.1), P(0.3, 0.3), 0.08, 0.07, gold)
    box_between(col, "dente1", P(0.18, 0.18), P(0.28, 0.08), 0.07, 0.06, gold)
    box_between(col, "dente2", P(0.28, 0.28), P(0.38, 0.18), 0.07, 0.06, gold)


def pillow(col, name, outline, mat, thickness, falloff, spacing=0.012):
    """Una forma piatta gonfiata come un cuscino: di fronte la sagoma esatta (outline: punti (u, v) in ordine), spessa
    thickness al centro e sottile fino a zero sul bordo (lo spessore cresce come la radice della distanza dal bordo, fino
    a falloff). Davanti e dietro condividono i punti del bordo: una pelle sola, chiusa, senza cuciture"""
    from mathutils.geometry import delaunay_2d_cdt
    pts = [Vector((u, -v)) for u, v in outline]  # (x, z)
    n = len(pts)
    edges2 = [(pts[i], pts[(i + 1) % n]) for i in range(n)]

    def dist(p):
        best = 1e9
        for a, b in edges2:
            ab = b - a
            t = max(0.0, min(1.0, (p - a).dot(ab) / max(ab.length_squared, 1e-12)))
            best = min(best, (p - (a + ab * t)).length)
        return best

    def inside(p):  # pari o dispari: quante volte una semiretta attraversa il contorno
        c = False
        for a, b in edges2:
            if (a.y > p.y) != (b.y > p.y) and p.x < a.x + (p.y - a.y) * (b.x - a.x) / (b.y - a.y):
                c = not c
        return c
    lo = Vector((min(p.x for p in pts), min(p.y for p in pts)))
    hi = Vector((max(p.x for p in pts), max(p.y for p in pts)))
    grid = []
    y = lo.y
    row = 0
    while y <= hi.y:
        x = lo.x + (spacing / 2 if row % 2 else 0)
        while x <= hi.x:
            q = Vector((x, y))
            if inside(q) and dist(q) > spacing * 0.6:
                grid.append(q)
            x += spacing
        y += spacing * 0.866
        row += 1
    allp = pts + grid
    vcos, _, faces, _, _, _ = delaunay_2d_cdt([tuple(p) for p in allp], [], [list(range(n))], 1, 1e-6)
    # i punti nell'ordine della triangolazione; quelli del bordo (spessore zero) li condividono davanti e dietro
    m = len(vcos)
    thick = []
    for c in vcos:
        p = Vector((c[0], c[1]))
        d = dist(p)
        x = min(1.0, d / falloff)
        thick.append(0.0 if d < 1e-5 else thickness * math.sqrt(1 - (1 - x) ** 2))  # un quarto di cerchio: liscio anche in cima
    verts, back_index = [], {}
    for i, c in enumerate(vcos):
        verts.append((c[0], -thick[i], c[1]))
    for i, c in enumerate(vcos):
        if thick[i] > 0:
            back_index[i] = len(verts)
            verts.append((c[0], thick[i], c[1]))
        else:
            back_index[i] = i
    tris = []
    for f in faces:
        a, b, c = f[0], f[1], f[2]
        # davanti guardano verso -y: il verso dei triangoli lo si sistema dopo con le normali
        tris.append((a, b, c))
        tris.append((back_index[c], back_index[b], back_index[a]))
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], tris)
    bm = bmesh.new()
    bm.from_mesh(me)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    return link(col, name, bm, mat)


def union_outline(circles, polys, center, n=240):
    """Il contorno dell'unione di cerchi (u, v, r) e poligoni convessi (punti (u, v)): un raggio per angolo dal centro,
    l'ultimo punto dentro la figura (la figura deve essere stellata dal centro)"""
    def inside(u, v):
        for cu, cv, r in circles:
            if (u - cu) ** 2 + (v - cv) ** 2 <= r * r:
                return True
        for poly in polys:
            signs = []
            for i in range(len(poly)):
                a, b = poly[i], poly[(i + 1) % len(poly)]
                signs.append((b[0] - a[0]) * (v - a[1]) - (b[1] - a[1]) * (u - a[0]))
            if all(x >= 0 for x in signs) or all(x <= 0 for x in signs):
                return True
        return False
    out = []
    for k in range(n):
        a = 2 * math.pi * k / n
        dx, dy = math.cos(a), math.sin(a)
        lo, hi = 0.0, 1.0
        for _ in range(40):  # l'ultimo punto dentro, per bisezione
            mid = (lo + hi) / 2
            if inside(center[0] + dx * mid, center[1] + dy * mid):
                lo = mid
            else:
                hi = mid
        out.append((center[0] + dx * lo, center[1] + dy * lo))
    return out


def build_cuore(col):
    """Il cuore: due cerchi (r 0.2 a ±0.17, -0.12) e il triangolo fino alla punta (0, 0.4), gonfio come un cuscino; rosso"""
    red = material("rosso", (220, 50, 50), gloss=0.5, rough=0.28, rim=0.55)
    tri = [(-0.36, -0.04), (0, 0.4), (0.36, -0.04)]  # in senso antiorario nel piano (u, v)
    outline = union_outline([(-0.17, -0.12, 0.2), (0.17, -0.12, 0.2)], [tri], (0, 0.02))
    pillow(col, "cuore", outline, red, thickness=0.16, falloff=0.2)


def build_moneta(col):
    """La moneta: il bordo scuro (r 0.32), la faccia d'oro (r 0.26) e il centro chiaro in rilievo (r 0.16)"""
    rim = material("oro_scuro", (196, 140, 30), gloss=0.5, rough=0.25, rim=0.6)
    face = material("oro", (244, 192, 64), gloss=0.55, rough=0.22, rim=0.75)
    light = material("oro_chiaro", (250, 214, 110), gloss=0.55, rough=0.22, rim=0.8)
    # il disco: spessore 0.09, con lo spigolo arrotondato
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, segments=64, radius1=0.32, radius2=0.32, depth=0.09)
    bmesh.ops.bevel(bm, geom=[e for e in bm.edges if len(e.link_faces) == 2 and abs(e.link_faces[0].normal.z - e.link_faces[1].normal.z) > 0.5],
                    offset=0.02, segments=4, affect='EDGES')
    bmesh.ops.rotate(bm, verts=bm.verts, cent=(0, 0, 0), matrix=Matrix.Rotation(math.pi / 2, 4, 'X'))
    link(col, "disco", bm, rim)
    # la faccia: un po' sopra il disco, su tutte e due le parti; il centro in rilievo
    for side in (-1, 1):
        for name, r, h, m in (("faccia", 0.2624, 0.051, face), ("centro", 0.16, 0.066, light)):
            bm = bmesh.new()
            bmesh.ops.create_cone(bm, cap_ends=True, segments=64, radius1=r, radius2=r * 0.96, depth=0.012)
            bmesh.ops.rotate(bm, verts=bm.verts, cent=(0, 0, 0), matrix=Matrix.Rotation(-side * math.pi / 2, 4, 'X'))
            bmesh.ops.translate(bm, vec=(0, side * h, 0), verts=bm.verts)
            o = link(col, f"{name}{side}", bm, m)
            for p in o.data.polygons:
                p.use_smooth = abs(p.normal.y) < 0.5


FONT = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))) if "__file__" in globals() else "", "assets", "fonts", "FiraSans-Bold.ttf")


def rounded_rect_outline(u, v, w, h, round_, n=10):
    """Il contorno di DrawRectangleRounded(u, v, w, h, roundness): il raggio degli angoli è roundness * min(w, h) / 2"""
    r = round_ * min(w, h) / 2
    pts = []
    corners = [(u + w - r, v + r, -math.pi / 2), (u + w - r, v + h - r, 0), (u + r, v + h - r, math.pi / 2), (u + r, v + r, math.pi)]
    for cx, cy, a0 in corners:
        for k in range(n + 1):
            a = a0 + (math.pi / 2) * k / n
            pts.append((cx + math.cos(a) * r, cy + math.sin(a) * r))
    return pts


def slab(col, name, outline, mat, depth, front, bevel=0.01, segs=3):
    """Una lastra: la sagoma (punti (u, v)) estrusa in profondità da front (y, verso chi guarda negativo) per depth, con gli
    spigoli davanti e dietro smussati"""
    bm = bmesh.new()
    vs = [bm.verts.new((u, front, -v)) for u, v in outline]
    f = bm.faces.new(vs)
    ext = bmesh.ops.extrude_face_region(bm, geom=[f])
    moved = [e for e in ext['geom'] if isinstance(e, bmesh.types.BMVert)]
    bmesh.ops.translate(bm, vec=(0, depth, 0), verts=moved)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    if bevel > 0:
        rim = [e for e in bm.edges if len(e.link_faces) == 2 and abs(e.link_faces[0].normal.y) > 0.9 or
               (len(e.link_faces) == 2 and abs(e.link_faces[1].normal.y) > 0.9)]
        bmesh.ops.bevel(bm, geom=rim, offset=bevel, segments=segs, affect='EDGES', clamp_overlap=True)
    o = link(col, name, bm, mat)
    for p in o.data.polygons:
        p.use_smooth = abs(p.normal.y) < 0.95
    return o


def disk(col, name, u, v, r, mat, front, depth, bevel=0.02):
    return slab(col, name, [(u + math.cos(a) * r, v + math.sin(a) * r) for a in [2 * math.pi * k / 72 for k in range(72)]], mat, depth, front, bevel, 4)


def glyph(col, name, text, box, mat, front, depth):
    """Una lettera dal font dell'app (Fira Sans Bold), estrusa, adattata al riquadro (u0, u1, v0, v1) che occupa nell'icona"""
    cu = bpy.data.curves.new(name, 'FONT')
    cu.body = text
    if os.path.exists(FONT):
        cu.font = bpy.data.fonts.load(FONT, check_existing=True)
    cu.extrude = depth / 2
    cu.bevel_depth = 0.0
    tmp = bpy.data.objects.new(name + "_t", cu)
    col.objects.link(tmp)
    bpy.context.view_layer.update()
    me = bpy.data.meshes.new_from_object(tmp.evaluated_get(bpy.context.evaluated_depsgraph_get()))
    bpy.data.objects.remove(tmp)
    # la lettera sta nel piano x, y del testo: nel modello x = u, z = -v (y del testo in alto), profondità lungo y
    xs = [v.co.x for v in me.vertices]
    ys = [v.co.y for v in me.vertices]
    u0, u1, v0, v1 = box
    sx = (u1 - u0) / (max(xs) - min(xs))
    sz = (v1 - v0) / (max(ys) - min(ys))
    for vt in me.vertices:
        x, y, z = vt.co
        vt.co = ((x - min(xs)) * sx + u0, front + depth / 2 - z, -((max(ys) - y) * sz + v0))
    me.materials.append(mat)
    for p in me.polygons:
        p.use_smooth = False
    o = bpy.data.objects.new(name, me)
    col.objects.link(o)
    return o


def tri_prism(col, name, pts, mat, front, depth):
    return slab(col, name, pts, mat, depth, front, bevel=0.004, segs=2)


def build_batteria(col):
    green = material("verde", (96, 196, 112), gloss=0.4, rough=0.3)
    steel = material("acciaio", (150, 156, 166), gloss=0.6, rough=0.2)
    ink = material("inchiostro", (30, 24, 26), gloss=0.2, rough=0.4, rim=0.8)
    slab(col, "corpo", rounded_rect_outline(-0.2, -0.3, 0.4, 0.68, 0.2), green, 0.26, -0.13, bevel=0.03, segs=4)
    slab(col, "polo", rounded_rect_outline(-0.08, -0.4, 0.16, 0.14, 0.3), steel, 0.14, -0.07, bevel=0.015)
    for side in (-1, 1):  # il fulmine davanti e dietro, in rilievo
        f = -0.145 if side < 0 else 0.13
        tri_prism(col, f"fulmine_a{side}", [(0.06, -0.18), (-0.12, 0.06), (0.02, 0.06)], ink, f, 0.015)
        tri_prism(col, f"fulmine_b{side}", [(-0.06, 0.26), (0.12, 0.02), (-0.02, 0.02)], ink, f, 0.015)


def build_gettone(col, outer, outer_rgb, face_rgb, letter, box, name_mat):
    """Un gettone: il disco col bordo scuro, la faccia in rilievo, la lettera bianca in rilievo, davanti e dietro"""
    edge = material(name_mat + "_bordo", outer_rgb, gloss=0.4, rough=0.25)
    face = material(name_mat, face_rgb, gloss=0.45, rough=0.25, rim=0.75)
    white = material("bianco", (255, 255, 255), gloss=0.3, rough=0.3, rim=0.85)
    disk(col, "disco", 0, 0, outer, edge, -0.05, 0.1, bevel=0.025)
    disk(col, "faccia_davanti", 0, 0, outer * 0.833, face, -0.062, 0.02, bevel=0.008)
    disk(col, "faccia_dietro", 0, 0, outer * 0.833, face, 0.042, 0.02, bevel=0.008)
    glyph(col, "lettera_davanti", letter, box, white, -0.08, 0.025)
    g = glyph(col, "lettera_dietro", letter, box, white, 0.055, 0.025)
    for vt in g.data.vertices:  # dietro: la lettera vista da dietro è dritta
        vt.co.x = -vt.co.x


def build_token(col):
    build_gettone(col, 0.36, (50, 100, 170), (84, 150, 220), "T", (-0.092, 0.096, -0.131, 0.117), "blu")


def build_megatoken(col):
    build_gettone(col, 0.37, (110, 60, 160), (168, 104, 220), "M", (-0.129, 0.129, -0.131, 0.117), "viola")


def build_score(col):
    """La stella dello score: cinque punte e il cerchio al centro, gonfia; d'oro"""
    gold = material("oro", (244, 192, 64), gloss=0.55, rough=0.22, rim=0.6)
    tris = []
    for k in range(5):
        a = k * 1.2566 - 1.5708
        tri = [(math.cos(a) * 0.42, math.sin(a) * 0.42), (math.cos(a + 2.2) * 0.17, math.sin(a + 2.2) * 0.17), (math.cos(a - 2.2) * 0.17, math.sin(a - 2.2) * 0.17)]
        tris.append(tri)
    outline = union_outline([(0, 0, 0.2)], tris, (0, 0), n=600)
    pillow(col, "stella", outline, gold, thickness=0.12, falloff=0.16, spacing=0.01)


def coin_at(col, name, u, v, r, y0, mats):
    """Una moneta dell'icona (coin(): bordo r, faccia 0.82 r, centro 0.5 r), centrata in (u, v), a profondità y0"""
    rim, face, light = mats
    t = 0.09 * r / 0.32
    disk(col, name + "_disco", u, v, r, rim, y0 - t / 2, t, bevel=0.02 * r / 0.32)
    for side in (-1, 1):
        f = y0 - t / 2 - 0.008 if side < 0 else y0 + t / 2 - 0.004
        disk(col, f"{name}_faccia{side}", u, v, r * 0.82, face, f, 0.012, bevel=0.004)
        f2 = y0 - t / 2 - 0.02 if side < 0 else y0 + t / 2 + 0.004
        disk(col, f"{name}_centro{side}", u, v, r * 0.5, light, f2, 0.016, bevel=0.005)


def coin_mats():
    return (material("oro_scuro", (196, 140, 30), gloss=0.5, rough=0.25, rim=0.6), material("oro", (244, 192, 64), gloss=0.55, rough=0.22, rim=0.75),
            material("oro_chiaro", (250, 214, 110), gloss=0.55, rough=0.22, rim=0.8))


def build_monete(col):
    """Il mucchietto: tre monete, quelle disegnate dopo davanti"""
    m = coin_mats()
    coin_at(col, "m1", -0.14, 0.1, 0.22, 0.07, m)
    coin_at(col, "m2", 0.16, 0.14, 0.2, 0.035, m)
    coin_at(col, "m3", 0, -0.1, 0.24, 0.0, m)


def build_sacco(col):
    """Il sacco: il corpo tondo con il collo (gonfio), la bocca aperta in alto, il laccio, il $ davanti e dietro"""
    wood = material("tela", (122, 78, 44), gloss=0.12, rough=0.5)
    paper = material("laccio", (236, 224, 196), gloss=0.15, rough=0.45)
    gold = material("dollaro", (240, 214, 130), gloss=0.35, rough=0.3, rim=0.8)
    body = union_outline([(0, 0.12, 0.3)], [[(-0.22, -0.02), (0, -0.26), (0.22, -0.02)]], (0, 0.1), n=360)
    pillow(col, "corpo", body, wood, thickness=0.26, falloff=0.24, spacing=0.012)
    pillow(col, "bocca", [(-0.16, -0.4), (0.16, -0.4), (0, -0.2)], wood, thickness=0.08, falloff=0.05, spacing=0.008)
    slab(col, "laccio", rounded_rect_outline(-0.12, -0.26, 0.24, 0.06, 0.5), paper, 0.3, -0.15, bevel=0.02)  # avvolge il collo
    glyph(col, "dollaro_davanti", "$", (-0.066, 0.064, -0.01, 0.25), gold, -0.275, 0.03)
    g = glyph(col, "dollaro_dietro", "$", (-0.066, 0.064, -0.01, 0.25), gold, 0.245, 0.03)
    for vt in g.data.vertices:
        vt.co.x = -vt.co.x


def build_forziere(col):
    """Il forziere: la cassa, il coperchio bombato, la fascia d'oro tutto intorno, la serratura col buco"""
    wood = material("legno", (122, 78, 44), gloss=0.15, rough=0.45)
    gold = material("oro", (244, 192, 64), gloss=0.55, rough=0.22, rim=0.6)
    ink = material("inchiostro", (30, 24, 26), gloss=0.1, rough=0.5, rim=0.9)
    slab(col, "cassa", rounded_rect_outline(-0.38, -0.06, 0.76, 0.4, 0.15), wood, 0.5, -0.25, bevel=0.015)
    # il coperchio: di fronte il rettangolo arrotondato; di lato bombato (una mezza botte)
    bm = bmesh.new()
    outline = rounded_rect_outline(-0.38, -0.3, 0.76, 0.3, 0.5)
    rows = []
    N = 16
    for k in range(N + 1):
        y = -0.25 + 0.5 * k / N
        bulge = math.sqrt(max(0.0, 1 - (2 * k / N - 1) ** 2))  # più alto in mezzo
        row = []
        for u, v in outline:
            vv = v
            if v < -0.15:  # la parte di sopra si alza in mezzo (verso il retro e il davanti scende)
                vv = -0.15 + (v + 0.15) * (0.45 + 0.55 * bulge)
            row.append(bm.verts.new((u, y, -vv)))
        rows.append(row)
    n = len(outline)
    for k in range(N):
        for i in range(n):
            bm.faces.new((rows[k][i], rows[k][(i + 1) % n], rows[k + 1][(i + 1) % n], rows[k + 1][i]))
    bm.faces.new(list(reversed(rows[0])))
    bm.faces.new(rows[-1])
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    o = link(col, "coperchio", bm, wood)
    for p in o.data.polygons:
        p.use_smooth = abs(p.normal.y) < 0.95
    slab(col, "fascia", [(-0.39, -0.08), (0.39, -0.08), (0.39, -0.02), (-0.39, -0.02)], gold, 0.52, -0.26, bevel=0.006)
    slab(col, "serratura", rounded_rect_outline(-0.07, -0.14, 0.14, 0.18, 0.3), gold, 0.03, -0.28, bevel=0.008)
    disk(col, "buco", 0, -0.04, 0.03, ink, -0.29, 0.02, bevel=0.0)


def build_cassaforte(col):
    """La cassaforte: la scatola d'acciaio, lo sportello, la manopola con la leva d'oro, i cardini"""
    dark = material("acciaio_scuro", (92, 98, 110), gloss=0.5, rough=0.25)
    steel = material("acciaio", (150, 156, 166), gloss=0.55, rough=0.22)
    gold = material("oro", (244, 192, 64), gloss=0.55, rough=0.22, rim=0.6)
    ink = material("inchiostro", (30, 24, 26), gloss=0.2, rough=0.4, rim=0.85)
    slab(col, "scatola", rounded_rect_outline(-0.38, -0.38, 0.76, 0.76, 0.15), dark, 0.6, -0.3, bevel=0.02)
    slab(col, "sportello", rounded_rect_outline(-0.3, -0.3, 0.6, 0.6, 0.1), steel, 0.05, -0.33, bevel=0.01)
    disk(col, "manopola", 0, 0, 0.17, dark, -0.37, 0.05, bevel=0.012)
    box_between(col, "leva", P(0, 0, -0.385), P(0.15, 0, -0.385), 0.04, 0.03, gold, bevel=0.006)
    disk(col, "perno", 0, 0, 0.04, gold, -0.41, 0.05, bevel=0.01)
    slab(col, "cardine1", [(0.2, -0.2), (0.25, -0.2), (0.25, -0.08), (0.2, -0.08)], ink, 0.03, -0.355, bevel=0.004)
    slab(col, "cardine2", [(0.2, 0.08), (0.25, 0.08), (0.25, 0.2), (0.2, 0.2)], ink, 0.03, -0.355, bevel=0.004)


BUILDERS = {"chiave": build_chiave, "cuore": build_cuore, "moneta": build_moneta, "batteria": build_batteria, "token": build_token,
            "megatoken": build_megatoken, "score": build_score, "monete": build_monete, "sacco": build_sacco, "forziere": build_forziere,
            "cassaforte": build_cassaforte}


def build(name):
    col = reset()
    BUILDERS[name](col)
    return col


def compare(name, icon_png, out_dir):
    """Il confronto: icona e modello di fronte (cmp), e il modello girato (rot0..rot3)"""
    sc = bpy.context.scene
    col = bpy.data.collections["Pickup"]
    off = Vector((0.55, 0, 0))
    for o in col.objects:
        o.location += off
    img = bpy.data.images.load(icon_png)
    bpy.ops.mesh.primitive_plane_add(size=1, location=(-0.55, 0, 0), rotation=(math.pi / 2, 0, 0))
    pl = bpy.context.active_object
    pl.name = "icona"
    m = bpy.data.materials.new("icona")
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    out = nt.nodes.new('ShaderNodeOutputMaterial')
    tex = nt.nodes.new('ShaderNodeTexImage')
    tex.image = img
    em = nt.nodes.new('ShaderNodeEmission')
    tr = nt.nodes.new('ShaderNodeBsdfTransparent')
    mix = nt.nodes.new('ShaderNodeMixShader')
    nt.links.new(tex.outputs['Color'], em.inputs['Color'])
    nt.links.new(tex.outputs['Alpha'], mix.inputs[0])
    nt.links.new(tr.outputs[0], mix.inputs[1])
    nt.links.new(em.outputs[0], mix.inputs[2])
    nt.links.new(mix.outputs[0], out.inputs['Surface'])
    pl.data.materials.append(m)
    cd = bpy.data.cameras.new("cam")
    cd.type = 'ORTHO'
    cam = bpy.data.objects.new("cam", cd)
    sc.collection.objects.link(cam)
    sc.camera = cam
    lamp = bpy.data.objects["lampada"]

    def shoot(path, loc, look, scale, rx, ry):
        sc.render.resolution_x, sc.render.resolution_y = rx, ry
        cd.ortho_scale = scale
        cam.location = loc
        cam.rotation_euler = (Vector(look) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
        sc.render.filepath = path
        bpy.ops.render.render(write_still=True)

    lamp.location = off + LIGHT_DIR * 2.2
    shoot(os.path.join(out_dir, f"{name}_cmp.png"), (0, -5, 0), (0, 0, 0), 2.1, 1024, 512)
    pl.hide_render = True
    for i, (yaw, pitch) in enumerate([(35, 10), (70, 15), (-40, 35), (180, 10)]):
        y, p = math.radians(yaw), math.radians(pitch)
        d = Vector((math.sin(y) * math.cos(p), -math.cos(y) * math.cos(p), math.sin(p)))
        shoot(os.path.join(out_dir, f"{name}_rot{i}.png"), off + d * 5, off, 1.05, 400, 400)
    pl.hide_render = False
