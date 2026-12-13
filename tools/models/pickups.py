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


BUILDERS = {"chiave": build_chiave, "cuore": build_cuore, "moneta": build_moneta}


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
