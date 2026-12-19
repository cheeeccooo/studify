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


def material(name, rgb, gloss=0.35, rough=0.3, rim=0.55, alpha=1.0):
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
    if alpha < 1.0:  # il vetro: trasparente, di più dove lo si guarda di fronte
        tr = nt.nodes.new('ShaderNodeBsdfTransparent')
        mx = nt.nodes.new('ShaderNodeMixShader')
        fr = nt.nodes.new('ShaderNodeLayerWeight')
        fr.inputs['Blend'].default_value = 0.4
        mp = nt.nodes.new('ShaderNodeMapRange')
        mp.inputs['To Min'].default_value = alpha
        mp.inputs['To Max'].default_value = min(1.0, alpha + 0.3)
        nt.links.new(fr.outputs['Fresnel'], mp.inputs['Value'])
        nt.links.new(mp.outputs[0], mx.inputs[0])
        nt.links.new(tr.outputs[0], mx.inputs[1])
        nt.links.new(add.outputs[0], mx.inputs[2])
        nt.links.new(mx.outputs[0], out.inputs['Surface'])
        try:
            m.surface_render_method = 'BLENDED'
        except Exception:
            pass
    else:
        nt.links.new(add.outputs[0], out.inputs['Surface'])
    m['alpha'] = alpha
    m['icon_color'] = list(rgb)
    m['gloss'] = gloss
    m['rough'] = rough
    m['rim'] = rim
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


def print_on(obj_glyph, surface, side, lift=0.004):
    """Stampa una lettera su una superficie curva: ogni punto della lettera va sulla superficie (lungo y), più il suo
    spessore; side -1 davanti, +1 dietro"""
    from mathutils.bvhtree import BVHTree
    bpy.context.view_layer.update()
    tree = BVHTree.FromObject(surface, bpy.context.evaluated_depsgraph_get())
    ys = [v.co.y for v in obj_glyph.data.vertices]
    mid = (max(ys) + min(ys)) / 2
    for v in obj_glyph.data.vertices:
        start = Vector((v.co.x, side * 2.0, v.co.z))
        hit = tree.ray_cast(start, Vector((0, -side, 0)), 4.0)
        if hit[0] is None:
            continue
        rel = (v.co.y - mid) * -side  # quanto il punto sporge (la faccia davanti della lettera sporge di più)
        v.co.y = hit[0].y + side * (lift + max(0.0, rel) * 2)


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
    """Tre monete normali impilate, coricate, un po' sfalsate (come una pila vera)"""
    m = coin_mats()
    for k, (du, dd, rot) in enumerate([(0.0, 0.0, 0.0), (0.035, -0.02, 0.6), (-0.02, 0.025, 1.3)]):
        tmp = bpy.data.collections.new("tmp")
        bpy.context.scene.collection.children.link(tmp)
        coin_at(tmp, f"m{k}", 0, 0, 0.32, 0, m)
        t = 0.09 + 0.024
        for o in list(tmp.objects):
            # coricata: l'asse della moneta (y) diventa verticale; poi impilata
            o.data.transform(Matrix.Rotation(math.pi / 2, 4, 'X'))
            o.data.transform(Matrix.Rotation(rot, 4, 'Z'))
            o.location = (du, dd, -0.25 + k * t)
            tmp.objects.unlink(o)
            col.objects.link(o)
        bpy.data.collections.remove(tmp)


def rivet(col, name, center, normal, r, mat):
    """Un chiodo: una cupoletta sulla superficie (center nel modello, normal verso fuori)"""
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=16, v_segments=8, radius=r)
    bmesh.ops.scale(bm, vec=(1, 1, 0.55), verts=bm.verts)
    rot = Vector(normal).normalized().to_track_quat('Z', 'Y').to_matrix().to_4x4()
    bmesh.ops.transform(bm, verts=bm.verts, matrix=Matrix.Translation(center) @ rot)
    return link(col, name, bm, mat)


def torus(col, name, center, axis, ra, rb, r, mat, a0=0.0, a1=2 * math.pi, seg=48, rseg=10):
    """Un anello (ellittico: semiassi ra, rb) intorno all'asse, sezione r; da a0 ad a1"""
    ax = Vector(axis).normalized()
    e1 = ax.orthogonal().normalized()
    e2 = ax.cross(e1)
    verts, faces = [], []
    closed = abs(a1 - a0 - 2 * math.pi) < 1e-6
    n = seg if closed else seg + 1
    for i in range(n):
        t = a0 + (a1 - a0) * i / seg
        c = Vector(center) + e1 * (math.cos(t) * ra) + e2 * (math.sin(t) * rb)
        tang = (e1 * (-math.sin(t) * ra) + e2 * (math.cos(t) * rb)).normalized()
        nn = tang.cross(ax).normalized()
        for j in range(rseg):
            p = 2 * math.pi * j / rseg
            verts.append(tuple(c + nn * (math.cos(p) * r) + ax * (math.sin(p) * r)))
    rows = n if closed else n - 1
    for i in range(rows):
        for j in range(rseg):
            a = i * rseg + j
            b = ((i + 1) % n) * rseg + j
            c = ((i + 1) % n) * rseg + (j + 1) % rseg
            d = i * rseg + (j + 1) % rseg
            faces.append((a, b, c, d))
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    me.materials.append(mat)
    for p in me.polygons:
        p.use_smooth = True
    o = bpy.data.objects.new(name, me)
    col.objects.link(o)
    return o


def tube_path(col, name, pts, r, mat, seg=10):
    """Un tubo liscio lungo i punti (le maniglie, le anse)"""
    verts, faces = [], []
    n = len(pts)
    e1 = None
    tp = None
    for i, c in enumerate(pts):
        c = Vector(c)
        t = (Vector(pts[min(i + 1, n - 1)]) - Vector(pts[max(i - 1, 0)])).normalized()
        # la sezione scorre lungo il tubo senza girare su se stessa (trasporto parallelo)
        if e1 is None:
            e1 = t.orthogonal().normalized()
        else:
            e1 = (tp.rotation_difference(t) @ e1)
            e1 = (e1 - t * e1.dot(t)).normalized()
        tp = t
        e2 = t.cross(e1)
        for j in range(seg):
            a = 2 * math.pi * j / seg
            verts.append(tuple(c + e1 * (math.cos(a) * r) + e2 * (math.sin(a) * r)))
    for i in range(n - 1):
        for j in range(seg):
            faces.append((i * seg + j, (i + 1) * seg + j, (i + 1) * seg + (j + 1) % seg, i * seg + (j + 1) % seg))
    faces.append(tuple(reversed(range(seg))))
    faces.append(tuple(range((n - 1) * seg, n * seg)))
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    me.materials.append(mat)
    for p in me.polygons:
        p.use_smooth = True
    o = bpy.data.objects.new(name, me)
    col.objects.link(o)
    return o


def build_sacco(col):
    """Il sacco di tela: gonfio e appesantito in basso, vissuto (qualche bozzo, le pieghe verso il collo), legato dalla
    corda a due giri col nodo; sopra la corda la tela si apre in un'imboccatura ondulata, e dentro si vede l'oro"""
    from mathutils import noise
    wood = material("tela", (122, 78, 44), gloss=0.1, rough=0.55, rim=0.5)
    inside = material("dentro", (58, 36, 22), gloss=0.0, rough=0.6, rim=0.9)
    rope = material("corda", (226, 210, 176), gloss=0.12, rough=0.5, rim=0.6)
    gold = material("dollaro", (240, 214, 130), gloss=0.25, rough=0.35, rim=0.85)
    neck = Vector((0, 0, 0.24))
    body = union_outline([(0, 0.12, 0.3)], [[(-0.25, -0.02), (-0.09, -0.24), (0.09, -0.24), (0.25, -0.02)]], (0, 0.1), n=360)
    o = corpo = pillow(col, "corpo", body, wood, thickness=0.26, falloff=0.24, spacing=0.01)
    for v in o.data.vertices:
        x, y, z = v.co
        p3 = Vector((x, 0, z))
        if z > 0.16:  # il collo: più tondo (non piatto come la sagoma gonfiata)
            y = math.copysign(max(abs(y), 0.075 * math.sqrt(max(0.0, 1 - (x / 0.1) ** 2)) * min(1.0, (z - 0.16) / 0.06)), y if y != 0 else 1)
        down = max(0.0, (-z - 0.05) / 0.37)
        y *= 1 + 0.32 * down                                   # più largo in basso
        y *= 1 + 0.06 * math.tanh(x * 6)                       # un lato appena più gonfio
        y *= 1 + 0.06 * noise.noise(p3 * 8 + Vector((3.1, 0, 1.7))) + 0.025 * noise.noise(p3 * 20)  # qualche bozzo
        d = math.hypot(x, z - neck.z)
        w = max(0.0, 1 - d / 0.34) ** 1.4
        th = math.atan2(x, neck.z - z) + 0.12 * noise.noise(p3 * 5)
        y *= 1 + (0.14 + 0.05 * noise.noise(Vector((th * 3, 0.5, 0)))) * w * math.sin(th * 10 + 0.8)  # le pieghe
        if z < -0.33:  # la base schiacciata a terra
            v.co.z = -0.33 + (z + 0.33) * 0.6
            v.co.x = x * (1 + (-0.33 - z) * 0.4)
        v.co.y = y
    # l'imboccatura: dal collo stretto (sotto la corda) all'orlo ovale e ondulato, un po' inclinato verso chi guarda
    z0, z1 = 0.205, 0.37
    rings, segs = 14, 48
    verts, faces = [], []
    for i in range(rings + 1):
        t = i / rings
        z = z0 + (z1 - z0) * t
        rx = 0.095 + (0.2 - 0.095) * t ** 0.8
        ry = 0.078 + (0.14 - 0.078) * t ** 0.8
        for j in range(segs):
            a = 2 * math.pi * j / segs
            wob = 1 + 0.12 * t * math.sin(a * 7 + 0.5) + 0.05 * t * noise.noise(Vector((math.cos(a) * 3, math.sin(a) * 3, t * 2)))
            zz = z + t * (0.025 * math.sin(a * 5 + 1.2) - 0.03 * math.sin(a))  # l'orlo ondulato, più basso davanti
            verts.append((math.cos(a) * rx * wob, math.sin(a) * ry * wob, zz))
    for i in range(rings):
        for j in range(segs):
            a, b2 = i * segs + j, i * segs + (j + 1) % segs
            faces.append((a, b2, b2 + segs, a + segs))
    me = bpy.data.meshes.new("bocca")
    me.from_pydata(verts, [], faces)
    # le normali verso fuori (la superficie è la faccia esterna; lo spessore va verso dentro ed è l'interno, scuro)
    p0 = me.polygons[len(me.polygons) // 2]
    if p0.normal.dot(Vector((p0.center.x, p0.center.y, 0))) < 0:
        me.flip_normals()
    o = bpy.data.objects.new("bocca", me)
    col.objects.link(o)
    so = o.modifiers.new("s", 'SOLIDIFY')
    so.thickness = 0.014
    so.offset = -1
    so.material_offset = 1
    so.material_offset_rim = 0
    bpy.context.view_layer.update()
    me2 = bpy.data.meshes.new_from_object(o.evaluated_get(bpy.context.evaluated_depsgraph_get()))
    o.modifiers.clear()
    o.data = me2
    me2.materials.append(wood)
    me2.materials.append(inside)
    for p in me2.polygons:
        p.use_smooth = True
    # dentro: il buio in fondo e il mucchietto d'oro, sotto l'orlo, con qualche moneta appoggiata
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=32, v_segments=12, radius=1)
    bmesh.ops.scale(bm, vec=(0.12, 0.085, 0.035), verts=bm.verts)
    bmesh.ops.translate(bm, vec=(0, 0, 0.3), verts=bm.verts)
    link(col, "fondo_buio", bm, inside)
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=32, v_segments=12, radius=1)
    for v in bm.verts:
        v.co.z = max(v.co.z, 0) * (1 + 0.15 * noise.noise(v.co * 4))
    bmesh.ops.scale(bm, vec=(0.12, 0.085, 0.045), verts=bm.verts)
    bmesh.ops.translate(bm, vec=(0, 0, 0.315), verts=bm.verts)
    coins = coin_mats()
    link(col, "oro_dentro", bm, coins[1])
    for k, (x, y, ang, tilt) in enumerate([(0.035, -0.02, 0.4, 0.35), (-0.05, 0.015, -0.5, 0.5), (0.0, 0.04, 1.0, 0.25)]):
        tmp = bpy.data.collections.new("tmp")
        bpy.context.scene.collection.children.link(tmp)
        coin_at(tmp, f"moneta{k}", 0, 0, 0.065, 0, coins)
        for ob in list(tmp.objects):
            ob.data.transform(Matrix.Rotation(math.pi / 2 - tilt, 4, 'X'))  # quasi coricata
            ob.data.transform(Matrix.Rotation(ang, 4, 'Z'))
            ob.location = (x, y, 0.36 + 0.004 * k)
            tmp.objects.unlink(ob)
            col.objects.link(ob)
        bpy.data.collections.remove(tmp)
    # la corda: due giri appoggiati alla tela (un raggio per angolo trova la superficie, la corda ci sta sopra appena
    # stretta), il fiocco davanti con le due anse e i capi che pendono lungo il sacco
    from mathutils.bvhtree import BVHTree
    bpy.context.view_layer.update()
    dg = bpy.context.evaluated_depsgraph_get()
    bm = bmesh.new()
    for ob in (corpo, bpy.data.objects["bocca"]):
        bm.from_object(ob, dg)
    tree = BVHTree.FromBMesh(bm)
    bm.free()
    rr = 0.016

    def surface(z, a):  # il punto della tela fuori, a quell'altezza e angolo
        d = Vector((math.cos(a), math.sin(a), 0))
        hit = tree.ray_cast(Vector((0, 0, z)) + d * 0.6, -d, 0.6)
        return (hit[0] if hit[0] is not None else Vector((0, 0, z)) + d * 0.1), d
    front = None
    for k, z in enumerate((0.2, 0.232)):
        pts = []
        for j in range(65):
            a = 2 * math.pi * j / 64 - math.pi / 2
            p, d = surface(z, a)
            pts.append(tuple(p + d * (rr - 0.004)))
            if j == 0 and k == 0:
                front = p + d * (rr - 0.004)
        tube_path(col, f"giro{k}", pts, rr, rope, seg=10)
    knot = front + Vector((0.015, -0.025, 0.012))
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=16, v_segments=10, radius=0.026)
    bmesh.ops.scale(bm, vec=(1.2, 0.9, 1), verts=bm.verts)
    bmesh.ops.translate(bm, vec=knot, verts=bm.verts)
    link(col, "nodo", bm, rope)
    for sgn in (-1, 1):  # le anse del fiocco: davanti al nodo, un po' in fuori
        pts = []
        for k in range(17):
            t = 2 * math.pi * k / 16
            pts.append(tuple(knot + Vector((sgn * (0.05 + 0.045 * math.cos(t)), -0.012 - 0.012 * math.sin(t), 0.026 * math.sin(t)))))
        tube_path(col, f"ansa_fiocco{sgn}", pts, 0.01, rope)

    def on_body(x, z, lift):  # il punto della tela davanti, a (x, z), sollevato di lift
        hit = tree.ray_cast(Vector((x, -1.0, z)), Vector((0, 1, 0)), 2.0)
        return (hit[0] if hit[0] is not None else Vector((x, -0.2, z))) + Vector((0, -lift, 0))
    for k, (x1, z1) in enumerate([(0.07, 0.06), (-0.025, 0.04)]):
        pts = [tuple(knot)]
        for t in (0.3, 0.55, 0.8, 1.0):  # lungo la tela, verso il basso
            x = knot.x + (x1 - knot.x) * t
            z = knot.z + (z1 - knot.z) * t
            pts.append(tuple(on_body(x, z, 0.012)))
        tube_path(col, f"capo{k}", pts, 0.01, rope)
    g = glyph(col, "dollaro_davanti", "$", (-0.066, 0.064, -0.01, 0.25), gold, -0.3, 0.006)
    print_on(g, corpo, -1)
    g = glyph(col, "dollaro_dietro", "$", (-0.066, 0.064, -0.01, 0.25), gold, 0.3, 0.006)
    for vt in g.data.vertices:
        vt.co.x = -vt.co.x
    print_on(g, corpo, 1)


def build_forziere(col):
    """Il forziere: assi di legno con le fughe, il coperchio bombato ad assi, le fasce di ferro, gli angolari, la fascia
    d'oro con la serratura, i chiodi, le maniglie ad anello sui fianchi"""
    woods = [material(f"legno{k}", c, gloss=0.12, rough=0.5) for k, c in enumerate([(122, 78, 44), (114, 72, 40), (130, 84, 48)])]
    groove = material("fuga", (62, 38, 22), gloss=0.0, rough=0.6, rim=0.9)
    iron = material("ferro", (70, 66, 72), gloss=0.45, rough=0.3)
    gold = material("oro", (244, 192, 64), gloss=0.55, rough=0.22, rim=0.6)
    ink = material("inchiostro", (30, 24, 26), gloss=0.1, rough=0.5, rim=0.9)
    D = 0.5
    # la cassa: il fondo scuro (le fughe) e le assi davanti, dietro e sui fianchi
    slab(col, "cassa", rounded_rect_outline(-0.375, -0.055, 0.75, 0.39, 0.15), groove, D - 0.01, -D / 2 + 0.005, bevel=0.01)
    planks = [(-0.06, 0.07), (0.07, 0.2), (0.2, 0.34)]
    for k, (v0, v1) in enumerate(planks):
        out = rounded_rect_outline(-0.38, v0 + 0.006, 0.76, v1 - v0 - 0.012, 0.15 if k == 2 else 0.05)
        slab(col, f"asse{k}", out, woods[k % 3], D, -D / 2, bevel=0.008)
    # il coperchio bombato, ad assi lungo la profondità
    outline = rounded_rect_outline(-0.38, -0.3, 0.76, 0.3, 0.5)
    N = 5
    for k in range(N):
        y0, y1 = -D / 2 + D * k / N + 0.005, -D / 2 + D * (k + 1) / N - 0.005
        bm = bmesh.new()
        rows = []
        for y in (y0, y1):
            t = (y + D / 2) / D
            bulge = math.sqrt(max(0.0, 1 - (2 * t - 1) ** 2))
            row = []
            for u, v in outline:
                vv = v
                if v < -0.15:
                    vv = -0.15 + (v + 0.15) * (0.45 + 0.55 * bulge)
                row.append(bm.verts.new((u, y, -vv)))
            rows.append(row)
        n = len(outline)
        for i in range(n):
            bm.faces.new((rows[0][i], rows[0][(i + 1) % n], rows[1][(i + 1) % n], rows[1][i]))
        bm.faces.new(list(reversed(rows[0])))
        bm.faces.new(rows[1])
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        o = link(col, f"coperchio{k}", bm, woods[(k + 1) % 3])
        for p in o.data.polygons:
            p.use_smooth = abs(p.normal.y) < 0.95
    # le fasce di ferro: davanti e dietro sulla cassa, e sopra il coperchio seguendone la curva, appoggiate alla superficie
    def lid_top(y):  # l'altezza del coperchio (v) a una profondità, dove è piatto
        t = (y + D / 2) / D
        bulge = math.sqrt(max(0.0, 1 - (2 * t - 1) ** 2))
        return -0.15 + (-0.3 + 0.15) * (0.45 + 0.55 * bulge)
    th, w = 0.012, 0.035
    for u in (-0.26, 0.26):
        for side in (-1, 1):  # sulla cassa, davanti e dietro
            f = -D / 2 - th if side < 0 else D / 2
            slab(col, f"ferro_cassa{u}{side}", [(u - w, -0.02), (u + w, -0.02), (u + w, 0.34), (u - w, 0.34)], iron, th, f, bevel=0.003)
        # sul coperchio: una striscia dal davanti al dietro, che sale sul davanti, passa sopra e scende dietro
        path = [(-D / 2 - th, -0.02)]
        path.append((-D / 2 - th, lid_top(-D / 2 + 1e-4)))
        for k in range(1, 24):
            y = -D / 2 + D * k / 24
            path.append((y, lid_top(y) - th))
        path.append((D / 2 + th, lid_top(D / 2 - 1e-4)))
        path.append((D / 2 + th, -0.02))
        verts, faces = [], []
        for y, v in path:
            for uu in (u - w, u + w):
                verts.append((uu, y, -v))
        for k in range(len(path) - 1):
            i = 2 * k
            faces.append((i, i + 1, i + 3, i + 2))
        me = bpy.data.meshes.new(f"ferro_coperchio{u}")
        me.from_pydata(verts, [], faces)
        o = bpy.data.objects.new(f"ferro_coperchio{u}", me)
        col.objects.link(o)
        so = o.modifiers.new("s", 'SOLIDIFY')
        so.thickness = th
        so.offset = 1
        bpy.context.view_layer.update()
        me2 = bpy.data.meshes.new_from_object(o.evaluated_get(bpy.context.evaluated_depsgraph_get()))
        o.modifiers.clear()
        o.data = me2
        me2.materials.append(iron)
        for vv in (0.03, 0.16, 0.28):
            for side in (-1, 1):
                rivet(col, f"chiodo{u}{vv}{side}", P(u, vv, side * (D / 2 + th)), (0, side, 0), 0.013, iron)
    # gli angolari: piastre sottili sugli spigoli in basso, davanti, dietro e di lato
    for u, sgn in ((-0.38, 1), (0.38, -1)):
        for side in (-1, 1):
            f = -D / 2 - th if side < 0 else D / 2
            tri = [(u, 0.24), (u + sgn * 0.1, 0.34), (u, 0.34)]
            slab(col, f"angolare{u}{side}", tri if sgn > 0 else list(reversed(tri)), gold, th, f, bevel=0.002)
            # sul fianco: un triangolo nella profondità
            yy = side * (D / 2)
            verts = [(u, yy, -0.24), (u, yy - side * 0.1, -0.34), (u, yy, -0.34)]
            me = bpy.data.meshes.new("ang_f")
            me.from_pydata(verts, [], [(0, 1, 2)])
            o = bpy.data.objects.new(f"angolare_fianco{u}{side}", me)
            col.objects.link(o)
            so = o.modifiers.new("s", 'SOLIDIFY')
            so.thickness = th
            so.offset = -sgn
            bpy.context.view_layer.update()
            me2 = bpy.data.meshes.new_from_object(o.evaluated_get(bpy.context.evaluated_depsgraph_get()))
            o.modifiers.clear()
            o.data = me2
            me2.materials.append(gold)
    # la fascia d'oro e la serratura
    slab(col, "fascia", [(-0.39, -0.08), (0.39, -0.08), (0.39, -0.02), (-0.39, -0.02)], gold, D + 0.02, -D / 2 - 0.01, bevel=0.006)
    for uu in (-0.33, -0.18, 0.18, 0.33):
        rivet(col, f"chiodo_fascia{uu}", P(uu, -0.05, -D / 2 - 0.012), (0, -1, 0), 0.012, gold)
    slab(col, "serratura", rounded_rect_outline(-0.07, -0.14, 0.14, 0.18, 0.3), gold, 0.03, -D / 2 - 0.03, bevel=0.008)
    disk(col, "buco", 0, -0.04, 0.03, ink, -D / 2 - 0.035, 0.02, bevel=0.0)
    slab(col, "buco_fessura", [(-0.008, -0.04), (0.008, -0.04), (0.008, 0.0), (-0.008, 0.0)], ink, 0.02, -D / 2 - 0.035, bevel=0.0)
    # le maniglie sui fianchi: due piastrine avvitate e l'ansa a U appesa, con gli estremi nei supporti
    for sgn in (-1, 1):
        x0 = sgn * 0.38
        for yy in (-0.085, 0.085):
            slab(col, f"supporto{sgn}{yy}", [(yy - 0.025, 0.0), (yy + 0.025, 0.0), (yy + 0.025, 0.06), (yy - 0.025, 0.06)], iron, 0.012, 0, bevel=0.002)
            o = col.objects[f"supporto{sgn}{yy}"]
            # la lastra è nel piano u, v: la si gira sul fianco (u diventa la profondità)
            for vt in o.data.vertices:
                u_, y_, z_ = vt.co
                vt.co = (x0 + sgn * (y_ + 0.006), u_, z_)
            rivet(col, f"vite{sgn}{yy}", Vector((x0 + sgn * 0.013, yy, -0.03)), (sgn, 0, 0), 0.01, iron)
        pts = []
        for k in range(21):
            t = math.pi * k / 20
            pts.append((x0 + sgn * 0.03, -0.085 * math.cos(t), -0.03 - 0.075 * math.sin(t)))
        tube_path(col, f"ansa{sgn}", pts, 0.012, iron)


def build_cassaforte(col):
    """La cassaforte: il corpo d'acciaio coi bulloni, lo sportello incassato con la fessura, il quadrante con le tacche e
    l'anello, la leva d'oro, i cardini cilindrici, i piedini"""
    dark = material("acciaio_scuro", (92, 98, 110), gloss=0.5, rough=0.25)
    steel = material("acciaio", (150, 156, 166), gloss=0.55, rough=0.22)
    gap = material("fessura", (36, 38, 44), gloss=0.1, rough=0.5, rim=0.9)
    gold = material("oro", (244, 192, 64), gloss=0.55, rough=0.22, rim=0.6)
    ink = material("inchiostro", (30, 24, 26), gloss=0.3, rough=0.35, rim=0.85)
    slab(col, "scatola", rounded_rect_outline(-0.38, -0.38, 0.76, 0.76, 0.15), dark, 0.6, -0.3, bevel=0.025, segs=4)
    # lo sportello: incassato nel telaio, con la fessura scura intorno
    slab(col, "incasso", rounded_rect_outline(-0.305, -0.305, 0.61, 0.61, 0.11), gap, 0.02, -0.305, bevel=0.0)
    slab(col, "sportello", rounded_rect_outline(-0.29, -0.29, 0.58, 0.58, 0.1), steel, 0.05, -0.33, bevel=0.012, segs=4)
    slab(col, "pannello", rounded_rect_outline(-0.24, -0.24, 0.4, 0.48, 0.08), steel, 0.01, -0.337, bevel=0.006)
    # i bulloni agli angoli del corpo
    for u in (-0.345, 0.345):
        for vv in (-0.345, 0.345):
            rivet(col, f"bullone{u}{vv}", P(u, vv, -0.302), (0, -1, 0), 0.018, steel)
    # il quadrante: l'anello rialzato, le tacche, la manopola
    disk(col, "quadrante", 0, 0, 0.17, dark, -0.37, 0.05, bevel=0.012)
    torus(col, "anello", P(0, 0, -0.372), (0, 1, 0), 0.155, 0.155, 0.01, steel)
    for k in range(24):
        a = 2 * math.pi * k / 24
        r0, r1 = (0.115, 0.14) if k % 6 else (0.1, 0.14)
        box_between(col, f"tacca{k}", P(math.cos(a) * r0, math.sin(a) * r0, -0.373), P(math.cos(a) * r1, math.sin(a) * r1, -0.373), 0.008, 0.006, steel, bevel=0.001)
    box_between(col, "leva", P(0, 0, -0.39), P(0.15, 0, -0.39), 0.04, 0.03, gold, bevel=0.006)
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=16, v_segments=10, radius=0.026)
    bmesh.ops.translate(bm, vec=P(0.15, 0, -0.39), verts=bm.verts)
    link(col, "pomello", bm, gold)
    disk(col, "perno", 0, 0, 0.04, gold, -0.415, 0.05, bevel=0.01)
    # i cardini: le fessure dell'icona come alloggi scuri, con i perni cilindrici dentro
    for vv in ((-0.2, -0.08), (0.08, 0.2)):
        slab(col, f"cardine{vv[0]}", [(0.2, vv[0]), (0.25, vv[0]), (0.25, vv[1]), (0.2, vv[1])], ink, 0.03, -0.355, bevel=0.004)
        cylinder_between(col, f"perno_cardine{vv[0]}", P(0.225, vv[0] - 0.01, -0.36), P(0.225, vv[1] + 0.01, -0.36), 0.014, steel, seg=16)
    # i piedini
    for u in (-0.3, 0.3):
        for y in (-0.22, 0.22):
            slab(col, f"piede{u}{y}", rounded_rect_outline(u - 0.05, 0.38, 0.1, 0.05, 0.4), ink, 0.1, y - 0.05, bevel=0.01)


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
    pl.visible_glossy = False  # l'icona non si specchia nei modelli lucidi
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


def export(name, path):
    """Il modello in assets/models/<nome>.mesh, nel formato del gioco (come la bomba): i materiali (colore dell'icona,
    riflesso, lucentezza) e i triangoli con le normali, nelle coordinate dell'icona (larga 1, centro (0, 0))"""
    col = bpy.data.collections["Pickup"]
    # gli oggetti troppo fitti si alleggeriscono, mantenendo la forma: al più 5000 facce l'uno, 14000 in tutto
    meshes = [ob for ob in col.objects if ob.type == 'MESH']
    total = sum(len(ob.data.polygons) for ob in meshes)
    k = min(1.0, 14000 / max(total, 1))
    for ob in meshes:
        n = len(ob.data.polygons)
        r = min(1.0, 5000 / n) * (k if n > 300 else 1.0)
        if r < 0.99:
            de = ob.modifiers.new("alleggerisci", 'DECIMATE')
            de.ratio = r
    bpy.context.view_layer.update()
    dg = bpy.context.evaluated_depsgraph_get()
    mats, lines = [], []
    for ob in col.objects:
        if ob.type not in ('MESH', 'CURVE', 'FONT') or ob.get('solo_blender'):  # solo_blender: c'è solo nel confronto
            continue
        ev = ob.evaluated_get(dg)
        me = ev.to_mesh()
        me.calc_loop_triangles()
        mw = ob.matrix_world
        nm = mw.to_3x3().inverted().transposed()
        zs = [(mw @ v.co).z for v in me.vertices] or [0.0]
        z0, z1 = min(zs), max(zs)  # nel fuoco: l'altezza 0-1 dentro la fiamma
        for lt in me.loop_triangles:
            m = me.materials[lt.material_index] if me.materials else None
            if m is None or 'icon_color' not in m:
                continue
            if m.name not in mats:
                mats.append(m.name)
            mi = mats.index(m.name)
            vs = []
            for li, vi in zip(lt.loops, lt.vertices):
                p = mw @ me.vertices[vi].co
                n = (nm @ (me.corner_normals[li].vector if lt.use_smooth else lt.normal)).normalized()
                h = (p.z - z0) / max(z1 - z0, 1e-6) if m.get('flame') else 0.0
                vs.append("%.4f %.4f %.4f %.3f %.3f %.3f %.3f" % (p.x, p.y, p.z, n.x, n.y, n.z, h))
            lines.append("t %d " % mi + " ".join(vs))
        ev.to_mesh_clear()
    out = ["# Studify: %s, da tools/models/pickups.py" % name]
    for mn in mats:
        m = bpy.data.materials[mn]
        c = m['icon_color']
        shin = max(4.0, min(80.0, 2.0 / max(m['rough'], 0.05) ** 2))
        # il nome senza il .001 che Blender aggiunge ai doppioni (il gioco sceglie il tipo dal nome); il vetro con la sua
        # trasparenza
        base = mn.split(".")[0]
        if m.get('flame'):
            out.append("mat %s %d %d %d %.3f %.1f flame" % (base, c[0], c[1], c[2], m['gloss'], shin))
        elif m.get('alpha', 1.0) < 1.0:
            out.append("mat %s %d %d %d %.3f %.1f glass %.3f" % (base, c[0], c[1], c[2], m['gloss'], shin, m['alpha']))
        else:
            out.append("mat %s %d %d %d %.3f %.1f lit" % (base, c[0], c[1], c[2], m['gloss'], shin))
    nl = chr(10)
    with open(path, "w", encoding="utf-8", newline=nl) as f:
        f.write(nl.join(out + lines) + nl)
    return len(lines)
